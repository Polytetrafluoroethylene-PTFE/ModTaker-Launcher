// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "version_installer.hpp"

#include "common/json.hpp"
#include "common/path_validation.hpp"
#include "meta/asset_index.hpp"
#include "meta/rule.hpp"
#include "net/download_queue.hpp"

#include <QDir>
#include <QFile>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>

#include <algorithm>
#include <utility>

namespace modtaker {

namespace {

QNetworkRequest makeRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", "ModTakerLauncher/0.1.0");
    request.setTransferTimeout(30000);
    return request;
}

} // namespace

VersionInstaller::VersionInstaller(const InstallOptions &options, QObject *parent)
    : QObject(parent)
    , m_options(options)
    , m_queue(new DownloadQueue(this))
{
    connect(m_queue, &DownloadQueue::progress, this, [this](qint64 completed, qint64 total) {
        if (m_operation == Operation::Install && m_stage == InstallStage::GameFiles) {
            emit progress(completed, total);
        }
    });
    connect(m_queue, &DownloadQueue::finished, this, &VersionInstaller::handleQueueFinished);
    connect(m_queue, &DownloadQueue::failed, this, &VersionInstaller::handleQueueFailed);
}

VersionInstaller::~VersionInstaller()
{
    if (m_manifestReply != nullptr) {
        QObject::disconnect(m_manifestReply, nullptr, this, nullptr);
        m_manifestReply->abort();
        m_manifestReply->deleteLater();
        m_manifestReply = nullptr;
    }
}

void VersionInstaller::fetchManifest()
{
    if (m_operation != Operation::None) {
        return;
    }
    m_errorString.clear();
    m_operation = Operation::Manifest;
    requestManifest();
}

bool VersionInstaller::install(const QString &gameRoot, const QString &versionId)
{
    if (m_operation != Operation::None) {
        m_errorString = QStringLiteral("Another installation operation is already running");
        return false;
    }

    const QString root = gameRoot.trimmed();
    const QString id = versionId.trimmed();
    if (root.isEmpty() || id.isEmpty()) {
        m_errorString = QStringLiteral("Game folder and version id must not be empty");
        return false;
    }
    if (!isSafePathComponent(id)) {
        m_errorString = QStringLiteral("Invalid version id \"%1\"").arg(id);
        return false;
    }

    m_errorString.clear();
    m_gameRoot = QDir(root).absolutePath();
    m_queue->setStoreRoot(QDir(m_gameRoot).filePath(QStringLiteral("store")));
    m_versionId = id;
    m_stage = InstallStage::None;
    m_operation = Operation::Install;

    if (m_manifest.versions.isEmpty()) {
        requestManifest();
    } else {
        const bool known = std::any_of(m_manifest.versions.cbegin(), m_manifest.versions.cend(),
                                       [&id](const VersionEntry &candidate) { return candidate.id == id; });
        if (!known) {
            m_operation = Operation::None;
            m_errorString = QStringLiteral("Version %1 was not found in the manifest").arg(id);
            return false;
        }
        startVersionJsonDownload();
    }
    return true;
}

void VersionInstaller::cancel()
{
    if (m_operation == Operation::None) {
        return;
    }
    if (m_manifestReply != nullptr) {
        QObject::disconnect(m_manifestReply, nullptr, this, nullptr);
        m_manifestReply->abort();
        m_manifestReply->deleteLater();
        m_manifestReply = nullptr;
    }
    m_queue->cancel();
    m_operation = Operation::None;
    m_stage = InstallStage::None;
    m_version = VersionInfo{};
    m_libraries = ResolvedLibraries{};
    m_errorString.clear();
    emit cancelled();
}

void VersionInstaller::requestManifest()
{
    m_manifestReply = m_network.get(makeRequest(m_options.manifestUrl));
    QNetworkReply *reply = m_manifestReply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { handleManifestReply(reply); });
}

