// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "download_queue.hpp"

#include "store/content_store.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QNetworkRequest>
#include <QSet>
#include <QTimer>

#include <functional>
#include <memory>
#include <utility>

namespace modtaker {

namespace {

class FunctionRunnable : public QRunnable
{
public:
    explicit FunctionRunnable(std::function<void()> work)
        : m_work(std::move(work))
    {
    }

    void run() override { m_work(); }

private:
    std::function<void()> m_work;
};

void runInPool(QThreadPool &pool, std::function<void()> work)
{
    pool.start(new FunctionRunnable(std::move(work)));
}

bool computeSha1(const QString &path, QString *output)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha1);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1 << 20);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError) {
            return false;
        }
        hash.addData(chunk);
    }
    *output = QString::fromLatin1(hash.result().toHex());
    return true;
}

bool fileIsValid(const QString &path, const QString &sha1, qint64 size)
{
    const QFileInfo info(path);
    if (!info.isFile()) {
        return false;
    }
    if (size >= 0 && info.size() != size) {
        return false;
    }

    QString actualSha1;
    if (!computeSha1(path, &actualSha1)) {
        return false;
    }
    return actualSha1.compare(sha1, Qt::CaseInsensitive) == 0;
}

bool storeObjectIsValid(const ContentStore &store, const QString &sha1, qint64 size, const QString &objectPath)
{
    const QFileInfo info(objectPath);
    if (!info.isFile()) {
        return false;
    }
    if (size >= 0 && info.size() != size) {
        return false;
    }
    return store.hasValidObject(sha1);
}

bool destinationIsStoreObject(const QString &destinationPath, const QString &objectPath)
{
    if (objectPath.isEmpty()) {
        return false;
    }
    const QString destinationCanonical = QFileInfo(destinationPath).canonicalFilePath();
    if (destinationCanonical.isEmpty()) {
        return false;
    }
    return destinationCanonical == QFileInfo(objectPath).canonicalFilePath();
}

QString partPathFor(const QString &destinationPath)
{
    return destinationPath + QStringLiteral(".part");
}

} // namespace

DownloadQueue::DownloadQueue(QObject *parent)
    : QObject(parent)
{
}

DownloadQueue::~DownloadQueue()
{
    // Let workers finish while this object is alive; queued callbacks are dropped on destruction.
    m_pool.waitForDone();
    cleanupActive();
}

void DownloadQueue::setStoreRoot(const QString &storeRoot)
{
    m_storeRoot = storeRoot.trimmed();
}

