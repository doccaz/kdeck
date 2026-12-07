// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckstore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QByteArray PngMagic = QByteArray::fromHex("89504e470d0a1a0a");

void writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
QByteArray fakePng(const QByteArray &body) { return PngMagic + body; }
} // namespace

class TstDeckStore : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // --- load / save ---------------------------------------------------------------
    void missingFileGivesDefaults()
    {
        QTemporaryDir d;
        const auto r = DeckStore::load(d.filePath("nope.json"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.settings.brightness, 86);
        QVERIFY(r.settings.page.isEmpty());
        QCOMPARE(r.settings.labelStyle.toJson(), D200::LabelStyle{}.toJson());
    }
    void saveThenLoadRoundTrips()
    {
        QTemporaryDir d;
        DeckSettings s;
        s.brightness = 40;
        s.labelStyle.align = "top";
        s.labelStyle.color = 0x00ff00;
        s.labelStyle.fontName = "Roboto";
        s.labelStyle.showTitle = false;
        s.labelStyle.size = 14;
        s.labelStyle.weight = 60;
        s.page = {{0, "Mute", "/icons/mute.png"}, {12, QString::fromUtf8("Áudio ✓"), {}}};
        QString err;
        QVERIFY2(DeckStore::save(d.filePath("deck.json"), s, &err), qPrintable(err));
        const auto r = DeckStore::load(d.filePath("deck.json"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.settings.brightness, 40);
        QCOMPARE(r.settings.labelStyle.toJson(), s.labelStyle.toJson());
        QCOMPARE(r.settings.page, s.page);
    }
    void saveCreatesMissingDirectories()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::save(d.filePath("a/b/deck.json"), {}));
        QVERIFY(QFile::exists(d.filePath("a/b/deck.json")));
    }
    void saveIsAtomicAndLeavesNoTempFiles()
    {
        QTemporaryDir d;
        const QString p = d.filePath("deck.json");
        QVERIFY(DeckStore::save(p, {}));
        DeckSettings s;
        s.brightness = 10;
        QVERIFY(DeckStore::save(p, s));
        QCOMPARE(QDir(d.path()).entryList(QDir::Files).size(), 1);
        QCOMPARE(DeckStore::load(p).settings.brightness, 10);
    }
    void saveFailsIntoAnUnwritableLocation()
    {
        QString err;
        QVERIFY(!DeckStore::save("/proc/nonexistent/deck.json", {}, &err));
        QVERIFY(!err.isEmpty());
    }
    void savedFileIsVersionedJson()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), {}));
        const auto o = QJsonDocument::fromJson(readFile(d.filePath("deck.json"))).object();
        QCOMPARE(o["version"].toInt(), 1);
        QVERIFY(o["labelStyle"].isObject());
        QVERIFY(o["page"].isArray());
    }

    // --- strict validation ------------------------------------------------------------
    void rejectsBrokenInput_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("not json") << QByteArray("{nope");
        QTest::newRow("not an object") << QByteArray("[1,2]");
        QTest::newRow("no version") << QByteArray(R"({"brightness":50})");
        QTest::newRow("future version") << QByteArray(R"({"version":2})");
        QTest::newRow("brightness high") << QByteArray(R"({"version":1,"brightness":101})");
        QTest::newRow("brightness low") << QByteArray(R"({"version":1,"brightness":-1})");
        QTest::newRow("brightness string") << QByteArray(R"({"version":1,"brightness":"50"})");
        QTest::newRow("brightness fraction") << QByteArray(R"({"version":1,"brightness":50.5})");
        QTest::newRow("page not array") << QByteArray(R"({"version":1,"page":{}})");
        QTest::newRow("key index high") << QByteArray(R"({"version":1,"page":[{"index":13}]})");
        QTest::newRow("key index negative") << QByteArray(R"({"version":1,"page":[{"index":-1}]})");
        QTest::newRow("key index missing") << QByteArray(R"({"version":1,"page":[{"text":"x"}]})");
        QTest::newRow("duplicate index") << QByteArray(R"({"version":1,"page":[{"index":1},{"index":1}]})");
        QTest::newRow("text not string") << QByteArray(R"({"version":1,"page":[{"index":1,"text":5}]})");
        QTest::newRow("icon not string") << QByteArray(R"({"version":1,"page":[{"index":1,"icon":[]}]})");
        QTest::newRow("key not object") << QByteArray(R"({"version":1,"page":[3]})");
        QTest::newRow("style not object") << QByteArray(R"({"version":1,"labelStyle":"big"})");
        QTest::newRow("style size") << QByteArray(R"({"version":1,"labelStyle":{"size":0}})");
        QTest::newRow("style showTitle") << QByteArray(R"({"version":1,"labelStyle":{"showTitle":"yes"}})");
        QTest::newRow("style color range") << QByteArray(R"({"version":1,"labelStyle":{"color":16777216}})");
    }
    void rejectsBrokenInput()
    {
        QFETCH(QByteArray, json);
        QTemporaryDir d;
        writeFile(d.filePath("deck.json"), json);
        const auto r = DeckStore::load(d.filePath("deck.json"));
        QVERIFY(!r.ok());
        QVERIFY(!r.error.isEmpty());
    }
    void acceptsMinimalAndBoundaryValues()
    {
        QTemporaryDir d;
        writeFile(d.filePath("deck.json"),
                  R"({"version":1,"brightness":0,"labelStyle":{"color":16777215},"page":[{"index":0},{"index":12,"icon":""}]})");
        const auto r = DeckStore::load(d.filePath("deck.json"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.settings.brightness, 0);
        QCOMPARE(r.settings.labelStyle.color, 0xFFFFFF);
        QCOMPARE(r.settings.page.size(), 2);
        QCOMPARE(r.settings.page[1].index, 12);
        writeFile(d.filePath("b.json"), R"({"version":1,"brightness":100})");
        QCOMPARE(DeckStore::load(d.filePath("b.json")).settings.brightness, 100);
    }
    void omittedFieldsKeepTheirDefaults()
    {
        QTemporaryDir d;
        writeFile(d.filePath("deck.json"), R"({"version":1,"labelStyle":{"size":12}})");
        const auto r = DeckStore::load(d.filePath("deck.json"));
        QVERIFY(r.ok());
        QCOMPARE(r.settings.brightness, 86);
        QCOMPARE(r.settings.labelStyle.size, 12);
        QCOMPARE(r.settings.labelStyle.fontName, D200::LabelStyle{}.fontName);
    }
    void unreadableFileIsAnError()
    {
        QTemporaryDir d;
        QVERIFY(!DeckStore::load(d.path()).ok()); // a directory
    }

    // --- bytes in, bytes out ---------------------------------------------------------------
    void parseAndSerializeRoundTrip()
    {
        DeckSettings s;
        s.brightness = 12;
        s.labelStyle.size = 20;
        s.page = {{4, "A", "/x.png"}, {2, "B", {}}};
        const auto r = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.settings == s);
        QCOMPARE(r.settings.page[0].index, 4); // order kept
    }
    void parseReportsErrorsWithoutAFileName()
    {
        const auto r = DeckStore::parse("{nope");
        QVERIFY(!r.ok());
        QVERIFY(!DeckStore::parse(R"({"version":1,"brightness":500})").ok());
    }
    void fileAndBytesAgree()
    {
        QTemporaryDir d;
        DeckSettings s;
        s.brightness = 33;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), s));
        QCOMPARE(readFile(d.filePath("deck.json")), DeckStore::serialize(s));
    }
    void settingsEqualityLooksAtEveryField()
    {
        DeckSettings a;
        a.page = {{0, "x", "/i.png"}, {1, "y", {}}};
        DeckSettings b = a;
        QVERIFY(a == b);
        b.brightness = 1;               QVERIFY(!(a == b)); b = a;
        b.labelStyle.size = 11;         QVERIFY(!(a == b)); b = a;
        b.labelStyle.fontName = "Q";    QVERIFY(!(a == b)); b = a;
        b.page[0].text = "z";           QVERIFY(!(a == b)); b = a;
        b.page[0].iconPath = "/j.png";  QVERIFY(!(a == b)); b = a;
        b.page[0].index = 5;            QVERIFY(!(a == b)); b = a;
        b.page.swapItemsAt(0, 1);       QVERIFY(!(a == b)); b = a;
        b.page.removeLast();            QVERIFY(!(a == b));
    }

    // --- default path ------------------------------------------------------------------
    void defaultPathIsUnderTheUsersConfig()
    {
        QVERIFY(DeckStore::defaultPath().endsWith("/kulanzi/deck.json"));
    }

    // --- page keys / icons ---------------------------------------------------------------
    void textOnlyKeysNeedNoFiles()
    {
        DeckSettings s;
        s.page = {{3, "Hi", {}}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys.size(), 1);
        QCOMPARE(r.keys[0].index, 3);
        QCOMPARE(r.keys[0].text, QString("Hi"));
        QVERIFY(r.keys[0].iconName.isEmpty());
        QVERIFY(r.keys[0].iconData.isEmpty());
    }
    void iconsAreReadAndNamedByContent()
    {
        QTemporaryDir d;
        const QByteArray png = fakePng("one");
        writeFile(d.filePath("a.png"), png);
        DeckSettings s;
        s.page = {{0, {}, d.filePath("a.png")}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys[0].iconData, png);
        QVERIFY(r.keys[0].iconName.endsWith(".png"));
        QCOMPARE(r.keys[0].iconName, QString(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(16)) + ".png");
    }
    void identicalFilesShareANameAndDifferentOnesDoNot()
    {
        QTemporaryDir d;
        writeFile(d.filePath("a.png"), fakePng("same"));
        writeFile(d.filePath("b.png"), fakePng("same"));
        writeFile(d.filePath("c.png"), fakePng("other"));
        DeckSettings s;
        s.page = {{0, {}, d.filePath("a.png")}, {1, {}, d.filePath("b.png")}, {2, {}, d.filePath("c.png")}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys[0].iconName, r.keys[1].iconName);
        QVERIFY(r.keys[0].iconName != r.keys[2].iconName);
        QVERIFY(D200::buildPageZip(r.keys).error.isEmpty()); // the zip builder accepts the result
    }
    void missingIconFileIsAnErrorNamingIt()
    {
        DeckSettings s;
        s.page = {{0, {}, "/nonexistent/x.png"}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("/nonexistent/x.png"));
        QVERIFY(r.keys.isEmpty());
    }
    void nonPngIconIsRejected()
    {
        QTemporaryDir d;
        writeFile(d.filePath("a.jpg"), QByteArray::fromHex("ffd8ffe0") + "jfif");
        writeFile(d.filePath("empty.png"), "");
        DeckSettings s;
        s.page = {{0, {}, d.filePath("a.jpg")}};
        QVERIFY(!DeckStore::toPageKeys(s).ok());
        s.page = {{0, {}, d.filePath("empty.png")}};
        QVERIFY(!DeckStore::toPageKeys(s).ok());
    }
};

QTEST_APPLESS_MAIN(TstDeckStore)
#include "tst_deckstore.moc"
