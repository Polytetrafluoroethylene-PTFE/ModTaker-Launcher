// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QList>

#include <zlib.h>

struct ZipTestEntry {
    QByteArray name;
    QByteArray data;
    bool deflate = false;
};

inline void appendZipU16(QByteArray &out, quint16 value)
{
    out.append(static_cast<char>(value & 0xFF));
    out.append(static_cast<char>((value >> 8) & 0xFF));
}

inline void appendZipU32(QByteArray &out, quint32 value)
{
    out.append(static_cast<char>(value & 0xFF));
    out.append(static_cast<char>((value >> 8) & 0xFF));
    out.append(static_cast<char>((value >> 16) & 0xFF));
    out.append(static_cast<char>((value >> 24) & 0xFF));
}

inline QByteArray deflateZipData(const QByteArray &data)
{
    z_stream stream{};
    if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        return {};
    }
    QByteArray output;
    output.resize(static_cast<qsizetype>(deflateBound(&stream, static_cast<uLong>(data.size()))));
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
    stream.avail_in = static_cast<uInt>(data.size());
    stream.next_out = reinterpret_cast<Bytef *>(output.data());
    stream.avail_out = static_cast<uInt>(output.size());
    const int status = deflate(&stream, Z_FINISH);
    const uLong produced = stream.total_out;
    deflateEnd(&stream);
    if (status != Z_STREAM_END) {
        return {};
    }
    output.resize(static_cast<qsizetype>(produced));
    return output;
}

inline QByteArray makeZipArchive(const QList<ZipTestEntry> &entries)
{
    QByteArray archive;
    QByteArray centralDirectory;

    for (const ZipTestEntry &entry : entries) {
        const quint32 offset = static_cast<quint32>(archive.size());
        const QByteArray compressed = entry.deflate ? deflateZipData(entry.data) : entry.data;
        const quint16 method = entry.deflate ? 8 : 0;
        const uLong checksum = crc32(crc32(0L, Z_NULL, 0),
                                     reinterpret_cast<const Bytef *>(entry.data.constData()),
                                     static_cast<uInt>(entry.data.size()));

        appendZipU32(archive, 0x04034b50u);
        appendZipU16(archive, 20);
        appendZipU16(archive, 0);
        appendZipU16(archive, method);
        appendZipU16(archive, 0);
        appendZipU16(archive, 0);
        appendZipU32(archive, static_cast<quint32>(checksum));
        appendZipU32(archive, static_cast<quint32>(compressed.size()));
        appendZipU32(archive, static_cast<quint32>(entry.data.size()));
        appendZipU16(archive, static_cast<quint16>(entry.name.size()));
        appendZipU16(archive, 0);
        archive.append(entry.name);
        archive.append(compressed);

        appendZipU32(centralDirectory, 0x02014b50u);
        appendZipU16(centralDirectory, 20);
        appendZipU16(centralDirectory, 20);
        appendZipU16(centralDirectory, 0);
        appendZipU16(centralDirectory, method);
        appendZipU16(centralDirectory, 0);
        appendZipU16(centralDirectory, 0);
        appendZipU32(centralDirectory, static_cast<quint32>(checksum));
        appendZipU32(centralDirectory, static_cast<quint32>(compressed.size()));
        appendZipU32(centralDirectory, static_cast<quint32>(entry.data.size()));
        appendZipU16(centralDirectory, static_cast<quint16>(entry.name.size()));
        appendZipU16(centralDirectory, 0);
        appendZipU16(centralDirectory, 0);
        appendZipU16(centralDirectory, 0);
        appendZipU16(centralDirectory, 0);
        appendZipU32(centralDirectory, 0);
        appendZipU32(centralDirectory, offset);
        centralDirectory.append(entry.name);
    }

    const quint32 centralOffset = static_cast<quint32>(archive.size());
    archive.append(centralDirectory);

    appendZipU32(archive, 0x06054b50u);
    appendZipU16(archive, 0);
    appendZipU16(archive, 0);
    appendZipU16(archive, static_cast<quint16>(entries.size()));
    appendZipU16(archive, static_cast<quint16>(entries.size()));
    appendZipU32(archive, static_cast<quint32>(centralDirectory.size()));
    appendZipU32(archive, centralOffset);
    appendZipU16(archive, 0);
    return archive;
}
