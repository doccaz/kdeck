// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckstore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
#include <linux/input-event-codes.h>

namespace {

Action keysAction(int code)
{
    Action a;
    a.type = Action::Keys;
    a.keys = {code};
    return a;
}

NavAction nav(NavAction::Op op, const QString &page = {})
{
    NavAction n;
    n.op = op;
    n.page = page;
    return n;
}

DeckKeySpec navKey(int index, NavAction n, const QString &text = {})
{
    DeckKeySpec k;
    k.index = index;
    k.text = text;
    k.nav = n;
    return k;
}

DeckProfile twoPages()
{
    DeckProfile p;
    p.brightness = 40;
    p.labelStyle.size = 14;
    DeckPage a;
    a.id = "main";
    a.name = "Main";
    a.keys = {{0, "Mute", {}, keysAction(KEY_M)}, navKey(1, nav(NavAction::Folder, "docs"), "Docs"), navKey(2, nav(NavAction::Next))};
    DeckPage b;
    b.id = "docs";
    b.name = "Docs";
    b.keys = {navKey(0, nav(NavAction::Back)), {1, "Wiki", "/i.png"}, navKey(13, nav(NavAction::Goto, "main"))};
    p.pages = {a, b};
    p.start = "docs";
    return p;
}

// A version 2 file with the given pages array and nothing else.
// JSON written with single quotes (moc cannot always read raw strings that hold quotes and brackets).
QByteArray J(const QByteArray &s)
{
    QByteArray out = s;
    out.replace('\'', '"');
    return out;
}

QByteArray v2(const QByteArray &pages, const QByteArray &extra = {})
{
    return "{\"version\":2," + extra + "\"pages\":" + pages + "}";
}

// The page of the matching rule, or "-" when nothing matches (so a miss is a failed comparison, not a null dereference).
QString matched(const QList<AppRule> &rules, const QString &desktopFile, const QString &windowClass, const QString &caption)
{
    const AppRule *r = DeckStore::matchAppRule(rules, desktopFile, windowClass, caption);
    return r ? r->page : QStringLiteral("-");
}

} // namespace

