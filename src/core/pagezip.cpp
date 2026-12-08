// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "pagezip.h"

#include "d200frame.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QtEndian>

#include <zlib.h>

namespace D200 {

namespace {

constexpr int MaxDummyRetries = 2000;

struct ZipEntry {
    QString name;
    QByteArray data;
};

bool deflateRaw(const QByteArray &in, QByteArray &out)
{
    z_stream s{};
    if (deflateInit2(&s, 1, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return false;
    out.resize(int(deflateBound(&s, ulong(in.size()))));
    s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    s.avail_in = uint(in.size());
    s.next_out = reinterpret_cast<Bytef *>(out.data());
    s.avail_out = uint(out.size());
    const int rc = deflate(&s, Z_FINISH);
    const bool ok = rc == Z_STREAM_END;
    out.resize(int(s.total_out));
    deflateEnd(&s);
    return ok;
}

void put16(QByteArray &b, quint16 v)
{
    char t[2];
    qToLittleEndian(v, t);
    b.append(t, 2);
}
void put32(QByteArray &b, quint32 v)
{
    char t[4];
    qToLittleEndian(v, t);
    b.append(t, 4);
}

// Local headers carry the sizes (no data descriptor), no extra fields, fixed
// 1980-01-01 timestamp so the output is reproducible.
QByteArray writeZip(const QList<ZipEntry> &entries, bool *ok)
{
    constexpr quint16 DosDate = (0 << 9) | (1 << 5) | 1;
    QByteArray out, central;
    for (const ZipEntry &e : entries) {
        const QByteArray name = e.name.toUtf8();
        QByteArray comp;
        if (!deflateRaw(e.data, comp)) {
            *ok = false;
            return {};
        }
        const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(e.data.constData()), uint(e.data.size())));
        const quint32 offset = quint32(out.size());

        put32(out, 0x04034b50);
        put16(out, 20);
        put16(out, 0);
        put16(out, 8);
        put16(out, 0);
        put16(out, DosDate);
        put32(out, crc);
        put32(out, quint32(comp.size()));
        put32(out, quint32(e.data.size()));
        put16(out, quint16(name.size()));
        put16(out, 0);
        out.append(name).append(comp);

        put32(central, 0x02014b50);
        put16(central, 20);
        put16(central, 20);
        put16(central, 0);
        put16(central, 8);
        put16(central, 0);
        put16(central, DosDate);
        put32(central, crc);
        put32(central, quint32(comp.size()));
        put32(central, quint32(e.data.size()));
        put16(central, quint16(name.size()));
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, offset);
        central.append(name);
    }
    const quint32 cdOffset = quint32(out.size());
    out.append(central);
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, quint16(entries.size()));
    put16(out, quint16(entries.size()));
    put32(out, quint32(central.size()));
    put32(out, cdOffset);
    put16(out, 0);
    *ok = true;
    return out;
}

bool validIconName(const QString &n)
{
    if (n.isEmpty() || n == QLatin1String(".") || n == QLatin1String(".."))
        return false;
    for (const QChar c : n)
        if (c.unicode() < 0x20 || c.unicode() > 0x7e || c == QLatin1Char('/') || c == QLatin1Char('\\'))
            return false;
    return true;
}

// Deterministic filler whose content changes with the retry number.
QByteArray dummyFor(int retry)
{
    quint32 x = 0x9e3779b9u * quint32(retry);
    QByteArray d;
    for (int i = 0; i < 8 * retry; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        d.append(char('a' + x % 26));
    }
    return d;
}

} // namespace

QString manifestKey(int index)
{
    return QStringLiteral("%1_%2").arg(index % PageColumns).arg(index / PageColumns);
}

PageZip buildPageZip(const QList<PageKey> &keys, const QJsonObject &font)
{
    PageZip res;
    QJsonObject manifest;
    QMap<QString, QByteArray> icons;

    for (const PageKey &k : keys) {
        if (k.index < 0 || k.index > LargeCellIndex) {
            res.error = QStringLiteral("key index %1 is out of range 0..%2").arg(k.index).arg(LargeCellIndex);
            return res;
        }
        if (k.index == LargeCellIndex && (!k.text.isEmpty() || (k.iconName.isEmpty() && k.iconData.isEmpty()))) {
            // the large cell shows only a picture: there is no label to put on it, and nothing to send without one
            res.error = QStringLiteral("the large cell takes a picture and no text");
            return res;
        }
        const QString mk = manifestKey(k.index);
        if (manifest.contains(mk)) {
            res.error = QStringLiteral("key index %1 is used twice").arg(k.index);
            return res;
        }
        QJsonObject view;
        // Studio nests the label style here. Firmware 5.3.1 still drew one face; size follows 0x000B.
        if (!font.isEmpty())
            view.insert(QStringLiteral("Font"), font);
        if (!k.text.isEmpty())
            view.insert(QStringLiteral("Text"), k.text);
        if (!k.iconName.isEmpty() || !k.iconData.isEmpty()) {
            if (!validIconName(k.iconName)) {
                res.error = QStringLiteral("unusable icon name '%1' for key %2").arg(k.iconName).arg(k.index);
                return res;
            }
            if (k.iconData.isEmpty()) {
                res.error = QStringLiteral("icon '%1' has no data").arg(k.iconName);
                return res;
            }
            const auto prev = icons.constFind(k.iconName);
            if (prev != icons.cend() && *prev != k.iconData) {
                res.error = QStringLiteral("icon name '%1' is used for two different images").arg(k.iconName);
                return res;
            }
            icons.insert(k.iconName, k.iconData);
            view.insert(QStringLiteral("Icon"), QString(QStringLiteral("icons/") + k.iconName));
        }
        QJsonObject entry;
        entry.insert(QStringLiteral("State"), 0);
        entry.insert(QStringLiteral("ViewParam"), QJsonArray{view});
        manifest.insert(mk, entry);
    }

    const QByteArray manifestJson = QJsonDocument(manifest).toJson(QJsonDocument::Compact);

    for (int retry = 0; retry <= MaxDummyRetries; ++retry) {
        QList<ZipEntry> entries;
        if (retry > 0)
            entries.append({QStringLiteral("dummy.txt"), dummyFor(retry)});
        entries.append({QStringLiteral("manifest.json"), manifestJson});
        for (auto it = icons.cbegin(); it != icons.cend(); ++it)
            entries.append({QStringLiteral("icons/") + it.key(), it.value()});

        bool ok = false;
        const QByteArray zip = writeZip(entries, &ok);
        if (!ok) {
            res.error = QStringLiteral("deflate failed");
            return res;
        }
        if (!hasUnsafeContinuationByte(zip)) {
            res.data = zip;
            res.dummyRetries = retry;
            return res;
        }
    }
    res.error = QStringLiteral("could not avoid the device's continuation-byte bug");
    return res;
}

} // namespace D200
