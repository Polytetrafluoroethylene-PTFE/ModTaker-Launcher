// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_extractor.hpp"

#include "store/content_store.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <zlib.h>

namespace modtaker {

namespace {

constexpr qsizetype kCentralHeaderSize = 46;
constexpr qsizetype kLocalHeaderSize = 30;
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

Result<QList<ZipEntry>> readCentralDirectory(const QByteArray &data)
{
    if (data.size() < 22) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip file is too small"));
    }

    const qsizetype minOffset = qMax<qsizetype>(0, data.size() - 22 - 0xFFFF);
    qsizetype eocdOffset = -1;
    for (qsizetype offset = data.size() - 22; offset >= minOffset; --offset) {
        if (readU32(data, offset) != 0x06054b50u) {
            continue;
        }
        const quint16 commentLength = readU16(data, offset + 20);
        if (offset + 22 + commentLength == data.size()) {
            eocdOffset = offset;
            break;
        }
    }
    if (eocdOffset < 0) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip end of central directory not found"));
    }

    const quint16 diskNumber = readU16(data, eocdOffset + 4);
    const quint16 centralDisk = readU16(data, eocdOffset + 6);
    const quint16 entriesOnDisk = readU16(data, eocdOffset + 8);
    const quint16 totalEntries = readU16(data, eocdOffset + 10);
    const quint32 centralSize = readU32(data, eocdOffset + 12);
    const quint32 centralOffset = readU32(data, eocdOffset + 16);
    if (diskNumber != 0 || centralDisk != 0 || entriesOnDisk != totalEntries) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("multi-disk zip archives are not supported"));
    }
    if (centralOffset == 0xFFFFFFFFu || centralSize == 0xFFFFFFFFu || totalEntries == 0xFFFFu) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("ZIP64 archives are not supported"));
    }
    const qint64 centralEnd = static_cast<qint64>(centralOffset) + static_cast<qint64>(centralSize);
    if (centralEnd > data.size() || centralEnd > eocdOffset) {
        return Result<QList<ZipEntry>>::failure(QStringLiteral("zip central directory is out of bounds"));
    }

    QList<ZipEntry> entries;
    entries.reserve(totalEntries);
    qsizetype cursor = centralOffset;
    for (quint16 i = 0; i < totalEntries; ++i) {
        if (cursor + kCentralHeaderSize > data.size() || readU32(data, cursor) != 0x02014b50u) {
            return Result<QList<ZipEntry>>::failure(QStringLiteral("invalid zip central directory entry"));
        }
        const quint16 flags = readU16(data, cursor + 8);
        const quint16 nameLength = readU16(data, cursor + 28);
        const quint16 extraLength = readU16(data, cursor + 30);
        const quint16 commentLength = readU16(data, cursor + 32);
        const qsizetype next = cursor + kCentralHeaderSize + nameLength + extraLength + commentLength;
        if (next > data.size()) {
            return Result<QList<ZipEntry>>::failure(QStringLiteral("zip central directory entry is truncated"));
        }
        if ((flags & 0x0001u) != 0) {
            return Result<QList<ZipEntry>>::failure(QStringLiteral("encrypted zip entries are not supported"));
        }

        ZipEntry entry;
        const QString rawPath = QString::fromUtf8(data.constData() + cursor + kCentralHeaderSize, nameLength);
        if (!rawPath.endsWith(QLatin1Char('/'))) {
            auto path = validateEntryPath(rawPath);
            if (!path) {
                return Result<QList<ZipEntry>>::failure(path.error());
            }
            entry.path = path.value();
        }
        entry.method = readU16(data, cursor + 10);
        entry.crc = readU32(data, cursor + 16);
        entry.compressedSize = readU32(data, cursor + 20);
        entry.uncompressedSize = readU32(data, cursor + 24);
        entry.localHeaderOffset = readU32(data, cursor + 42);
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

Result<QByteArray> readEntryData(const QByteArray &data, const ZipEntry &entry)
{
    if (entry.compressedSize == 0xFFFFFFFFu || entry.localHeaderOffset == 0xFFFFFFFFu) {
        return Result<QByteArray>::failure(QStringLiteral("ZIP64 entries are not supported"));
    }
    const qsizetype localOffset = entry.localHeaderOffset;
    if (localOffset + kLocalHeaderSize > data.size() || readU32(data, localOffset) != 0x04034b50u) {
        return Result<QByteArray>::failure(
            QStringLiteral("invalid local header for \"%1\"").arg(entry.path));
    }
    const quint16 nameLength = readU16(data, localOffset + 26);
    const quint16 extraLength = readU16(data, localOffset + 28);
    const qsizetype dataStart = localOffset + kLocalHeaderSize + nameLength + extraLength;
    const qsizetype dataEnd = dataStart + static_cast<qsizetype>(entry.compressedSize);
    if (dataStart < 0 || dataEnd > data.size()) {
        return Result<QByteArray>::failure(
            QStringLiteral("compressed data out of bounds for \"%1\"").arg(entry.path));
    }
    const QByteArray compressed = data.mid(dataStart, static_cast<qsizetype>(entry.compressedSize));

    QByteArray output;
    if (entry.method == 0) {
        if (entry.compressedSize != entry.uncompressedSize) {
            return Result<QByteArray>::failure(
                QStringLiteral("stored entry size mismatch for \"%1\"").arg(entry.path));
        }
        output = compressed;
    } else if (entry.method == 8) {
        output.resize(static_cast<qsizetype>(entry.uncompressedSize));
        z_stream stream{};
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
            return Result<QByteArray>::failure(QStringLiteral("cannot initialize zlib inflater"));
        }
        char emptyByte = 0;
        if (output.isEmpty()) {
            stream.next_out = reinterpret_cast<Bytef *>(&emptyByte);
            stream.avail_out = 1;
        } else {
            stream.next_out = reinterpret_cast<Bytef *>(output.data());
            stream.avail_out = static_cast<uInt>(output.size());
        }
        stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.constData()));
        stream.avail_in = static_cast<uInt>(compressed.size());
        const int status = inflate(&stream, Z_FINISH);
        const uLong totalOut = stream.total_out;
        inflateEnd(&stream);
        if (status != Z_STREAM_END || totalOut != entry.uncompressedSize) {
            return Result<QByteArray>::failure(
                QStringLiteral("deflated entry is corrupt for \"%1\"").arg(entry.path));
        }
        output.resize(static_cast<qsizetype>(totalOut));
    } else {
        return Result<QByteArray>::failure(
            QStringLiteral("unsupported zip compression method %1 for \"%2\"").arg(entry.method).arg(entry.path));
    }

    const uLong checksum = crc32(crc32(0L, Z_NULL, 0), reinterpret_cast<const Bytef *>(output.constData()),
                                 static_cast<uInt>(output.size()));
    if (static_cast<quint32>(checksum) != entry.crc) {
        return Result<QByteArray>::failure(QStringLiteral("CRC mismatch for \"%1\"").arg(entry.path));
    }
    return Result<QByteArray>::success(output);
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
    const QByteArray data = jar.readAll();

    auto entries = readCentralDirectory(data);
    if (!entries) {
        return Result<bool>::failure(QStringLiteral("%1: %2").arg(jarPath, entries.error()));
    }

    for (const ZipEntry &entry : entries.value()) {
        if (entry.path.isEmpty() || entry.path.startsWith(QStringLiteral("META-INF/"), Qt::CaseInsensitive)) {
            continue;
        }
        auto contents = readEntryData(data, entry);
        if (!contents) {
            return Result<bool>::failure(QStringLiteral("%1: %2").arg(jarPath, contents.error()));
        }

        const QString sha1 = QString::fromLatin1(
            QCryptographicHash::hash(contents.value(), QCryptographicHash::Sha1).toHex());
        auto stored = store.storeBytes(contents.value(), sha1);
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