class TstDeckProfile : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // --- version 1 files keep working as a single page ------------------------------------------
    void aVersion1FileIsOnePage()
    {
        const auto r = DeckStore::parseProfile(
            R"({"version":1,"brightness":30,"labelStyle":{"size":12},"page":[{"index":2,"text":"x"},{"index":13,"action":{"type":"keys","keys":["f5"]}}]})");
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.brightness, 30);
        QCOMPARE(r.profile.labelStyle.size, 12);
        QCOMPARE(r.profile.pages.size(), 1);
        QCOMPARE(r.profile.pages[0].id, QString("main"));
        QCOMPARE(r.profile.start, QString("main"));
        QCOMPARE(r.profile.pages[0].keys.size(), 2);
        QCOMPARE(r.profile.pages[0].keys[0].text, QString("x"));
        QVERIFY(r.profile.pages[0].keys[1].action.has_value());
    }
    void aVersion1FileWithoutAPageStillHasOneEmptyPage()
    {
        const auto r = DeckStore::parseProfile(R"({"version":1})");
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.pages.size(), 1);
        QVERIFY(r.profile.pages[0].keys.isEmpty());
        QCOMPARE(r.profile.start, QString("main"));
    }
    void aBrokenVersion1FileIsStillAnError()
    {
        QVERIFY(!DeckStore::parseProfile(R"({"version":1,"brightness":500})").ok());
        QVERIFY(!DeckStore::parseProfile(R"({"version":1,"page":[{"index":99}]})").ok());
    }
    void unknownVersionsAndNonObjectsAreErrors()
    {
        QVERIFY(!DeckStore::parseProfile(R"({"version":3,"pages":[{"id":"a"}]})").ok());
        QVERIFY(!DeckStore::parseProfile(R"({"pages":[{"id":"a"}]})").ok());
        QVERIFY(!DeckStore::parseProfile("[1]").ok());
        QVERIFY(!DeckStore::parseProfile("not json").ok());
        QVERIFY(!DeckStore::parseProfile("").ok());
    }

    // --- round trip ------------------------------------------------------------------------
    void serializeWritesVersion2AndParseReadsItBack()
    {
        const DeckProfile p = twoPages();
        const QByteArray json = DeckStore::serializeProfile(p);
        const QJsonObject o = QJsonDocument::fromJson(json).object();
        QCOMPARE(o["version"].toInt(), 2);
        QVERIFY(o["pages"].isArray());
        QVERIFY(!o.contains("page"));
        const auto r = DeckStore::parseProfile(json);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == p);
        QCOMPARE(r.profile.start, QString("docs"));
        QCOMPARE(r.profile.pages[1].keys[2].nav->op, NavAction::Goto);
        QCOMPARE(r.profile.pages[1].keys[2].nav->page, QString("main"));
    }
    void aVersion1FileIsRewrittenAsVersion2()
    {
        const auto r = DeckStore::parseProfile(R"({"version":1,"page":[{"index":0,"text":"a"}]})");
        const auto again = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
        QVERIFY2(again.ok(), qPrintable(again.error));
        QVERIFY(again.profile == r.profile);
    }
    void everyNavigationOperationRoundTrips()
    {
        DeckProfile p;
        DeckPage a;
        a.id = "a";
        a.keys = {navKey(0, nav(NavAction::Next)), navKey(1, nav(NavAction::Prev)), navKey(2, nav(NavAction::Back)),
                  navKey(3, nav(NavAction::Goto, "a")), navKey(4, nav(NavAction::Folder, "a"))};
        p.pages = {a};
        p.start = "a";
        const auto r = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == p);
    }
    void actionsAndNavigationAreDistinctInTheFile()
    {
        const QJsonObject o = QJsonDocument::fromJson(DeckStore::serializeProfile(twoPages())).object();
        const QJsonArray keys = o["pages"].toArray()[0].toObject()["keys"].toArray();
        QCOMPARE(keys[0].toObject()["action"].toObject()["type"].toString(), QString("keys"));
        QCOMPARE(keys[1].toObject()["action"].toObject()["type"].toString(), QString("page"));
        QCOMPARE(keys[1].toObject()["action"].toObject()["op"].toString(), QString("folder"));
        QCOMPARE(keys[1].toObject()["action"].toObject()["page"].toString(), QString("docs"));
        QVERIFY(!keys[2].toObject()["action"].toObject().contains("page")); // next has no target
    }

    // --- start page ------------------------------------------------------------------------
    void theStartPageDefaultsToTheFirst()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"x"},{"id":"y"}])"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.start, QString("x"));
    }
    void anExplicitStartPageIsHonoured()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"x"},{"id":"y"}])", R"("start":"y",)"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.start, QString("y"));
    }
    void aStartPageThatDoesNotExistIsAnError()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"x"}])", R"("start":"nope",)"));
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("nope"));
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"x"}])", R"("start":5,)")).ok());
    }

    // --- pages -----------------------------------------------------------------------------
    void aProfileNeedsAtLeastOnePage()
    {
        QVERIFY(!DeckStore::parseProfile(v2("[]")).ok());
        QVERIFY(!DeckStore::parseProfile(R"({"version":2})").ok());
        QVERIFY(!DeckStore::parseProfile(R"({"version":2,"pages":{}})").ok());
    }
    void pageIdsMustBeNonEmptyUniqueStrings()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"name":"x"}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":""}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":7}])")).ok());
        const auto dup = DeckStore::parseProfile(v2(R"([{"id":"a"},{"id":"a"}])"));
        QVERIFY(!dup.ok());
        QVERIFY(dup.error.contains("a"));
        QVERIFY(!DeckStore::parseProfile(v2(R"(["a"])")).ok());
    }
    void aPageNameIsOptionalButMustBeAString()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.pages[0].name.isEmpty());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","name":3}])")).ok());
    }
    void pageKeysMustBeAnArrayOfValidKeys()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":{}}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":14}]}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":1},{"index":1}]}])")).ok());
        QVERIFY(DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":13,"text":"x"}]}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":13,"icon":"/x.png"}]}])")).ok());
    }
    void theSameKeyIndexMayAppearOnDifferentPages()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":1,"text":"A"}]},{"id":"b","keys":[{"index":1,"text":"B"}]}])"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.pages[0].keys[0].text, QString("A"));
        QCOMPARE(r.profile.pages[1].keys[0].text, QString("B"));
    }
    void brightnessAndStyleAreValidatedInVersion2Too()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("brightness":101,)")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("labelStyle":{"size":0},)")).ok());
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("brightness":5,"labelStyle":{"size":9},)"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.brightness, 5);
        QCOMPARE(r.profile.labelStyle.size, 9);
    }

    // --- navigation actions ----------------------------------------------------------------
    void navigationOperationsParse()
    {
        const auto r = DeckStore::parseProfile(
            v2(R"([{"id":"a","keys":[
                {"index":0,"action":{"type":"page","op":"next"}},
                {"index":1,"action":{"type":"page","op":"prev"}},
                {"index":2,"action":{"type":"page","op":"back"}},
                {"index":3,"action":{"type":"page","op":"goto","page":"a"}},
                {"index":4,"text":"f","action":{"type":"page","op":"folder","page":"a"}}]}])"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        const auto &k = r.profile.pages[0].keys;
        QCOMPARE(k[0].nav->op, NavAction::Next);
        QCOMPARE(k[1].nav->op, NavAction::Prev);
        QCOMPARE(k[2].nav->op, NavAction::Back);
        QCOMPARE(k[3].nav->op, NavAction::Goto);
        QCOMPARE(k[4].nav->op, NavAction::Folder);
        QCOMPARE(k[4].nav->page, QString("a"));
        for (const auto &key : k)
            QVERIFY(!key.action.has_value()); // navigation is not a desktop action
    }
    void gotoAndFolderNeedAnExistingPage()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"goto"}}]}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"folder","page":""}}]}])")).ok());
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"folder","page":"gone"}}]}])"));
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("gone"));
    }
    void aTargetMayBeAPageDefinedLater()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"goto","page":"b"}}]},{"id":"b"}])"));
        QVERIFY2(r.ok(), qPrintable(r.error));
    }
    void nextPrevAndBackTakeNoTarget()
    {
        const QByteArray tmpl = v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"OP","page":"a"}}]}])");
        for (const char *op : {"next", "prev", "back"}) {
            QByteArray json = tmpl;
            json.replace("OP", op);
            QVERIFY2(!DeckStore::parseProfile(json).ok(), op);
        }
    }
    void anUnknownOperationOrAMalformedActionIsAnError()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"teleport"}}]}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page"}}]}])")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":0,"action":{"type":"page","op":5}}]}])")).ok());
    }
    void theLargeCellCanNavigateAndCarryALabelButNoIcon()
    {
        const auto ok = DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":13,"text":"Next >","action":{"type":"page","op":"next"}}]}])"));
        QVERIFY2(ok.ok(), qPrintable(ok.error));
        QCOMPARE(ok.profile.pages[0].keys[0].text, QString("Next >"));
        QVERIFY(ok.profile.pages[0].keys[0].nav);
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a","keys":[{"index":13,"icon":"/x.png"}]}])")).ok());
    }
    void aSingleVersion1PageMayUseNavigationOnlyIfItsTargetsExist()
    {
        QVERIFY(DeckStore::parseProfile(R"({"version":1,"page":[{"index":0,"action":{"type":"page","op":"next"}}]})").ok());
        QVERIFY(!DeckStore::parseProfile(R"({"version":1,"page":[{"index":0,"action":{"type":"page","op":"goto","page":"x"}}]})").ok());
        QVERIFY(DeckStore::parseProfile(R"({"version":1,"page":[{"index":0,"action":{"type":"page","op":"goto","page":"main"}}]})").ok());
    }

    // --- name and description (for presets) ---------------------------------------------------------
    void aProfileMayHaveANameAndADescription()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("name":"Everyday","description":"Browser and KDE shortcuts",)"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.name, QString("Everyday"));
        QCOMPARE(r.profile.description, QString("Browser and KDE shortcuts"));
        const auto none = DeckStore::parseProfile(v2(R"([{"id":"a"}])"));
        QVERIFY(none.profile.name.isEmpty());
        QVERIFY(none.profile.description.isEmpty());
        QVERIFY(DeckStore::parseProfile(R"({"version":1})").profile.name.isEmpty());
    }
    void nameAndDescriptionMustBeStrings()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("name":5,)")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("description":[],)")).ok());
    }
    void nameAndDescriptionRoundTripAndAreOnlyWrittenWhenSet()
    {
        DeckProfile p = twoPages();
        p.name = "Mine";
        p.description = "For me";
        const auto r = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == p);
        const QJsonObject plain = QJsonDocument::fromJson(DeckStore::serializeProfile(twoPages())).object();
        QVERIFY(!plain.contains("name"));
        QVERIFY(!plain.contains("description"));
        DeckProfile q = p;
        q.name = "Other";
        QVERIFY(!(p == q));
        q = p;
        q.description = "Else";
        QVERIFY(!(p == q));
    }

    // --- what the large cell shows -------------------------------------------------------------------
    void theLargeCellShowsTheTimeUnlessToldOtherwise()
    {
        QCOMPARE(int(DeckProfile().largeCell), int(D200::SmallWindow::Clock));
        QCOMPARE(int(DeckStore::defaultProfile().largeCell), int(D200::SmallWindow::Clock));
        QCOMPARE(int(DeckStore::parseProfile(v2(R"([{"id":"a"}])")).profile.largeCell), int(D200::SmallWindow::Clock));
        QCOMPARE(int(DeckStore::parseProfile(R"({"version":1})").profile.largeCell), int(D200::SmallWindow::Clock));
    }
    void aVersion1FileWithALargeCellModeKeepsItWhenLoadedAsAProfile()
    {
        const auto r = DeckStore::parseProfile(R"({"version":1,"largeCell":"stats"})");
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(int(r.profile.largeCell), int(D200::SmallWindow::Stats));
    }
    void theLargeCellModeIsReadByName()
    {
        const QList<std::pair<const char *, D200::SmallWindow::Mode>> modes = {
            {"background", D200::SmallWindow::Background},
            {"clock", D200::SmallWindow::Clock},
            {"digital", D200::SmallWindow::DigitalTime},
            {"digital-weekday", D200::SmallWindow::DigitalTimeWeekday},
            {"digital-date", D200::SmallWindow::DigitalTimeDate},
            {"digital-datetime", D200::SmallWindow::DigitalDateTimeWeekday},
            {"stats", D200::SmallWindow::Stats}};
        for (const auto &m : modes) {
            const QByteArray extra = QByteArray("\"largeCell\":\"") + m.first + "\",";
            const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])", extra));
            QVERIFY2(r.ok(), m.first);
            QCOMPARE(int(r.profile.largeCell), int(m.second));
        }
    }
    void aBadLargeCellModeIsAnErrorNamingIt()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("largeCell":"disco",)"));
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("largeCell"));
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("largeCell":2,)")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("largeCell":"",)")).ok());
    }
    void theLargeCellModeRoundTripsAndCountsForEquality()
    {
        for (auto mode : {D200::SmallWindow::Background, D200::SmallWindow::Clock, D200::SmallWindow::Stats, D200::SmallWindow::DigitalTime,
                          D200::SmallWindow::DigitalTimeDate}) {
            DeckProfile p = twoPages();
            p.largeCell = mode;
            const auto r = DeckStore::parseProfile(DeckStore::serializeProfile(p));
            QVERIFY2(r.ok(), qPrintable(r.error));
            QCOMPARE(int(r.profile.largeCell), int(mode));
            QVERIFY(r.profile == p);
        }
        DeckProfile a = twoPages(), b = a;
        b.largeCell = D200::SmallWindow::Stats;
        QVERIFY(!(a == b));
        QVERIFY(QJsonDocument::fromJson(DeckStore::serializeProfile(a)).object().contains("largeCell"));
    }
    void theViewOfAPageCarriesTheLargeCellMode()
    {
        DeckProfile p = twoPages();
        p.largeCell = D200::SmallWindow::Stats;
        QCOMPARE(int(p.settingsFor("main").largeCell), int(D200::SmallWindow::Stats));
        QCOMPARE(int(p.settingsFor("nope").largeCell), int(D200::SmallWindow::Stats));
        DeckSettings a, b;
        b.largeCell = D200::SmallWindow::Stats;
        QVERIFY(!(a == b));
    }

    // --- a picture and a caption for the large cell ---------------------------------------------------------
    void theLargeCellHasNoPictureOrTextUnlessSet()
    {
        QVERIFY(DeckProfile().largeCellPicture.isEmpty());
        QVERIFY(DeckProfile().largeCellText.isEmpty());
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])"));
        QVERIFY(r.profile.largeCellPicture.isEmpty() && r.profile.largeCellText.isEmpty());
        QVERIFY(DeckStore::parseProfile(R"({"version":1})").profile.largeCellText.isEmpty());
        const QJsonObject o = QJsonDocument::fromJson(DeckStore::serializeProfile(twoPages())).object();
        QVERIFY(!o.contains("largeCellPicture")); // only written when there is something to say
        QVERIFY(!o.contains("largeCellText"));
        QCOMPARE(r.profile.largeCellLabelSize, 32); // missing means the readable default, not the key size
        QCOMPARE(o["largeCellLabelSize"].toInt(), 32);
        QCOMPARE(r.profile.labelInset, 16);
        QCOMPARE(o["labelInset"].toInt(), 16);
    }
    void aPictureAndATextAreReadWrittenAndCompared()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("largeCell":"background","largeCellPicture":"theme:firefox","largeCellText":"Browse",)"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.largeCellPicture, QString("theme:firefox"));
        QCOMPARE(r.profile.largeCellText, QString("Browse"));
        DeckProfile p = twoPages();
        p.largeCellPicture = "/home/me/pic.png";
        p.largeCellText = "Caption";
        const auto again = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(again.ok(), qPrintable(again.error));
        QVERIFY(again.profile == p);
        DeckProfile q = p;
        q.largeCellText = "Other";
        QVERIFY(!(p == q));
        q = p;
        q.largeCellPicture = "theme:x";
        QVERIFY(!(p == q));
    }
    void thePictureAndTextMustBeStringsOfReasonableLength()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("largeCellPicture":5,)")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("largeCellText":[],)")).ok());
        QVERIFY(DeckStore::parseProfile(v2(R"([{"id":"a"}])", QByteArray("\"largeCellText\":\"") + QByteArray(80, 'x') + "\",")).ok()); // exactly the limit
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"a"}])", QByteArray("\"largeCellText\":\"") + QByteArray(81, 'x') + "\","));
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("largeCellText"));
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", QByteArray("\"largeCellPicture\":\"") + QByteArray(1001, 'p') + "\",")).ok());
    }
    void theViewOfAPageCarriesThePictureAndText()
    {
        DeckProfile p = twoPages();
        p.largeCellPicture = "theme:firefox";
        p.largeCellText = "Hi";
        const DeckSettings s = p.settingsFor("main");
        QCOMPARE(s.largeCellPicture, QString("theme:firefox"));
        QCOMPARE(s.largeCellText, QString("Hi"));
        DeckSettings a, b;
        b.largeCellText = "x";
        QVERIFY(!(a == b));
        b = a;
        b.largeCellPicture = "x";
        QVERIFY(!(a == b));
    }
    void aVersion1FileWithThemKeepsThemWhenLoadedAsAProfile()
    {
        const auto r = DeckStore::parseProfile(R"({"version":1,"largeCellPicture":"theme:a","largeCellText":"t"})");
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.largeCellPicture, QString("theme:a"));
        QCOMPARE(r.profile.largeCellText, QString("t"));
        DeckSettings s;
        s.largeCellPicture = "theme:b";
        s.largeCellText = "u";
        const auto back = DeckStore::parse(DeckStore::serialize(s)); // the form D-Bus SetSettings uses
        QVERIFY2(back.ok(), qPrintable(back.error));
        QCOMPARE(back.settings.largeCellPicture, QString("theme:b"));
        QCOMPARE(back.settings.largeCellText, QString("u"));
    }

    // --- wrap ------------------------------------------------------------------------------
    void wrapDefaultsToOffAndIsReadFromVersion2()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])")).profile.wrap);
        QVERIFY(!DeckStore::parseProfile(R"({"version":1})").profile.wrap);
        const auto on = DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("wrap":true,)"));
        QVERIFY2(on.ok(), qPrintable(on.error));
        QVERIFY(on.profile.wrap);
        const auto off = DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("wrap":false,)"));
        QVERIFY2(off.ok(), qPrintable(off.error));
        QVERIFY(!off.profile.wrap);
    }
    void wrapMustBeABoolean()
    {
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("wrap":1,)")).ok());
        QVERIFY(!DeckStore::parseProfile(v2(R"([{"id":"a"}])", R"("wrap":"yes",)")).ok());
    }
    void wrapRoundTripsAndCountsForEquality()
    {
        DeckProfile p = twoPages();
        p.wrap = true;
        const auto r = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.wrap);
        QVERIFY(r.profile == p);
        DeckProfile q = p;
        q.wrap = false;
        QVERIFY(!(p == q));
        QVERIFY(!DeckStore::parseProfile(DeckStore::serializeProfile(q)).profile.wrap);
    }

    // --- files -----------------------------------------------------------------------------
    void theDefaultProfileIsOneEmptyPage()
    {
        const DeckProfile p = DeckStore::defaultProfile();
        QCOMPARE(p.pages.size(), 1);
        QCOMPARE(p.pages[0].id, QString("main"));
        QCOMPARE(p.start, QString("main"));
        QVERIFY(p.pages[0].keys.isEmpty());
        QCOMPARE(p.brightness, DeckSettings{}.brightness);
        QVERIFY(!p.wrap);
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(p)).ok());
    }
    void aMissingFileGivesTheDefaultProfile()
    {
        QTemporaryDir d;
        const auto r = DeckStore::loadProfile(d.filePath("nope.json"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == DeckStore::defaultProfile());
    }
    void saveAndLoadRoundTripAndCreateTheDirectory()
    {
        QTemporaryDir d;
        const QString path = d.filePath("sub/dir/deck.json");
        const DeckProfile p = twoPages();
        QString err;
        QVERIFY2(DeckStore::saveProfile(path, p, &err), qPrintable(err));
        const auto r = DeckStore::loadProfile(path);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == p);
    }
    void aBrokenFileIsAnErrorNamingIt()
    {
        QTemporaryDir d;
        QFile f(d.filePath("deck.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{oops");
        f.close();
        const auto r = DeckStore::loadProfile(d.filePath("deck.json"));
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("deck.json"));
    }
    void aVersion1FileOnDiskLoadsAsOnePage()
    {
        QTemporaryDir d;
        DeckSettings s;
        s.brightness = 12;
        s.page = {{4, "x", {}}};
        QVERIFY(DeckStore::save(d.filePath("deck.json"), s));
        const auto r = DeckStore::loadProfile(d.filePath("deck.json"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.settingsFor(r.profile.start) == s);
    }
    void savingToAnUnwritablePlaceFailsWithAMessage()
    {
        QString err;
        QVERIFY(!DeckStore::saveProfile("/proc/nonexistent/deck.json", DeckStore::defaultProfile(), &err));
        QVERIFY(!err.isEmpty());
    }

    // --- the view of one page ---------------------------------------------------------------
    void settingsForOnePageCarriesTheSharedValuesAndThatPagesKeys()
    {
        const DeckProfile p = twoPages();
        const DeckSettings s = p.settingsFor("docs");
        QCOMPARE(s.brightness, 40);
        QCOMPARE(s.labelStyle.size, 14);
        QCOMPARE(s.page.size(), 3);
        QCOMPARE(s.page[1].text, QString("Wiki"));
        const DeckSettings m = p.settingsFor("main");
        QCOMPARE(m.page.size(), 3);
        QCOMPARE(m.page[0].text, QString("Mute"));
    }
    void anUnknownPageGivesAnEmptyView()
    {
        const DeckProfile p = twoPages();
        const DeckSettings s = p.settingsFor("nope");
        QVERIFY(s.page.isEmpty());
        QCOMPARE(s.brightness, 40);
        QVERIFY(p.page("nope") == nullptr);
        QVERIFY(p.page("main") != nullptr);
        QCOMPARE(p.page("main")->name, QString("Main"));
    }
    void aNavigationKeyIsNotABindingButItsLabelIsDrawn()
    {
        const DeckSettings s = twoPages().settingsFor("main");
        const ActionBindings b = DeckStore::bindingsFrom(s);
        QVERIFY(b.get(0).has_value()); // the real action
        QVERIFY(!b.get(1).has_value()); // the folder key: handled by the navigator
        QVERIFY(DeckStore::hasVisibleContent(s));
        const auto page = DeckStore::toPageKeys(s);
        QVERIFY2(page.ok(), qPrintable(page.error));
        QCOMPARE(page.keys[1].text, QString("Docs"));
    }
    void profileEqualityLooksAtEverything()
    {
        DeckProfile a = twoPages();
        DeckProfile b = a;
        QVERIFY(a == b);
        b.start = "main";
        QVERIFY(!(a == b));
        b = a;
        b.pages[0].name = "other";
        QVERIFY(!(a == b));
        b = a;
        b.pages[1].keys[0].nav->op = NavAction::Next;
        QVERIFY(!(a == b));
        b = a;
        b.brightness = 41;
        QVERIFY(!(a == b));
        b = a;
        b.labelStyle.size = 15;
        QVERIFY(!(a == b));
        b = a;
        b.pages.removeLast();
        QVERIFY(!(a == b));
    }

    // --- per-application pages ----------------------------------------------------------------------
    void rulesRoundTripAndAreWrittenOnlyWhenThereAreAny()
    {
        DeckProfile p = twoPages();
        QVERIFY(!QString::fromUtf8(DeckStore::serializeProfile(p)).contains("apps"));
        p.apps = {{"org.kde.kdenlive", {}, "docs"}, {{}, "Onshape", "main"}, {"firefox", "Jira", "docs"}};
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QCOMPARE(back.profile.apps.size(), 3);
        QVERIFY(back.profile.apps == p.apps);
        QVERIFY(back.profile == p);
        // an app-only rule has no title key and the other way round
        const QJsonObject r0 = QJsonDocument::fromJson(DeckStore::serializeProfile(p)).object()["apps"].toArray()[0].toObject();
        QVERIFY(!r0.contains("title"));
        QCOMPARE(r0["app"].toString(), QString("org.kde.kdenlive"));
        const QJsonObject r1 = QJsonDocument::fromJson(DeckStore::serializeProfile(p)).object()["apps"].toArray()[1].toObject();
        QVERIFY(!r1.contains("app"));
    }
    void aFileWithoutRulesHasNone()
    {
        const auto r = DeckStore::parseProfile(v2("[{\"id\":\"a\"}]"));
        QVERIFY(r.ok());
        QVERIFY(r.profile.apps.isEmpty());
    }
    void rulesAreChecked()
    {
        const QByteArray pages = "[{\"id\":\"a\"},{\"id\":\"b\"}]";
        auto bad = [&](const QByteArray &apps, const QString &fragment) {
            const auto r = DeckStore::parseProfile(v2(pages, "\"apps\":" + apps + ","));
            QVERIFY2(!r.ok(), qPrintable(fragment));
            QVERIFY2(r.error.contains(fragment), qPrintable(r.error));
        };
        bad("{}", "apps must be an array");
        bad("[1]", "rule 1 must be an object");
        bad("[{\"app\":\"x\",\"page\":\"zzz\"}]", "page must be the id of a page");
        bad("[{\"app\":\"x\"}]", "page must be the id of a page");
        bad("[{\"page\":\"a\"}]", "needs an app or a title");
        bad("[{\"app\":\"  \",\"title\":\"\",\"page\":\"a\"}]", "needs an app or a title");
        bad("[{\"app\":5,\"page\":\"a\"}]", "app must be a string");
        bad("[{\"app\":\"x\",\"page\":7}]", "page must be a string");
        bad("[{\"app\":\"x\",\"page\":\"a\"},{\"app\":\"" + QByteArray(201, 'y') + "\",\"page\":\"a\"}]", "rule 2: app is longer than 200");
        QByteArray many = "[";
        for (int i = 0; i < 65; ++i)
            many += QByteArray(i ? "," : "") + "{\"app\":\"x\",\"page\":\"a\"}";
        bad(many + "]", "more than 64 rules");
        // the limits themselves are fine
        QByteArray ok = "[";
        for (int i = 0; i < 64; ++i)
            ok += QByteArray(i ? "," : "") + "{\"app\":\"" + QByteArray(200, 'y') + "\",\"page\":\"a\"}";
        QVERIFY(DeckStore::parseProfile(v2(pages, "\"apps\":" + ok + "],")).ok());
    }
    void matchingUsesTheDesktopFileOrTheWindowClassInAnyCase()
    {
        const QList<AppRule> rules = {{"org.kde.Kdenlive", {}, "a"}};
        QCOMPARE(matched(rules, "org.kde.kdenlive", "", ""), QString("a"));
        QCOMPARE(matched(rules, "", "ORG.KDE.KDENLIVE", ""), QString("a"));
        QCOMPARE(matched(rules, "org.kde.kdenlive.desktop", "", "x"), QString("a"));
        QCOMPARE(matched(rules, "org.kde.kate", "kate", "Kdenlive"), QString("-"));
        QCOMPARE(matched(rules, "org.kde.kdenlive2", "", ""), QString("-"));
        const QList<AppRule> withSuffix = {{"firefox.desktop", {}, "b"}};
        QCOMPARE(matched(withSuffix, "firefox", "", ""), QString("b"));
    }
    void aTitleOnlyHasToContainTheRulesTitle()
    {
        const QList<AppRule> rules = {{"firefox", "onshape", "a"}, {{}, "Jira", "b"}};
        QCOMPARE(matched(rules, "firefox", "firefox", "Docs - Mozilla Firefox"), QString("-"));
        QCOMPARE(matched(rules, "firefox", "firefox", "My part | Onshape - Mozilla Firefox"), QString("a"));
        // a rule with only a title fits any application
        QCOMPARE(matched(rules, "brave", "brave", "PROJ-12 in Jira"), QString("b"));
        QCOMPARE(matched(rules, "onshape", "onshape", "something else"), QString("-"));
    }
    void theFirstRuleThatFitsWins()
    {
        const QList<AppRule> rules = {{"firefox", "Jira", "a"}, {"firefox", {}, "b"}};
        QCOMPARE(matched(rules, "firefox", "", "Jira board"), QString("a"));
        QCOMPARE(matched(rules, "firefox", "", "News"), QString("b"));
    }
    void aWindowThatReportsNothingMatchesNothing()
    {
        const QList<AppRule> rules = {{{}, "x", "a"}, {"firefox", {}, "b"}};
        QCOMPARE(matched(rules, "", "", ""), QString("-"));
        QCOMPARE(matched({}, "firefox", "firefox", "x"), QString("-"));
    }
    // --- gestures point at pages too -------------------------------------------------------------------------
    void aGestureThatGoesToAPageThatIsNotThereMakesTheFileInvalid()
    {
        const QByteArray ok = v2(J("[{'id':'a','keys':[{'index':1,'long':{'type':'page','op':'goto','page':'b'}}]},{'id':'b'}]"));
        QVERIFY(DeckStore::parseProfile(ok).ok());
        for (const char *slot : {"long", "double"}) {
            const auto r = DeckStore::parseProfile(v2(J("[{'id':'a','keys':[{'index':1,'") + slot + J("':{'type':'page','op':'folder','page':'nope'}}]}]")));
            QVERIFY2(!r.ok(), slot);
            QVERIFY2(r.error.contains("key 1") && r.error.contains("nope"), qPrintable(r.error));
        }
    }

    // --- the folder flag of a page ---------------------------------------------------------------------
    void aPageIsNotAFolderUnlessTheFileSaysSo()
    {
        const auto r = DeckStore::parseProfile(v2(R"([{"id":"x"},{"id":"y","folder":true},{"id":"z","folder":false}])"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(!r.profile.pages[0].folder);
        QVERIFY(r.profile.pages[1].folder);
        QVERIFY(!r.profile.pages[2].folder);
    }
    void theFolderFlagIsWrittenOnlyWhenSetAndReadBack()
    {
        DeckProfile p = twoPages();
        const QJsonObject plain = QJsonDocument::fromJson(DeckStore::serializeProfile(p)).object();
        for (const QJsonValue &v : plain["pages"].toArray())
            QVERIFY(!v.toObject().contains("folder")); // a file that never used it stays as it was
        p.pages[1].folder = true;
        const QJsonObject o = QJsonDocument::fromJson(DeckStore::serializeProfile(p)).object();
        QVERIFY(!o["pages"].toArray()[0].toObject().contains("folder"));
        QCOMPARE(o["pages"].toArray()[1].toObject()["folder"].toBool(), true);
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.profile.pages[1].folder);
        QVERIFY(!back.profile.pages[0].folder);
        QVERIFY(back.profile == p);
    }
    void profilesDifferByWhichPagesAreFolders()
    {
        DeckProfile a = twoPages(), b = twoPages();
        QVERIFY(a == b);
        b.pages[0].folder = true;
        QVERIFY(!(a == b));
    }
    void aFolderFlagThatIsNotTrueOrFalseIsRefused()
    {
        for (const char *bad : {R"("yes")", "1", "null", "[]", R"({})"}) {
            const auto r = DeckStore::parseProfile(v2(QByteArray(R"([{"id":"x","folder":)") + bad + "}]"));
            QVERIFY2(!r.ok(), bad);
            QVERIFY2(r.error.contains("folder"), qPrintable(r.error));
        }
    }
    void theFolderFlagIsNotWhatAPageShows()
    {
        DeckProfile p = twoPages();
        const DeckSettings before = p.settingsFor("main");
        p.pages[0].folder = true;
        QVERIFY(DeckStore::samePageContent(before, p.settingsFor("main"))); // nothing is uploaded when only the flag changes
    }

    // --- how the deck answers a press and a page change --------------------------------------------------
    void feedbackIsOnByDefaultAndNotWrittenWhileItIs()
    {
        const DeckProfile p = twoPages();
        QCOMPARE(int(p.feedback.press), int(Feedback::PressHighlight));
        QCOMPARE(int(p.feedback.transition), int(Feedback::TransitionWipe));
        QCOMPARE(p.feedback.transitionMs, 100);
        const QJsonObject o = QJsonDocument::fromJson(DeckStore::serializeProfile(p)).object();
        QVERIFY(!o.contains("pressFeedback"));
        QVERIFY(!o.contains("pageTransition"));
        QVERIFY(!o.contains("transitionMs"));
        // and a file that says nothing about it means the defaults
        const auto r = DeckStore::parseProfile(v2("[{\"id\":\"a\"}]"));
        QVERIFY(r.ok());
        QVERIFY(r.profile.feedback == Feedback());
    }
    void feedbackThatIsChangedIsWrittenAndReadBack()
    {
        DeckProfile p = twoPages();
        p.feedback.press = Feedback::PressNone;
        p.feedback.transition = Feedback::TransitionNone;
        p.feedback.transitionMs = 150;
        const QJsonObject o = QJsonDocument::fromJson(DeckStore::serializeProfile(p)).object();
        QCOMPARE(o["pressFeedback"].toString(), QString("none"));
        QCOMPARE(o["pageTransition"].toString(), QString("none"));
        QCOMPARE(o["transitionMs"].toInt(), 150);
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(p));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.profile.feedback == p.feedback);
        QVERIFY(back.profile == p);
        // each on its own
        DeckProfile q = twoPages();
        q.feedback.transitionMs = 30;
        QCOMPARE(DeckStore::parseProfile(DeckStore::serializeProfile(q)).profile.feedback.transitionMs, 30);
        q.feedback.transitionMs = 400;
        QCOMPARE(DeckStore::parseProfile(DeckStore::serializeProfile(q)).profile.feedback.transitionMs, 400);
        const QJsonObject only = QJsonDocument::fromJson(DeckStore::serializeProfile(q)).object();
        QVERIFY(!only.contains("pressFeedback") && !only.contains("pageTransition"));
    }
    void feedbackInTheOldSingleSettingsFormKeepsWorking()
    {
        DeckSettings s;
        s.feedback.press = Feedback::PressNone;
        s.feedback.transitionMs = 200;
        const auto back = DeckStore::parse(DeckStore::serialize(s));
        QVERIFY(back.ok());
        QVERIFY(back.settings.feedback == s.feedback);
        // a version 1 file with it becomes a profile that has it
        const auto prof = DeckStore::parseProfile(DeckStore::serialize(s));
        QVERIFY(prof.ok());
        QVERIFY(prof.profile.feedback == s.feedback);
        QVERIFY(prof.profile.settingsFor(prof.profile.start).feedback == s.feedback);
    }
    void badFeedbackSettingsAreRefusedWithAReason()
    {
        auto bad = [&](const QByteArray &extra, const QString &fragment) {
            const auto r = DeckStore::parseProfile(v2("[{\"id\":\"a\"}]", extra));
            QVERIFY2(!r.ok(), qPrintable(fragment));
            QVERIFY2(r.error.contains(fragment), qPrintable(r.error));
        };
        bad("\"pressFeedback\":\"flash\",", "pressFeedback");
        bad("\"pressFeedback\":true,", "pressFeedback");
        bad("\"pressFeedback\":5,", "pressFeedback");
        bad("\"pageTransition\":\"fade\",", "pageTransition");
        bad("\"pageTransition\":false,", "pageTransition");
        bad("\"transitionMs\":29,", "transitionMs");
        bad("\"transitionMs\":401,", "transitionMs");
        bad("\"transitionMs\":\"80\",", "transitionMs");
        bad("\"transitionMs\":80.5,", "transitionMs");
        QVERIFY(DeckStore::parseProfile(v2("[{\"id\":\"a\"}]", "\"pressFeedback\":\"highlight\",\"pageTransition\":\"wipe\",\"transitionMs\":120,")).ok());
    }
    void feedbackIsNotPartOfWhatAPageShows()
    {
        DeckSettings a, b;
        b.feedback.press = Feedback::PressNone;
        b.feedback.transition = Feedback::TransitionNone;
        b.feedback.transitionMs = 300;
        QVERIFY(!(a == b));
        QVERIFY(DeckStore::samePageContent(a, b)); // changing it uploads nothing
    }
    void profilesDifferByTheirFeedback()
    {
        DeckProfile a = twoPages(), b = twoPages();
        QVERIFY(a == b);
        b.feedback.transitionMs = 150;
        QVERIFY(!(a == b));
    }
    void blankingOnLockIsOnUnlessTheFileSaysOffAndOnlyOffIsWritten()
    {
        DeckProfile p = DeckStore::defaultProfile();
        QVERIFY(p.feedback.blankOnLock);
        QVERIFY(!DeckStore::serializeProfile(p).contains("blankOnLock"));
        p.feedback.blankOnLock = false;
        QVERIFY(!(p == DeckStore::defaultProfile()));
        const QByteArray json = DeckStore::serializeProfile(p);
        QVERIFY(json.contains("blankOnLock"));
        const auto back = DeckStore::parseProfile(json);
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(!back.profile.feedback.blankOnLock);
        QVERIFY(!back.profile.settingsFor(back.profile.start).feedback.blankOnLock);
        QByteArray wrong = json;
        wrong.replace("\"blankOnLock\": false", "\"blankOnLock\": 0");
        QVERIFY(wrong != json);
        QVERIFY(!DeckStore::parseProfile(wrong).ok());
    }
};

QTEST_GUILESS_MAIN(TstDeckProfile)
#include "tst_deckprofile.moc"
