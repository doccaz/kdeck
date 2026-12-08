// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

// Writes zip files for the tests, by hand, with knobs to damage each field of the headers. It does not use zlib's own
// zip code, so the reader is not checked against itself: deflate data comes from qCompress (a zlib stream, whose header and
// checksum are cut off to leave raw deflate).

#include <QByteArray>
#include <QList>
#include <QString>
#include <QtEndian>
#include <QtGlobal>

#include <optional>

namespace ZipBuilder {

struct File {
    QString name;
    QByteArray data;
    int method = 8; // 0 stored, 8 deflate: what the data really is
    // Lies in the headers, to build damaged archives.
    std::optional<quint32> crc;
    std::optional<quint32> size;
    std::optional<quint32> compressedSize;
    std::optional<quint16> declaredMethod;
    quint16 flags = 0;
    std::optional<quint32> localOffset;
};

inline quint32 crc32Of(const QByteArray &d)
{
    quint32 table[256];
    for (quint32 i = 0; i < 256; ++i) {
        quint32 c = i;
        for (int k = 0; k < 8; ++k)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char b : d)
        c = table[(c ^ quint8(b)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

inline QByteArray rawDeflate(const QByteArray &data)
{
    const QByteArray z = qCompress(data, 6); // 4 bytes of length, then a zlib stream: 2 byte header ... 4 byte adler32
    return z.mid(6, z.size() - 10);
}

inline void put16(QByteArray &b, quint16 v)
{
    char t[2];
    qToLittleEndian(v, t);
    b.append(t, 2);
}
inline void put32(QByteArray &b, quint32 v)
{
    char t[4];
    qToLittleEndian(v, t);
    b.append(t, 4);
}

inline QByteArray build(const QList<File> &files, const QByteArray &comment = {})
{
    QByteArray out, central;
    for (const File &f : files) {
        const QByteArray name = f.name.toUtf8();
        const QByteArray stored = f.method == 0 ? f.data : rawDeflate(f.data);
        const quint32 crc = f.crc.value_or(crc32Of(f.data));
        const quint32 usize = f.size.value_or(quint32(f.data.size()));
        const quint32 csize = f.compressedSize.value_or(quint32(stored.size()));
        const quint16 method = f.declaredMethod.value_or(quint16(f.method));
        const quint32 offset = f.localOffset.value_or(quint32(out.size()));
        const quint32 realOffset = quint32(out.size());
        // local header
        put32(out, 0x04034b50);
        put16(out, 20);
        put16(out, f.flags);
        put16(out, method);
        put32(out, 0); // time and date
        put32(out, crc);
        put32(out, csize);
        put32(out, usize);
        put16(out, quint16(name.size()));
        put16(out, 0);
        out.append(name);
        out.append(stored);
        // central directory entry
        put32(central, 0x02014b50);
        put16(central, 20);
        put16(central, 20);
        put16(central, f.flags);
        put16(central, method);
        put32(central, 0);
        put32(central, crc);
        put32(central, csize);
        put32(central, usize);
        put16(central, quint16(name.size()));
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, offset);
        Q_UNUSED(realOffset)
        central.append(name);
    }
    const quint32 cdOffset = quint32(out.size());
    out.append(central);
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, quint16(files.size()));
    put16(out, quint16(files.size()));
    put32(out, quint32(central.size()));
    put32(out, cdOffset);
    put16(out, quint16(comment.size()));
    out.append(comment);
    return out;
}

} // namespace ZipBuilder
