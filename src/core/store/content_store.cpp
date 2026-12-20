// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "content_store.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUuid>

#include <cstdio>
#include <utility>

namespace modtaker {

namespace {

QString normalizeSha1(const QString &sha1)
{
    return sha1.trimmed().toLower();
}

bool computeFileSha1(const QString &path, QString *output)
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

bool replaceFile(const QString &sourcePath, const QString &destinationPath)
{
#ifdef Q_OS_WIN
    if (QFileInfo::exists(destinationPath)) {
        QFile::remove(destinationPath);
    }
#endif
    return std::rename(QFile::encodeName(sourcePath).constData(),
                       QFile::encodeName(destinationPath).constData())
        == 0;
}

Result<bool> copyFile(const QString &sourcePath, const QString &destinationPath)
{
    if (!QFile::copy(sourcePath, destinationPath)) {
        return Result<bool>::failure(
            QStringLiteral("Cannot copy %1 to %2").arg(sourcePath, destinationPath));
    }
    return Result<bool>::success(true);
}

} // namespace

ContentStore::ContentStore(QString root)
    : m_root(std::move(root))
{
}

bool ContentStore::isValidSha1(const QString &sha1)
{
    if (sha1.size() != 40) {
        return false;
    }
    for (const QChar character : sha1) {
        const ushort value = character.unicode();
        const bool hex = (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f')
            || (value >= 'A' && value <= 'F');
        if (!hex) {
            return false;
        }
    }
    return true;
}

QString ContentStore::objectPath(const QString &sha1) const
{
    const QString normalized = normalizeSha1(sha1);
    if (!isValidSha1(normalized)) {
        return {};
    }
    return QDir(m_root).filePath(normalized.left(2) + QLatin1Char('/') + normalized);
}

bool ContentStore::hasValidObject(const QString &sha1) const
{
    const QString normalized = normalizeSha1(sha1);
    const QString path = objectPath(normalized);
    if (path.isEmpty() || !QFileInfo(path).isFile()) {
        return false;
    }
    QString actualSha1;
    return computeFileSha1(path, &actualSha1)
        && actualSha1.compare(normalized, Qt::CaseInsensitive) == 0;
}

Result<QString> ContentStore::storeBytes(const QByteArray &data, const QString &expectedSha1)
{
    if (!isValidSha1(expectedSha1.trimmed())) {
        return Result<QString>::failure(QStringLiteral("Invalid SHA1 \"%1\"").arg(expectedSha1));
    }
    const QString normalized = normalizeSha1(expectedSha1);
    const QString actualSha1 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
    if (actualSha1.compare(normalized, Qt::CaseInsensitive) != 0) {
        return Result<QString>::failure(
            QStringLiteral("SHA1 mismatch: expected %1, got %2").arg(normalized, actualSha1));
    }

    const QString object = objectPath(normalized);
    if (hasValidObject(normalized)) {
        return Result<QString>::success(object);
    }
    if (!QDir().mkpath(QFileInfo(object).absolutePath())) {
        return Result<QString>::failure(QStringLiteral("Cannot create store directory for %1").arg(object));
    }

    QSaveFile file(object);
    if (!file.open(QIODevice::WriteOnly)) {
        return Result<QString>::failure(QStringLiteral("Cannot write %1: %2").arg(object, file.errorString()));
    }
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return Result<QString>::failure(QStringLiteral("Cannot write %1: %2").arg(object, file.errorString()));
    }
    if (!file.commit()) {
        return Result<QString>::failure(QStringLiteral("Cannot save %1: %2").arg(object, file.errorString()));
    }
    return Result<QString>::success(object);
}

Result<QString> ContentStore::storeFile(const QString &sourcePath, const QString &expectedSha1, bool moveSource)
{
    if (!isValidSha1(expectedSha1.trimmed())) {
        return Result<QString>::failure(QStringLiteral("Invalid SHA1 \"%1\"").arg(expectedSha1));
    }
    const QString normalized = normalizeSha1(expectedSha1);
    QString actualSha1;
    if (!computeFileSha1(sourcePath, &actualSha1)) {
        return Result<QString>::failure(QStringLiteral("Cannot read %1").arg(sourcePath));
    }
    if (actualSha1.compare(normalized, Qt::CaseInsensitive) != 0) {
        return Result<QString>::failure(
            QStringLiteral("SHA1 mismatch: expected %1, got %2").arg(normalized, actualSha1));
    }

    const QString object = objectPath(normalized);
    if (hasValidObject(normalized)) {
        if (moveSource) {
            QFile::remove(sourcePath);
        }
        return Result<QString>::success(object);
    }
    if (!QDir().mkpath(QFileInfo(object).absolutePath())) {
        return Result<QString>::failure(QStringLiteral("Cannot create store directory for %1").arg(object));
    }

    const QString tempPath = object + QStringLiteral(".tmp-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool prepared = false;
    if (moveSource) {
        prepared = QFile::rename(sourcePath, tempPath);
        if (!prepared) {
            auto copied = copyFile(sourcePath, tempPath);
            if (copied) {
                QFile::remove(sourcePath);
                prepared = true;
            }
        }
    } else {
        prepared = copyFile(sourcePath, tempPath).isOk();
    }
    if (!prepared) {
        QFile::remove(tempPath);
        return Result<QString>::failure(QStringLiteral("Cannot move %1 into the store").arg(sourcePath));
    }
    if (!replaceFile(tempPath, object)) {
        QFile::remove(tempPath);
        return Result<QString>::failure(QStringLiteral("Cannot save store object %1").arg(object));
    }
    return Result<QString>::success(object);
}

Result<QString> ContentStore::linkObject(const QString &sha1, const QString &linkPath, bool replaceExisting)
{
    if (!isValidSha1(sha1.trimmed())) {
        return Result<QString>::failure(QStringLiteral("Invalid SHA1 \"%1\"").arg(sha1));
    }
    const QString object = objectPath(sha1);
    if (!QFileInfo(object).isFile()) {
        return Result<QString>::failure(QStringLiteral("Store object missing for %1").arg(sha1));
    }
    if (linkPath.isEmpty()) {
        return Result<QString>::failure(QStringLiteral("Link path is empty"));
    }

    const QFileInfo linkInfo(linkPath);
    const bool linkExists = linkInfo.exists() || linkInfo.isSymLink();
    if (linkExists) {
        if (!replaceExisting) {
            return Result<QString>::failure(QStringLiteral("Refusing to overwrite %1").arg(linkPath));
        }
        if (linkInfo.isDir() && !linkInfo.isSymLink()) {
            return Result<QString>::failure(QStringLiteral("Cannot replace directory %1").arg(linkPath));
        }
        if (!QFile::remove(linkPath)) {
            return Result<QString>::failure(QStringLiteral("Cannot replace %1").arg(linkPath));
        }
    }
    if (!QDir().mkpath(linkInfo.absolutePath())) {
        return Result<QString>::failure(
            QStringLiteral("Cannot create directory for %1").arg(linkPath));
    }

#ifndef Q_OS_WIN
    const QString relativeTarget = QDir(linkInfo.absolutePath()).relativeFilePath(object);
    if (QFile::link(relativeTarget, linkPath)) {
        return Result<QString>::success(linkPath);
    }
#else
    // Windows basic support avoids .lnk shortcuts; a copy keeps the game working without symlink privileges.
#endif
    auto copied = copyFile(object, linkPath);
    if (!copied) {
        return Result<QString>::failure(copied.error());
    }
    return Result<QString>::success(linkPath);
}

} // namespace modtaker
