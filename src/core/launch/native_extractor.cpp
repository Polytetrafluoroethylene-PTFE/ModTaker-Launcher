// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_extractor.hpp"

#include "store/content_store.hpp"

#include <QByteArrayView>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryFile>

#include <zlib.h>

namespace modtaker {

namespace {

constexpr qsizetype kCentralHeaderSize = 46;
constexpr qsizetype kLocalHeaderSize = 30;
constexpr qsizetype kEocdSize = 22;
constexpr qsizetype kMaxCommentSize = 0xFFFF;
constexpr qsizetype kStreamChunkSize = 64 * 1024;
constexpr quint32 kMaxEntrySize = 128u * 1024u * 1024u;

struct ZipEntry {
    QString path;
    quint16 method = 0;
    quint32 crc = 0;
    quint32 compressedSize = 0;
    quint32 uncompressedSize = 0;
    quint32 localHeaderOffset = 0;
};

quint16 readU16(const QByteArray &data, qsizetype offset)
{
    const auto *p = reinterpret_cast<const uchar *>(data.constData() + offset);
    return static_cast<quint16>(p[0] | (p[1] << 8));
}

quint32 readU32(const QByteArray &data, qsizetype offset)
{
    const auto *p = reinterpret_cast<const uchar *>(data.constData() + offset);
    return static_cast<quint32>(p[0]) | (static_cast<quint32>(p[1]) << 8) | (static_cast<quint32>(p[2]) << 16)
        | (static_cast<quint32>(p[3]) << 24);
}

Result<QString> validateEntryPath(const QString &path)
{
    if (path.isEmpty()) {
        return Result<QString>::failure(QStringLiteral("zip entry path is empty"));
    }
    if (path.startsWith(QLatin1Char('/')) || QDir::isAbsolutePath(path) || path.contains(QLatin1Char('\\'))) {
        return Result<QString>::failure(QStringLiteral("zip entry has an unsafe path: \"%1\"").arg(path));
    }
    const QStringList parts = path.split(QLatin1Char('/'));
    for (const QString &part : parts) {
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..") || part.contains(QLatin1Char(':'))) {
            return Result<QString>::failure(QStringLiteral("zip entry has an unsafe path: \"%1\"").arg(path));
        }
    }
    return Result<QString>::success(path);
}

Result<QList<ZipEntry>> readCentralDirectory(QFile &jar, qint64 fileSize)
{
    if (fileSize < kEocdSize) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip file is too small"));
    }