bool DownloadQueue::start(QList<DownloadItem> items, int maxConcurrent)
{
    if (m_running) {
        m_errorString = QStringLiteral("A download is already running");
        return false;
    }

    QSet<QString> seenDestinations;
    for (const DownloadItem &item : items) {
        if (!item.url.isValid() || item.url.isEmpty()) {
            m_errorString = QStringLiteral("Invalid download URL");
            return false;
        }
        if (item.destinationPath.isEmpty()) {
            m_errorString = QStringLiteral("Download destination path is empty");
            return false;
        }
        const QString cleanedDestination = QDir::cleanPath(item.destinationPath);
        if (seenDestinations.contains(cleanedDestination)) {
            m_errorString = QStringLiteral("Duplicate download destination: %1").arg(item.destinationPath);
            return false;
        }
        seenDestinations.insert(cleanedDestination);
        if (item.sha1.isEmpty()) {
            m_errorString = QStringLiteral("Expected SHA1 is missing for %1").arg(item.url.toString());
            return false;
        }
    }

    m_pending.clear();
    m_nextIndex = 0;
    m_activeCount = 0;
    m_completedBytes = 0;
    m_totalBytes = 0;
    m_failed = false;
    m_errorString.clear();
    m_maxConcurrent = qMax(1, maxConcurrent);
    ++m_generation;
    const quint64 generation = m_generation;
    m_running = true;
    m_network.clearAccessCache();

    const QString storeRoot = m_storeRoot;
    auto sharedItems = std::make_shared<QList<DownloadItem>>(std::move(items));
    runInPool(m_pool, [this, generation, sharedItems, storeRoot]() {
        QList<bool> valid;
        QList<bool> reusable;
        valid.reserve(sharedItems->size());
        reusable.reserve(sharedItems->size());
        const ContentStore store(storeRoot);
        for (const DownloadItem &item : std::as_const(*sharedItems)) {
            const bool storeEligible = !storeRoot.isEmpty() && ContentStore::isValidSha1(item.sha1);
            const QString objectPath = storeEligible ? store.objectPath(item.sha1) : QString();
            const bool destinationIsObject = storeEligible
                && destinationIsStoreObject(item.destinationPath, objectPath);
            bool destinationValid = false;
            bool objectValid = false;
            bool objectChecked = false;
            if (destinationIsObject) {
                objectValid = storeObjectIsValid(store, item.sha1, item.size, objectPath);
                objectChecked = true;
                destinationValid = objectValid;
            } else {
                destinationValid = fileIsValid(item.destinationPath, item.sha1, item.size);
            }
            bool canReuse = !destinationValid && storeEligible;
            if (canReuse) {
                if (!objectChecked) {
                    objectValid = storeObjectIsValid(store, item.sha1, item.size, objectPath);
                }
                canReuse = objectValid;
            }
            valid.append(destinationValid);
            reusable.append(canReuse);
        }

        QMetaObject::invokeMethod(this, [this, generation, sharedItems, valid, reusable, storeRoot]() {
            if (!m_running || m_failed || m_generation != generation) {
                return;
            }
            ContentStore store(storeRoot);
            m_pending.reserve(valid.size());
            for (qsizetype i = 0; i < sharedItems->size(); ++i) {
                DownloadItem &item = (*sharedItems)[i];
                if (item.size >= 0) {
                    m_totalBytes += item.size;
                }
                if (valid.at(i)) {
                    const qint64 existingSize = QFileInfo(item.destinationPath).size();
                    m_completedBytes += existingSize;
                    if (item.size < 0) {
                        m_totalBytes += existingSize;
                    }
                } else if (reusable.at(i)) {
                    auto linked = store.linkObject(item.sha1, item.destinationPath, true);
                    if (!linked) {
                        fail(linked.error());
                        return;
                    }
                    const qint64 existingSize = QFileInfo(item.destinationPath).size();
                    m_completedBytes += existingSize;
                    if (item.size < 0) {
                        m_totalBytes += existingSize;
                    }
                } else {
                    m_pending.append(std::move(item));
                }
            }

            emitProgress(true);

            if (m_pending.isEmpty()) {
                QTimer::singleShot(0, this, [this, generation]() {
                    if (m_running && !m_failed && m_generation == generation) {
                        m_running = false;
                        emitProgress(true);
                        emit finished();
                    }
                });
                return;
            }

            startNext();
        }, Qt::QueuedConnection);
    });
    return true;
}

void DownloadQueue::cancel()
{
    if (!m_running) {
        return;
    }
    ++m_generation;
    cleanupActive();
    m_pending.clear();
    m_nextIndex = 0;
    m_activeCount = 0;
    m_running = false;
}

void DownloadQueue::startNext()
{
    if (m_failed) {
        return;
    }

    while (m_activeCount < m_maxConcurrent && m_nextIndex < m_pending.size()) {
        launch(m_pending.at(m_nextIndex++));
        if (m_failed) {
            return;
        }
    }

    if (m_activeCount == 0 && m_nextIndex >= m_pending.size() && m_verifyingParts.isEmpty() && m_running) {
        m_running = false;
        emitProgress(true);
        emit finished();
    }
}

void DownloadQueue::emitProgress(bool force)
{
    if (!force && m_progressTimer.isValid() && m_progressTimer.elapsed() < 50) {
        return;
    }
    if (m_progressTimer.isValid()) {
        m_progressTimer.restart();
    } else {
        m_progressTimer.start();
    }
    emit progress(m_completedBytes, m_totalBytes);
}

void DownloadQueue::launch(const DownloadItem &item)
{
    const QString partPath = partPathFor(item.destinationPath);
    if (!QDir().mkpath(QFileInfo(item.destinationPath).absolutePath())) {
        fail(QStringLiteral("Cannot create directory for %1").arg(item.destinationPath));
        return;
    }

    auto *file = new QFile(partPath);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString message = QStringLiteral("Cannot write %1: %2").arg(partPath, file->errorString());
        delete file;
        fail(message);
        return;
    }

    QNetworkRequest request(item.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", "ModTakerLauncher/0.1.0");
    request.setTransferTimeout(30000);
    QNetworkReply *reply = m_network.get(request);

    ActiveDownload active;
    active.item = item;
    active.file = file;
    m_activeDownloads.insert(reply, active);
    ++m_activeCount;

    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() { handleReadyRead(reply); });
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { handleReplyFinished(reply); });
}

void DownloadQueue::handleReadyRead(QNetworkReply *reply)
{
    auto it = m_activeDownloads.find(reply);
    if (it == m_activeDownloads.end()) {
        return;
    }

    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) {
        return;
    }

    const qint64 written = it.value().file->write(chunk);
    if (written != chunk.size()) {
        fail(QStringLiteral("Failed to write %1: %2").arg(it.value().item.destinationPath, it.value().file->errorString()));
        return;
    }

    it.value().received += written;
    m_completedBytes += written;
    if (it.value().item.size < 0) {
        m_totalBytes += written;
    }
    emitProgress();
}

