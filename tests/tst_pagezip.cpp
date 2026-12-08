// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "d200frame.h"
#include "pagezip.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMap>
#include <QtEndian>
#include <QtTest>

#include <zlib.h>

using namespace D200;

namespace {

// Independent minimal zip reader (central directory + inflate), so the builder
// is not checked against itself.
struct Entry {
    QByteArray data;
    quint16 method = 0;
    quint16 flags = 0;
    quint16 extraLen = 0;
};

quint16 u16(const QByteArray &b, int o) { return qFromLittleEndian<quint16>(b.constData() + o); }
quint32 u32(const QByteArray &b, int o) { return qFromLittleEndian<quint32>(b.constData() + o); }

bool readZip(const QByteArray &z, QMap<QString, Entry> &out, QString *why = nullptr)
{
    auto fail = [&](const char *m) { if (why) *why = m; return false; };
    int eocd = z.lastIndexOf(QByteArray::fromHex("504b0506"));
    if (eocd < 0) return fail("no eocd");
    const int count = u16(z, eocd + 10);
    int cd = int(u32(z, eocd + 16));
    for (int i = 0; i < count; ++i) {
        if (u32(z, cd) != 0x02014b50) return fail("bad central header");
        Entry e;
        e.flags = u16(z, cd + 8);
        e.method = u16(z, cd + 10);
        const quint32 crc = u32(z, cd + 16), csize = u32(z, cd + 20), usize = u32(z, cd + 24);
        const int nlen = u16(z, cd + 28), elen = u16(z, cd + 30), clen = u16(z, cd + 32);
        const int lho = int(u32(z, cd + 42));
        const QString name = QString::fromUtf8(z.mid(cd + 46, nlen));
        if (u32(z, lho) != 0x04034b50) return fail("bad local header");
        const int lnlen = u16(z, lho + 26), lelen = u16(z, lho + 28);
        e.extraLen = quint16(lelen);
        const QByteArray raw = z.mid(lho + 30 + lnlen + lelen, int(csize));
        if (e.method == 0) {
            e.data = raw;
        } else if (e.method == 8) {
            z_stream s{};
            if (inflateInit2(&s, -15) != Z_OK) return fail("inflateInit");
            e.data.resize(int(usize));
            s.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(raw.constData()));
            s.avail_in = uint(raw.size());
            s.next_out = reinterpret_cast<Bytef *>(e.data.data());
            s.avail_out = uint(e.data.size());
            const int rc = inflate(&s, Z_FINISH);
            inflateEnd(&s);
            if (rc != Z_STREAM_END) return fail("inflate");
        } else {
            return fail("method");
        }
        if (quint32(crc32(0, reinterpret_cast<const Bytef *>(e.data.constData()), uint(e.data.size()))) != crc)
            return fail("crc");
        if (quint32(e.data.size()) != usize) return fail("size");
        out.insert(name, e);
        cd += 46 + nlen + elen + clen;
    }
    return true;
}

QByteArray noise(int n, quint32 seed)
{
    QByteArray b(n, 0);
    quint32 x = seed ? seed : 1;
    for (int i = 0; i < n; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        b[i] = char(x & 0xff);
    }
    return b;
}

QJsonObject manifestOf(const PageZip &p)
{
    QMap<QString, Entry> es;
    if (!readZip(p.data, es)) return {};
    return QJsonDocument::fromJson(es.value("manifest.json").data).object();
}

} // namespace