    const qint64 tailSize = qMin<qint64>(fileSize, kEocdSize + kMaxCommentSize);
    const qint64 tailStart = fileSize - tailSize;
    if (!jar.seek(tailStart)) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("cannot seek to zip end of central directory"));
    }
    const QByteArray tail = jar.read(tailSize);
    if (tail.size() != tailSize) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("cannot read zip end of central directory"));
    }

    qsizetype eocdInTail = -1;
    for (qsizetype offset = tail.size() - kEocdSize; offset >= 0; --offset) {
        if (readU32(tail, offset) != 0x06054b50u) {
            continue;
        }
        const quint16 commentLength = readU16(tail, offset + 20);
        if (offset + kEocdSize + commentLength == tail.size()) {
            eocdInTail = offset;
            break;
        }
    }
    if (eocdInTail < 0) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip end of central directory not found"));
    }
    const qint64 eocdOffset = tailStart + eocdInTail;

    const quint16 diskNumber = readU16(tail, eocdInTail + 4);
    const quint16 centralDisk = readU16(tail, eocdInTail + 6);
    const quint16 entriesOnDisk = readU16(tail, eocdInTail + 8);
    const quint16 totalEntries = readU16(tail, eocdInTail + 10);
    const quint32 centralSize = readU32(tail, eocdInTail + 12);
    const quint32 centralOffset = readU32(tail, eocdInTail + 16);
    if (diskNumber != 0 || centralDisk != 0 || entriesOnDisk != totalEntries) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("multi-disk zip archives are not supported"));
    }
    if (centralOffset == 0xFFFFFFFFu || centralSize == 0xFFFFFFFFu || totalEntries == 0xFFFFu) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("ZIP64 archives are not supported"));
    }
    const qint64 centralEnd = static_cast<qint64>(centralOffset) + static_cast<qint64>(centralSize);
    if (centralEnd > fileSize || centralEnd > eocdOffset) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip central directory is out of bounds"));
    }
    if (!jar.seek(centralOffset)) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("cannot seek to zip central directory"));
    }
    const QByteArray central = jar.read(static_cast<qint64>(centralSize));
    if (central.size() != static_cast<qsizetype>(centralSize)) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip central directory is truncated"));
    }

    QList<ZipEntry> entries;
    entries.reserve(totalEntries);
    qsizetype cursor = 0;
    for (quint16 i = 0; i < totalEntries; ++i) {
        if (cursor + kCentralHeaderSize > central.size() || readU32(central, cursor) != 0x02014b50u) {
            return Result<QList<ZipEntry>>::failure(QStringLiteral("invalid zip central directory entry"));
        }
        const quint16 flags = readU16(central, cursor + 8);
        const quint16 nameLength = readU16(central, cursor + 28);
        const quint16 extraLength = readU16(central, cursor + 30);
        const quint16 commentLength = readU16(central, cursor + 32);
        const qsizetype next = cursor + kCentralHeaderSize + nameLength + extraLength + commentLength;
        if (next > central.size()) {
            return Result<QList<ZipEntry>>::failure(QStringLiteral("zip central directory entry is truncated"));
        }
        if ((flags & 0x0001u) != 0) {
            return Result<QList<ZipEntry>>::failure(QStringLiteral("encrypted zip entries are not supported"));
        }

        ZipEntry entry;
        const QString rawPath = QString::fromUtf8(central.constData() + cursor + kCentralHeaderSize, nameLength);
        if (!rawPath.endsWith(QLatin1Char('/'))) {
            auto path = validateEntryPath(rawPath);
            if (!path) {
                return Result<QList<ZipEntry>>::failure(path.error());
            }
            entry.path = path.value();
        }
        entry.method = readU16(central, cursor + 10);
        entry.crc = readU32(central, cursor + 16);
        entry.compressedSize = readU32(central, cursor + 20);
        entry.uncompressedSize = readU32(central, cursor + 24);
        entry.localHeaderOffset = readU32(central, cursor + 42);
        if (entry.uncompressedSize > kMaxEntrySize) {
            return Result<QList<ZipEntry>>::failure(
                QStringLiteral("zip entry \"%1\" is too large").arg(entry.path));
        }
        if (entry.path.isEmpty()) {
            entries.append(entry);
            cursor = next;
            continue;
        }
        entries.append(entry);
        cursor = next;
    }
    return Result<QList<ZipEntry>>::success(entries);
}

Result<bool> writeStreamedChunk(QFile &output,
                                const char *data,
                                qsizetype size,
                                QCryptographicHash &hash,
                                uLong &crc)
{
    if (output.write(data, size) != size) {
        return Result<bool>::failure(
            QStringLiteral("Cannot write temporary native file: %1").arg(output.errorString()));
    }
    hash.addData(QByteArrayView(data, size));
    crc = crc32(crc, reinterpret_cast<const Bytef *>(data), static_cast<uInt>(size));
    return Result<bool>::success(true);
}