void DownloadQueue::handleReplyFinished(QNetworkReply *reply)
{
    auto it = m_activeDownloads.find(reply);
    if (it == m_activeDownloads.end()) {
        reply->deleteLater();
        return;
    }

    const ActiveDownload active = it.value();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorString = reply->errorString();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    m_activeDownloads.erase(it);
    --m_activeCount;

    active.file->close();
    delete active.file;
    reply->deleteLater();

    const QString partPath = partPathFor(active.item.destinationPath);
    if (networkError != QNetworkReply::NoError) {
        QFile::remove(partPath);
        fail(QStringLiteral("Download failed for %1: %2").arg(active.item.url.toString(), networkErrorString));
        return;
    }
    if (httpStatus != 0 && httpStatus != 200) {
        QFile::remove(partPath);
        fail(QStringLiteral("HTTP %1 downloading %2").arg(httpStatus).arg(active.item.url.toString()));
        return;
    }

    const QFileInfo partInfo(partPath);
    if (!partInfo.isFile()) {
        fail(QStringLiteral("Download produced no file for %1").arg(active.item.url.toString()));
        return;
    }
    if (active.item.size >= 0 && partInfo.size() != active.item.size) {
        QFile::remove(partPath);
        fail(QStringLiteral("Size mismatch for %1: expected %2 bytes, got %3")
                 .arg(active.item.url.toString())
                 .arg(active.item.size)
                 .arg(partInfo.size()));
        return;
    }

    const quint64 generation = m_generation;
    const QString storeRoot = m_storeRoot;
    m_verifyingParts.append(partPath);
    runInPool(m_pool, [this, generation, active, partPath, storeRoot]() {
        QString actualSha1;
        const bool hashed = computeSha1(partPath, &actualSha1);

        QMetaObject::invokeMethod(this, [this, generation, active, partPath, storeRoot, hashed, actualSha1]() {
            if (!m_running || m_failed || m_generation != generation) {
                return;
            }
            m_verifyingParts.removeAll(partPath);
            if (!hashed || actualSha1.compare(active.item.sha1, Qt::CaseInsensitive) != 0) {
                QFile::remove(partPath);
                fail(QStringLiteral("SHA1 mismatch for %1: expected %2, got %3")
                         .arg(active.item.url.toString(), active.item.sha1, actualSha1));
                return;
            }

            if (storeRoot.isEmpty()) {
                if (QFileInfo::exists(active.item.destinationPath) && !QFile::remove(active.item.destinationPath)) {
                    QFile::remove(partPath);
                    fail(QStringLiteral("Cannot replace %1").arg(active.item.destinationPath));
                    return;
                }
                if (!QFile::rename(partPath, active.item.destinationPath)) {
                    QFile::remove(partPath);
                    fail(QStringLiteral("Cannot move %1 to %2").arg(partPath, active.item.destinationPath));
                    return;
                }
            } else {
                ContentStore store(storeRoot);
                auto stored = store.storeFile(partPath, active.item.sha1, true);
                if (!stored) {
                    QFile::remove(partPath);
                    fail(stored.error());
                    return;
                }
                auto linked = store.linkObject(active.item.sha1, active.item.destinationPath, true);
                if (!linked) {
                    fail(linked.error());
                    return;
                }
            }

            startNext();
        }, Qt::QueuedConnection);
    });
}

void DownloadQueue::fail(const QString &message)
{
    if (m_failed) {
        return;
    }
    ++m_generation;
    m_failed = true;
    m_errorString = message;
    cleanupActive();
    m_pending.clear();
    m_nextIndex = 0;
    m_activeCount = 0;
    m_running = false;
    emit failed(message);
}

void DownloadQueue::cleanupActive()
{
    const QList<QNetworkReply *> replies = m_activeDownloads.keys();
    for (QNetworkReply *reply : replies) {
        const ActiveDownload active = m_activeDownloads.take(reply);
        QObject::disconnect(reply, nullptr, this, nullptr);
        if (active.file != nullptr) {
            active.file->close();
            delete active.file;
        }
        QFile::remove(partPathFor(active.item.destinationPath));
        reply->abort();
        reply->deleteLater();
    }
    m_activeDownloads.clear();
    for (const QString &partPath : std::as_const(m_verifyingParts)) {
        QFile::remove(partPath);
    }
    m_verifyingParts.clear();
}

} // namespace modtaker
