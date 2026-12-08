// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "zipreader.h"

#include <QtEndian>

#include <zlib.h>

namespace {

constexpr quint32 EocdSignature = 0x06054b50;
constexpr quint32 CentralSignature = 0x02014b50;
constexpr quint32 LocalSignature = 0x04034b50;
constexpr int EocdSize = 22;
constexpr int CentralSize = 46;
constexpr int LocalSize = 30;
constexpr qint64 MaxPrefix = 1024 * 1024; // bytes before the zip data that are tolerated

quint16 u16(const QByteArray &b, qint64 o) { return qFromLittleEndian<quint16>(b.constData() + o); }
quint32 u32(const QByteArray &b, qint64 o) { return qFromLittleEndian<quint32>(b.constData() + o); }

} // namespace

ZipReader::ZipReader(const QByteArray &zip)
    : ZipReader(zip, Limits())
{
}

ZipReader::ZipReader(const QByteArray &zip, const Limits &limits)
    : m_zip(zip)
    , m_limits(limits)
{
    if (!parse()) {
        m_entries.clear();
        m_order.clear();
    }
}

bool ZipReader::parse()
{
    auto fail = [this](const QString &why) {
        m_error = why;
        return false;
    };
    const qint64 n = m_zip.size();
    if (n < EocdSize)
        return fail(QStringLiteral("this is not a zip file"));
    // The end record is the last thing in the file, followed only by a comment of at most 65535 bytes.
    qint64 eocd = -1;
    for (qint64 p = n - EocdSize; p >= 0 && p >= n - EocdSize - 65535; --p)
        if (u32(m_zip, p) == EocdSignature) {
            eocd = p;
            break;
        }
    if (eocd < 0)
        return fail(QStringLiteral("this is not a zip file (or it is cut short)"));
    const int count = u16(m_zip, eocd + 10);
    const quint32 cdSize = u32(m_zip, eocd + 12);
    const quint32 cdOffset = u32(m_zip, eocd + 16);
    if (u16(m_zip, eocd + 4) != 0 || u16(m_zip, eocd + 6) != 0)
        return fail(QStringLiteral("zip files in several parts are not supported"));
    if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu)
        return fail(QStringLiteral("zip64 files are not supported"));
    if (count > m_limits.maxEntries)
        return fail(QStringLiteral("the archive has too many files (%1)").arg(count));
    // Some programs put a line of text (or a stub) before the zip data and leave every offset relative to where the zip
    // starts. The directory is known to end where the end record begins, so the distance between where it is and where the
    // offsets say it is tells how long that prefix is. It has to be small, and it can never be negative.
    if (qint64(cdSize) > eocd)
        return fail(QStringLiteral("the archive's directory points outside the file (it is cut short or damaged)"));
    const qint64 cdStart = eocd - qint64(cdSize);
    const qint64 base = cdStart - qint64(cdOffset);
    if (base < 0 || base > MaxPrefix)
        return fail(QStringLiteral("the archive's directory points outside the file (it is cut short or damaged)"));

    qint64 at = cdStart;
    for (int i = 0; i < count; ++i) {
        if (at + CentralSize > n || u32(m_zip, at) != CentralSignature)
            return fail(QStringLiteral("the archive's directory is damaged"));
        const quint16 flags = u16(m_zip, at + 8);
        Entry e;
        e.method = u16(m_zip, at + 10);
        e.crc = u32(m_zip, at + 16);
        e.compressedSize = u32(m_zip, at + 20);
        e.size = u32(m_zip, at + 24);
        const int nameLen = u16(m_zip, at + 28);
        const int extraLen = u16(m_zip, at + 30);
        const int commentLen = u16(m_zip, at + 32);
        const quint32 localOffset = u32(m_zip, at + 42);
        if (at + CentralSize + nameLen + extraLen + commentLen > n)
            return fail(QStringLiteral("the archive's directory is damaged"));
        const QString name = QString::fromUtf8(m_zip.constData() + at + CentralSize, nameLen);
        at += CentralSize + nameLen + extraLen + commentLen;

        if (flags & 1)
            return fail(QStringLiteral("encrypted archives are not supported"));
        if (e.method != 0 && e.method != 8)
            return fail(QStringLiteral("an entry uses a compression that is not supported"));
        if (e.size == 0xFFFFFFFFu || e.compressedSize == 0xFFFFFFFFu || localOffset == 0xFFFFFFFFu)
            return fail(QStringLiteral("zip64 files are not supported"));
        if (m_entries.contains(name))
            return fail(QStringLiteral("the archive lists the same name twice"));
        // The local header repeats the name and has its own extra field; the data follows both.
        const qint64 local = qint64(localOffset) + base;
        if (local + LocalSize > cdStart || u32(m_zip, local) != LocalSignature)
            return fail(QStringLiteral("an entry points outside the file (it is cut short or damaged)"));
        e.dataOffset = local + LocalSize + u16(m_zip, local + 26) + u16(m_zip, local + 28);
        if (e.dataOffset + e.compressedSize > cdStart)
            return fail(QStringLiteral("an entry points outside the file (it is cut short or damaged)"));
        if (e.method == 0 && e.compressedSize != e.size)
            return fail(QStringLiteral("an entry's sizes do not agree"));
        m_entries.insert(name, e);
        m_order.append(name);
    }
    return true;
}

qint64 ZipReader::size(const QString &name) const
{
    const auto it = m_entries.constFind(name);
    return it == m_entries.constEnd() ? -1 : qint64(it->size);
}

QByteArray ZipReader::read(const QString &name, QString *error)
{
    auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return QByteArray();
    };
    const auto it = m_entries.constFind(name);
    if (!ok() || it == m_entries.constEnd())
        return fail(QStringLiteral("there is no such file in the archive"));
    const Entry &e = *it;
    if (e.size > m_limits.maxEntrySize)
        return fail(QStringLiteral("a file in the archive is too large"));
    if (m_total + e.size > m_limits.maxTotalSize)
        return fail(QStringLiteral("the archive's files add up to too much"));

    QByteArray out;
    if (e.method == 0) {
        out = m_zip.mid(e.dataOffset, e.size);
    } else {
        out = QByteArray(qsizetype(e.size), '\0'); // zeroed, so nothing but the entry's own bytes can ever come back
        z_stream s{};
        if (inflateInit2(&s, -15) != Z_OK)
            return fail(QStringLiteral("could not start unpacking"));
        s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(m_zip.constData() + e.dataOffset));
        s.avail_in = e.compressedSize;
        s.next_out = reinterpret_cast<Bytef *>(out.data());
        s.avail_out = e.size;
        // The output buffer is exactly the declared size: data that would not fit is refused, never allocated.
        const int rc = inflate(&s, Z_FINISH);
        const bool full = s.avail_out == 0 && s.total_out == e.size;
        inflateEnd(&s);
        if (rc != Z_STREAM_END || !full)
            return fail(QStringLiteral("a file in the archive is damaged (its size does not match)"));
    }
    if (quint32(crc32(0, reinterpret_cast<const Bytef *>(out.constData()), uInt(out.size()))) != e.crc)
        return fail(QStringLiteral("a file in the archive is damaged (its checksum does not match)"));
    m_total += e.size;
    return out;
}