Result<bool> extractStoredEntry(QFile &jar,
                                const ZipEntry &entry,
                                qint64 dataStart,
                                QFile &output,
                                QCryptographicHash &hash,
                                uLong &crc)
{
    if (entry.compressedSize != entry.uncompressedSize) {
        return Result<bool>::failure(
            QStringLiteral("stored entry size mismatch for \"%1\"").arg(entry.path));
    }
    if (!jar.seek(dataStart)) {
        return Result<bool>::failure(QStringLiteral("cannot seek to stored entry \"%1\"").arg(entry.path));
    }
    QByteArray buffer;
    buffer.resize(kStreamChunkSize);
    qint64 remaining = entry.compressedSize;
    while (remaining > 0) {
        const qsizetype toRead = static_cast<qsizetype>(qMin<qint64>(remaining, buffer.size()));
        if (jar.read(buffer.data(), toRead) != toRead) {
            return Result<bool>::failure(QStringLiteral("stored entry is truncated for \"%1\"").arg(entry.path));
        }
        auto written = writeStreamedChunk(output, buffer.constData(), toRead, hash, crc);
        if (!written) {
            return written;
        }
        remaining -= toRead;
    }
    return Result<bool>::success(true);
}

Result<bool> extractDeflatedEntry(QFile &jar,
                                  const ZipEntry &entry,
                                  qint64 dataStart,
                                  QFile &output,
                                  QCryptographicHash &hash,
                                  uLong &crc)
{
    if (!jar.seek(dataStart)) {
        return Result<bool>::failure(QStringLiteral("cannot seek to deflated entry \"%1\"").arg(entry.path));
    }
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
        return Result<bool>::failure(QStringLiteral("cannot initialize zlib inflater"));
    }
    auto finish = [&stream](Result<bool> result) {
        inflateEnd(&stream);
        return result;
    };

    QByteArray inBuffer;
    inBuffer.resize(kStreamChunkSize);
    QByteArray outBuffer;
    outBuffer.resize(kStreamChunkSize);
    qint64 remaining = entry.compressedSize;
    qint64 totalOut = 0;
    while (true) {
        if (stream.avail_in == 0 && remaining > 0) {
            const qsizetype toRead = static_cast<qsizetype>(qMin<qint64>(remaining, inBuffer.size()));
            if (jar.read(inBuffer.data(), toRead) != toRead) {
                return finish(Result<bool>::failure(
                    QStringLiteral("deflated entry is truncated for \"%1\"").arg(entry.path)));
            }
            remaining -= toRead;
            stream.next_in = reinterpret_cast<Bytef *>(inBuffer.data());
            stream.avail_in = static_cast<uInt>(toRead);
        }
        stream.next_out = reinterpret_cast<Bytef *>(outBuffer.data());
        stream.avail_out = static_cast<uInt>(outBuffer.size());
        const int status = inflate(&stream, Z_NO_FLUSH);
        const qsizetype produced = outBuffer.size() - static_cast<qsizetype>(stream.avail_out);
        if (produced > 0) {
            if (totalOut + produced > static_cast<qint64>(entry.uncompressedSize)) {
                return finish(Result<bool>::failure(
                    QStringLiteral("deflated entry exceeds declared size for \"%1\"").arg(entry.path)));
            }
            auto written = writeStreamedChunk(output, outBuffer.constData(), produced, hash, crc);
            if (!written) {
                return finish(written);
            }
            totalOut += produced;
        }
        if (status == Z_STREAM_END) {
            break;
        }
        if (status != Z_OK || (produced == 0 && stream.avail_in == 0 && remaining == 0)) {
            return finish(Result<bool>::failure(
                QStringLiteral("deflated entry is corrupt for \"%1\"").arg(entry.path)));
        }
    }
    inflateEnd(&stream);
    if (totalOut != static_cast<qint64>(entry.uncompressedSize)) {
        return Result<bool>::failure(
            QStringLiteral("deflated entry size mismatch for \"%1\"").arg(entry.path));
    }
    return Result<bool>::success(true);
}

