// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckstore.h"

#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
#include <linux/input-event-codes.h>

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
// JSON written with single quotes, which keeps the test strings readable without raw strings (moc cannot always read those).
QByteArray J(const QByteArray &s)
{
    QByteArray out = s;
    out.replace('\'', '"');
    return out;
}
// A version 1 file with this one key in it.
DeckStore::LoadResult parseKey(const QByteArray &keyJson)
{
    return DeckStore::parse(J("{'version':1,'page':[") + J(keyJson) + "]}");
}
const QByteArray KeysF5 = "{'type':'keys','keys':['f5']}";
const QByteArray KeysF6 = "{'type':'keys','keys':['f6']}";
const QByteArray RunTrue = "{'type':'run','program':'true'}";
const QByteArray GotoMain = "{'type':'page','op':'goto','page':'main'}";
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
        QTest::newRow("key index high") << QByteArray(R"({"version":1,"page":[{"index":14}]})");
        QTest::newRow("key index negative") << QByteArray(R"({"version":1,"page":[{"index":-1}]})");
        QTest::newRow("key index missing") << QByteArray(R"({"version":1,"page":[{"text":"x"}]})");
        QTest::newRow("duplicate index") << QByteArray(R"({"version":1,"page":[{"index":1},{"index":1}]})");
        QTest::newRow("text not string") << QByteArray(R"({"version":1,"page":[{"index":1,"text":5}]})");
        QTest::newRow("icon not string") << QByteArray(R"({"version":1,"page":[{"index":1,"icon":[]}]})");
        QTest::newRow("key not object") << QByteArray(R"({"version":1,"page":[3]})");
        QTest::newRow("large cell with icon") << QByteArray(R"({"version":1,"page":[{"index":13,"icon":"/x.png"}]})");
        QTest::newRow("action not object") << QByteArray(R"({"version":1,"page":[{"index":1,"action":"ctrl+c"}]})");
        QTest::newRow("action unknown type") << QByteArray(R"({"version":1,"page":[{"index":1,"action":{"type":"nope"}}]})");
        QTest::newRow("action keys empty") << QByteArray(R"({"version":1,"page":[{"index":1,"action":{"type":"keys","keys":[]}}]})");
        QTest::newRow("action macro held") << QByteArray(R"({"version":1,"page":[{"index":1,"action":{"type":"macro","hold":true,"steps":[{"keys":["a"]}]}}]})");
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

    // --- actions ----------------------------------------------------------------------------------
    static Action keysAction(std::initializer_list<int> codes, bool hold = false)
    {
        Action a;
        a.type = Action::Keys;
        a.keys = QList<int>(codes);
        a.hold = hold;
        return a;
    }
    void everyKindOfActionRoundTrips()
    {
        DeckSettings s;
        s.page = {{0, "Undo", {}, keysAction({KEY_LEFTCTRL, KEY_Z})},
                  {1, {}, {}, *Action::fromKeyText("shift+space", true)},
                  {2, "Run", {}, *Action::fromCommandText("notify-send \"two words\"")},
                  {3, "Macro", {}, *Action::fromMacroText("ctrl+a; wait 100; click left; scroll down 2")}};
        Action click;
        click.type = Action::Click;
        click.mouseButton = BTN_MIDDLE;
        s.page.append({4, {}, {}, click});
        Action scroll;
        scroll.type = Action::Scroll;
        scroll.scrollDirection = Action::ScrollRight;
        scroll.notches = 3;
        scroll.hold = true;
        s.page.append({5, {}, {}, scroll});
        const auto r = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.settings == s);
        for (int i = 0; i < s.page.size(); ++i)
            QVERIFY2(r.settings.page[i].action && *r.settings.page[i].action == *s.page[i].action, qPrintable(QString::number(i)));
    }
    void aKeyWithoutAnActionHasNone()
    {
        const auto r = DeckStore::parse(R"({"version":1,"page":[{"index":1,"text":"x"}]})");
        QVERIFY(r.ok());
        QVERIFY(!r.settings.page[0].action);
        QVERIFY(!QJsonDocument::fromJson(DeckStore::serialize(r.settings)).object()["page"].toArray()[0].toObject().contains("action"));
    }
    void theLargeCellMayHaveAnAction()
    {
        const auto r = DeckStore::parse(R"({"version":1,"page":[{"index":13,"action":{"type":"keys","keys":["f5"]}}]})");
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.settings.page[0].index, 13);
    }
    void anActionErrorNamesTheKey()
    {
        const auto r = DeckStore::parse(R"({"version":1,"page":[{"index":7,"action":{"type":"nope"}}]})");
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("7"));
    }
    void bindingsComeFromTheKeysThatHaveAnAction()
    {
        DeckSettings s;
        s.page = {{0, "plain", {}}, {3, {}, {}, keysAction({KEY_F5})}, {13, {}, {}, keysAction({KEY_F6})}};
        const ActionBindings b = DeckStore::bindingsFrom(s);
        QVERIFY(!b.get(0));
        QVERIFY(b.get(3) && *b.get(3) == keysAction({KEY_F5}));
        QVERIFY(b.get(13) && *b.get(13) == keysAction({KEY_F6}));
        QVERIFY(DeckStore::bindingsFrom(DeckSettings{}).isEmpty());
    }
    void anActionOnlyKeyIsBlankAndTheLargeCellGetsOnlyItsBlackPicture()
    {
        DeckSettings s;
        s.page = {{0, "Mute", {}, keysAction({KEY_M})}, {1, {}, {}, keysAction({KEY_F5})}, {13, "big", {}, keysAction({KEY_F6})}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys.size(), D200::ButtonCount + 1); // the 13 keys and the large cell's picture; its label is painted in, not sent as text
        QVERIFY(r.keys.last().text.isEmpty());
        QCOMPARE(r.keys[0].text, QString("Mute"));
        QVERIFY(r.keys[1].text.isEmpty()); // key 1 has an action but nothing to show: a blank
        QVERIFY(!r.keys[1].iconData.isEmpty());
    }
    void changingOnlyAnActionDoesNotChangeThePageContent()
    {
        DeckSettings a, b;
        a.page = {{0, "x", "/i.png", keysAction({KEY_A})}, {1, "y", {}}};
        b = a;
        b.page[0].action = keysAction({KEY_B});
        QVERIFY(!(a == b));
        QVERIFY(DeckStore::samePageContent(a, b));
        b.page[0].text = "z";
        QVERIFY(!DeckStore::samePageContent(a, b));
        b = a;
        b.page[1].iconPath = "/j.png";
        QVERIFY(!DeckStore::samePageContent(a, b));
        b = a;
        b.page.removeLast();
        QVERIFY(!DeckStore::samePageContent(a, b));
        b = a;
        b.page[0].action.reset(); // dropping an action is also not a visual change
        QVERIFY(DeckStore::samePageContent(a, b));
        b = a;
        b.page.append({13, {}, {}, keysAction({KEY_F7})}); // nor is an action-only large cell
        QVERIFY(DeckStore::samePageContent(a, b));
        b = a;
        b.page.append({7, {}, {}, keysAction({KEY_F8})}); // nor an action-only key that shows nothing
        QVERIFY(DeckStore::samePageContent(a, b));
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

    // --- the large cell (version 1 settings carry it too, so a round trip never loses it) -----------
    void theLargeCellModeSurvivesTheVersion1Format()
    {
        for (auto mode : {D200::SmallWindow::Background, D200::SmallWindow::Clock, D200::SmallWindow::Stats, D200::SmallWindow::DigitalTime,
                          D200::SmallWindow::DigitalTimeWeekday, D200::SmallWindow::DigitalTimeDate, D200::SmallWindow::DigitalDateTimeWeekday}) {
            DeckSettings s;
            s.largeCell = mode;
            const auto r = DeckStore::parse(DeckStore::serialize(s));
            QVERIFY2(r.ok(), qPrintable(r.error));
            QCOMPARE(int(r.settings.largeCell), int(mode));
        }
        QCOMPARE(int(DeckStore::parse(R"({"version":1})").settings.largeCell), int(D200::SmallWindow::Clock)); // the default: the time
        QVERIFY(!DeckStore::parse(R"({"version":1,"largeCell":"disco"})").ok());
        QVERIFY(!DeckStore::parse(R"({"version":1,"largeCell":3})").ok());
        DeckSettings hour;
        hour.largeCell = D200::SmallWindow::DigitalTime;
        hour.largeCellTwelveHour = true;
        const auto back = DeckStore::parse(DeckStore::serialize(hour));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.settings.largeCellTwelveHour);
        QVERIFY(!DeckStore::parse(R"({"version":1,"largeCellTwelveHour":"yes"})").ok());
        QVERIFY(!DeckStore::parse(R"({"version":1})").settings.largeCellTwelveHour);
    }

    // --- default path ------------------------------------------------------------------
    void defaultPathIsUnderTheUsersConfig()
    {
        QVERIFY(DeckStore::defaultPath().endsWith("/kdeck/deck.json"));
    }

    // --- page keys / icons ---------------------------------------------------------------
    void textOnlyKeysNeedNoFiles()
    {
        DeckSettings s;
        s.page = {{3, "Hi", {}}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys.size(), D200::ButtonCount + 1);
        QCOMPARE(r.keys[3].index, 3);
        QCOMPARE(r.keys[3].text, QString("Hi"));
        QVERIFY(r.keys[3].iconName.isEmpty());
        QVERIFY(r.keys[3].iconData.isEmpty());
    }
    // An upload merges into what is already on the device, so a key that shows nothing must be sent
    // explicitly (as a blank) or it keeps its old picture.
    void everyKeyIsAlwaysSentInIndexOrder()
    {
        DeckSettings s;
        s.page = {{9, "z", {}}, {2, "a", {}}, {13, {}, {}, keysAction({KEY_A})}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys.size(), D200::ButtonCount + 1);
        for (int i = 0; i < r.keys.size(); ++i)
            QCOMPARE(r.keys[i].index, i); // 0..12, then the large cell (13) last
        QCOMPARE(r.keys[2].text, QString("a"));
        QCOMPARE(r.keys[9].text, QString("z"));
    }
    // The deck draws its stored logo behind the large cell unless a picture is sent for it. A plain black one (verified on the
    // device, 2026-12-07) replaces the logo, so the clock and the stats drawn over it can be read.
    void theLargeCellAlwaysGetsAPlainBlackPictureInsteadOfTheLogo()
    {
        DeckSettings s; // even an empty page
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        const D200::PageKey &big = r.keys.last();
        QCOMPARE(big.index, D200::LargeCellIndex);
        QVERIFY(big.text.isEmpty());
        QVERIFY(big.iconName.endsWith(".png"));
        QImage img;
        QVERIFY(img.loadFromData(big.iconData, "PNG"));
        QCOMPARE(img.size(), QSize(458, 196)); // exactly the cell: measured on the device, wider ones are rejected
        QCOMPARE(img.pixelColor(0, 0), QColor(Qt::black));
        QCOMPARE(img.pixelColor(457, 195), QColor(Qt::black));
        QCOMPARE(img.pixelColor(200, 100), QColor(Qt::black));
        QVERIFY(big.iconName != r.keys[0].iconName); // not the same file as the small blanks
        DeckSettings other;
        other.page = {{3, "Hi", {}}};
        const auto r2 = DeckStore::toPageKeys(other);
        QCOMPARE(r2.keys.last().iconName, big.iconName); // the same picture whatever the page shows
        QCOMPARE(r2.keys.last().iconData, big.iconData);
        const auto zip = D200::buildPageZip(r.keys);
        QVERIFY2(zip.error.isEmpty(), qPrintable(zip.error));
    }
    void aLabelOnTheLargeCellIsPartOfThePageEvenOverTheClock()
    {
        DeckSettings clock, labelled;
        clock.largeCell = labelled.largeCell = D200::SmallWindow::Clock;
        labelled.page = {{13, "Next >", {}}};
        QVERIFY(!DeckStore::samePageContent(clock, labelled));
        const auto parsed = DeckStore::parse(R"({"version":1,"page":[{"index":13,"text":"Next >"}]})");
        QVERIFY2(parsed.ok(), qPrintable(parsed.error));
        QCOMPARE(parsed.settings.page[0].text, QString("Next >"));
        const auto r = DeckStore::toPageKeys(labelled);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.keys.last().text.isEmpty()); // the deck draws no text of its own on this cell
        QVERIFY(D200::buildPageZip(r.keys).error.isEmpty());
        DeckSettings bigger = labelled;
        bigger.largeCellLabelSize = 48;
        QVERIFY(!DeckStore::samePageContent(labelled, bigger)); // its own size, not the key size
        const auto sized = DeckStore::parse(R"({"version":1,"largeCellLabelSize":48})");
        QVERIFY2(sized.ok(), qPrintable(sized.error));
        QCOMPARE(sized.settings.largeCellLabelSize, 48);
        QCOMPARE(DeckStore::parse(R"({"version":1})").settings.largeCellLabelSize, 32);
        QVERIFY(!DeckStore::parse(R"({"version":1,"largeCellLabelSize":0})").ok());
        QCOMPARE(DeckStore::parse(R"({"version":1})").settings.labelInset, 16); // the large cell's gap
        const auto spaced = DeckStore::parse(R"({"version":1,"labelInset":24})");
        QVERIFY2(spaced.ok(), qPrintable(spaced.error));
        QCOMPARE(spaced.settings.labelInset, 24);
        QVERIFY(DeckStore::parse(R"({"version":1,"labelInset":0})").ok()); // flush with the edge, on purpose
        QVERIFY(!DeckStore::parse(R"({"version":1,"labelInset":-1})").ok());
        QVERIFY(!DeckStore::parse(R"({"version":1,"labelInset":81})").ok());
        DeckSettings lifted = labelled;
        lifted.labelInset = 28;
        QVERIFY(!(labelled == lifted));
        QVERIFY(!DeckStore::samePageContent(labelled, lifted)); // the pictures change, so the page is sent again
        const auto back = DeckStore::parse(DeckStore::serialize(lifted));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QCOMPARE(back.settings.labelInset, 28);
    }
    void theLargeCellPictureIsIndependentOfAnythingConfiguredOnTheLargeCell()
    {
        DeckSettings s;
        s.page = {{13, {}, {}, keysAction({KEY_F6})}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY(r.ok());
        QCOMPARE(r.keys.last().index, D200::LargeCellIndex);
        QVERIFY(!r.keys.last().iconData.isEmpty());
        QVERIFY(!DeckStore::hasVisibleContent(s)); // an action on it is still nothing to draw
    }
    void aKeyThatShowsNothingIsABlankIconWithNoText()
    {
        DeckSettings s;
        s.page = {{3, "Hi", {}}};
        const auto r = DeckStore::toPageKeys(s);
        const auto &blank = r.keys[4];
        QVERIFY(blank.text.isEmpty());
        QVERIFY(blank.iconName.endsWith(".png"));
        QImage img;
        QVERIFY(img.loadFromData(blank.iconData, "PNG"));
        QCOMPARE(img.size(), QSize(196, 196));
        QCOMPARE(img.pixelColor(0, 0), QColor(Qt::black));
        QCOMPARE(img.pixelColor(100, 100), QColor(Qt::black));
        for (int i = 0; i < D200::ButtonCount; ++i) // every blank is the same picture, but each key has its own file
            if (i != 3) {
                if (i != 4)
                    QVERIFY(r.keys[i].iconName != blank.iconName);
                QCOMPARE(r.keys[i].iconData, blank.iconData);
            }
        QVERIFY(D200::buildPageZip(r.keys).error.isEmpty());
    }
    void anEmptiedKeyIsStillSentSoItsOldPictureIsReplaced()
    {
        DeckSettings before, after;
        before.page = {{3, "Old", {}}};
        after.page = {{4, "New", {}}}; // key 3 no longer shows anything
        const auto b = DeckStore::toPageKeys(before);
        const auto a = DeckStore::toPageKeys(after);
        QCOMPARE(b.keys[3].text, QString("Old"));
        QVERIFY(a.keys[3].text.isEmpty());
        QVERIFY(!a.keys[3].iconData.isEmpty());
        QVERIFY(D200::buildPageZip(a.keys).error.isEmpty());
    }
    void hasVisibleContentIgnoresActionsAndTheLargeCell()
    {
        DeckSettings s;
        QVERIFY(!DeckStore::hasVisibleContent(s));
        s.page = {{2, {}, {}, keysAction({KEY_A})}, {13, {}, {}, keysAction({KEY_B})}};
        QVERIFY(!DeckStore::hasVisibleContent(s));
        s.page.append({5, "x", {}});
        QVERIFY(DeckStore::hasVisibleContent(s));
        s.page = {{6, {}, "/i.png"}};
        QVERIFY(DeckStore::hasVisibleContent(s));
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
        // made from the picture's content and the key's number
        QCOMPARE(r.keys[0].iconName, QString(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(16)) + "_0.png");
    }
    // The deck was seen to leave a key black when one key started using a picture file that another key stopped using in the same
    // update (2026-12-08, user watching). So no two keys ever share a file: the name holds the key's number.
    void identicalPicturesOnDifferentKeysGetTheirOwnFiles()
    {
        QTemporaryDir d;
        writeFile(d.filePath("a.png"), fakePng("same"));
        writeFile(d.filePath("b.png"), fakePng("same"));
        writeFile(d.filePath("c.png"), fakePng("other"));
        DeckSettings s;
        s.page = {{0, {}, d.filePath("a.png")}, {1, {}, d.filePath("b.png")}, {2, {}, d.filePath("c.png")}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys[0].iconData, r.keys[1].iconData); // the same picture ...
        QVERIFY(r.keys[0].iconName != r.keys[1].iconName); // ... in two files
        QVERIFY(r.keys[0].iconName != r.keys[2].iconName);
        QVERIFY(D200::buildPageZip(r.keys).error.isEmpty()); // the zip builder accepts the result
    }
    void noTwoKeysOfAPageShareAFileNameEvenWhenAllLookAlike()
    {
        // thirteen empty keys and the large cell: fourteen files, none shared
        const auto r = DeckStore::toPageKeys(DeckSettings());
        QVERIFY(r.ok());
        QSet<QString> names;
        for (const auto &k : r.keys) {
            QVERIFY2(!names.contains(k.iconName), qPrintable(k.iconName));
            names.insert(k.iconName);
        }
        QCOMPARE(names.size(), D200::ButtonCount + 1);
        // the file made for a key is the same every time, and differs from the one made for another key
        QCOMPARE(DeckStore::toPageKeys(DeckSettings()).keys[5].iconName, r.keys[5].iconName);
    }
    void aKeysLitPictureHasItsOwnFileToo()
    {
        QTemporaryDir d;
        QImage img(196, 196, QImage::Format_RGB32);
        img.fill(QColor(30, 60, 160));
        QVERIFY(img.save(d.filePath("a.png")));
        DeckSettings s;
        s.page = {{2, {}, d.filePath("a.png")}, {7, {}, d.filePath("a.png")}};
        const auto keys = DeckStore::toPageKeys(s).keys;
        const auto look2 = DeckStore::pressedLook(keys[2]);
        const auto look7 = DeckStore::pressedLook(keys[7]);
        QCOMPARE(look2.iconData, look7.iconData);
        QVERIFY(look2.iconName != look7.iconName);
        QVERIFY(look2.iconName != keys[2].iconName);
        QVERIFY(look2.iconName != keys[7].iconName);
    }
    // "theme:name" icons come from the desktop's icon theme. Without a graphical application (this test binary has none)
    // there is no theme to ask, so the key simply shows its label: never an error, never a crash.
    void aThemeIconThatCannotBeDrawnLeavesTheLabelAndIsNotAnError()
    {
        DeckSettings s;
        s.page = {{2, "Files", "theme:system-file-manager"}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.keys[2].text, QString("Files"));
        QVERIFY(r.keys[2].iconData.isEmpty());
        QVERIFY(r.keys[2].iconName.isEmpty());
        QVERIFY(D200::buildPageZip(r.keys).error.isEmpty());
        QVERIFY(DeckStore::hasVisibleContent(s));
    }
    // The picture is the cell's background in every mode, so choosing one means a new upload. The caption is drawn
    // only when the cell shows nothing else.
    void theLargeCellPictureIsSentBehindEveryMode()
    {
        DeckSettings a, b;
        a.largeCell = b.largeCell = D200::SmallWindow::Background;
        QVERIFY(DeckStore::samePageContent(a, b));
        b.largeCellText = "Hi";
        QVERIFY(!DeckStore::samePageContent(a, b)); // shown: a new picture has to be sent
        b = a;
        b.largeCellPicture = "theme:x";
        QVERIFY(!DeckStore::samePageContent(a, b));
        a.largeCell = b.largeCell = D200::SmallWindow::Clock;
        a.largeCellPicture = "theme:x";
        QVERIFY(DeckStore::samePageContent(a, b)); // the same picture behind the clock
        b.largeCellPicture.clear();
        QVERIFY(!DeckStore::samePageContent(a, b)); // dropping it goes back to black
        b.largeCellPicture = "theme:x";
        b.largeCell = D200::SmallWindow::DigitalTime;
        QVERIFY(DeckStore::samePageContent(a, b)); // the overlay is not part of the picture
        DeckSettings c = b, d = b;
        c.largeCell = D200::SmallWindow::Background;
        c.largeCellText = "Hi";
        QVERIFY(!DeckStore::samePageContent(c, d)); // the caption is drawn only in this mode
    }
    void withoutAGraphicalApplicationTheLargeCellFallsBackToPlainBlack()
    {
        DeckSettings plain, withText;
        withText.largeCell = D200::SmallWindow::Background;
        withText.largeCellText = "Hello";
        const auto a = DeckStore::toPageKeys(plain);
        const auto b = DeckStore::toPageKeys(withText); // nothing can draw the text here
        QVERIFY(b.ok());
        QCOMPARE(b.keys.last().index, D200::LargeCellIndex);
        QVERIFY(!b.keys.last().iconData.isEmpty());
        QCOMPARE(b.keys.last().iconData, a.keys.last().iconData); // the same plain black picture
    }
    void aThemeIconIsNeverReadAsAFile()
    {
        DeckSettings s;
        s.page = {{0, {}, "theme:no-such-file.png"}};
        QVERIFY(DeckStore::toPageKeys(s).ok()); // not "cannot read icon"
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
    // --- long press and double press: more actions on one key ---------------------------------------------
    void aKeyCanHaveALongAndADoublePressAction()
    {
        const auto r = parseKey(J("{'index':3,'action':") + KeysF5 + J(",'long':") + RunTrue + J(",'double':") + KeysF6 + "}");
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckKeySpec &k = r.settings.page[0];
        QVERIFY(k.action && k.action->type == Action::Keys);
        QVERIFY(k.longPress.action && k.longPress.action->type == Action::Run);
        QVERIFY(!k.longPress.nav);
        QVERIFY(k.doublePress.action && k.doublePress.action->type == Action::Keys);
        QVERIFY(k.doublePress.action->keys != k.action->keys);
    }
    void aGestureMayMoveTheDeckInsteadOfDoingSomething()
    {
        const auto r = parseKey(J("{'index':3,'long':") + GotoMain + J(",'double':{'type':'page','op':'next'}}"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckKeySpec &k = r.settings.page[0];
        QVERIFY(!k.action && !k.nav); // no normal action: a tap does nothing
        QVERIFY(k.longPress.nav && k.longPress.nav->op == NavAction::Goto && k.longPress.nav->page == "main");
        QVERIFY(!k.longPress.action);
        QVERIFY(k.doublePress.nav && k.doublePress.nav->op == NavAction::Next);
    }
    void gesturesAreWrittenOnlyWhenSetAndReadBack()
    {
        DeckSettings s;
        DeckKeySpec plain;
        plain.index = 1;
        plain.action = *Action::fromCommandText("true");
        DeckKeySpec both;
        both.index = 2;
        both.action = *Action::fromCommandText("true");
        both.longPress.action = *Action::fromCommandText("false");
        both.doublePress.nav = NavAction{NavAction::Goto, "main"};
        s.page = {plain, both};
        const QJsonArray page = QJsonDocument::fromJson(DeckStore::serialize(s)).object()["page"].toArray();
        QVERIFY(!page[0].toObject().contains("long"));
        QVERIFY(!page[0].toObject().contains("double"));
        QVERIFY(page[1].toObject().contains("long"));
        QCOMPARE(page[1].toObject()["double"].toObject()["page"].toString(), QString("main"));
        const auto back = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.settings == s);
    }
    void keysDifferByTheirGesturesButShowTheSame()
    {
        DeckSettings a, b;
        DeckKeySpec k;
        k.index = 4;
        k.text = "Go";
        k.action = *Action::fromCommandText("true");
        a.page = {k};
        k.longPress.action = *Action::fromCommandText("false");
        b.page = {k};
        QVERIFY(!(a == b));
        QVERIFY(DeckStore::samePageContent(a, b)); // changing a gesture uploads nothing
    }
    void aGestureThatIsNotAnActionIsRefusedWithAReason()
    {
        const QByteArrayList badOnes{"5", "null", "[]", J("'keys'"), "{}", J("{'type':'nope'}"), J("{'type':'page','op':'goto'}"), J("{'type':'page','op':'sideways'}")};
        for (const QByteArray &bad : badOnes) {
            for (const char *slot : {"long", "double"}) {
                const auto r = parseKey(QByteArray(J("{'index':3,'")) + slot + J("':") + bad + "}");
                QVERIFY2(!r.ok(), bad.constData());
                QVERIFY2(r.error.contains("key 3"), qPrintable(r.error));
            }
        }
        const auto r = parseKey(J("{'index':3,'long':{}}"));
        QVERIFY2(r.error.contains("long press"), qPrintable(r.error)); // it names which one
        QVERIFY2(parseKey(J("{'index':3,'double':{}}")).error.contains("double press"), "double");
    }
    void aGestureCannotBeHeld()
    {
        // a hold keeps keys down until the key comes up, which a long or double press has no way of telling
        for (const char *slot : {"long", "double"}) {
            const auto r = parseKey(QByteArray(J("{'index':3,'")) + slot + J("':{'type':'keys','keys':['f5'],'hold':true}}"));
            QVERIFY2(!r.ok(), slot);
            QVERIFY2(r.error.contains("key 3") && r.error.contains("held"), qPrintable(r.error));
        }
        QVERIFY(!parseKey(J("{'index':3,'long':{'type':'click','button':'left','hold':true}}")).ok());
        QVERIFY(!parseKey(J("{'index':3,'double':{'type':'scroll','direction':'down','hold':true}}")).ok());
    }
    void aKeyWithGesturesCannotHoldItsNormalAction()
    {
        const QByteArray held = J("{'type':'keys','keys':['f5'],'hold':true}");
        QVERIFY(parseKey(J("{'index':3,'action':") + held + "}").ok()); // alone it is fine, as before
        for (const char *slot : {"long", "double"}) {
            const auto r = parseKey(QByteArray(J("{'index':3,'action':")) + held + J(",'") + slot + J("':") + RunTrue + "}");
            QVERIFY2(!r.ok(), slot);
            QVERIFY2(r.error.contains("key 3") && r.error.contains("hold"), qPrintable(r.error));
        }
    }
    void theLargeCellTakesNoGestures()
    {
        QVERIFY(parseKey(J("{'index':13,'action':") + KeysF5 + "}").ok());
        for (const char *slot : {"long", "double"}) {
            const auto r = parseKey(QByteArray(J("{'index':13,'")) + slot + J("':") + RunTrue + "}");
            QVERIFY2(!r.ok(), slot);
            QVERIFY2(r.error.contains("large cell"), qPrintable(r.error));
        }
    }
    // A profile (a ready-made one) may say what picture its folder key has when it is added as a folder: the same kind of string as a key's icon.
    void aProfileMayHaveAnIconForItsFolderKeyAndItIsWrittenOnlyWhenSet()
    {
        const auto r = DeckStore::parseProfile(J("{'version':2,'icon':'theme:kdeck.obs_folder|folder','pages':[{'id':'a'}]}"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.icon, QString("theme:kdeck.obs_folder|folder"));
        const QJsonObject o = QJsonDocument::fromJson(DeckStore::serializeProfile(r.profile)).object();
        QCOMPARE(o["icon"].toString(), QString("theme:kdeck.obs_folder|folder"));
        const auto again = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
        QVERIFY(again.ok() && again.profile == r.profile);
        const auto none = DeckStore::parseProfile(J("{'version':2,'pages':[{'id':'a'}]}"));
        QVERIFY(none.ok() && none.profile.icon.isEmpty());
        QVERIFY(!QJsonDocument::fromJson(DeckStore::serializeProfile(none.profile)).object().contains("icon")); // nothing is written that was not set
        QVERIFY(!(r.profile == none.profile));
        QVERIFY(!DeckStore::parseProfile(J("{'version':2,'icon':5,'pages':[{'id':'a'}]}")).ok());
        const auto empty = DeckStore::parseProfile(J("{'version':2,'icon':'','pages':[{'id':'a'}]}")); // an empty one is none
        QVERIFY(empty.ok() && empty.profile.icon.isEmpty());
    }
    void gesturesAreReadInProfilesToo()
    {
        const auto r = DeckStore::parseProfile(
            J("{'version':2,'pages':[{'id':'a','keys':[{'index':2,'long':{'type':'run','program':'true'}}]}]}"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.pages[0].keys[0].longPress.action);
        const auto bad = DeckStore::parseProfile(J("{'version':2,'pages':[{'id':'a','keys':[{'index':2,'long':5}]}]}"));
        QVERIFY(!bad.ok());
        QVERIFY(bad.error.contains("key 2"));
        const auto again = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
        QVERIFY(again.ok() && again.profile == r.profile);
    }
    // What the gesture dispatcher is configured with: only the keys that have a long or a double press, with all three of their
    // bindings, as a value that is equal exactly when nothing it needs has changed.
    void theGestureLayoutHoldsOnlyKeysWithGesturesAndAllTheirBindings()
    {
        DeckSettings s;
        DeckKeySpec plain, withLong, withDouble;
        plain.index = 0;
        plain.action = *Action::fromCommandText("true");
        withLong.index = 1;
        withLong.action = *Action::fromCommandText("true");
        withLong.longPress.action = *Action::fromCommandText("false");
        withDouble.index = 2;
        withDouble.nav = NavAction{NavAction::Next, {}};
        withDouble.doublePress.nav = NavAction{NavAction::Goto, "main"};
        s.page = {plain, withLong, withDouble};
        const DeckStore::GestureLayout layout = DeckStore::gestureLayoutFrom(s);
        QCOMPARE(layout.keys(), (QList<int>{1, 2}));
        QVERIFY(layout[1].normal.action && layout[1].longPress.action && layout[1].doublePress.isEmpty());
        QVERIFY(layout[2].normal.nav && layout[2].doublePress.nav && layout[2].longPress.isEmpty());
        QVERIFY(layout == DeckStore::gestureLayoutFrom(s));
        // the normal action is part of it: a tap runs it, so a change of it is a change of what the dispatcher must do
        DeckSettings t = s;
        t.page[1].action = *Action::fromCommandText("other");
        QVERIFY(!(layout == DeckStore::gestureLayoutFrom(t)));
        // a change of something it does not need leaves it equal
        DeckSettings u = s;
        u.brightness = 20;
        u.page[0].text = "changed";
        u.page[0].action = *Action::fromCommandText("changed"); // a key without gestures
        QVERIFY(layout == DeckStore::gestureLayoutFrom(u));
        QVERIFY(DeckStore::gestureLayoutFrom(DeckSettings()).isEmpty());
    }

    // --- several looks on one key ------------------------------------------------------------------------------------
    void aKeyCanHaveMoreLooksAndAskToCycleThroughThem()
    {
        const auto r = parseKey(J("{'index':3,'text':'Mic on','icon':'/a.png','looks':[{'text':'Mic off','icon':'/b.png'},{'text':'Muted'}],'cycle':true}"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckKeySpec &k = r.settings.page[0];
        QCOMPARE(k.looks.size(), 2);
        QCOMPARE(k.looks[0].text, QString("Mic off"));
        QCOMPARE(k.looks[0].iconPath, QString("/b.png"));
        QCOMPARE(k.looks[1].text, QString("Muted"));
        QVERIFY(k.looks[1].iconPath.isEmpty());
        QVERIFY(k.cycle);
        QCOMPARE(k.lookCount(), 3); // its own look and the two
    }
    void looksAreWrittenOnlyWhenSetAndReadBack()
    {
        DeckSettings s;
        DeckKeySpec plain, many;
        plain.index = 1;
        plain.text = "x";
        many.index = 2;
        many.text = "a";
        many.looks = {{"b", "/b.png"}, {"c", {}}};
        many.cycle = true;
        s.page = {plain, many};
        const QJsonArray page = QJsonDocument::fromJson(DeckStore::serialize(s)).object()["page"].toArray();
        QVERIFY(!page[0].toObject().contains("looks"));
        QVERIFY(!page[0].toObject().contains("cycle"));
        QCOMPARE(page[1].toObject()["looks"].toArray().size(), 2);
        QCOMPARE(page[1].toObject()["cycle"].toBool(), true);
        const auto back = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.settings == s);
        // a look that is empty is kept as an empty look, written as {} and not as empty strings
        s.page[1].looks = {{{}, {}}};
        s.page[1].cycle = false;
        QVERIFY(DeckStore::parse(DeckStore::serialize(s)).settings == s);
        const QJsonObject empty = QJsonDocument::fromJson(DeckStore::serialize(s)).object()["page"].toArray()[1].toObject()["looks"].toArray()[0].toObject();
        QVERIFY(empty.isEmpty());
    }
    void looksCountInEqualityButNotInWhatAPageShows()
    {
        DeckSettings a, b;
        DeckKeySpec k;
        k.index = 4;
        k.text = "Go";
        a.page = {k};
        k.looks = {{"Other", {}}};
        b.page = {k};
        QVERIFY(!(a == b));
        QVERIFY(DeckStore::samePageContent(a, b)); // only the key's current look is drawn
        DeckSettings c = b;
        c.page[0].cycle = true; // the same looks, but pressing now moves on
        QVERIFY(!(b == c));
    }
    // --- badges: a mark over the key's picture that says what a look means ----------------------------------------------------------
    void aLookCanCarryABadgeThatMayFlash()
    {
        const auto r = parseKey(J("{'index':3,'text':'Rec','looks':[{'badge':'rec','blink':true},{'text':'Live','badge':'live'},{'text':'x'}]}"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckKeySpec &k = r.settings.page[0];
        QCOMPARE(k.looks[0].badge, QString("rec"));
        QVERIFY(k.looks[0].blink);
        QVERIFY(k.looks[0].text.isEmpty() && k.looks[0].iconPath.isEmpty()); // a badge and nothing else: the key's own face with the badge
        QCOMPARE(k.looks[1].badge, QString("live"));
        QVERIFY(!k.looks[1].blink); // steady unless it says so
        QVERIFY(k.looks[2].badge.isEmpty() && !k.looks[2].blink);
        QVERIFY(k.badge.isEmpty() && !k.blink); // the key's own face has none
    }
    void badgesAreWrittenOnlyWhenSetAndReadBack()
    {
        DeckSettings s;
        DeckKeySpec k;
        k.index = 2;
        k.text = "Rec";
        KeyFace plain{"Off", {}}, steady{{}, {}}, flashing{{}, {}};
        steady.badge = "on";
        flashing.badge = "rec";
        flashing.blink = true;
        k.looks = {plain, steady, flashing};
        s.page = {k};
        const QJsonArray looks = QJsonDocument::fromJson(DeckStore::serialize(s)).object()["page"].toArray()[0].toObject()["looks"].toArray();
        QVERIFY(!looks[0].toObject().contains("badge") && !looks[0].toObject().contains("blink")); // nothing is written that was not set
        QCOMPARE(looks[1].toObject()["badge"].toString(), QString("on"));
        QVERIFY(!looks[1].toObject().contains("blink"));
        QCOMPARE(looks[2].toObject()["badge"].toString(), QString("rec"));
        QCOMPARE(looks[2].toObject()["blink"].toBool(), true);
        const auto back = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.settings == s);
    }
    void badBadgesAreRefusedWithAReason()
    {
        for (const char *bad : {"{'badge':'green'}", "{'badge':'REC'}", "{'badge':5}", "{'badge':''}", "{'badge':'rec','blink':'yes'}", "{'blink':true}",
                                "{'text':'x','blink':true}", "{'badge':'rec','blink':1}"}) {
            const auto r = parseKey(J("{'index':3,'text':'a','looks':[") + J(bad) + "]}");
            QVERIFY2(!r.ok(), bad);
            QVERIFY2(r.error.contains("key 3") && (r.error.contains("badge") || r.error.contains("blink")), qPrintable(QString(bad) + ": " + r.error));
        }
        QVERIFY(parseKey(J("{'index':3,'text':'a','looks':[{'badge':'rec','blink':false}]}")).ok()); // a flag that is off is fine
        const auto named = parseKey(J("{'index':3,'text':'a','looks':[{'badge':'green'}]}"));
        for (const QString &known : DeckStore::badgeNames())
            QVERIFY2(named.error.contains(known), qPrintable(known + " is not named in: " + named.error)); // the reason says which there are
    }
    void aLookWithOnlyABadgeShowsTheKeysOwnFaceAndTheBadge()
    {
        DeckKeySpec k;
        k.index = 2;
        k.text = "Rec";
        k.iconPath = "theme:media-record";
        KeyFace onlyBadge{{}, {}}, withFace{"Live", "/live.png"}, empty{{}, {}};
        onlyBadge.badge = "rec";
        onlyBadge.blink = true;
        withFace.badge = "live";
        k.looks = {onlyBadge, withFace, empty};
        const DeckKeySpec own = k.shownAs(0);
        QVERIFY(own.badge.isEmpty() && !own.blink);
        QCOMPARE(own.text, QString("Rec"));
        const DeckKeySpec one = k.shownAs(1); // a badge and nothing else: the key itself, marked
        QCOMPARE(one.text, QString("Rec"));
        QCOMPARE(one.iconPath, QString("theme:media-record"));
        QCOMPARE(one.badge, QString("rec"));
        QVERIFY(one.blink);
        const DeckKeySpec two = k.shownAs(2); // a look with a face of its own keeps it, and the badge goes on it
        QCOMPARE(two.text, QString("Live"));
        QCOMPARE(two.iconPath, QString("/live.png"));
        QCOMPARE(two.badge, QString("live"));
        QVERIFY(!two.blink);
        const DeckKeySpec three = k.shownAs(3); // an empty look with no badge is what it always was: a blank key
        QVERIFY(three.text.isEmpty() && three.iconPath.isEmpty() && three.badge.isEmpty());
        QCOMPARE(k.shownAs(9).text, QString("Rec")); // a look that does not exist is the first
        QVERIFY(k.shownAs(9).badge.isEmpty());
        QVERIFY(one.looks.isEmpty() && !one.cycle); // and what is shown is a plain key
    }
    void aBadgeAndWhetherItIsLitAreWhatAKeyShowsButTheFlashFlagIsNot()
    {
        DeckSettings a, b;
        DeckKeySpec k;
        k.index = 4;
        k.text = "Go";
        a.page = {k};
        k.badge = "rec";
        b.page = {k};
        QVERIFY(!DeckStore::samePageContent(a, b)); // a badge is a change of the picture
        QVERIFY(!(a == b));
        DeckSettings unlit = b;
        unlit.page[0].badgeLit = false; // the dark half of a flash is the key without it
        QVERIFY(DeckStore::samePageContent(a, unlit));
        QVERIFY(!(b == unlit));
        DeckSettings flashes = b;
        flashes.page[0].blink = true; // only says whether it will flash: nothing to draw yet
        QVERIFY(DeckStore::samePageContent(b, flashes));
        QVERIFY(!(b == flashes));
        DeckSettings other = b;
        other.page[0].badge = "live";
        QVERIFY(!DeckStore::samePageContent(b, other));
    }

    void badLooksAreRefusedWithAReason()
    {
        for (const char *bad : {"5", "'x'", "[5]", "[{'text':5}]", "[{'icon':[]}]", "{}", "null"}) {
            const auto r = parseKey(J("{'index':3,'looks':") + J(bad) + "}");
            QVERIFY2(!r.ok(), bad);
            QVERIFY2(r.error.contains("key 3") && r.error.contains("look"), qPrintable(r.error));
        }
        // at most eight looks in all: the key's own and seven more
        QByteArray many = "[";
        for (int i = 0; i < 8; ++i)
            many += J(i ? ",{'text':'x'}" : "{'text':'x'}");
        many += "]";
        const auto r = parseKey(J("{'index':3,'looks':") + many + "}");
        QVERIFY(!r.ok());
        QVERIFY2(r.error.contains("seven") || r.error.contains("7"), qPrintable(r.error));
        QByteArray seven = "[";
        for (int i = 0; i < 7; ++i)
            seven += J(i ? ",{'text':'x'}" : "{'text':'x'}");
        seven += "]";
        QVERIFY(parseKey(J("{'index':3,'looks':") + seven + "}").ok());
    }
    void cycleNeedsAnotherLookAndIsABoolean()
    {
        QVERIFY(!parseKey(J("{'index':3,'text':'x','cycle':true}")).ok()); // nothing to cycle to
        QVERIFY(parseKey(J("{'index':3,'text':'x','cycle':false}")).ok());
        QVERIFY(!parseKey(J("{'index':3,'looks':[{'text':'y'}],'cycle':'yes'}")).ok());
        const auto r = parseKey(J("{'index':3,'cycle':true}"));
        QVERIFY2(!r.ok() && r.error.contains("cycle") && r.error.contains("key 3"), qPrintable(r.error));
    }
    // A key that controls OBS shows OBS's state (look 1 while it is on), so pressing it must not also move the look: the two would
    // fight, and the key would drift away from what OBS is doing.
    void aKeyThatMutesTheSystemCannotAlsoCycle()
    {
        for (const char *op : {"micmute", "speakermute"}) {
            const auto r = parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'audio','op':'") + op + J("'}}"));
            QVERIFY2(!r.ok() && r.error.contains("key 3") && r.error.contains("cycle") && r.error.contains("state"), qPrintable(op + QString(": ") + r.error));
            // without the cycling it is a key like another, with looks
            QVERIFY(parseKey(J("{'index':3,'text':'x','looks':[{'badge':'muted'}],'action':{'type':'audio','op':'") + op + J("'}}")).ok());
        }
    }
    void aKeyThatControlsObsCannotAlsoCycle()
    {
        for (const char *op : {"record", "stream", "virtualcam", "studiomode"}) {
            const QByteArray key = J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'obs','op':'") + op + J("'}}");
            const auto r = parseKey(key);
            QVERIFY2(!r.ok(), op);
            QVERIFY2(r.error.contains("key 3") && r.error.contains("OBS") && r.error.contains("cycle"), qPrintable(r.error));
        }
        QVERIFY(!parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'obs','op':'scene','name':'Game'}}")).ok());
        QVERIFY(!parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'obs','op':'mute','name':'Mic'}}")).ok());
        // the same key that does not cycle is fine, and so is a cycling key whose action is something else
        QVERIFY(parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'action':{'type':'obs','op':'record'}}")).ok());
        QVERIFY(parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'keys','keys':['f1']}}")).ok());
        // OBS on the long press shows nothing on the key, so the key may cycle
        QVERIFY(parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'long':{'type':'obs','op':'record'}}")).ok());
        QVERIFY(parseKey(J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'double':{'type':'obs','op':'record'}}")).ok());
    }
    // A momentary OBS action (save the replay, the Studio Mode transition, a screenshot) has no state to show, so its key is not followed and
    // may cycle through its looks like any other key; the others show state and may not.
    void onlyTheObsActionsThatShowStateRefuseToCycle()
    {
        for (const char *op : {"savereplay", "transition", "screenshot"}) {
            const QByteArray key = J("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'obs','op':'") + op + J("'}}");
            QVERIFY2(parseKey(key).ok(), op);
        }
        for (const char *json : {"{'op':'replaybuffer'}", "{'op':'scenetransition','name':'Fade'}", "{'op':'previewscene','name':'Game'}",
                                 "{'op':'scenecollection','name':'Main'}", "{'op':'profile','name':'Main'}", "{'op':'source','name':'Cam','scene':'Game'}"}) {
            const QByteArray key = J(QByteArray("{'index':3,'text':'x','looks':[{'text':'y'}],'cycle':true,'action':{'type':'obs',") + QByteArray(json).mid(1) + QByteArray("}"));
            const auto r = parseKey(key);
            QVERIFY2(!r.ok(), json);
            QVERIFY2(r.error.contains("OBS") && r.error.contains("cycle"), qPrintable(r.error));
        }
    }
    void anObsActionRoundTripsThroughTheFile()
    {
        DeckSettings s;
        DeckKeySpec k;
        k.index = 2;
        k.text = "Game";
        k.action = Action::fromObs(Action::ObsScene, "Game");
        k.looks = {{"Game live", {}}};
        k.longPress.action = Action::fromObs(Action::ObsRecord, {});
        s.page = {k};
        const auto r = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.settings.page[0].action == k.action);
        QVERIFY(r.settings.page[0].longPress.action == k.longPress.action);
        QCOMPARE(r.settings.page[0].action->target, QString("Game"));
    }
    void theLargeCellTakesNoLooks()
    {
        const auto r = parseKey(J("{'index':13,'looks':[{'text':'y'}]}"));
        QVERIFY(!r.ok());
        QVERIFY2(r.error.contains("large cell"), qPrintable(r.error));
    }
    void looksAreReadInProfilesToo()
    {
        const auto r = DeckStore::parseProfile(DeckStore::serializeProfile([] {
            DeckProfile p;
            DeckPage page;
            page.id = "a";
            DeckKeySpec k;
            k.index = 2;
            k.text = "one";
            k.looks = {{"two", {}}};
            k.cycle = true;
            page.keys = {k};
            p.pages = {page};
            p.start = "a";
            return p;
        }()));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.pages[0].keys[0].cycle);
        QCOMPARE(r.profile.pages[0].keys[0].looks.size(), 1);
    }
    void aKeyShowsTheLookItIsGivenAndKeepsItsActions()
    {
        DeckKeySpec k;
        k.index = 5;
        k.text = "Mic on";
        k.iconPath = "/on.png";
        k.looks = {{"Mic off", "/off.png"}, {"Muted", {}}};
        k.action = *Action::fromCommandText("true");
        k.longPress.action = *Action::fromCommandText("false");
        QCOMPARE(k.lookCount(), 3);
        const DeckKeySpec l0 = k.shownAs(0);
        QCOMPARE(l0.text, QString("Mic on"));
        const DeckKeySpec l1 = k.shownAs(1);
        QCOMPARE(l1.text, QString("Mic off"));
        QCOMPARE(l1.iconPath, QString("/off.png"));
        QCOMPARE(k.shownAs(2).text, QString("Muted"));
        QVERIFY(k.shownAs(2).iconPath.isEmpty()); // a look is the whole face: nothing is borrowed from look 1
        QVERIFY(l1.action == k.action && l1.longPress == k.longPress); // what the key does does not change
        QCOMPARE(k.shownAs(9).text, QString("Mic on")); // a look that is not there is look 1
        QCOMPARE(k.shownAs(-1).text, QString("Mic on"));
        QVERIFY(l1.looks.isEmpty() && !l1.cycle); // and the result is a plain key
    }

    // --- the picture of a held key -------------------------------------------------------------------
    void aKeyWithAPictureHasAHighlightedLookOfTheSameSize()
    {
        QTemporaryDir d;
        QImage img(196, 196, QImage::Format_RGB32);
        img.fill(QColor(30, 60, 160));
        QVERIFY(img.save(d.filePath("a.png")));
        DeckSettings s;
        s.page = {{2, {}, d.filePath("a.png")}};
        const auto keys = DeckStore::toPageKeys(s).keys;
        const D200::PageKey base = keys[2];
        const D200::PageKey look = DeckStore::pressedLook(base);
        QCOMPARE(look.index, 2);
        QVERIFY(!look.iconData.isEmpty());
        QVERIFY(look.iconData != base.iconData);
        QVERIFY(look.iconName.endsWith(".png"));
        QVERIFY(look.iconName != base.iconName);
        QImage out;
        QVERIFY(out.loadFromData(look.iconData, "PNG"));
        QCOMPARE(out.size(), QSize(196, 196));
        QCOMPARE(DeckStore::pressedLook(base).iconName, look.iconName); // the same key always gets the same picture name
    }
    void theLargeCellAnEmptyKeyAndNonsenseDoNotLightUp()
    {
        DeckSettings s;
        s.page = {{1, "Mute", {}}};
        const auto keys = DeckStore::toPageKeys(s).keys;
        QVERIFY(DeckStore::pressedLook(keys[13]).iconData.isEmpty()); // the large cell
        QVERIFY(DeckStore::pressedLook(keys[5]).iconData.isEmpty());  // nothing on it
        D200::PageKey bad = keys[1];
        bad.iconData = "not a picture"; // not a picture at all (a key with no picture is another matter, below)
        QVERIFY(DeckStore::pressedLook(bad).iconData.isEmpty());
        bad = keys[1];
        bad.index = -1;
        QVERIFY(DeckStore::pressedLook(bad).iconData.isEmpty());
        bad.index = 14;
        QVERIFY(DeckStore::pressedLook(bad).iconData.isEmpty());
    }
    void aKeyWithOnlyWordsAndNoPictureIsLitOverPlainBlack()
    {
        D200::PageKey k;
        k.index = 6;
        k.text = "Mute"; // what a key is while titles are off, or without a graphical application: no picture under the words
        const D200::PageKey look = DeckStore::pressedLook(k);
        QVERIFY(!look.iconData.isEmpty());
        QCOMPARE(look.text, QString("Mute"));
        QImage out;
        QVERIFY(out.loadFromData(look.iconData, "PNG"));
        QCOMPARE(out.size(), QSize(196, 196));
        D200::PageKey nothing;
        nothing.index = 6; // no words and no picture: nothing to light
        QVERIFY(DeckStore::pressedLook(nothing).iconData.isEmpty());
    }
    void aLitKeyKeepsTheWordsTheDeckDrawsOverItsPicture()
    {
        QTemporaryDir d;
        QImage img(196, 196, QImage::Format_RGB32);
        img.fill(QColor(160, 60, 30));
        QVERIFY(img.save(d.filePath("a.png")));
        DeckSettings s;
        s.labelStyle.showTitle = false; // the words are not painted into the picture, the deck draws them
        s.page = {{4, "Mute", d.filePath("a.png")}};
        const D200::PageKey base = DeckStore::toPageKeys(s).keys[4];
        QCOMPARE(base.text, QString("Mute"));
        const D200::PageKey look = DeckStore::pressedLook(base);
        QVERIFY(!look.iconData.isEmpty());
        QCOMPARE(look.text, QString("Mute")); // the title must not vanish while the key is held
    }
};

QTEST_APPLESS_MAIN(TstDeckStore)
#include "tst_deckstore.moc"