class TstPageZip : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void manifestKeysAreColumnUnderscoreRow()
    {
        QCOMPARE(manifestKey(0), QString("0_0"));
        QCOMPARE(manifestKey(4), QString("4_0"));
        QCOMPARE(manifestKey(5), QString("0_1"));
        QCOMPARE(manifestKey(7), QString("2_1"));
        QCOMPARE(manifestKey(12), QString("2_2"));
    }
    void matchesTheZipThatWorkedOnHardware()
    {
        // The page uploaded on 2026-12-07: key 0 with icon and text, key 1 text only.
        const QByteArray png = noise(300, 7);
        const auto p = buildPageZip({{0, "TEST", "test.png", png}, {1, "KDeck", {}, {}}});
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        QMap<QString, Entry> es;
        QVERIFY(readZip(p.data, es));
        QCOMPARE(es.keys(), (QStringList{"icons/test.png", "manifest.json"}));
        QCOMPARE(es["icons/test.png"].data, png);
        const auto m = manifestOf(p);
        QCOMPARE(m.keys(), (QStringList{"0_0", "1_0"}));
        QCOMPARE(m["0_0"].toObject()["State"].toInt(-1), 0);
        const auto vp0 = m["0_0"].toObject()["ViewParam"].toArray();
        QCOMPARE(vp0.size(), 1);
        QCOMPARE(vp0[0].toObject()["Text"].toString(), QString("TEST"));
        QCOMPARE(vp0[0].toObject()["Icon"].toString(), QString("icons/test.png"));
        const auto vp1 = m["1_0"].toObject()["ViewParam"].toArray();
        QCOMPARE(vp1[0].toObject()["Text"].toString(), QString("KDeck"));
        QVERIFY(!vp1[0].toObject().contains("Icon"));
        QVERIFY(!vp0[0].toObject().contains("Font")); // omitted unless a style is given
    }
    void eachKeyCarriesTheTypefaceTheDeckDraws()
    {
        const QJsonObject font = QJsonDocument::fromJson(
            QByteArray(R"({"Align":"bottom","Color":16777215,"FontName":"Crimson Text","ShowTitle":true,"Size":12,"Weight":80})")).object();
        const auto p = buildPageZip({{0, "TEST", "t.png", noise(20, 1)}, {1, "KDeck", {}, {}}}, font);
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        for (const char *slot : {"0_0", "1_0"}) {
            const auto view = manifestOf(p)[slot].toObject()["ViewParam"].toArray()[0].toObject();
            QCOMPARE(view["Font"].toObject()["FontName"].toString(), QString("Crimson Text"));
            QCOMPARE(view["Font"].toObject()["Size"].toInt(), 12);
        }
        QCOMPARE(manifestOf(p)["1_0"].toObject()["ViewParam"].toArray()[0].toObject().keys(),
                 (QStringList{"Font", "Text"}));
    }
    void keysWithoutTextHaveNoTextField()
    {
        const auto p = buildPageZip({{3, {}, "a.png", noise(50, 3)}});
        const auto vp = manifestOf(p)["3_0"].toObject()["ViewParam"].toArray();
        QVERIFY(!vp[0].toObject().contains("Text"));
        QCOMPARE(vp[0].toObject()["Icon"].toString(), QString("icons/a.png"));
    }
    void emptyPageIsAnEmptyManifest()
    {
        const auto p = buildPageZip({});
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        QMap<QString, Entry> es;
        QVERIFY(readZip(p.data, es));
        QCOMPARE(es.keys(), (QStringList{"manifest.json"}));
        QVERIFY(manifestOf(p).isEmpty());
    }
    void entriesAreDeflatedWithoutExtraFieldsOrDirectories()
    {
        const auto p = buildPageZip({{0, "A", "a.png", QByteArray(2000, 'x')}});
        QMap<QString, Entry> es;
        QVERIFY(readZip(p.data, es));
        for (auto it = es.cbegin(); it != es.cend(); ++it) {
            QCOMPARE(it->method, quint16(8));
            QCOMPARE(it->flags, quint16(0)); // sizes in the local header, no data descriptor
            QCOMPARE(it->extraLen, quint16(0));
            QVERIFY(!it.key().endsWith('/'));
        }
        QVERIFY(es["icons/a.png"].data == QByteArray(2000, 'x'));
        QVERIFY(p.data.size() < 600); // actually compressed
    }
    void unicodeTextSurvives()
    {
        const auto p = buildPageZip({{2, QString::fromUtf8("Áudio ✓ 日本"), {}, {}}});
        const auto vp = manifestOf(p)["2_0"].toObject()["ViewParam"].toArray();
        QCOMPARE(vp[0].toObject()["Text"].toString(), QString::fromUtf8("Áudio ✓ 日本"));
    }
    void rejectsBadIndexes()
    {
        QVERIFY(!buildPageZip({{-1, "x", {}, {}}}).error.isEmpty());
        QVERIFY(!buildPageZip({{14, "x", {}, {}}}).error.isEmpty());
        QVERIFY(buildPageZip({{-1, "x", {}, {}}}).data.isEmpty());
    }
    // The large cell is the 14th slot, "3_2" (two columns wide). Only a picture may go there: it has no label.
    void theLargeCellCanCarryAPictureUnderItsOwnKey()
    {
        const QByteArray png = noise(120, 11);
        const auto p = buildPageZip({{0, "A", {}, {}}, {LargeCellIndex, {}, "wide.png", png}});
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        const auto m = manifestOf(p);
        QCOMPARE(m.keys(), (QStringList{"0_0", "3_2"}));
        const auto vp = m["3_2"].toObject()["ViewParam"].toArray();
        QCOMPARE(vp.size(), 1);
        QCOMPARE(vp[0].toObject()["Icon"].toString(), QString("icons/wide.png"));
        QVERIFY(!vp[0].toObject().contains("Text"));
        QCOMPARE(m["3_2"].toObject()["State"].toInt(-1), 0);
        QMap<QString, Entry> es;
        QVERIFY(readZip(p.data, es));
        QCOMPARE(es["icons/wide.png"].data, png);
    }
    void theLargeCellTakesNoTextAndNeedsAPicture()
    {
        const auto text = buildPageZip({{LargeCellIndex, "x", "w.png", noise(40, 5)}});
        QVERIFY(!text.error.isEmpty());
        QVERIFY(text.error.contains("large cell"));
        const auto none = buildPageZip({{LargeCellIndex, {}, {}, {}}});
        QVERIFY(!none.error.isEmpty());
        QVERIFY(none.error.contains("large cell"));
        QVERIFY(text.data.isEmpty() && none.data.isEmpty());
    }
    void theLargeCellMayShareAPictureWithAKey()
    {
        const QByteArray png = noise(60, 9);
        const auto p = buildPageZip({{2, {}, "same.png", png}, {LargeCellIndex, {}, "same.png", png}});
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        QMap<QString, Entry> es;
        QVERIFY(readZip(p.data, es));
        QCOMPARE(es.keys(), (QStringList{"icons/same.png", "manifest.json"})); // one file, two users
    }
    void indexesBeyondTheLargeCellAreStillRejected()
    {
        QVERIFY(!buildPageZip({{LargeCellIndex + 1, {}, "x.png", noise(10, 1)}}).error.isEmpty());
        QVERIFY(!buildPageZip({{-1, {}, "x.png", noise(10, 1)}}).error.isEmpty());
    }
    void rejectsDuplicateIndexes()
    {
        QVERIFY(!buildPageZip({{1, "a", {}, {}}, {1, "b", {}, {}}}).error.isEmpty());
    }
    void rejectsUnsafeIconNames()
    {
        for (const char *bad : {"../x.png", "a/b.png", "a\\b.png", "", "."})
            if (QByteArray(bad).isEmpty()) {
                // empty name with data is an error; empty name without data means "no icon"
                QVERIFY(!buildPageZip({{0, {}, QString(), QByteArray("data")}}).error.isEmpty());
            } else {
                QVERIFY2(!buildPageZip({{0, {}, QString(bad), QByteArray("data")}}).error.isEmpty(), bad);
            }
        QVERIFY(!buildPageZip({{0, {}, "a.png", {}}}).error.isEmpty()); // name without data
    }
    void rejectsNonAsciiAndControlCharactersInIconNames()
    {
        QVERIFY(!buildPageZip({{0, {}, QString::fromUtf8("é.png"), "d"}}).error.isEmpty());
        QVERIFY(!buildPageZip({{0, {}, QString::fromUtf8("日本.png"), "d"}}).error.isEmpty());
        QVERIFY(!buildPageZip({{0, {}, QString("a\tb.png"), "d"}}).error.isEmpty());
        QVERIFY(buildPageZip({{0, {}, QString("ok-1_a.png"), "d"}}).error.isEmpty());
    }
    void twoKeysCanShareAnIconName()
    {
        const QByteArray d = noise(80, 5);
        const auto p = buildPageZip({{0, {}, "same.png", d}, {1, {}, "same.png", d}});
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        QMap<QString, Entry> es;
        QVERIFY(readZip(p.data, es));
        QCOMPARE(es.keys(), (QStringList{"icons/same.png", "manifest.json"}));
    }
    void sameNameDifferentDataIsAnError()
    {
        QVERIFY(!buildPageZip({{0, {}, "same.png", "aa"}, {1, {}, "same.png", "bb"}}).error.isEmpty());
    }
    void neverProducesAZipThatTripsTheContinuationByteBug()
    {
        int needed = 0;
        for (quint32 seed = 1; seed <= 600; ++seed) {
            QList<PageKey> keys;
            const int n = 1 + int(seed % 12);
            for (int i = 0; i < n; ++i)
                keys.append({i, QString("K%1").arg(i), QString("i%1.png").arg(i), noise(150 + int((seed * 37 + i * 11) % 900), seed * 131 + quint32(i))});
            const auto p = buildPageZip(keys);
            QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
            QVERIFY2(!hasUnsafeContinuationByte(p.data), qPrintable(QString("seed %1").arg(seed)));
            QMap<QString, Entry> es;
            QString why;
            QVERIFY2(readZip(p.data, es, &why), qPrintable(why));
            if (p.dummyRetries > 0) {
                ++needed;
                QVERIFY(es.contains("dummy.txt"));
            } else {
                QVERIFY(!es.contains("dummy.txt"));
            }
        }
        QVERIFY2(needed > 0, "test data never triggered the retry path; enlarge it");
    }
    void deterministic()
    {
        const auto a = buildPageZip({{0, "A", "a.png", noise(500, 9)}});
        const auto b = buildPageZip({{0, "A", "a.png", noise(500, 9)}});
        QCOMPARE(a.data, b.data);
    }
};

QTEST_APPLESS_MAIN(TstPageZip)
#include "tst_pagezip.moc"