Result<bool> extractJar(const QString &jarPath,
                        const QString &nativesDirectory,
                        ContentStore &store,
                        QStringList *extractedFiles)
{
    QFile jar(jarPath);
    if (!jar.open(QIODevice::ReadOnly)) {
        return Result<bool>::failure(QStringLiteral("Cannot open native jar %1").arg(jarPath));
    }
    const qint64 fileSize = jar.size();

    auto entries = readCentralDirectory(jar, fileSize);
    if (!entries) {
        return Result<bool>::failure(QStringLiteral("%1: %2").arg(jarPath, entries.error()));
    }

    for (const ZipEntry &entry : entries.value()) {
        if (entry.path.isEmpty() || entry.path.startsWith(QStringLiteral("META-INF/"), Qt::CaseInsensitive)) {
            continue;
        }
        if (entry.compressedSize == 0xFFFFFFFFu || entry.localHeaderOffset == 0xFFFFFFFFu) {
            return Result<bool>::failure(
                QStringLiteral("%1: ZIP64 entries are not supported").arg(jarPath));
        }
        const qint64 localOffset = entry.localHeaderOffset;
        if (localOffset + kLocalHeaderSize > fileSize || !jar.seek(localOffset)) {
            return Result<bool>::failure(
                QStringLiteral("%1: invalid local header for \"%2\"").arg(jarPath, entry.path));
        }
        const QByteArray localHeader = jar.read(kLocalHeaderSize);
        if (localHeader.size() != kLocalHeaderSize || readU32(localHeader, 0) != 0x04034b50u) {
            return Result<bool>::failure(
                QStringLiteral("%1: invalid local header for \"%2\"").arg(jarPath, entry.path));
        }
        const quint16 nameLength = readU16(localHeader, 26);
        const quint16 extraLength = readU16(localHeader, 28);
        const qint64 dataStart = localOffset + kLocalHeaderSize + nameLength + extraLength;
        if (dataStart < 0 || dataStart > fileSize
            || static_cast<qint64>(entry.compressedSize) > fileSize - dataStart) {
            return Result<bool>::failure(
                QStringLiteral("%1: compressed data out of bounds for \"%2\"").arg(jarPath, entry.path));
        }

        QTemporaryFile tempFile(QDir(nativesDirectory).filePath(QStringLiteral(".modtaker-native-XXXXXX")));
        if (!tempFile.open()) {
            return Result<bool>::failure(
                QStringLiteral("%1: cannot create temporary native file: %2").arg(jarPath, tempFile.errorString()));
        }
        QCryptographicHash hash(QCryptographicHash::Sha1);
        uLong crc = crc32(0L, Z_NULL, 0);
        Result<bool> streamed = Result<bool>::failure(QStringLiteral("unsupported compression"));
        if (entry.method == 0) {
            streamed = extractStoredEntry(jar, entry, dataStart, tempFile, hash, crc);
        } else if (entry.method == 8) {
            streamed = extractDeflatedEntry(jar, entry, dataStart, tempFile, hash, crc);
        } else {
            streamed = Result<bool>::failure(
                QStringLiteral("unsupported zip compression method %1 for \"%2\"").arg(entry.method).arg(entry.path));
        }
        if (!streamed) {
            return Result<bool>::failure(QStringLiteral("%1: %2").arg(jarPath, streamed.error()));
        }
        if (static_cast<quint32>(crc) != entry.crc) {
            return Result<bool>::failure(
                QStringLiteral("%1: CRC mismatch for \"%2\"").arg(jarPath, entry.path));
        }
        if (!tempFile.flush()) {
            return Result<bool>::failure(
                QStringLiteral("%1: cannot write temporary native file: %2").arg(jarPath, tempFile.errorString()));
        }
        tempFile.close();

        const QString sha1 = QString::fromLatin1(hash.result().toHex());
        auto stored = store.storeFile(tempFile.fileName(), sha1, true);
        if (!stored) {
            return Result<bool>::failure(QStringLiteral("%1: %2").arg(jarPath, stored.error()));
        }
        const QString destination = QDir(nativesDirectory).filePath(entry.path);
        auto linked = store.linkObject(sha1, destination, true);
        if (!linked) {
            return Result<bool>::failure(QStringLiteral("Cannot write %1: %2").arg(destination, linked.error()));
        }
        if (!extractedFiles->contains(entry.path)) {
            extractedFiles->append(entry.path);
        }
    }
    return Result<bool>::success(true);
}