void VersionInstaller::handleManifestReply(QNetworkReply *reply)
{
    if (m_manifestReply == reply) {
        m_manifestReply = nullptr;
    }

    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorString = reply->errorString();
    reply->deleteLater();

    const Operation operation = m_operation;
    if (networkError != QNetworkReply::NoError) {
        failOperation(QStringLiteral("Failed to fetch version manifest: %1").arg(networkErrorString));
        return;
    }

    auto json = parseJsonObject(data);
    if (!json) {
        failOperation(QStringLiteral("Invalid version manifest: %1").arg(json.error()));
        return;
    }
    auto manifest = VersionManifest::fromJson(json.value());
    if (!manifest) {
        failOperation(QStringLiteral("Invalid version manifest: %1").arg(manifest.error()));
        return;
    }
    m_manifest = std::move(manifest.value());

    if (operation == Operation::Manifest) {
        m_operation = Operation::None;
        emit manifestReady();
        return;
    }
    startVersionJsonDownload();
}

void VersionInstaller::startVersionJsonDownload()
{
    const auto entry = std::find_if(m_manifest.versions.cbegin(), m_manifest.versions.cend(),
                                    [this](const VersionEntry &candidate) { return candidate.id == m_versionId; });
    if (entry == m_manifest.versions.cend()) {
        failOperation(QStringLiteral("Version %1 was not found in the manifest").arg(m_versionId));
        return;
    }

    m_stage = InstallStage::VersionJson;
    emit statusChanged(QStringLiteral("Descargando metadatos de la versión..."));

    DownloadItem item;
    item.url = QUrl(entry->url);
    item.destinationPath = QDir(m_gameRoot).filePath(
        QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId + QStringLiteral(".json"));
    item.sha1 = entry->sha1;
    item.size = -1;

    if (!m_queue->start({item}, 1)) {
        failOperation(m_queue->errorString());
    }
}