QString markerPath(const QString &nativesDirectory)
{
    return QDir(nativesDirectory).filePath(QStringLiteral(".modtaker-natives"));
}

bool nativesMarkerMatches(const ResolvedLibraries &libraries, const QString &nativesDirectory)
{
    QFile file(markerPath(nativesDirectory));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return false;
    }
    const QJsonObject root = document.object();
    const QJsonArray jars = root.value(QStringLiteral("jars")).toArray();
    if (jars.size() != libraries.nativeJars.size()) {
        return false;
    }
    for (qsizetype i = 0; i < libraries.nativeJars.size(); ++i) {
        const ResolvedArtifact &native = libraries.nativeJars.at(i);
        const QJsonObject jar = jars.at(i).toObject();
        if (jar.value(QStringLiteral("sha1")).toString() != native.sha1
            || jar.value(QStringLiteral("path")).toString() != native.relativePath) {
            return false;
        }
    }

    const QJsonValue filesValue = root.value(QStringLiteral("files"));
    if (!filesValue.isArray() || filesValue.toArray().isEmpty()) {
        return false;
    }
    const QJsonArray files = filesValue.toArray();
    for (const QJsonValue &value : files) {
        const QString path = value.toString();
        const auto safePath = validateEntryPath(path);
        if (!safePath || !QFileInfo(QDir(nativesDirectory).filePath(path)).isFile()) {
            return false;
        }
    }
    return true;
}

void writeNativesMarker(const ResolvedLibraries &libraries, const QString &nativesDirectory,
                        const QStringList &extractedFiles)
{
    QJsonArray jars;
    for (const ResolvedArtifact &native : libraries.nativeJars) {
        jars.append(QJsonObject{{QStringLiteral("sha1"), native.sha1},
                                {QStringLiteral("path"), native.relativePath}});
    }
    QJsonArray files;
    for (const QString &path : extractedFiles) {
        files.append(path);
    }
    // The marker is only an optimization, so write failures can be ignored.
    QSaveFile marker(markerPath(nativesDirectory));
    if (!marker.open(QIODevice::WriteOnly)) {
        return;
    }
    marker.write(QJsonDocument(QJsonObject{{QStringLiteral("jars"), jars},
                                           {QStringLiteral("files"), files}})
                     .toJson(QJsonDocument::Compact));
    marker.commit();
}

} // namespace

Result<bool> extractNativeLibraries(const ResolvedLibraries &libraries, const LaunchPaths &paths)
{
    if (libraries.nativeJars.isEmpty()) {
        return Result<bool>::success(true);
    }
    if (paths.storeDirectory.isEmpty()) {
        return Result<bool>::failure(QStringLiteral("Store directory is not configured"));
    }
    if (!QDir().mkpath(paths.nativesDirectory)) {
        return Result<bool>::failure(QStringLiteral("Cannot create natives directory %1").arg(paths.nativesDirectory));
    }
    if (nativesMarkerMatches(libraries, paths.nativesDirectory)) {
        return Result<bool>::success(true);
    }

    ContentStore store(paths.storeDirectory);
    const QDir librariesDirectory(paths.librariesDirectory);
    QStringList extractedFiles;
    for (const ResolvedArtifact &native : libraries.nativeJars) {
        auto result = extractJar(librariesDirectory.filePath(native.relativePath), paths.nativesDirectory, store,
                                 &extractedFiles);
        if (!result) {
            return Result<bool>::failure(QStringLiteral("%1: %2").arg(native.name, result.error()));
        }
    }
    writeNativesMarker(libraries, paths.nativesDirectory, extractedFiles);
    return Result<bool>::success(true);
}

} // namespace modtaker