void VersionInstaller::handleQueueFinished()
{
    if (m_operation != Operation::Install) {
        return;
    }

    const QDir root(m_gameRoot);

    if (m_stage == InstallStage::VersionJson) {
        const QString versionJsonPath = root.filePath(
            QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId + QStringLiteral(".json"));
        {
            QFile file(versionJsonPath);
            if (!file.open(QIODevice::ReadOnly)) {
                failOperation(QStringLiteral("Cannot read %1").arg(versionJsonPath));
                return;
            }
            auto json = parseJsonObject(file.readAll());
            if (!json) {
                failOperation(QStringLiteral("Invalid version JSON: %1").arg(json.error()));
                return;
            }
            auto version = VersionInfo::fromJson(json.value());
            if (!version) {
                failOperation(QStringLiteral("Invalid version JSON: %1").arg(version.error()));
                return;
            }
            m_version = std::move(version.value());
        }

        auto libraries = resolveLibraries(m_version.libraries, Environment::current());
        if (!libraries) {
            failOperation(libraries.error());
            return;
        }
        m_libraries = std::move(libraries.value());

        m_stage = InstallStage::AssetIndex;
        emit statusChanged(QStringLiteral("Descargando índice de assets..."));

        DownloadItem item;
        item.url = QUrl(m_version.assetIndex.url);
        item.destinationPath = root.filePath(
            QStringLiteral("assets/indexes/") + m_version.assetIndex.id + QStringLiteral(".json"));
        item.sha1 = m_version.assetIndex.sha1;
        item.size = m_version.assetIndex.size;
        if (!m_queue->start({item}, 1)) {
            failOperation(m_queue->errorString());
        }
        return;
    }

    if (m_stage == InstallStage::AssetIndex) {
        const QString indexPath = root.filePath(
            QStringLiteral("assets/indexes/") + m_version.assetIndex.id + QStringLiteral(".json"));
        AssetIndex index;
        {
            QFile file(indexPath);
            if (!file.open(QIODevice::ReadOnly)) {
                failOperation(QStringLiteral("Cannot read %1").arg(indexPath));
                return;
            }
            auto json = parseJsonObject(file.readAll());
            if (!json) {
                failOperation(QStringLiteral("Invalid asset index: %1").arg(json.error()));
                return;
            }
            auto parsedIndex = AssetIndex::fromJson(json.value());
            if (!parsedIndex) {
                failOperation(QStringLiteral("Invalid asset index: %1").arg(parsedIndex.error()));
                return;
            }
            index = std::move(parsedIndex.value());
        }

        QList<DownloadItem> items;
        {
            const qsizetype estimatedItems = index.objects.size() + m_libraries.classpath.size()
                + m_libraries.nativeJars.size() + 1;
            items.reserve(estimatedItems);
            QSet<QString> destinations;
            destinations.reserve(estimatedItems);
            auto addItem = [&items, &destinations](const QString &destination,
                                                   const QString &url,
                                                   const QString &sha1,
                                                   qint64 size) {
                const QString cleaned = QDir::cleanPath(destination);
                if (destinations.contains(cleaned)) {
                    return;
                }
                destinations.insert(cleaned);
                DownloadItem item;
                item.url = QUrl(url);
                item.destinationPath = cleaned;
                item.sha1 = sha1;
                item.size = size;
                items.append(std::move(item));
            };

            addItem(root.filePath(QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId
                                  + QStringLiteral(".jar")),
                    m_version.client.url, m_version.client.sha1, m_version.client.size);

            const QDir librariesDirectory(root.filePath(QStringLiteral("libraries")));
            auto addLibrary = [&](const ResolvedArtifact &artifact) {
                addItem(librariesDirectory.filePath(artifact.relativePath), artifact.url, artifact.sha1, artifact.size);
            };
            for (const ResolvedArtifact &artifact : m_libraries.classpath) {
                addLibrary(artifact);
            }
            for (const ResolvedArtifact &artifact : m_libraries.nativeJars) {
                addLibrary(artifact);
            }

            QString baseUrl = m_options.resourcesBaseUrl.toString();
            if (!baseUrl.endsWith(QLatin1Char('/'))) {
                baseUrl += QLatin1Char('/');
            }
            const QDir objectsDirectory(root.filePath(QStringLiteral("assets/objects")));
            QSet<QString> seenHashes;
            seenHashes.reserve(index.objects.size());
            for (auto it = index.objects.cbegin(); it != index.objects.cend(); ++it) {
                const AssetObject &object = it.value();
                if (seenHashes.contains(object.hash)) {
                    continue;
                }
                seenHashes.insert(object.hash);
                const QString relative = object.hash.left(2) + QLatin1Char('/') + object.hash;
                addItem(objectsDirectory.filePath(relative), baseUrl + relative, object.hash, object.size);
            }
        }

        m_stage = InstallStage::GameFiles;
        emit statusChanged(QStringLiteral("Descargando archivos del juego..."));
        m_version = VersionInfo{};
        m_libraries = ResolvedLibraries{};
        if (!m_queue->start(std::move(items), 4)) {
            failOperation(m_queue->errorString());
        }
        return;
    }

    if (m_stage == InstallStage::GameFiles) {
        emit progress(m_queue->completedBytes(), m_queue->totalBytes());
        const QString installedId = m_versionId;
        m_operation = Operation::None;
        m_stage = InstallStage::None;
        m_version = VersionInfo{};
        m_libraries = ResolvedLibraries{};
        m_errorString.clear();
        emit finished(installedId);
    }
}

void VersionInstaller::handleQueueFailed(const QString &message)
{
    if (m_operation != Operation::Install) {
        return;
    }
    failOperation(message);
}

void VersionInstaller::failOperation(const QString &message)
{
    const Operation operation = m_operation;
    m_operation = Operation::None;
    m_stage = InstallStage::None;
    m_version = VersionInfo{};
    m_libraries = ResolvedLibraries{};
    m_errorString = message;

    if (operation == Operation::Manifest) {
        emit manifestFailed(message);
    } else if (operation == Operation::Install) {
        emit failed(message);
    }
}

} // namespace modtaker
