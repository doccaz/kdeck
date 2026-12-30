// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "profileeditor.h"
#include "zipbuilder.h"

#include <QAbstractItemModel>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUrl>
#include <QtTest>
#include <linux/input-event-codes.h>

namespace {

DeckProfile baseProfile()
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
        DeckPage page;
        page.id = id;
        page.name = id.toUpper() + QStringLiteral(" page");
        DeckKeySpec k;
        k.index = 0;
        k.text = id;
        page.keys = {k};
        p.pages.append(page);
    }
    p.start = "a";
    return p;
}

// The key of a page at an index, or nullptr
const DeckKeySpec *keyAtIndex(const DeckPage &page, int index)
{
    for (const DeckKeySpec &k : page.keys)
        if (k.index == index)
            return &k;
    return nullptr;
}

// A small export from the other program, written to `path`: two pages, three keys of different kinds (invented content).
QString writeStudioFile(const QString &dir, const QString &model = QStringLiteral("D200H"))
{
    auto key = [](const QString &type, const QJsonObject &param, const QString &text) {
        return QJsonObject{{"Action", QString("com.ulanzi.ulanzideck." + type)}, {"ActionParam", param}, {"ViewParam", QJsonArray{QJsonObject{{"Text", text}}}}};
    };
    auto page = [](const QJsonObject &keys) {
        return QJsonDocument(QJsonObject{{"Controllers", QJsonArray{QJsonObject{{"Type", "Keypad"}, {"Actions", keys}}}}}).toJson();
    };
    const QJsonObject top{{"Device", QJsonObject{{"Model", model}}}, {"Name", "Imported"}, {"Pages", QJsonObject{{"Pages", QJsonArray{"x", "y"}}}}};
    const QByteArray zip = "#Version: 2\n"
        + ZipBuilder::build({{"i.ulanziProfile/manifest.json", QJsonDocument(top).toJson(), 8},
                             {"i.ulanziProfile/Profiles/x/manifest.json",
                              page({{"0_0", key("system.website", {{"Url", "https://example.com/"}}, "Web")},
                                    {"1_0", key("system.text", {{"Text", "hi"}}, "Typed")},
                                    {"2_0", key("page.next", {}, "Next")}}), 8},
                             {"i.ulanziProfile/Profiles/y/manifest.json", page({{"0_0", key("page.prev", {}, "Prev")}}), 8}});
    const QString path = dir + QStringLiteral("/export.ulanziDeckProfile");
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(zip);
    return path;
}

QVariant role(QAbstractItemModel *m, int row, const char *name)
{
    const auto roles = m->roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it)
        if (it.value() == name)
            return m->data(m->index(row, 0), it.key());
    return QVariant();
}

const DeckKeySpec *keyOf(const DeckProfile &p, const QString &page, int index)
{
    const DeckPage *pg = p.page(page);
    if (!pg)
        return nullptr;
    for (const DeckKeySpec &k : pg->keys)
        if (k.index == index)
            return &k;
    return nullptr;
}

} // namespace

class TstProfileEditor : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // --- loading and dirty state ---------------------------------------------------------------
    void startsOnTheDefaultProfileAndClean()
    {
        ProfileEditor e;
        QVERIFY(e.profile() == DeckStore::defaultProfile());
        QVERIFY(!e.dirty());
        QCOMPARE(e.selectedPage(), QString("main"));
    }
    void aBaseFromTheDaemonReplacesACleanCopy()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.profile() == baseProfile());
        QVERIFY(!e.dirty());
        QCOMPARE(e.selectedPage(), QString("a")); // the start page, since "main" is gone
    }
    void editingMakesItDirtyAndRevertingMakesItClean()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy dirty(&e, &ProfileEditor::dirtyChanged);
        e.setBrightness(20);
        QVERIFY(e.dirty());
        QCOMPARE(dirty.count(), 1);
        e.setBrightness(21);
        QCOMPARE(dirty.count(), 1); // still dirty: no new signal
        e.revert();
        QVERIFY(!e.dirty());
        QCOMPARE(e.brightness(), 86);
        QCOMPARE(dirty.count(), 2);
    }
    void changingBackToTheSavedValueIsClean()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(10);
        QVERIFY(e.dirty());
        e.setBrightness(86);
        QVERIFY(!e.dirty());
    }
    void markSavedMakesTheCurrentCopyTheBase()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(33);
        e.markSaved();
        QVERIFY(!e.dirty());
        e.revert();
        QCOMPARE(e.brightness(), 33);
    }
    void aBaseThatArrivesWhileCleanIsFollowed()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        DeckProfile other = baseProfile();
        other.brightness = 50;
        e.setBase(other);
        QCOMPARE(e.brightness(), 50);
        QVERIFY(!e.externalChange());
    }
    void aBaseThatArrivesWhileDirtyIsNotAppliedButFlagged()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(10);
        DeckProfile other = baseProfile();
        other.brightness = 50;
        e.setBase(other);
        QCOMPARE(e.brightness(), 10); // our edit is kept
        QVERIFY(e.externalChange());
        QVERIFY(e.dirty());
        e.revert(); // taking the daemon's version clears the flag
        QCOMPARE(e.brightness(), 50);
        QVERIFY(!e.externalChange());
    }
    void anEditThatEqualsWhatTheDaemonSendsIsNotAConflict()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(50);
        DeckProfile other = baseProfile();
        other.brightness = 50; // someone else made the same change
        e.setBase(other);
        QVERIFY(!e.externalChange());
        QVERIFY(!e.dirty());
    }
    void theConflictFlagClearsWhenOurEditsBecomeTheDaemonsVersion()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(10);
        DeckProfile other = baseProfile();
        other.brightness = 50;
        e.setBase(other);
        QVERIFY(e.externalChange());
        e.setBrightness(50); // we now agree with it
        QVERIFY(!e.dirty());
        QVERIFY(!e.externalChange());
    }
    void theDaemonEchoOfOurOwnSaveIsNotAnExternalChange()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(10);
        const DeckProfile sent = e.profile();
        e.markSaved();
        e.setBrightness(40); // edited again while the save was in flight
        e.setBase(sent);     // the daemon announces what we sent
        QVERIFY(!e.externalChange());
        QCOMPARE(e.brightness(), 40);
    }

    // --- shared settings -------------------------------------------------------------------
    void sharedSettingsAreEditable()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(5);
        e.setWrap(true);
        e.setFontSize(14);
        e.setFontWeight(40);
        e.setFontColor(0xFF0000);
        e.setFontName("Noto Sans");
        e.setAlign("top");
        e.setShowTitle(false);
        const DeckProfile p = e.profile();
        QCOMPARE(p.brightness, 5);
        QVERIFY(p.wrap);
        QCOMPARE(p.labelStyle.size, 14);
        QCOMPARE(p.labelStyle.weight, 40);
        QCOMPARE(p.labelStyle.color, 0xFF0000);
        QCOMPARE(p.labelStyle.fontName, QString("Noto Sans"));
        QCOMPARE(p.labelStyle.align, QString("top"));
        QVERIFY(!p.labelStyle.showTitle);
    }
    void theLargeCellModeIsChosenByNameAndIsAnUnsavedEdit()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.largeCell(), QString("clock")); // the default: the time
        QSignalSpy changed(&e, &ProfileEditor::settingsChanged);
        e.setLargeCell("background");
        QCOMPARE(e.largeCell(), QString("background"));
        QCOMPARE(int(e.profile().largeCell), int(D200::SmallWindow::Background));
        QVERIFY(e.dirty());
        QVERIFY(changed.count() >= 1);
        e.setLargeCell("stats");
        QCOMPARE(int(e.profile().largeCell), int(D200::SmallWindow::Stats));
        e.setLargeCell("clock");
        QCOMPARE(int(e.profile().largeCell), int(D200::SmallWindow::Clock));
        QVERIFY(!e.dirty()); // back to what was saved
        e.setLargeCell("digital");
        QCOMPARE(e.largeCell(), QString("digital"));
        QCOMPARE(int(e.profile().largeCell), int(D200::SmallWindow::DigitalTime));
        e.setLargeCell("digital-datetime");
        QCOMPARE(int(e.profile().largeCell), int(D200::SmallWindow::DigitalDateTimeWeekday));
        e.setLargeCellTwelveHour(true);
        QVERIFY(e.largeCellTwelveHour());
        e.setLargeCellPicture("theme:firefox");
        QCOMPARE(e.largeCellPicture(), QString("theme:firefox"));
        QVERIFY(e.setLargeCellThemeIcon("folder").isEmpty());
        QCOMPARE(e.profile().largeCellPicture, QString("theme:folder"));
        e.setLargeCell("clock");
        e.setLargeCellTwelveHour(false);
        e.setLargeCellPicture("");
        QVERIFY(!e.dirty());
    }
    void choosingTheModeItAlreadyHasChangesNothing()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy changed(&e, &ProfileEditor::settingsChanged);
        QSignalSpy profile(&e, &ProfileEditor::profileChanged);
        e.setLargeCell("clock"); // it already shows the time
        QCOMPARE(changed.count(), 0);
        QCOMPARE(profile.count(), 0);
    }
    void anUnknownLargeCellModeIsIgnored()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setLargeCell("disco");
        e.setLargeCell("");
        QCOMPARE(e.largeCell(), QString("clock"));
        QVERIFY(!e.dirty());
    }
    void theLargeCellModeSurvivesTheFileFormatAndRevert()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setLargeCell("stats");
        const auto r = DeckStore::parseProfile(e.toJson().toUtf8());
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(int(r.profile.largeCell), int(D200::SmallWindow::Stats));
        e.revert();
        QCOMPARE(e.largeCell(), QString("clock"));
    }
    void loadingAPresetKeepsTheUsersLargeCellMode()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"largeCell":"stats","pages":[{"id":"only"}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setLargeCell("background");
        e.setLargeCellLabelSize(48);
        e.setLabelInset(28);
        e.setPressHighlight(false);
        e.setPageWipe(false);
        e.setTransitionMs(250);
        e.setBlankOnLock(false);
        e.setLargeCellPicture("theme:firefox");
        e.setLargeCellTwelveHour(true);
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.loadPreset("p").isEmpty());
        QCOMPARE(e.largeCell(), QString("background")); // a personal setting, like brightness (the preset says stats)
        QCOMPARE(e.largeCellLabelSize(), 48);
        QCOMPARE(e.labelInset(), 28);
        QVERIFY(!e.pressHighlight()); // how the deck answers a press is the user's too
        QVERIFY(!e.pageWipe());
        QCOMPARE(e.transitionMs(), 250);
        QVERIFY(!e.blankOnLock());
        QCOMPARE(e.largeCellPicture(), QString("theme:firefox"));
        QVERIFY(e.largeCellTwelveHour());
    }
    void feedbackIsOnByDefaultAndEachSettingIsAnEditThatIsClamped()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.pressHighlight());
        QVERIFY(e.pageWipe());
        QCOMPARE(e.transitionMs(), 100);
        QVERIFY(!e.dirty());
        QSignalSpy changed(&e, &ProfileEditor::settingsChanged);
        e.setPressHighlight(true); // already so: not an edit
        e.setPageWipe(true);
        e.setTransitionMs(Feedback::DefaultTransitionMs);
        QCOMPARE(changed.count(), 0);
        QVERIFY(!e.dirty());
        e.setPressHighlight(false);
        QVERIFY(e.dirty());
        QVERIFY(!e.pressHighlight());
        QCOMPARE(e.profile().feedback.press, Feedback::PressNone);
        e.setPageWipe(false);
        QCOMPARE(e.profile().feedback.transition, Feedback::TransitionNone);
        QVERIFY(!e.pageWipe());
        e.setTransitionMs(5);
        QCOMPARE(e.transitionMs(), 30);
        e.setTransitionMs(9999);
        QCOMPARE(e.transitionMs(), 400);
        e.setTransitionMs(200);
        QCOMPARE(e.profile().feedback.transitionMs, 200);
        QCOMPARE(changed.count(), 5);
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok()); // what the editor makes always validates
    }
    void blankingOnLockIsAnEditThatCanBeTakenBack()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.blankOnLock());
        QSignalSpy changed(&e, &ProfileEditor::settingsChanged);
        e.setBlankOnLock(true);
        QCOMPARE(changed.count(), 0);
        e.setBlankOnLock(false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(e.dirty());
        QVERIFY(!e.blankOnLock());
        QVERIFY(!e.profile().feedback.blankOnLock);
        e.setBlankOnLock(true);
        QVERIFY(!e.dirty());
    }
    void feedbackBackToTheDefaultsIsNotDirty()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPageWipe(false);
        QVERIFY(e.dirty());
        e.setPageWipe(true);
        QVERIFY(!e.dirty());
        // each of the three is an unsaved edit on its own, and the panel is told (that is what lights its Save button)
        QSignalSpy dirtied(&e, &ProfileEditor::dirtyChanged);
        QSignalSpy edits(&e, &ProfileEditor::profileChanged);
        e.setTransitionMs(200);
        QVERIFY(e.dirty());
        QCOMPARE(dirtied.count(), 1);
        QCOMPARE(edits.count(), 1);
        e.setTransitionMs(Feedback::DefaultTransitionMs);
        QVERIFY(!e.dirty());
        QCOMPARE(dirtied.count(), 2);
        e.setPressHighlight(false);
        QVERIFY(e.dirty());
        QCOMPARE(dirtied.count(), 3);
        e.setPressHighlight(true);
        QVERIFY(!e.dirty());
        QCOMPARE(dirtied.count(), 4);
        e.setPageWipe(false);
        QCOMPARE(dirtied.count(), 5);
        e.setPageWipe(true);
        QCOMPARE(dirtied.count(), 6);
        QCOMPARE(edits.count(), 6);
    }
    void aPageCanBeMarkedAsAFolderAndTheModelSaysSo()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        const QString id = e.profile().pages[0].id;
        QVERIFY(!e.pageIsFolder(id));
        QCOMPARE(role(e.pages(), 0, "isFolder").toBool(), false);
        QSignalSpy dirtied(&e, &ProfileEditor::dirtyChanged);
        QSignalSpy rows(e.pages(), &QAbstractItemModel::dataChanged);
        QVERIFY(e.setPageFolder(id, true));
        QVERIFY(e.pageIsFolder(id));
        QVERIFY(e.profile().pages[0].folder);
        QCOMPARE(role(e.pages(), 0, "isFolder").toBool(), true);
        QVERIFY(e.dirty());
        QCOMPARE(dirtied.count(), 1);
        QVERIFY(rows.count() >= 1); // the list is told, so the page's button can change
        QVERIFY(e.setPageFolder(id, true)); // already so: nothing happens
        QCOMPARE(dirtied.count(), 1);
        QVERIFY(e.setPageFolder(id, false));
        QVERIFY(!e.dirty()); // back to what was saved
        QCOMPARE(dirtied.count(), 2);
    }
    void aPageThatDoesNotExistCannotBeMarked()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(!e.setPageFolder("nope", true));
        QVERIFY(!e.pageIsFolder("nope"));
        QVERIFY(!e.dirty());
    }
    void theFolderFlagTravelsWithThePageWhenPagesAreMoved()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        const QString first = e.profile().pages[0].id;
        QVERIFY(e.setPageFolder(first, true));
        e.movePage(0, 1);
        QVERIFY(e.pageIsFolder(first));
        QVERIFY(e.profile().pages[1].folder);
        QVERIFY(!e.profile().pages[0].folder);
    }
    // --- long press and double press ---------------------------------------------------------------------------
    // slot 0 = the normal press, 1 = held, 2 = pressed twice
    void aKeyGetsALongAndADoublePressActionAndTheModelSaysSo()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(3, "keys", "ctrl+c", false, 1).isEmpty());
        QVERIFY2(e.setKeyAction(3, "run", "firefox", false, 1, 1).isEmpty(), "long");
        QVERIFY2(e.setKeyAction(3, "scroll", "down", false, 4, 2).isEmpty(), "double");
        const DeckKeySpec *k = keyOf(e.profile(), "a", 3);
        QVERIFY(k && k->action && k->action->type == Action::Keys);
        QVERIFY(k->longPress.action && k->longPress.action->type == Action::Run);
        QVERIFY(k->doublePress.action && k->doublePress.action->type == Action::Scroll && k->doublePress.action->notches == 4);
        // the model, per slot
        QCOMPARE(role(e.keys(), 3, "kind").toString(), QString("keys"));
        QCOMPARE(role(e.keys(), 3, "longKind").toString(), QString("run"));
        QCOMPARE(role(e.keys(), 3, "longText").toString(), QString("firefox"));
        QCOMPARE(role(e.keys(), 3, "doubleKind").toString(), QString("scroll"));
        QCOMPARE(role(e.keys(), 3, "doubleText").toString(), QString("down"));
        QCOMPARE(role(e.keys(), 3, "doubleAmount").toInt(), 4);
        QCOMPARE(role(e.keys(), 3, "hasGestures").toBool(), true);
        QVERIFY(role(e.keys(), 3, "gestureSummary").toString().contains("firefox"));
        QCOMPARE(role(e.keys(), 4, "hasGestures").toBool(), false);
        QCOMPARE(role(e.keys(), 4, "longKind").toString(), QString("none"));
        // each of the two counts on its own
        QVERIFY(e.setKeyAction(8, "keys", "f9", false, 1, 2).isEmpty());
        QCOMPARE(role(e.keys(), 8, "hasGestures").toBool(), true); // only a double press
        QVERIFY(e.setKeyAction(9, "keys", "f9", false, 1, 1).isEmpty());
        QCOMPARE(role(e.keys(), 9, "hasGestures").toBool(), true); // only a long press
        QVERIFY(role(e.keys(), 8, "gestureSummary").toString().startsWith("Twice:"));
        QVERIFY(role(e.keys(), 9, "gestureSummary").toString().startsWith("Held:"));
        QVERIFY(e.dirty());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }
    void aGestureMayBeAPageNavigation()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(3, "goto", "b", false, 1, 1).isEmpty());
        QVERIFY(e.setKeyAction(3, "next", {}, false, 1, 2).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 3);
        QVERIFY(k && !k->action && !k->nav); // no normal action: a tap does nothing
        QVERIFY(k->longPress.nav && k->longPress.nav->op == NavAction::Goto && k->longPress.nav->page == "b");
        QVERIFY(k->doublePress.nav && k->doublePress.nav->op == NavAction::Next);
        QCOMPARE(role(e.keys(), 3, "longKind").toString(), QString("goto"));
        QCOMPARE(role(e.keys(), 3, "longTarget").toString(), QString("b"));
        QCOMPARE(role(e.keys(), 3, "doubleKind").toString(), QString("next"));
        QVERIFY(!e.setKeyAction(3, "goto", "nowhere", false, 1, 1).isEmpty()); // a page that is not there
    }
    void aTextActionCanBeTheLongPress()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyTypeAction(3, "hello", true, "ctrl+shift+v", 1).isEmpty());
        QVERIFY(e.keyTypeEnter(3, 1));
        QCOMPARE(e.keyTypePaste(3, 1), QString("ctrl+shift+v"));
        QVERIFY(!e.keyTypeEnter(3, 0)); // the normal press is not that key
        QVERIFY(!e.keyTypeEnter(3, 2));
        QCOMPARE(role(e.keys(), 3, "longKind").toString(), QString("text"));
        QCOMPARE(role(e.keys(), 3, "longText").toString(), QString("hello"));
        const DeckKeySpec *k = keyOf(e.profile(), "a", 3);
        QVERIFY(!k->action); // only the slot was set
        QVERIFY(!e.setKeyTypeAction(3, QString(), false, QString(), 2).isEmpty()); // an empty text is refused in a slot too
    }
    void noneClearsJustThatSlot()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(3, "keys", "f5", false, 1).isEmpty());
        QVERIFY(e.setKeyAction(3, "keys", "f6", false, 1, 1).isEmpty());
        QVERIFY(e.setKeyAction(3, "keys", "f7", false, 1, 2).isEmpty());
        QVERIFY(e.setKeyAction(3, "none", {}, false, 1, 1).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 3);
        QVERIFY(k && k->action && k->doublePress.action && k->longPress.isEmpty());
        QVERIFY(e.setKeyAction(3, "none", {}, false, 1, 0).isEmpty());
        k = keyOf(e.profile(), "a", 3);
        QVERIFY(k && !k->action && k->doublePress.action); // the double press is all that is left, and the key stays
    }
    void aKeyWithOnlyAGestureIsKeptAndAKeyWithNothingIsNot()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(5, "keys", "f5", false, 1, 1).isEmpty()); // only a long press, no text, no picture, no normal action
        QVERIFY(keyOf(e.profile(), "a", 5) != nullptr); // tidy() must not throw it away
        QCOMPARE(role(e.keys(), 5, "hasContent").toBool(), true);
        QVERIFY(e.setKeyAction(5, "none", {}, false, 1, 1).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 5) == nullptr); // now there is nothing left
        QVERIFY(!e.dirty());
    }
    void gesturesAreRefusedWithAReasonWhereTheyCannotWork()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        // a long or double press cannot be held
        QString why = e.setKeyAction(3, "keys", "shift", true, 1, 1);
        QVERIFY2(why.contains("held"), qPrintable(why));
        QVERIFY(e.setKeyAction(3, "click", "left", true, 1, 2).contains("held"));
        QVERIFY(e.setKeyAction(3, "scroll", "up", true, 2, 1).contains("held"));
        QVERIFY(keyOf(e.profile(), "a", 3) == nullptr);
        // the large cell takes none
        why = e.setKeyAction(13, "keys", "f5", false, 1, 1);
        QVERIFY2(why.contains("large cell"), qPrintable(why));
        QVERIFY(e.setKeyAction(13, "keys", "f5", false, 1, 2).contains("large cell"));
        QVERIFY(e.setKeyAction(13, "keys", "f5", false, 1).isEmpty()); // its normal action is fine
        // a key that holds its normal action cannot get a gesture ...
        QVERIFY(e.setKeyAction(4, "keys", "shift", true, 1).isEmpty());
        why = e.setKeyAction(4, "keys", "f5", false, 1, 1);
        QVERIFY2(why.contains("Hold"), qPrintable(why));
        QVERIFY(e.setKeyAction(4, "keys", "f5", false, 1, 2).contains("Hold"));
        // ... and a key with a gesture cannot hold
        QVERIFY(e.setKeyAction(5, "keys", "f1", false, 1).isEmpty());
        QVERIFY(e.setKeyAction(5, "keys", "f5", false, 1, 1).isEmpty());
        why = e.setKeyAction(5, "keys", "shift", true, 1, 0);
        QVERIFY2(why.contains("long or double"), qPrintable(why));
        QVERIFY(e.setKeyAction(5, "click", "left", true, 1, 0).contains("long or double"));
        // a way of pressing that does not exist
        QVERIFY(!e.setKeyAction(5, "keys", "f5", false, 1, 3).isEmpty());
        QVERIFY(!e.setKeyAction(5, "keys", "f5", false, 1, -1).isEmpty());
        // nothing that was refused changed anything, and what is there is a valid profile
        const DeckKeySpec *k4 = keyOf(e.profile(), "a", 4);
        QVERIFY(k4 && k4->action->hold && k4->longPress.isEmpty());
        const DeckKeySpec *k5 = keyOf(e.profile(), "a", 5);
        QVERIFY(k5 && !k5->action->hold && k5->longPress.action);
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }
    void aTapThatNeedsNoHoldCanBeTurnedIntoOneThatDoesOnlyAfterTheGesturesGo()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(5, "keys", "f1", false, 1).isEmpty());
        QVERIFY(e.setKeyAction(5, "keys", "f5", false, 1, 2).isEmpty());
        QVERIFY(!e.setKeyAction(5, "keys", "shift", true, 1).isEmpty()); // refused while the double press is there
        QVERIFY(e.setKeyAction(5, "none", {}, false, 1, 2).isEmpty());
        QVERIFY(e.setKeyAction(5, "keys", "shift", true, 1).isEmpty()); // and fine once it is gone
    }
    void gesturesTravelWithTheKeyWhenKeysAreSwapped()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(2, "keys", "f1", false, 1).isEmpty());
        QVERIFY(e.setKeyAction(2, "keys", "f2", false, 1, 1).isEmpty());
        QVERIFY(e.setKeyAction(7, "keys", "f3", false, 1, 2).isEmpty()); // a key with only a gesture
        e.moveKey(2, 7);
        const DeckKeySpec *a = keyOf(e.profile(), "a", 7);
        const DeckKeySpec *b = keyOf(e.profile(), "a", 2);
        QVERIFY(a && a->action && a->longPress.action); // key 2 is now key 7, gestures and all
        QVERIFY(b && !b->action && b->doublePress.action); // and the other way round
        e.moveKey(7, 9); // into an empty place
        QVERIFY(keyOf(e.profile(), "a", 9) && keyOf(e.profile(), "a", 9)->longPress.action);
        QVERIFY(keyOf(e.profile(), "a", 7) == nullptr);
        // two keys that have nothing but a gesture still swap (they are not blank)
        QVERIFY(e.setKeyAction(10, "keys", "f8", false, 1, 1).isEmpty());
        e.moveKey(10, 11);
        QVERIFY(keyOf(e.profile(), "a", 11) && keyOf(e.profile(), "a", 11)->longPress.action);
    }
    void deletingAPageClearsTheGesturesThatLeadToItAndTheyAreCounted()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(3, "goto", "c", false, 1, 1).isEmpty());
        QVERIFY(e.setKeyAction(4, "folder", "c", false, 1, 2).isEmpty());
        QVERIFY(e.setKeyAction(5, "goto", "c", false, 1).isEmpty()); // an ordinary one, for comparison
        QCOMPARE(e.pageReferences("c"), 3);
        QCOMPARE(e.removePage("c"), 3);
        QVERIFY(keyOf(e.profile(), "a", 3) == nullptr || keyOf(e.profile(), "a", 3)->longPress.isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 4) == nullptr || keyOf(e.profile(), "a", 4)->doublePress.isEmpty());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok()); // nothing points at the page that is gone
    }
    void editingASlotTellsThePanelAboutThatKeyOnly()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy rows(e.keys(), &QAbstractItemModel::dataChanged);
        QVERIFY(e.setKeyAction(6, "keys", "f5", false, 1, 1).isEmpty());
        QVERIFY(rows.count() >= 1);
        QCOMPARE(rows.last()[0].toModelIndex().row(), 6);
    }

    // --- the large cell's caption -----------------------------------------------------------------------------------
    void theLargeCellCaptionIsSetReadAndClearedLikeAnyEdit()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.largeCellText().isEmpty());
        QSignalSpy changed(&e, &ProfileEditor::settingsChanged);
        QSignalSpy dirtied(&e, &ProfileEditor::dirtyChanged);
        e.setLargeCellText("Hello KDeck");
        QCOMPARE(e.largeCellText(), QString("Hello KDeck"));
        QCOMPARE(e.profile().largeCellText, QString("Hello KDeck"));
        QVERIFY(e.dirty());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(dirtied.count(), 1);
        e.setLargeCellText("Hello KDeck"); // the same: not an edit
        QCOMPARE(changed.count(), 1);
        e.setLargeCellText({});
        QVERIFY(e.largeCellText().isEmpty());
        QVERIFY(!e.dirty()); // back to what was saved
        QCOMPARE(dirtied.count(), 2);
    }
    void aCaptionIsOneShortLineAndTheResultAlwaysValidates()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setLargeCellText("  two\nlines\tand   gaps  ");
        QCOMPARE(e.largeCellText(), QString("two lines and gaps")); // one line, single spaces, trimmed
        e.setLargeCellText(QString("a") + QChar(0x07) + QString("b") + QChar(0)); // control characters are not drawn
        QCOMPARE(e.largeCellText(), QString("a b"));
        e.setLargeCellText(QString(200, QChar('x')));
        QCOMPARE(e.largeCellText().size(), 80); // the file allows no more
        e.setLargeCellText(QString(79, QChar('x')) + QString(" tail")); // cut right after a space: no trailing blank is left
        QCOMPARE(e.largeCellText(), QString(79, QChar('x')));
        // a letter that takes two UTF-16 units must not be cut in half at the limit
        e.setLargeCellText(QString(79, QChar('x')) + QString::fromUtf8("\xF0\x9F\x98\x80") + QString("tail"));
        QVERIFY(e.largeCellText().size() <= 80);
        QVERIFY(!e.largeCellText().isEmpty() && !e.largeCellText().at(e.largeCellText().size() - 1).isHighSurrogate());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
        e.setLargeCellText("   "); // nothing but blanks is no caption
        QVERIFY(e.largeCellText().isEmpty());
    }
    void theCaptionStaysWhenAPresetOrAStudioProfileIsLoaded()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"largeCellText":"theirs","pages":[{"id":"only"}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setLargeCellText("mine");
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.loadPreset("p").isEmpty());
        QCOMPARE(e.largeCellText(), QString("mine")); // a personal setting, like the picture and the mode
    }

    // --- several looks on one key -----------------------------------------------------------------------------------
    void aKeyGetsMoreLooksAndEachHasItsOwnWordsAndPicture()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "Mic on").isEmpty());
        QVERIFY(e.setKeyIcon(3, "/on.png").isEmpty());
        QCOMPARE(e.addKeyLook(3), 1);
        QCOMPARE(e.addKeyLook(3), 2);
        QVERIFY(e.setKeyText(3, "Mic off", 1).isEmpty());
        QVERIFY(e.setKeyIcon(3, "/off.png", 1).isEmpty());
        QVERIFY(e.setKeyThemeIcon(3, "microphone-sensitivity-muted", 2).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 3);
        QVERIFY(k);
        QCOMPARE(k->text, QString("Mic on")); // its own look is untouched
        QCOMPARE(k->iconPath, QString("/on.png"));
        QCOMPARE(k->looks.size(), 2);
        QCOMPARE(k->looks[0].text, QString("Mic off"));
        QCOMPARE(k->looks[0].iconPath, QString("/off.png"));
        QVERIFY(k->looks[1].text.isEmpty());
        QCOMPARE(k->looks[1].iconPath, QString("theme:microphone-sensitivity-muted"));
        // the model, for the panel
        QCOMPARE(role(e.keys(), 3, "lookCount").toInt(), 3);
        const QVariantList looks = role(e.keys(), 3, "looks").toList();
        QCOMPARE(looks.size(), 2);
        QCOMPARE(looks[0].toMap()["text"].toString(), QString("Mic off"));
        QCOMPARE(looks[1].toMap()["iconPath"].toString(), QString("theme:microphone-sensitivity-muted"));
        QCOMPARE(role(e.keys(), 4, "lookCount").toInt(), 1);
        QVERIFY(e.dirty());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }
    void aKeyHasAtMostEightLooksAndTheLargeCellNone()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        for (int i = 1; i <= 7; ++i)
            QCOMPARE(e.addKeyLook(2), i);
        QCOMPARE(e.addKeyLook(2), -1); // an eighth
        QCOMPARE(keyOf(e.profile(), "a", 2)->looks.size(), 7);
        QCOMPARE(e.addKeyLook(13), -1);
        QVERIFY(e.setKeyText(13, "x", 1).contains("large cell"));
        QCOMPARE(e.addKeyLook(14), -1);
        QCOMPARE(e.addKeyLook(-1), -1);
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }
    void aLookThatIsNotThereCannotBeEdited()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "x").isEmpty());
        QVERIFY(!e.setKeyText(3, "y", 1).isEmpty()); // no look 2 yet
        QVERIFY(!e.setKeyIcon(3, "/y.png", 2).isEmpty());
        QVERIFY(!e.setKeyText(3, "y", -1).isEmpty());
        QCOMPARE(e.addKeyLook(3), 1);
        QVERIFY(e.setKeyText(3, "y", 1).isEmpty());
        QVERIFY(!e.setKeyText(3, "z", 2).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->text, QString("x"));
    }
    void aKeyThatOnlyHasAnExtraLookIsNotBlank()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.addKeyLook(6), 1); // an empty own look and an empty second one
        QVERIFY(e.setKeyText(6, "second", 1).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 6);
        QVERIFY2(k != nullptr, "tidy() threw the key away");
        QCOMPARE(role(e.keys(), 6, "hasContent").toBool(), true);
        // and a swap with an empty place moves it whole
        e.moveKey(6, 8);
        QVERIFY(keyOf(e.profile(), "a", 8) && keyOf(e.profile(), "a", 8)->looks.size() == 1);
        QVERIFY(keyOf(e.profile(), "a", 6) == nullptr);
    }
    void aKeyCyclesOnlyWhileItHasAnotherLook()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "x").isEmpty());
        QVERIFY(e.setKeyCycle(3, true).contains("look")); // nothing to cycle to: the reason
        QVERIFY(!keyOf(e.profile(), "a", 3)->cycle);
        QCOMPARE(e.addKeyLook(3), 1);
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        QCOMPARE(role(e.keys(), 3, "cycle").toBool(), true);
        QVERIFY(e.setKeyCycle(3, false).isEmpty());
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        // taking the last extra look away takes the cycling with it: otherwise the profile would not be valid
        QVERIFY(e.removeKeyLook(3, 1).isEmpty());
        QVERIFY(!keyOf(e.profile(), "a", 3)->cycle);
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
        QVERIFY(!e.setKeyCycle(13, true).isEmpty());
        QVERIFY(!e.setKeyCycle(99, true).isEmpty());
    }
    void aLookCanHaveABadgeThatFlashesAndOnlyAnExtraLookCan()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "Rec").isEmpty());
        QCOMPARE(e.addKeyLook(3), 1);
        QCOMPARE(e.addKeyLook(3), 2);
        QVERIFY(e.setKeyBadge(3, 1, "rec", true).isEmpty());
        QVERIFY(e.setKeyBadge(3, 2, "on").isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 3);
        QCOMPARE(k->looks[0].badge, QString("rec"));
        QVERIFY(k->looks[0].blink);
        QCOMPARE(k->looks[1].badge, QString("on"));
        QVERIFY(!k->looks[1].blink);
        QVERIFY(k->badge.isEmpty());
        const QVariantList looks = role(e.keys(), 3, "looks").toList();
        QCOMPARE(looks[0].toMap()["badge"].toString(), QString("rec"));
        QCOMPARE(looks[0].toMap()["blink"].toBool(), true);
        QCOMPARE(looks[1].toMap()["blink"].toBool(), false);
        QVERIFY(e.dirty());
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(e.profile()));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QCOMPARE(keyOf(back.profile, "a", 3)->looks[0].badge, QString("rec"));
        // clearing the badge stops the flashing; a flash needs a badge
        QVERIFY(e.setKeyBadge(3, 1, "", true).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 3)->looks[0].badge.isEmpty() && !keyOf(e.profile(), "a", 3)->looks[0].blink);
        // what cannot be done says why, and changes nothing
        QVERIFY(!e.setKeyBadge(3, 0, "rec").isEmpty());     // the key's own look
        QVERIFY(!e.setKeyBadge(3, 5, "rec").isEmpty());     // a look that is not there
        QVERIFY(!e.setKeyBadge(13, 1, "rec").isEmpty());    // the large cell
        QVERIFY(!e.setKeyBadge(3, 1, "green").isEmpty());   // not a badge
        QVERIFY(!e.setKeyBadge(3, 2, "REC").isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks[1].badge, QString("on"));
    }
    void removingTheOwnLookKeepsTheKeysFaceWhenTheNextLookIsOnlyABadge()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "Rec").isEmpty());
        QVERIFY(e.setKeyIcon(3, "/own.png").isEmpty());
        e.addKeyLook(3);
        QVERIFY(e.setKeyBadge(3, 1, "rec", true).isEmpty());
        QVERIFY(e.removeKeyLook(3, 0).isEmpty()); // the badge look was only the key with a badge: the key stays as it was
        QCOMPARE(keyOf(e.profile(), "a", 3)->text, QString("Rec"));
        QCOMPARE(keyOf(e.profile(), "a", 3)->iconPath, QString("/own.png"));
        QVERIFY(keyOf(e.profile(), "a", 3)->looks.isEmpty());
        // while a look with a face of its own, badge or not, takes the place as before
        e.addKeyLook(3);
        QVERIFY(e.setKeyText(3, "Live", 1).isEmpty());
        QVERIFY(e.setKeyBadge(3, 1, "live").isEmpty());
        QVERIFY(e.removeKeyLook(3, 0).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->text, QString("Live"));
    }
    void aLookIsRemovedAndTheOthersCloseUp()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "one").isEmpty());
        e.addKeyLook(3);
        e.addKeyLook(3);
        QVERIFY(e.setKeyText(3, "two", 1).isEmpty());
        QVERIFY(e.setKeyText(3, "three", 2).isEmpty());
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        QVERIFY(e.removeKeyLook(3, 1).isEmpty()); // "two" goes
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks.size(), 1);
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks[0].text, QString("three"));
        QVERIFY(keyOf(e.profile(), "a", 3)->cycle); // one extra look is left: still cycles
        // the key's own look can go too: the next one takes its place, words and picture
        e.addKeyLook(3);
        QVERIFY(e.setKeyText(3, "four", 2).isEmpty());
        QVERIFY(e.setKeyIcon(3, "/three.png", 1).isEmpty());
        QVERIFY(e.setKeyIcon(3, "/four.png", 2).isEmpty());
        QVERIFY(e.setKeyIcon(3, "/own.png").isEmpty());
        QVERIFY(e.removeKeyLook(3, 0).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->text, QString("three"));
        QCOMPARE(keyOf(e.profile(), "a", 3)->iconPath, QString("/three.png"));
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks.size(), 1);
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks[0].text, QString("four"));
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks[0].iconPath, QString("/four.png"));
        // a look that is not there cannot be removed, on a key that has looks
        QVERIFY(!e.removeKeyLook(3, 5).isEmpty());
        QVERIFY(!e.removeKeyLook(3, -1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks.size(), 1);
        // a middle look goes and the ones around it stay in order
        e.addKeyLook(3);
        e.addKeyLook(3);
        QVERIFY(e.setKeyText(3, "five", 2).isEmpty());
        QVERIFY(e.setKeyText(3, "six", 3).isEmpty());
        QVERIFY(e.removeKeyLook(3, 2).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks.size(), 2);
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks[0].text, QString("four"));
        QCOMPARE(keyOf(e.profile(), "a", 3)->looks[1].text, QString("six"));
        QVERIFY(e.removeKeyLook(3, 2).isEmpty());
        // a key with one look has nothing to remove
        QVERIFY(e.removeKeyLook(3, 1).isEmpty());
        QVERIFY(!e.removeKeyLook(3, 0).isEmpty());
        QVERIFY(!e.removeKeyLook(3, 5).isEmpty());
        QVERIFY(!e.removeKeyLook(99, 1).isEmpty());
    }
    void clearingAKeyTakesItsLooksWithIt()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.addKeyLook(3);
        QVERIFY(e.setKeyText(3, "x", 1).isEmpty());
        e.clearKey(3);
        QVERIFY(keyOf(e.profile(), "a", 3) == nullptr);
        QVERIFY(!e.dirty());
    }
    void editingALookTellsThePanelAboutThatKeyOnly()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy rows(e.keys(), &QAbstractItemModel::dataChanged);
        e.addKeyLook(5);
        QVERIFY(rows.count() >= 1);
        QCOMPARE(rows.last()[0].toModelIndex().row(), 5);
    }

    // --- OBS keys -------------------------------------------------------------------------------------------------------
    void obsKindsAreChosenLikeAnyOtherAndTheModelShowsThem()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        for (const char *op : {"record", "stream", "virtualcam", "studiomode"}) {
            const QString kind = QStringLiteral("obs-") + op;
            QVERIFY2(e.setKeyAction(2, kind, "", false, 1).isEmpty(), op);
            const DeckKeySpec *k = keyOf(e.profile(), "a", 2);
            QVERIFY(k && k->action);
            QCOMPARE(k->action->type, Action::Obs);
            QCOMPARE(Action::obsOpName(k->action->obsOp), QString(op));
            QCOMPARE(role(e.keys(), 2, "kind").toString(), kind);
            QCOMPARE(role(e.keys(), 2, "actionText").toString(), QString());
            QVERIFY(role(e.keys(), 2, "summary").toString().startsWith("OBS: "));
        }
        QVERIFY(e.setKeyAction(2, "obs-scene", "  Game  ", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 2)->action->target, QString("Game"));
        QCOMPARE(role(e.keys(), 2, "kind").toString(), QString("obs-scene"));
        QCOMPARE(role(e.keys(), 2, "actionText").toString(), QString("Game"));
        QCOMPARE(role(e.keys(), 2, "summary").toString(), QString("OBS: scene Game"));
        QVERIFY(e.setKeyAction(2, "obs-mute", "Mic", false, 1).isEmpty());
        QCOMPARE(role(e.keys(), 2, "summary").toString(), QString("OBS: toggle mute of Mic"));
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }
    void anObsKeyThatCannotBeUsedIsRefusedWithTheReasonAndNothingChanges()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(2, "keys", "ctrl+z", false, 1).isEmpty());
        const QString before = QString::fromUtf8(DeckStore::serializeProfile(e.profile()));
        QVERIFY(e.setKeyAction(2, "obs-scene", "", false, 1).contains("scene"));
        QVERIFY(e.setKeyAction(2, "obs-mute", "   ", false, 1).contains("input"));
        QVERIFY(e.setKeyAction(2, "obs-scene", QString(Action::maxObsNameLength() + 1, QLatin1Char('x')), false, 1).contains(QString::number(Action::maxObsNameLength())));
        QVERIFY(!e.setKeyAction(2, "obs-scene", "a\nb", false, 1).isEmpty());
        QVERIFY(e.setKeyAction(2, "obs-replay", "", false, 1).contains("obs-replay"));
        QVERIFY(e.setKeyAction(2, "obs-", "", false, 1).contains("obs-"));
        QCOMPARE(QString::fromUtf8(DeckStore::serializeProfile(e.profile())), before);
        QVERIFY(e.setKeyAction(2, "obs-record", "", true, 1).isEmpty()); // a hold asked for is ignored: an OBS action is never held
        QVERIFY2(!keyOf(e.profile(), "a", 2)->action->hold, "an OBS action is never held");
    }
    void obsActionsWorkOnTheLongAndTheDoublePressToo()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(2, "obs-record", "", false, 1, 1).isEmpty());
        QVERIFY(e.setKeyAction(2, "obs-scene", "Game", false, 1, 2).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 2);
        QCOMPARE(k->longPress.action->obsOp, Action::ObsRecord);
        QCOMPARE(k->doublePress.action->obsOp, Action::ObsScene);
        QCOMPARE(role(e.keys(), 2, "longKind").toString(), QString("obs-record"));
        QCOMPARE(role(e.keys(), 2, "doubleKind").toString(), QString("obs-scene"));
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }
    // A key that follows OBS shows OBS's state, so pressing it must not also move its look (the store refuses that combination).
    // The ops with a second name need a way to give it, and every op has a kind of its own.
    void everyObsOpIsAKindAndASourceTakesItsSceneToo()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        for (const char *kind : {"obs-replaybuffer", "obs-savereplay", "obs-transition", "obs-screenshot"}) {
            QVERIFY2(e.setKeyObsAction(2, kind, {}, {}).isEmpty(), kind);
            QCOMPARE(role(e.keys(), 2, "kind").toString(), QString(kind));
        }
        for (const char *kind : {"obs-scenetransition", "obs-previewscene", "obs-scenecollection", "obs-profile"}) {
            QVERIFY2(e.setKeyObsAction(2, kind, "Name", {}).isEmpty(), kind);
            QCOMPARE(role(e.keys(), 2, "kind").toString(), QString(kind));
            QCOMPARE(role(e.keys(), 2, "actionText").toString(), QString("Name"));
            QVERIFY(e.keyObsScene(2).isEmpty());
        }
        QVERIFY(!e.setKeyObsAction(2, "obs-profile", "", {}).isEmpty()); // a name is needed
        // a source: its name and its scene
        QVERIFY(e.setKeyObsAction(2, "obs-source", "Webcam", "Game").isEmpty());
        QCOMPARE(role(e.keys(), 2, "kind").toString(), QString("obs-source"));
        QCOMPARE(role(e.keys(), 2, "actionText").toString(), QString("Webcam"));
        QCOMPARE(e.keyObsScene(2), QString("Game"));
        QCOMPARE(role(e.keys(), 2, "summary").toString(), QString("OBS: show or hide Webcam in Game"));
        const QString before = QString::fromUtf8(DeckStore::serializeProfile(e.profile()));
        const QString noScene = e.setKeyObsAction(2, "obs-source", "Webcam", "  ");
        QVERIFY2(noScene.contains("scene", Qt::CaseInsensitive), qPrintable(noScene));
        QVERIFY(e.setKeyObsAction(2, "obs-source", "", "Game").contains("source", Qt::CaseInsensitive));
        QVERIFY(e.setKeyObsAction(2, "obs-nothing", "x", "y").contains("obs-nothing"));
        QCOMPARE(QString::fromUtf8(DeckStore::serializeProfile(e.profile())), before); // refused: nothing changed
        // the gesture slots take them too, each with its own scene
        QVERIFY(e.setKeyObsAction(2, "obs-source", "Mic cam", "Talk", 1).isEmpty());
        QCOMPARE(e.keyObsScene(2, 1), QString("Talk"));
        QCOMPARE(e.keyObsScene(2, 0), QString("Game"));
        QVERIFY(e.keyObsScene(2, 2).isEmpty());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
        // setKeyAction still reaches the ops that take one name
        QVERIFY(e.setKeyAction(3, "obs-scenecollection", "Main", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->obsOp, Action::ObsSceneCollection);
    }
    // A momentary action has no state to show, so such a key may cycle; the others may not.
    void aMomentaryObsKeyMayCycleAndOneThatShowsStateMayNot()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "x").isEmpty());
        QCOMPARE(e.addKeyLook(3), 1);
        for (const char *kind : {"obs-savereplay", "obs-transition", "obs-screenshot"}) {
            QVERIFY2(e.setKeyObsAction(3, kind, {}, {}).isEmpty(), kind);
            QVERIFY2(e.setKeyCycle(3, true).isEmpty(), kind);
            QVERIFY(keyOf(e.profile(), "a", 3)->cycle);
            QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
            QVERIFY(e.setKeyCycle(3, false).isEmpty());
        }
        QVERIFY(e.setKeyObsAction(3, "obs-savereplay", {}, {}).isEmpty());
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        // a state-showing action cannot be put on a key that cycles, nor can a key with one cycle
        QVERIFY(e.setKeyObsAction(3, "obs-replaybuffer", {}, {}).contains("OBS"));
        QVERIFY(e.setKeyObsAction(3, "obs-source", "Cam", "Game").contains("OBS"));
        QVERIFY(keyOf(e.profile(), "a", 3)->action->obsOp == Action::ObsSaveReplay);
        QVERIFY(e.setKeyCycle(3, false).isEmpty());
        QVERIFY(e.setKeyObsAction(3, "obs-replaybuffer", {}, {}).isEmpty());
        QVERIFY(e.setKeyCycle(3, true).contains("OBS"));
    }
    // --- the system's audio keys ----------------------------------------------------------------------------------------------------
    void aKeyCanMuteTheMicrophoneOrTheSpeakersAndTheEditorReadsItBack()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(3, "audio-micmute", "", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->type, Action::Audio);
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->audioOp, Action::AudioMicMute);
        QCOMPARE(role(e.keys(), 3, "kind").toString(), QString("audio-micmute"));
        QVERIFY(e.setKeyAction(3, "audio-speakermute", "left over text", false, 1).isEmpty()); // there is no text for it: dropped
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->audioOp, Action::AudioSpeakerMute);
        QCOMPARE(role(e.keys(), 3, "kind").toString(), QString("audio-speakermute"));
        QCOMPARE(role(e.keys(), 3, "actionText").toString(), QString()); // nothing to type
        QVERIFY(e.setKeyAction(4, "audio-micmute", "", false, 1, 1).isEmpty()); // on the long press too
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
        QVERIFY(!e.setKeyAction(3, "audio-volume", "", false, 1).isEmpty()); // not one of ours
        QVERIFY(!e.setKeyAction(3, "audio-", "", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->audioOp, Action::AudioSpeakerMute); // refused edits change nothing
        QVERIFY(e.setKeyAction(3, "none", "", false, 1).isEmpty());
        QVERIFY(!keyOf(e.profile(), "a", 3)); // a key with nothing on it is not kept
    }
    void aKeyThatMutesTheSystemShowsItsStateSoItCannotAlsoCycle()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "Mic").isEmpty());
        QCOMPARE(e.addKeyLook(3), 1);
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        const QString why = e.setKeyAction(3, "audio-micmute", "", false, 1);
        QVERIFY2(!why.isEmpty() && why.contains("state"), qPrintable(why));
        QVERIFY(!keyOf(e.profile(), "a", 3)->action);
        QVERIFY(e.setKeyAction(3, "audio-micmute", "", false, 1, 1).isEmpty()); // the long press shows nothing
        QVERIFY(e.setKeyCycle(3, false).isEmpty());
        QVERIFY(e.setKeyAction(3, "audio-micmute", "", false, 1).isEmpty());
        const QString why2 = e.setKeyCycle(3, true);
        QVERIFY2(!why2.isEmpty() && why2.contains("state"), qPrintable(why2));
        QVERIFY(!keyOf(e.profile(), "a", 3)->cycle);
    }
    void aKeyThatControlsObsAndACyclingKeyAreNotTheSameKey()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(3, "x").isEmpty());
        QCOMPARE(e.addKeyLook(3), 1);
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        // a cycling key cannot be given an OBS action on its normal press...
        const QString why = e.setKeyAction(3, "obs-record", "", false, 1);
        QVERIFY2(why.contains("OBS"), qPrintable(why));
        QVERIFY(!keyOf(e.profile(), "a", 3)->action);
        QVERIFY(keyOf(e.profile(), "a", 3)->cycle);
        // ...but may have one on the long press, which shows nothing
        QVERIFY(e.setKeyAction(3, "obs-record", "", false, 1, 1).isEmpty());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
        // and an OBS key cannot be made to cycle
        QVERIFY(e.setKeyCycle(3, false).isEmpty());
        QVERIFY(e.setKeyAction(3, "obs-stream", "", false, 1).isEmpty());
        const QString why2 = e.setKeyCycle(3, true);
        QVERIFY2(!why2.isEmpty() && why2.contains("OBS"), qPrintable(why2));
        QVERIFY(!keyOf(e.profile(), "a", 3)->cycle);
        // taking the OBS action off makes cycling possible again
        QVERIFY(e.setKeyAction(3, "none", "", false, 1).isEmpty());
        QVERIFY(e.setKeyCycle(3, true).isEmpty());
        QVERIFY(DeckStore::parseProfile(DeckStore::serializeProfile(e.profile())).ok());
    }

    void outOfRangeSettingsAreClamped()
    {
        ProfileEditor e;
        e.setBrightness(500);
        QCOMPARE(e.brightness(), 100);
        e.setBrightness(-5);
        QCOMPARE(e.brightness(), 0);
        e.setFontSize(0);
        QCOMPARE(e.profile().labelStyle.size, 1);
        e.setFontSize(999);
        QCOMPARE(e.profile().labelStyle.size, 200);
        e.setLargeCellLabelSize(0);
        QCOMPARE(e.largeCellLabelSize(), 1);
        e.setLargeCellLabelSize(999);
        QCOMPARE(e.largeCellLabelSize(), 200);
        e.setLabelInset(-4);
        QCOMPARE(e.labelInset(), 0);
        e.setLabelInset(200);
        QCOMPARE(e.labelInset(), 80);
    }
    void theResultAlwaysValidates()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(1);
        e.setWrap(true);
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }

    // --- pages -----------------------------------------------------------------------------
    void aNewPageGetsAGeneratedUniqueIdAndAName()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        const QString one = e.addPage("Games");
        const QString two = e.addPage("Games");
        QVERIFY(!one.isEmpty());
        QVERIFY(one != two);
        QVERIFY(one != "a" && one != "b" && one != "c");
        QCOMPARE(e.profile().pages.size(), 5);
        QCOMPARE(e.profile().page(one)->name, QString("Games"));
        QVERIFY(e.dirty());
        QCOMPARE(e.selectedPage(), two); // the new page is selected for editing
    }
    void aBlankNameGetsADefault()
    {
        ProfileEditor e;
        const QString id = e.addPage("   ");
        QVERIFY(!e.profile().page(id)->name.trimmed().isEmpty());
    }
    void renamingChangesTheNameNeverTheId()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.renamePage("b", "Work"));
        QCOMPARE(e.profile().page("b")->name, QString("Work"));
        QVERIFY(e.profile().page("b")->id == "b");
        QVERIFY(!e.renamePage("nope", "x"));
        QVERIFY(e.renamePage("c", "  Spaced out  "));
        QCOMPARE(e.profile().page("c")->name, QString("Spaced out"));
    }
    void removingAPageRemovesItAndFixesWhatPointedAtIt()
    {
        DeckProfile p = baseProfile();
        NavAction go;
        go.op = NavAction::Goto;
        go.page = "b";
        NavAction folder = go;
        folder.op = NavAction::Folder;
        DeckKeySpec k1;
        k1.index = 1;
        k1.text = "go";
        k1.nav = go;
        DeckKeySpec k2;
        k2.index = 2;
        k2.nav = folder;
        NavAction next;
        next.op = NavAction::Next;
        DeckKeySpec k3;
        k3.index = 3;
        k3.nav = next;
        p.pages[0].keys += {k1, k2, k3};
        ProfileEditor e;
        e.setBase(p);
        QCOMPARE(e.removePage("b"), 2); // two keys pointed at it
        QVERIFY(!e.profile().page("b"));
        QVERIFY(keyOf(e.profile(), "a", 1) != nullptr);
        QVERIFY(!keyOf(e.profile(), "a", 1)->nav); // no longer navigates
        QCOMPARE(keyOf(e.profile(), "a", 1)->text, QString("go")); // but keeps its label
        QVERIFY(keyOf(e.profile(), "a", 2) == nullptr); // nothing left on it: tidied away
        QVERIFY(keyOf(e.profile(), "a", 3)->nav.has_value()); // next has no target and stays
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void removingTheStartPageMovesTheStart()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.removePage("a"), 0);
        QCOMPARE(e.profile().start, QString("b"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void theLastPageCannotBeRemoved()
    {
        ProfileEditor e;
        QCOMPARE(e.removePage("main"), -1);
        QCOMPARE(e.profile().pages.size(), 1);
        e.setBase(baseProfile());
        QCOMPARE(e.removePage("zzz"), -1);
    }
    void removingTheSelectedPageSelectsANeighbour()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.selectPage("b");
        e.removePage("b");
        QCOMPARE(e.selectedPage(), QString("c")); // the page that took its place
        e.removePage("c");                        // the last one: the one before it
        QCOMPARE(e.selectedPage(), QString("a"));
    }
    void pagesCanBeReordered()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.movePage(0, 2);
        QCOMPARE(e.profile().pages[0].id, QString("b"));
        QCOMPARE(e.profile().pages[2].id, QString("a"));
        e.movePage(2, 0);
        QVERIFY(e.profile() == baseProfile());
        QVERIFY(!e.dirty());
        e.movePage(0, 9); // out of range: ignored
        e.movePage(-1, 0);
        QVERIFY(e.profile() == baseProfile());
    }
    void theStartPageMustExist()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setStartPage("c"));
        QCOMPARE(e.profile().start, QString("c"));
        QVERIFY(!e.setStartPage("zzz"));
        QCOMPARE(e.profile().start, QString("c"));
    }
    void selectingAnUnknownPageIsIgnored()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.selectPage("zzz");
        QCOMPARE(e.selectedPage(), QString("a"));
        QSignalSpy sel(&e, &ProfileEditor::selectedPageChanged);
        e.selectPage("c");
        QCOMPARE(sel.count(), 1);
        e.selectPage("c");
        QCOMPARE(sel.count(), 1);
    }
    void pagesModelListsPagesWithNameStartAndKeyCount()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        auto *m = e.pages();
        QCOMPARE(m->rowCount(), 3);
        QCOMPARE(role(m, 0, "pageId").toString(), QString("a"));
        QCOMPARE(role(m, 1, "name").toString(), QString("B page"));
        QCOMPARE(role(m, 0, "isStart").toBool(), true);
        QCOMPARE(role(m, 1, "isStart").toBool(), false);
        QCOMPARE(role(m, 2, "keyCount").toInt(), 1);
        e.setStartPage("c");
        QCOMPARE(role(m, 2, "isStart").toBool(), true);
        QCOMPARE(role(m, 0, "isStart").toBool(), false);
        e.setKeyText(5, "x");
        QCOMPARE(role(m, 0, "keyCount").toInt(), 2);
    }

    // A reset destroys the rows a view is showing (flicker, lost focus, dangling items), so it is only for real structure changes.
    void selectingRenamingAndRestartingDoNotResetThePagesModel()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy reset(e.pages(), &QAbstractItemModel::modelReset);
        QSignalSpy changed(e.pages(), &QAbstractItemModel::dataChanged);
        e.selectPage("c");
        QVERIFY(changed.count() >= 1);
        e.renamePage("b", "Bee");
        e.setStartPage("b");
        e.setKeyText(4, "x");
        e.setBrightness(3);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(role(e.pages(), 1, "name").toString(), QString("Bee"));
        QCOMPARE(role(e.pages(), 2, "isSelected").toBool(), true);
    }
    void addingRemovingAndMovingPagesResetThePagesModel()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy reset(e.pages(), &QAbstractItemModel::modelReset);
        e.addPage("x");
        QCOMPARE(reset.count(), 1);
        e.movePage(0, 1);
        QCOMPARE(reset.count(), 2);
        e.removePage("b");
        QCOMPARE(reset.count(), 3);
        QCOMPARE(e.pages()->rowCount(), 3);
    }
    void editingSharedSettingsLeavesBothModelsAlone()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy kr(e.keys(), &QAbstractItemModel::modelReset);
        QSignalSpy kc(e.keys(), &QAbstractItemModel::dataChanged);
        QSignalSpy pc(e.pages(), &QAbstractItemModel::dataChanged);
        e.setBrightness(7);
        e.setWrap(true);
        e.setFontSize(12);
        QCOMPARE(kr.count() + kc.count() + pc.count(), 0);
    }
    void editingOneKeyOnlyChangesThatCell()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy kr(e.keys(), &QAbstractItemModel::modelReset);
        QSignalSpy kc(e.keys(), &QAbstractItemModel::dataChanged);
        e.setKeyText(6, "x");
        QCOMPARE(kr.count(), 0);
        QCOMPARE(kc.count(), 1);
        QCOMPARE(kc[0][0].value<QModelIndex>().row(), 6);
    }

    // --- keys model ------------------------------------------------------------------------
    void theKeysModelHasFourteenCellsInOrder()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        auto *m = e.keys();
        QCOMPARE(m->rowCount(), 14);
        for (int i = 0; i < 14; ++i)
            QCOMPARE(role(m, i, "keyIndex").toInt(), i);
        QCOMPARE(role(m, 0, "text").toString(), QString("a"));
        QCOMPARE(role(m, 1, "text").toString(), QString());
        QCOMPARE(role(m, 13, "isLarge").toBool(), true);
        QCOMPARE(role(m, 12, "isLarge").toBool(), false);
    }
    void theKeysFollowTheSelectedPage()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.selectPage("c");
        QCOMPARE(role(e.keys(), 0, "text").toString(), QString("c"));
        e.selectPage("b");
        QCOMPARE(role(e.keys(), 0, "text").toString(), QString("b"));
    }
    void editingAKeyUpdatesTheModelAndAnnouncesIt()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy changed(e.keys(), &QAbstractItemModel::dataChanged);
        QSignalSpy reset(e.keys(), &QAbstractItemModel::modelReset);
        QVERIFY(e.setKeyText(4, "Hello").isEmpty());
        QVERIFY(changed.count() + reset.count() >= 1);
        QCOMPARE(role(e.keys(), 4, "text").toString(), QString("Hello"));
    }

    // --- key text and icon -----------------------------------------------------------------
    void keyTextIsStoredOnTheSelectedPageOnly()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.selectPage("b");
        QVERIFY(e.setKeyText(6, "Six").isEmpty());
        QCOMPARE(keyOf(e.profile(), "b", 6)->text, QString("Six"));
        QVERIFY(keyOf(e.profile(), "a", 6) == nullptr);
    }
    void clearingTextAndIconAndActionRemovesTheKeyEntry()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setKeyText(0, "");
        QVERIFY(keyOf(e.profile(), "a", 0) == nullptr);
        QVERIFY(e.dirty());
        e.setKeyText(0, "a");
        QVERIFY(!e.dirty()); // exactly as it was
    }
    void theLargeCellTakesALabelButNoIcon()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(13, "Next >").isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 13)->text, QString("Next >"));
        QCOMPARE(role(e.keys(), 13, "text").toString(), QString("Next >"));
        QVERIFY(e.dirty());
        QVERIFY(!e.setKeyIcon(13, "/x.png").isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 13)->iconPath.isEmpty());
    }
    void keyIndexesOutOfRangeAreRefused()
    {
        ProfileEditor e;
        QVERIFY(!e.setKeyText(-1, "x").isEmpty());
        QVERIFY(!e.setKeyText(14, "x").isEmpty());
        QVERIFY(!e.setKeyAction(14, "next", "", false, 1).isEmpty());
        QVERIFY(!e.dirty());
    }
    void anIconPathIsStoredAndCanBeCleared()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyIcon(2, "/icons/x.png").isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 2)->iconPath, QString("/icons/x.png"));
        QCOMPARE(role(e.keys(), 2, "iconPath").toString(), QString("/icons/x.png"));
        QVERIFY(e.setKeyIcon(2, "").isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 2) == nullptr);
    }
    void clearKeyRemovesEverythingOnIt()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setKeyAction(0, "keys", "ctrl+z", false, 1);
        e.clearKey(0);
        QVERIFY(keyOf(e.profile(), "a", 0) == nullptr);
    }
    void draggingAKeySwapsItWithTheOneItLandsOn()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyText(0, "Undo").isEmpty());
        QVERIFY(e.setKeyIcon(0, "theme:edit-undo").isEmpty());
        QVERIFY(e.setKeyAction(0, "keys", "ctrl+z", false, 1).isEmpty());
        QVERIFY(e.setKeyText(4, "Next").isEmpty());
        QVERIFY(e.setKeyAction(4, "next", "", false, 1).isEmpty());
        e.moveKey(0, 4);
        QCOMPARE(keyOf(e.profile(), "a", 4)->text, QString("Undo"));
        QCOMPARE(keyOf(e.profile(), "a", 4)->iconPath, QString("theme:edit-undo"));
        QVERIFY(keyOf(e.profile(), "a", 4)->action);
        QCOMPARE(keyOf(e.profile(), "a", 0)->text, QString("Next"));
        QVERIFY(keyOf(e.profile(), "a", 0)->nav);
        QCOMPARE(role(e.keys(), 4, "text").toString(), QString("Undo"));
        QCOMPARE(role(e.keys(), 0, "text").toString(), QString("Next"));
        QVERIFY(e.dirty());
        QCOMPARE(keyOf(e.profile(), "b", 0)->text, QString("b")); // the other page stays put
    }
    void draggingOntoAnEmptySlotMovesTheKey()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.moveKey(0, 7);
        QVERIFY(keyOf(e.profile(), "a", 0) == nullptr);
        QCOMPARE(keyOf(e.profile(), "a", 7)->text, QString("a"));
    }
    void draggingAnEmptyKeyOrTheLargeCellDoesNothing()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.moveKey(2, 3);
        e.moveKey(0, 13);
        e.moveKey(13, 0);
        e.moveKey(0, 0);
        e.moveKey(-1, 1);
        QCOMPARE(keyOf(e.profile(), "a", 0)->text, QString("a"));
        QVERIFY(!e.dirty());
    }

    // --- presets --------------------------------------------------------------------------------
    static void writePreset(const QString &dir, const QString &id, const QByteArray &json)
    {
        QDir().mkpath(dir);
        QFile f(dir + "/" + id + ".json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(json);
    }
    void presetsAreListedForTheUi()
    {
        QTemporaryDir d;
        writePreset(d.path(), "b", R"({"version":2,"name":"Beta","description":"second","pages":[{"id":"x"}]})");
        writePreset(d.path(), "a", R"({"version":2,"name":"Alpha","pages":[{"id":"x"}]})");
        ProfileEditor e;
        e.setPresetStore(PresetStore({d.path()}));
        const QVariantList l = e.presets();
        QCOMPARE(l.size(), 2);
        QCOMPARE(l[0].toMap().value("id").toString(), QString("a"));
        QCOMPARE(l[0].toMap().value("name").toString(), QString("Alpha"));
        QCOMPARE(l[1].toMap().value("description").toString(), QString("second"));
    }
    // --- per-application pages ----------------------------------------------------------------------
    void removingAPageDropsTheRulesThatPointedAtItSoTheFileStaysValid()
    {
        DeckProfile p = baseProfile();
        p.apps = {{"org.kde.kdenlive", {}, "b"}, {"firefox", "Jira", "a"}, {{}, "Onshape", "b"}};
        ProfileEditor e;
        e.setBase(p);
        e.removePage("b");
        QCOMPARE(e.profile().apps.size(), 1);
        QCOMPARE(e.profile().apps[0].app, QString("firefox"));
        const auto back = DeckStore::parseProfile(e.toJson().toUtf8());
        QVERIFY2(back.ok(), qPrintable(back.error));
        QCOMPARE(back.profile.apps.size(), 1);
    }
    void rulesSurviveEditsThatAreNotAboutPages()
    {
        DeckProfile p = baseProfile();
        p.apps = {{"org.kde.kdenlive", {}, "b"}};
        ProfileEditor e;
        e.setBase(p);
        e.setBrightness(33);
        e.removePage("a");
        QCOMPARE(e.profile().apps.size(), 1);
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).profile.apps == p.apps);
    }
    void loadingAPresetDropsTheRulesBecauseThePagesAreNew()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"one"},{"id":"two"}]})");
        DeckProfile p = baseProfile();
        p.apps = {{"org.kde.kdenlive", {}, "b"}};
        ProfileEditor e;
        e.setBase(p);
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.loadPreset("p").isEmpty(), "load");
        QVERIFY(e.profile().apps.isEmpty());
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    // A profile that comes with rules of its own (the ready-made Meetings one has pages that appear by themselves) keeps them: they name its own pages.
    // The rules of the profile that was there are gone with its pages.
    void aPresetKeepsItsOwnRulesWhenLoadedAndTheOldOnesGo()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"start":"one","pages":[{"id":"one"},{"id":"two"}],
            "apps":[{"app":"slack","page":"two"},{"title":"Meet - ","page":"one"}]})");
        DeckProfile p = baseProfile();
        p.apps = {{"org.kde.kdenlive", {}, "b"}};
        ProfileEditor e;
        e.setBase(p);
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.loadPreset("p").isEmpty(), "load");
        QCOMPARE(e.profile().apps.size(), 2);
        QCOMPARE(e.profile().apps[0].app, QString("slack"));
        QCOMPARE(e.profile().apps[0].page, QString("two"));
        QCOMPARE(e.profile().apps[1].title, QString("Meet - "));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void addedPagesBringTheirRulesAfterTheUsersAndFollowThePagesNewIds()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"start":"a","pages":[{"id":"a"},{"id":"z"}],
            "apps":[{"app":"slack","page":"a"},{"title":"Teams","page":"z"}]})");
        DeckProfile p = baseProfile(); // has a page "a" already: the new one becomes "a-2"
        p.apps = {{"firefox", {}, "b"}};
        ProfileEditor e;
        e.setBase(p);
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.addPreset("p").isEmpty(), "add");
        QCOMPARE(e.profile().apps.size(), 3);
        QCOMPARE(e.profile().apps[0].app, QString("firefox")); // theirs first, and unchanged
        QCOMPARE(e.profile().apps[0].page, QString("b"));
        QCOMPARE(e.profile().apps[1].app, QString("slack"));
        QCOMPARE(e.profile().apps[1].page, QString("a-2")); // the page it names is the added one, under its new id
        QCOMPARE(e.profile().apps[2].title, QString("Teams"));
        QCOMPARE(e.profile().apps[2].page, QString("z"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void addingRulesThatDoNotFitIsRefusedAndChangesNothing()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"n"}],"apps":[{"app":"slack","page":"n"}]})");
        DeckProfile p = baseProfile();
        for (int i = 0; i < DeckStore::MaxAppRules; ++i)
            p.apps.append({QString("app%1").arg(i), {}, "a"});
        ProfileEditor e;
        e.setBase(p);
        e.setPresetStore(PresetStore({d.path()}));
        const QString why = e.addPreset("p");
        QVERIFY2(why.contains("rules"), qPrintable(why));
        QCOMPARE(e.profile().pages.size(), 3); // nothing was added
        QCOMPARE(e.profile().apps.size(), DeckStore::MaxAppRules);
    }
    // --- per-application rules: the editing side ------------------------------------------------------
    void aRuleIsAddedForTheChosenPageAndTheListFollows()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy reset(e.rules(), &QAbstractItemModel::modelReset);
        QVERIFY(!e.dirty());
        QCOMPARE(e.addRule("  org.kde.kdenlive ", "", "b"), QString());
        QCOMPARE(e.profile().apps.size(), 1);
        QCOMPARE(e.profile().apps[0].app, QString("org.kde.kdenlive")); // trimmed
        QCOMPARE(e.profile().apps[0].page, QString("b"));
        QCOMPARE(reset.count(), 1);
        QVERIFY(e.dirty());
        QCOMPARE(e.rules()->rowCount(), 1);
        QCOMPARE(role(e.rules(), 0, "app").toString(), QString("org.kde.kdenlive"));
        QCOMPARE(role(e.rules(), 0, "page").toString(), QString("b"));
        QCOMPARE(role(e.rules(), 0, "pageName").toString(), e.pageName("b"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
        // no page given: the page being edited
        e.selectPage("b");
        QCOMPARE(e.addRule("firefox", "Jira", ""), QString());
        QCOMPARE(e.profile().apps[1].page, QString("b"));
        QCOMPARE(e.profile().apps[1].title, QString("Jira"));
    }
    void aRuleThatWouldMakeTheFileInvalidIsRefusedAndNothingChanges()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QSignalSpy reset(e.rules(), &QAbstractItemModel::modelReset);
        QVERIFY(!e.addRule("", "", "a").isEmpty());
        QVERIFY(!e.addRule("   ", " ", "a").isEmpty());
        QVERIFY(!e.addRule("x", "", "no-such-page").isEmpty());
        QVERIFY(!e.addRule(QString(201, 'x'), "", "a").isEmpty());
        QVERIFY(!e.addRule("x", QString(201, 'y'), "a").isEmpty());
        QVERIFY(e.addRule(QString(200, 'x'), QString(200, 'y'), "a").isEmpty()); // the limit itself is fine
        e.removeRule(0);
        QVERIFY(e.profile().apps.isEmpty());
        QVERIFY(!e.dirty());
        QCOMPARE(reset.count(), 2); // the add and the remove only
        for (int i = 0; i < DeckStore::MaxAppRules; ++i)
            QCOMPARE(e.addRule(QString("app%1").arg(i), "", "a"), QString());
        QVERIFY(e.addRule("one-too-many", "", "a").contains("64"));
        QCOMPARE(e.profile().apps.size(), DeckStore::MaxAppRules);
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void changingARuleKeepsTheRowsAndRefusesWhatIsInvalid()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.addRule("kate", "", "a");
        e.addRule("dolphin", "", "a");
        QSignalSpy reset(e.rules(), &QAbstractItemModel::modelReset);
        QSignalSpy changed(e.rules(), &QAbstractItemModel::dataChanged);
        QCOMPARE(e.setRule(1, "org.kde.dolphin", "Home", "b"), QString());
        QCOMPARE(e.profile().apps[1].app, QString("org.kde.dolphin"));
        QCOMPARE(e.profile().apps[1].title, QString("Home"));
        QCOMPARE(e.profile().apps[1].page, QString("b"));
        QCOMPARE(reset.count(), 0); // typing in a row must not rebuild the list under the cursor
        QVERIFY(changed.count() >= 1);
        QCOMPARE(e.profile().apps[0].app, QString("kate")); // the other row is untouched
        // changing only the application keeps the title and the page
        QCOMPARE(e.setRuleApp(1, "konsole"), QString());
        QCOMPARE(e.profile().apps[1].app, QString("konsole"));
        QCOMPARE(e.profile().apps[1].title, QString("Home"));
        QCOMPARE(e.profile().apps[1].page, QString("b"));
        QVERIFY(!e.setRuleApp(7, "x").isEmpty());
        // clearing the application is fine while there is a title (a rule for any application), not when there is none
        QCOMPARE(e.setRuleApp(1, ""), QString());
        QCOMPARE(e.profile().apps[1].app, QString());
        QCOMPARE(e.profile().apps[1].title, QString("Home"));
        QVERIFY(!e.setRuleApp(0, "").isEmpty());
        QCOMPARE(e.profile().apps[0].app, QString("kate"));
        e.setRule(1, "dolphin", "Home", "b");
        // a page left empty keeps the rule's page
        QCOMPARE(e.setRule(1, "dolphin", "", ""), QString());
        QCOMPARE(e.profile().apps[1].page, QString("b"));
        // invalid: nothing changes
        QVERIFY(!e.setRule(1, "", "", "b").isEmpty());
        QVERIFY(!e.setRule(1, "x", "", "zzz").isEmpty());
        QVERIFY(!e.setRule(5, "x", "", "a").isEmpty());
        QVERIFY(!e.setRule(-1, "x", "", "a").isEmpty());
        QCOMPARE(e.profile().apps[1].app, QString("dolphin"));
        QCOMPARE(e.profile().apps.size(), 2);
        // the same values again is not an edit
        e.revert();
        QVERIFY(!e.dirty());
        QCOMPARE(e.addRule("kate", "", "a"), QString());
        e.markSaved();
        QVERIFY(!e.dirty());
        QCOMPARE(e.setRule(0, "kate", "", "a"), QString());
        QVERIFY(!e.dirty());
    }
    void rulesAreRemovedAndReorderedWithTheListFollowing()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        for (const char *a : {"one", "two", "three"})
            e.addRule(a, "", "a");
        e.moveRule(0, 2);
        QCOMPARE(role(e.rules(), 0, "app").toString(), QString("two"));
        QCOMPARE(role(e.rules(), 2, "app").toString(), QString("one"));
        e.moveRule(5, 0);  // nothing
        e.moveRule(1, 1);  // nothing
        e.moveRule(-1, 0); // nothing
        e.moveRule(0, 3);  // nothing: there is no fourth row to move to
        e.moveRule(0, -1);
        QCOMPARE(e.profile().apps.size(), 3);
        QCOMPARE(e.profile().apps[0].app, QString("two"));
        QCOMPARE(e.profile().apps[0].app, QString("two"));
        e.removeRule(1);
        QCOMPARE(e.rules()->rowCount(), 2);
        QCOMPARE(role(e.rules(), 1, "app").toString(), QString("one"));
        e.removeRule(9); // nothing
        e.removeRule(-1);
        QCOMPARE(e.rules()->rowCount(), 2);
    }
    void theRulesListFollowsEveryWayTheProfileChanges()
    {
        DeckProfile p = baseProfile();
        p.apps = {{"kate", {}, "a"}, {"dolphin", {}, "b"}};
        ProfileEditor e;
        e.setBase(p);
        QCOMPARE(e.rules()->rowCount(), 2);
        // a page is renamed: the rows say so
        QSignalSpy changed(e.rules(), &QAbstractItemModel::dataChanged);
        e.renamePage("b", "Videos");
        QVERIFY(changed.count() >= 1);
        QCOMPARE(role(e.rules(), 1, "pageName").toString(), QString("Videos"));
        // a page is removed: its rules go and the list shrinks, and the view is told
        QSignalSpy reset(e.rules(), &QAbstractItemModel::modelReset);
        e.removePage("b");
        QCOMPARE(e.rules()->rowCount(), 1);
        QCOMPARE(reset.count(), 1);
        // editing, then throwing the edits away
        e.addRule("firefox", "", "a");
        QCOMPARE(e.rules()->rowCount(), 2);
        reset.clear();
        e.revert();
        QCOMPARE(reset.count(), 1);
        QCOMPARE(e.rules()->rowCount(), 2); // back to the two saved ones, with b's rule again
        QCOMPARE(role(e.rules(), 1, "app").toString(), QString("dolphin"));
        // the daemon's profile changed under us
        DeckProfile q = p;
        q.apps = {{"konsole", {}, "a"}};
        reset.clear();
        e.setBase(q);
        QCOMPARE(reset.count(), 1);
        QCOMPARE(e.rules()->rowCount(), 1);
        QCOMPARE(role(e.rules(), 0, "app").toString(), QString("konsole"));
    }
    void applicationsAreOfferedAndKnownIdsGetTheirNameAndIcon()
    {
        QTemporaryDir d;
        QDir().mkpath(d.path());
        QFile f(d.filePath("org.kde.dolphin.desktop"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[Desktop Entry]\nType=Application\nName=Dolphin\nIcon=system-file-manager\n");
        f.close();
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setAppCatalog(AppCatalog({d.path()}));
        const QVariantList apps = e.installedApps();
        QCOMPARE(apps.size(), 1);
        QCOMPARE(apps[0].toMap()["id"].toString(), QString("org.kde.dolphin"));
        e.addRule("ORG.KDE.DOLPHIN", "", "a"); // the id is compared without regard to case, as the matching is
        e.addRule("some-unknown-app", "", "a");
        QCOMPARE(role(e.rules(), 0, "appName").toString(), QString("Dolphin"));
        QCOMPARE(role(e.rules(), 0, "appIcon").toString(), QString("system-file-manager"));
        QCOMPARE(role(e.rules(), 1, "appName").toString(), QString());
        QCOMPARE(role(e.rules(), 1, "appIcon").toString(), QString());
    }
    // --- importing from Ulanzi Studio -------------------------------------------------------------------------
    void importingReplacesThePagesKeepsTheUsersLookAndIsAnUnsavedEdit()
    {
        QTemporaryDir d, icons;
        DeckProfile p = baseProfile();
        p.brightness = 33;
        p.labelStyle.size = 17;
        p.largeCell = D200::SmallWindow::Stats;
        p.largeCellText = "mine";
        p.labelInset = 22;
        p.feedback.press = Feedback::PressNone;
        p.feedback.transitionMs = 300;
        p.apps = {{"kate", {}, "b"}};
        p.name = "old name";
        ProfileEditor e;
        e.setIconStore(IconStore(icons.path()));
        e.setBase(p);
        QVERIFY(!e.dirty());
        const QVariantMap r = e.importStudioProfile(QUrl::fromLocalFile(writeStudioFile(d.path())));
        QVERIFY2(r["ok"].toBool(), qPrintable(r["error"].toString()));
        QCOMPARE(r["pages"].toInt(), 2);
        QCOMPARE(r["keys"].toInt(), 4);
        QCOMPARE(r["name"].toString(), QString("Imported"));
        QVERIFY(r["notes"].toStringList().filter("pasting it through the clipboard").size() == 1);
        const DeckProfile &now = e.profile();
        QCOMPARE(now.pages.size(), 2);
        QCOMPARE(now.start, now.pages[0].id);
        QCOMPARE(e.selectedPage(), now.start);
        QCOMPARE(now.brightness, 33); // the user's own look stays
        QCOMPARE(now.labelStyle.size, 17);
        QCOMPARE(now.largeCell, D200::SmallWindow::Stats);
        QCOMPARE(now.largeCellText, QString("mine"));
        QCOMPARE(now.labelInset, 22);
        QVERIFY(now.feedback == p.feedback); // the press and page-change feedback stay too
        QVERIFY(now.apps.isEmpty()); // rules named pages that are gone
        QVERIFY(now.name.isEmpty());
        QVERIFY(e.dirty());
        QCOMPARE(e.pages()->rowCount(), 2);
        QCOMPARE(role(e.keys(), 0, "text").toString(), QString("Web"));
        QCOMPARE(e.rules()->rowCount(), 0);
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
        // and Reset takes it all back
        e.revert();
        QVERIFY(!e.dirty());
        QCOMPARE(e.profile().pages.size(), 3);
        QCOMPARE(e.profile().apps.size(), 1);
    }
    void aFileThatCannotBeImportedChangesNothingAndSaysWhy()
    {
        QTemporaryDir d;
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(40);
        const DeckProfile before = e.profile();
        const bool dirtyBefore = e.dirty();
        QSignalSpy changed(&e, &ProfileEditor::profileChanged);
        // not a local file, a missing file, a file that is not a zip, a profile of another model
        QTemporaryFile junk;
        QVERIFY(junk.open());
        junk.write("not a zip");
        junk.flush();
        for (const QUrl &u : {QUrl("https://example.com/x.ulanziDeckProfile"), QUrl::fromLocalFile(d.filePath("missing")), QUrl::fromLocalFile(junk.fileName()),
                              QUrl::fromLocalFile(writeStudioFile(d.path(), "AU05"))}) {
            const QVariantMap r = e.importStudioProfile(u);
            QVERIFY2(!r["ok"].toBool(), qPrintable(u.toString()));
            QVERIFY(!r["error"].toString().isEmpty());
        }
        QVERIFY(e.profile() == before);
        QCOMPARE(e.dirty(), dirtyBefore);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(e.selectedPage(), before.start);
    }
    void importingSelectsTheFirstPageAndTheModelsFollow()
    {
        QTemporaryDir d, icons;
        ProfileEditor e;
        e.setIconStore(IconStore(icons.path()));
        e.setBase(baseProfile());
        e.selectPage("c");
        QSignalSpy sel(&e, &ProfileEditor::selectedPageChanged), pagesReset(e.pages(), &QAbstractItemModel::modelReset);
        QVERIFY(e.importStudioProfile(QUrl::fromLocalFile(writeStudioFile(d.path())))["ok"].toBool());
        QVERIFY(sel.count() >= 1);
        QVERIFY(pagesReset.count() >= 1);
        QCOMPARE(e.pages()->rowCount(), 2);
        QCOMPARE(e.selectedPageRow(), 0);
    }
    // --- typed text -------------------------------------------------------------------------------------
    void aKeyCanTypeTextAndTheEditorShowsIt()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyTypeAction(3, QStringLiteral("Thanks! \U0001F44D"), true, QStringLiteral("ctrl+shift+v")), QString());
        QCOMPARE(role(e.keys(), 3, "kind").toString(), QString("text"));
        QCOMPARE(role(e.keys(), 3, "actionText").toString(), QStringLiteral("Thanks! \U0001F44D"));
        QVERIFY(role(e.keys(), 3, "summary").toString().startsWith("Type: Thanks!"));
        QVERIFY(e.keyTypeEnter(3));
        QCOMPARE(e.keyTypePaste(3), QString("ctrl+shift+v"));
        QVERIFY(e.dirty());
        const auto back = DeckStore::parseProfile(e.toJson().toUtf8());
        QVERIFY2(back.ok(), qPrintable(back.error));
        const DeckPage *page = back.profile.page(e.selectedPage());
        const DeckKeySpec *k = nullptr;
        for (const DeckKeySpec &x : page->keys)
            if (x.index == 3)
                k = &x;
        QVERIFY(k && k->action);
        QCOMPARE(k->action->typed, QStringLiteral("Thanks! \U0001F44D"));
        QVERIFY(k->action->pressEnter);
    }
    void theDefaultPasteShortcutIsUsedWhenNoneIsGiven()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyTypeAction(0, "hi", false, QString()), QString());
        QCOMPARE(e.keyTypePaste(0), QString("ctrl+v"));
        QVERIFY(!e.keyTypeEnter(0));
        // a key that is not a text key answers with the defaults
        QCOMPARE(e.keyTypePaste(7), QString("ctrl+v"));
        QVERIFY(!e.keyTypeEnter(7));
        QVERIFY(!e.keyTypeEnter(-1));
        QVERIFY(!e.keyTypeEnter(99));
        QCOMPARE(e.setKeyAction(8, "keys", "ctrl+c", false, 1), QString()); // a key that does something else
        QCOMPARE(e.keyTypePaste(8), QString("ctrl+v"));
        QVERIFY(!e.keyTypeEnter(8));
    }
    void textThatCannotBeTypedIsRefusedWithAReasonAndTheKeyKeepsWhatItHad()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyTypeAction(0, "first", false, QString()), QString());
        const DeckProfile before = e.profile();
        for (const QString &bad : {QString(), QString(QStringLiteral("a") + QChar(0x1b)), QString(QStringLiteral("a") + QChar(0x202e)),
                                   QString(Action::maxTextLength() + 1, QLatin1Char('x')), QString(QStringLiteral("a") + QChar(0xD83D))}) {
            const QString why = e.setKeyTypeAction(0, bad, false, QString());
            QVERIFY2(!why.isEmpty(), "refused with a reason");
        }
        QVERIFY(!e.setKeyTypeAction(0, "ok", false, QStringLiteral("ctrl+")).isEmpty());
        QVERIFY(!e.setKeyTypeAction(0, "ok", false, QStringLiteral("ctrl+nokey")).isEmpty());
        QVERIFY(e.profile() == before);
        QVERIFY(!e.setKeyTypeAction(-1, "x", false, QString()).isEmpty());
        QVERIFY(!e.setKeyTypeAction(14, "x", false, QString()).isEmpty());
    }
    void lineBreaksAreMadeOneKindWhenTypingText()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyTypeAction(0, QStringLiteral("a\r\nb\rc"), false, QString()), QString());
        QCOMPARE(role(e.keys(), 0, "actionText").toString(), QStringLiteral("a\nb\nc"));
    }
    void aTextKeyReplacesWhatTheKeyDidAndIsReplacedInTurn()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyAction(2, "next", {}, false, 1), QString()); // a page key
        QCOMPARE(role(e.keys(), 2, "kind").toString(), QString("next"));
        QCOMPARE(e.setKeyTypeAction(2, "hello", false, QString()), QString());
        QCOMPARE(role(e.keys(), 2, "kind").toString(), QString("text")); // no longer a page key
        QCOMPARE(e.setKeyAction(2, "keys", "ctrl+c", false, 1), QString());
        QCOMPARE(role(e.keys(), 2, "kind").toString(), QString("keys"));
        QCOMPARE(e.setKeyTypeAction(2, "again", false, QString()), QString());
        e.clearKey(2);
        QCOMPARE(role(e.keys(), 2, "kind").toString(), QString("none"));
    }
    void theLargeCellCanTypeTextToo()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyTypeAction(13, "from the wide cell", false, QString()), QString());
        QCOMPARE(role(e.keys(), 13, "kind").toString(), QString("text"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void theGenericActionSetterDoesNotKnowAboutText()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(!e.setKeyAction(0, "text", "hello", false, 1).isEmpty()); // text has its own setter
        QCOMPARE(role(e.keys(), 0, "kind").toString(), QString("none"));
    }
    // --- open a web address or a file, start an application ---------------------------------------------
    void aKeyCanOpenAWebAddressOrAFile()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyAction(1, "open", "https://example.com/a?b=1", false, 1), QString());
        QCOMPARE(role(e.keys(), 1, "kind").toString(), QString("open"));
        QCOMPARE(role(e.keys(), 1, "actionText").toString(), QString("https://example.com/a?b=1"));
        QCOMPARE(role(e.keys(), 1, "summary").toString(), QString("Open https://example.com/a?b=1"));
        QCOMPARE(e.setKeyAction(2, "open", "~/Documents/My Report.pdf", false, 1), QString());
        QCOMPARE(role(e.keys(), 2, "actionText").toString(), QString("~/Documents/My Report.pdf"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void aTargetThatCannotBeOpenedIsRefusedWithAReasonAndTheKeyKeepsWhatItHad()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyAction(1, "open", "https://example.com/", false, 1), QString());
        const DeckProfile before = e.profile();
        for (const char *bad : {"", "example.com", "--help", "-x https://example.com/", "docs/x.pdf", "file:///etc/passwd", "javascript:alert(1)", "~root/x", "https://example.com/a b"})
            QVERIFY2(!e.setKeyAction(1, "open", bad, false, 1).isEmpty(), bad);
        QVERIFY(e.profile() == before);
    }
    void theReasonsGivenForARefusedTargetAreTheUsefulOnes()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(1, "open", "example.com", false, 1).contains("web address"));
        QVERIFY(e.setKeyAction(1, "open", "javascript:alert(1)", false, 1).contains("Only http, https and mailto"));
        QVERIFY(e.setKeyAction(1, "open", "", false, 1).contains("Type a web address"));
        QVERIFY(e.setKeyAction(1, "launch", "", false, 1).contains("Choose an application"));
        QVERIFY(e.setKeyAction(1, "launch", "a/b", false, 1).contains("not an application id"));
    }
    void aKeyCanStartAnApplicationById()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.setKeyAction(3, "launch", "org.kde.kcalc", false, 1), QString());
        QCOMPARE(role(e.keys(), 3, "kind").toString(), QString("launch"));
        QCOMPARE(role(e.keys(), 3, "actionText").toString(), QString("org.kde.kcalc"));
        QCOMPARE(e.setKeyAction(4, "launch", "firefox.desktop", false, 1), QString());
        QCOMPARE(role(e.keys(), 4, "actionText").toString(), QString("firefox")); // the suffix is dropped
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
        for (const char *bad : {"", "-evil", "a/b", "../x", "a b", ".desktop"})
            QVERIFY2(!e.setKeyAction(5, "launch", bad, false, 1).isEmpty(), bad);
        QCOMPARE(role(e.keys(), 5, "kind").toString(), QString("none"));
    }
    void loadingAPresetReplacesThePagesButKeepsTheUsersLook()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"name":"Preset","brightness":5,"wrap":true,"start":"two","labelStyle":{"size":30},
            "pages":[{"id":"one","name":"One","keys":[{"index":0,"text":"A"}]},{"id":"two","name":"Two","keys":[{"index":1,"text":"B"}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setBrightness(40);
        e.setFontSize(14);
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.loadPreset("p").isEmpty(), "load");
        const DeckProfile &p = e.profile();
        QCOMPARE(p.pages.size(), 2);
        QCOMPARE(p.pages[0].id, QString("one"));
        QCOMPARE(p.start, QString("two"));
        QVERIFY(p.wrap);
        QCOMPARE(p.brightness, 40);          // the user's own settings stay
        QCOMPARE(p.labelStyle.size, 14);
        QVERIFY(p.name.isEmpty());           // and the preset's name is not copied into their file
        QCOMPARE(e.selectedPage(), QString("two"));
        QVERIFY(e.dirty());
        QCOMPARE(e.pages()->rowCount(), 2);
        QCOMPARE(role(e.keys(), 1, "text").toString(), QString("B"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void aLoadedPresetCanBeDiscardedWithReset()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"only","keys":[{"index":0,"text":"Z"}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.loadPreset("p").isEmpty());
        e.revert();
        QVERIFY(e.profile() == baseProfile());
        QVERIFY(!e.dirty());
    }
    // --- adding a ready-made profile as more pages --------------------------------------------------------------------------------
    void aPresetCanBeAddedAsMorePagesAndEverythingElseOfTheUsersStays()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"name":"Preset","brightness":5,"wrap":true,"start":"y","labelStyle":{"size":30},
            "pages":[{"id":"x","name":"X page","keys":[{"index":0,"text":"X0"}]},{"id":"y","name":"Y page","folder":true,"keys":[{"index":1,"text":"Y1"}]}]})");
        ProfileEditor e;
        DeckProfile base = baseProfile();
        base.brightness = 40;
        base.wrap = false;
        base.labelStyle.size = 14;
        base.apps = {AppRule{QStringLiteral("firefox"), QString(), QStringLiteral("b")}};
        e.setBase(base);
        e.setPresetStore(PresetStore({d.path()}));
        QSignalSpy sel(&e, &ProfileEditor::selectedPageChanged);
        QSignalSpy changed(&e, &ProfileEditor::profileChanged);
        QSignalSpy dirtied(&e, &ProfileEditor::dirtyChanged);
        QVERIFY2(e.addPreset("p").isEmpty(), "add");
        QVERIFY(changed.count() >= 1); // the panel is told, and its page buttons and the keys of the page that is shown follow
        QCOMPARE(dirtied.count(), 1);
        QCOMPARE(role(e.keys(), 0, "text").toString(), QString("X0"));
        const DeckProfile p = e.profile();
        QCOMPARE(p.pages.size(), 5); // the three of the user, then the two of the profile
        QCOMPARE(p.pages[0].id, QString("a"));
        QCOMPARE(p.pages[2].id, QString("c"));
        QCOMPARE(p.pages[3].id, QString("x"));
        QCOMPARE(p.pages[4].id, QString("y"));
        QVERIFY(p.pages[4].folder); // a folder stays a folder
        QCOMPARE(p.pages[3].keys.size(), 1);
        QCOMPARE(p.pages[3].keys[0].text, QString("X0"));
        QCOMPARE(p.pages[3].name, QString("X page"));
        QCOMPARE(p.brightness, 40); // the user's own settings, the page shown first, and the rules stay
        QCOMPARE(p.labelStyle.size, 14);
        QVERIFY(!p.wrap);
        QCOMPARE(p.start, QString("a"));
        QCOMPARE(p.apps.size(), 1);
        QVERIFY(p.name.isEmpty());
        QCOMPARE(e.selectedPage(), QString("x")); // the first new page is shown, so the person sees what came
        QVERIFY(sel.count() >= 1);
        QVERIFY(e.dirty());
        QCOMPARE(e.pages()->rowCount(), 5);
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void aPageIdThatIsTakenIsChangedAndTheLinksBetweenTheNewPagesFollow()
    {
        QTemporaryDir d;
        // "a" is the user's page too; "z" leads to "a" with a press, a long press and a double press (a profile's links stay inside it: a link
        // to a page it does not have is refused when it is read)
        writePreset(d.path(), "p", R"({"version":2,"pages":[
            {"id":"a","name":"Their A","keys":[{"index":0,"text":"A0"}]},
            {"id":"z","name":"Z","keys":[
                {"index":0,"text":"go","action":{"type":"page","op":"goto","page":"a"},"long":{"type":"page","op":"folder","page":"a"},"double":{"type":"page","op":"goto","page":"a"}}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        const QString why = e.addPreset("p");
        QVERIFY2(why.isEmpty(), qPrintable(why));
        DeckProfile p = e.profile();
        QCOMPARE(p.pages.size(), 5);
        QCOMPARE(p.pages[0].id, QString("a")); // the user's page was not touched
        QCOMPARE(p.pages[0].name, QString("A page"));
        QCOMPARE(p.pages[3].id, QString("a-2")); // the new one, named as it was
        QCOMPARE(p.pages[3].name, QString("Their A"));
        QCOMPARE(p.pages[4].id, QString("z"));
        const DeckKeySpec &go = p.pages[4].keys[0];
        QVERIFY(go.nav && go.longPress.nav && go.doublePress.nav);
        QCOMPARE(go.nav->page, QString("a-2")); // the links of the new pages lead to the new pages
        QCOMPARE(go.longPress.nav->page, QString("a-2"));
        QCOMPARE(go.doublePress.nav->page, QString("a-2"));
        // the same profile again: the ids that are taken are taken by now, whatever renamed them
        QVERIFY(e.addPreset("p").isEmpty());
        p = e.profile();
        QCOMPARE(p.pages.size(), 7);
        QCOMPARE(p.pages[5].id, QString("a-3"));
        QVERIFY(p.pages[6].id != QLatin1String("z") && p.pages[6].id.startsWith(QLatin1String("z")));
        QCOMPARE(p.pages[6].keys[0].nav->page, p.pages[5].id);
        QSet<QString> ids;
        for (const DeckPage &pg : std::as_const(p.pages)) {
            QVERIFY2(!ids.contains(pg.id), qPrintable(pg.id));
            ids.insert(pg.id);
        }
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void aRenamedPageNeverTakesTheIdOfAnotherNewPage()
    {
        QTemporaryDir d;
        // "a" is the user's, so the new "a" must be renamed, and the first name it would get ("a-2") is the id of another new page
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"a","name":"New A"},{"id":"a-2","name":"New A2"}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.addPreset("p").isEmpty());
        const DeckProfile p = e.profile();
        QCOMPARE(p.pages.size(), 5);
        QSet<QString> ids;
        for (const DeckPage &pg : p.pages) {
            QVERIFY2(!ids.contains(pg.id), qPrintable(pg.id));
            ids.insert(pg.id);
        }
        QCOMPARE(p.pages[3].name, QString("New A")); // the order of the profile is kept
        QCOMPARE(p.pages[4].name, QString("New A2"));
    }
    // --- the folder key's picture: the profile's own, when it has one -------------------------------------------------------------------
    void theFolderKeyShowsTheProfilesOwnIconWhenItHasOneAndTheThemesFolderOtherwise()
    {
        QTemporaryDir d;
        writePreset(d.path(), "withicon", R"({"version":2,"name":"Logo","icon":"theme:kdeck.obs_folder|folder","pages":[{"id":"x","keys":[{"index":0,"text":"X0"}]}]})");
        writePreset(d.path(), "plain", R"({"version":2,"name":"Plain","pages":[{"id":"y","keys":[{"index":0,"text":"Y0"}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.addPreset("withicon", true).isEmpty(), "add 1");
        QVERIFY2(e.addPreset("plain", true).isEmpty(), "add 2");
        const DeckPage *first = e.profile().page("a");
        const DeckKeySpec *logo = nullptr, *plain = nullptr;
        for (const DeckKeySpec &k : first->keys) {
            logo = k.text == "Logo" ? &k : logo;
            plain = k.text == "Plain" ? &k : plain;
        }
        QVERIFY(logo && plain);
        QCOMPARE(logo->iconPath, QString("theme:kdeck.obs_folder|folder"));
        QCOMPARE(plain->iconPath, QString("theme:folder")); // as before
    }
    void aProfileLoadedForItselfDoesNotKeepTheIconOfAFolderKey()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"icon":"theme:kdeck.obs_folder","pages":[{"id":"x"}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.loadPreset("p").isEmpty(), "load");
        QVERIFY(e.profile().icon.isEmpty()); // it describes the preset, not the person's file (like its name and description)
        QVERIFY(!QJsonDocument::fromJson(e.toJson().toUtf8()).object().contains("icon"));
    }
    // --- ... with a key for them on the page shown first -------------------------------------------------------------------------
    void aKeyThatOpensTheNewPagesAsAFolderCanBePutOnThePageShownFirst()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"name":"Replay","pages":[{"id":"x","name":"X page","keys":[{"index":0,"text":"X0"},{"index":10,"text":"mine"}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile()); // page "a" is shown first and has a key 0
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY2(e.addPreset("p", true).isEmpty(), "add");
        const DeckProfile p = e.profile();
        const DeckPage *first = p.page("a");
        QVERIFY(first);
        const DeckKeySpec *key = keyAtIndex(*first, 1); // the lowest key that was free
        QVERIFY(key && key->nav);
        QCOMPARE(key->nav->op, NavAction::Folder);
        QCOMPARE(key->nav->page, QString("x"));
        QCOMPARE(key->text, QString("Replay")); // the profile's name
        QVERIFY(key->iconPath.startsWith(QLatin1String("theme:"))); // a picture from the desktop's theme
        QCOMPARE(keyAtIndex(*first, 0)->text, QString("a")); // what was there stays
        const DeckPage *folder = p.page("x");
        QVERIFY(folder && folder->folder); // so Next and Prev skip it and Back returns
        QCOMPARE(keyAtIndex(*folder, 0)->text, QString("X0")); // the profile's own keys stay
        QCOMPARE(keyAtIndex(*folder, 10)->text, QString("mine")); // even the one where a Back key would have gone best
        const DeckKeySpec *bigBack = keyAtIndex(*folder, 13);
        QVERIFY(bigBack && bigBack->nav && bigBack->nav->op == NavAction::Back); // the big cell goes back
        const DeckKeySpec *smallBack = keyAtIndex(*folder, 1); // and so does the first small key that was free
        QVERIFY(smallBack && smallBack->nav && smallBack->nav->op == NavAction::Back);
        QVERIFY(!smallBack->text.isEmpty());
        QCOMPARE(p.start, QString("a")); // the page shown first stays the one shown first
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void withoutTheOptionNoKeyIsAddedAndThePagesAreNotFolders()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"x","keys":[{"index":0,"text":"X0"}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.addPreset("p").isEmpty());
        QVERIFY(!e.profile().page("x")->folder);
        QCOMPARE(e.profile().page("a")->keys.size(), 1);
        QCOMPARE(e.profile().page("x")->keys.size(), 1);
    }
    void theKeyLeadsToTheRenamedPageAndToTheEntryPageOfAProfileWithSeveralPages()
    {
        QTemporaryDir d;
        // the profile starts on its second page, and its first page has the id of one of the user's
        writePreset(d.path(), "p", R"({"version":2,"name":"A very long profile name","start":"a","pages":[
            {"id":"b","name":"Not the entry","keys":[{"index":0,"text":"B0"}]},
            {"id":"a","name":"The entry","keys":[{"index":0,"text":"A0","action":{"type":"page","op":"goto","page":"b"}}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.addPreset("p", true).isEmpty());
        const DeckProfile p = e.profile();
        const DeckKeySpec *key = keyAtIndex(*p.page("a"), 1);
        QVERIFY(key && key->nav);
        const DeckPage *entry = p.page(key->nav->page);
        QVERIFY(entry);
        QCOMPARE(entry->name, QString("The entry")); // the page the profile starts on, under the id it was given here
        QCOMPARE(entry->id, QString("a-2")); // and not the user's page of that id
        QVERIFY(entry->folder);
        QVERIFY(key->text.size() <= 12); // a long name is shortened to fit the key
        QVERIFY(!key->text.isEmpty());
        QVERIFY(!p.page("b-2")->folder); // only the entry page is a folder; the other is reached from it, as the profile has it
        QCOMPARE(keyAtIndex(*entry, 0)->nav->page, QString("b-2")); // and the link between the two follows the new id
        const DeckKeySpec *back = keyAtIndex(*entry, 10); // the bottom left key was free, so the way back is there, as in the ready-made profile
        QVERIFY(back && back->nav && back->nav->op == NavAction::Back);
        QVERIFY(keyAtIndex(*entry, 13) && keyAtIndex(*entry, 13)->nav); // and the large cell goes back too
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void withNoRoomForTheKeyNothingChangesAndTheReasonIsGiven()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"x","keys":[{"index":0,"text":"X0"}]}]})");
        ProfileEditor e;
        DeckProfile base = baseProfile();
        base.pages[0].keys.clear(); // the page shown first has all of its small keys in use
        for (int i = 0; i < DeckStore::MaxKeyIndex; ++i) {
            DeckKeySpec k;
            k.index = i;
            k.text = QString::number(i);
            base.pages[0].keys.append(k);
        }
        e.setBase(base);
        e.setPresetStore(PresetStore({d.path()}));
        const QString why = e.addPreset("p", true);
        QVERIFY(!why.isEmpty());
        QVERIFY2(why.contains("key", Qt::CaseInsensitive), qPrintable(why));
        QVERIFY(e.profile() == base);
        QVERIFY(!e.dirty());
        QVERIFY(e.addPreset("p").isEmpty()); // without the key it still goes in
    }
    void aProfileWhosePageHasNoRoomForBackKeysIsRefusedAsAFolderButOneBigCellIsEnough()
    {
        QTemporaryDir d;
        QJsonArray keys; // a profile whose page uses all of its small keys
        for (int i = 0; i < 13; ++i)
            keys.append(QJsonObject{{"index", i}, {"text", QString("k%1").arg(i)}});
        const QJsonObject page{{"id", "x"}, {"keys", keys}};
        writePreset(d.path(), "p", QJsonDocument(QJsonObject{{"version", 2}, {"pages", QJsonArray{page}}}).toJson());
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.addPreset("p", true).isEmpty()); // every small key is the profile's, but the big cell is free: it goes back
        const DeckPage *folder = e.profile().page("x");
        QVERIFY(folder && folder->folder);
        QCOMPARE(folder->keys.size(), 14); // the 13 of the profile and the big cell
        const DeckKeySpec *back = keyAtIndex(*folder, 13);
        QVERIFY(back && back->nav && back->nav->op == NavAction::Back);
    }
    void aNameThatIsTooLongForAKeyIsCutAndAPageWithNoRoomForAWayBackIsRefused()
    {
        QTemporaryDir d;
        writePreset(d.path(), "long", R"({"version":2,"name":"A very long profile name","pages":[{"id":"x","name":"An equally long page name","keys":[{"index":0,"text":"X0"}]}]})");
        QJsonArray keys; // every key of the page in use, the large cell too: nothing is left for a way back
        for (int i = 0; i <= 13; ++i)
            keys.append(QJsonObject{{"index", i}, {"text", QString("k%1").arg(i)}});
        writePreset(d.path(), "full", QJsonDocument(QJsonObject{{"version", 2}, {"pages", QJsonArray{QJsonObject{{"id", "y"}, {"keys", keys}}}}}).toJson());
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.addPreset("long", true).isEmpty());
        const DeckKeySpec *key = keyAtIndex(*e.profile().page("a"), 1);
        QVERIFY(key);
        QCOMPARE(key->text.size(), 12); // neither name fits: the start of the profile's, and a mark that it was cut
        QVERIFY(key->text.endsWith(QChar(0x2026)));
        QVERIFY(key->text.startsWith(QLatin1String("A very long")));
        e.revert();
        const QString why = e.addPreset("full", true);
        QVERIFY2(!why.isEmpty() && why.contains("way back", Qt::CaseInsensitive), qPrintable(why));
        QVERIFY(e.profile() == baseProfile()); // nothing was added, not the pages and not the key
        QVERIFY(!e.dirty());
    }
    void aFolderThatAlreadyGoesBackIsLeftAsItIs()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"x","folder":true,"keys":[{"index":0,"text":"X0"},{"index":5,"action":{"type":"page","op":"back"}}]}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(e.addPreset("p", true).isEmpty());
        QCOMPARE(e.profile().page("x")->keys.size(), 2); // its own way back is enough: nothing was added
        QVERIFY(keyAtIndex(*e.profile().page("a"), 1)); // but the key to it is there
    }
    void pagesThatWereAddedCanBeDiscardedWithResetAndAnUnknownPresetAddsNothing()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"only","keys":[{"index":0,"text":"Z"}]}]})");
        writePreset(d.path(), "broken", "{oops");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(!e.addPreset("nope").isEmpty());
        QVERIFY(!e.addPreset("broken").isEmpty());
        QVERIFY(!e.addPreset("../etc/passwd").isEmpty());
        QVERIFY(e.profile() == baseProfile());
        QVERIFY(!e.dirty());
        QVERIFY(e.addPreset("p").isEmpty());
        QVERIFY(e.dirty());
        e.revert();
        QVERIFY(e.profile() == baseProfile());
        QVERIFY(!e.dirty());
    }
    void anUnknownOrBrokenPresetChangesNothingAndSaysWhy()
    {
        QTemporaryDir d;
        writePreset(d.path(), "broken", "{oops");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setPresetStore(PresetStore({d.path()}));
        QVERIFY(!e.loadPreset("nope").isEmpty());
        QVERIFY(!e.loadPreset("broken").isEmpty());
        QVERIFY(!e.loadPreset("../etc/passwd").isEmpty());
        QVERIFY(e.profile() == baseProfile());
        QVERIFY(!e.dirty());
    }
    void presetsKeepAnEditedCopyDirtyAndSelectionValid()
    {
        QTemporaryDir d;
        writePreset(d.path(), "p", R"({"version":2,"pages":[{"id":"fresh"}]})");
        ProfileEditor e;
        e.setBase(baseProfile());
        e.selectPage("c"); // a page the preset does not have
        e.setPresetStore(PresetStore({d.path()}));
        QSignalSpy sel(&e, &ProfileEditor::selectedPageChanged);
        QVERIFY(e.loadPreset("p").isEmpty());
        QCOMPARE(e.selectedPage(), QString("fresh"));
        QVERIFY(sel.count() >= 1);
        QVERIFY(e.profile().page(e.selectedPage()));
    }

    // --- icons from files ------------------------------------------------------------------
    void aPickedPictureBecomesTheKeysIconInTheStore()
    {
        QTemporaryDir src, store;
        QImage img(300, 200, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(src.filePath("pic.jpg"), "JPG"));
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setIconStore(IconStore(store.filePath("icons")));
        QVERIFY2(e.setKeyIconFromFile(2, QUrl::fromLocalFile(src.filePath("pic.jpg"))).isEmpty(), "import");
        const QString path = keyOf(e.profile(), "a", 2)->iconPath;
        QVERIFY(path.startsWith(store.filePath("icons")));
        QVERIFY(path.endsWith(".png"));
        QCOMPARE(QImage(path).size(), QSize(196, 196));
        QCOMPARE(role(e.keys(), 2, "iconPath").toString(), path);
        QVERIFY(e.dirty());
    }
    void anUnusablePictureLeavesTheKeyAloneAndSaysWhy()
    {
        QTemporaryDir src, store;
        QFile f(src.filePath("junk.png"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not an image");
        f.close();
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setIconStore(IconStore(store.path()));
        const QString err = e.setKeyIconFromFile(2, QUrl::fromLocalFile(src.filePath("junk.png")));
        QVERIFY(!err.isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 2) == nullptr);
        QVERIFY(!e.dirty());
        QVERIFY(!e.setKeyIconFromFile(2, QUrl::fromLocalFile(src.filePath("missing.png"))).isEmpty());
        QVERIFY(!e.setKeyIconFromFile(2, QUrl("https://example.com/x.png")).isEmpty()); // only local files
    }
    void theLargeCellAndBadIndexesNeverImportAnything()
    {
        QTemporaryDir src, store;
        QImage img(10, 10, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(src.filePath("p.png")));
        ProfileEditor e;
        e.setIconStore(IconStore(store.path()));
        QVERIFY(!e.setKeyIconFromFile(13, QUrl::fromLocalFile(src.filePath("p.png"))).isEmpty());
        QVERIFY(!e.setKeyIconFromFile(14, QUrl::fromLocalFile(src.filePath("p.png"))).isEmpty());
        QVERIFY(!e.setKeyIconFromFile(-1, QUrl::fromLocalFile(src.filePath("p.png"))).isEmpty());
        QVERIFY(QDir(store.path()).entryList(QDir::Files).isEmpty()); // refused before touching the store
    }
    void aPlainPathAlsoWorksForScripts()
    {
        QTemporaryDir src, store;
        QImage img(10, 10, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(src.filePath("p.png")));
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setIconStore(IconStore(store.path()));
        QVERIFY(e.setKeyIconFromFile(1, QUrl(src.filePath("p.png"))).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 1)->iconPath.startsWith(store.path()));
    }

    // --- theme icons --------------------------------------------------------------------------------
    void aThemeIconIsStoredAsThemeColonName()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY2(e.setKeyThemeIcon(2, "edit-copy").isEmpty(), "set");
        QCOMPARE(keyOf(e.profile(), "a", 2)->iconPath, QString("theme:edit-copy"));
        QCOMPARE(role(e.keys(), 2, "iconPath").toString(), QString("theme:edit-copy"));
        QVERIFY(e.dirty());
        QVERIFY(e.setKeyThemeIcon(2, "  go-next  ").isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 2)->iconPath, QString("theme:go-next")); // trimmed
        QVERIFY(e.setKeyThemeIcon(3, "chromium|internet-web-browser").isEmpty()); // a chain
        QCOMPARE(keyOf(e.profile(), "a", 3)->iconPath, QString("theme:chromium|internet-web-browser"));
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void emptyPartsOfAChainAreDropped()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyThemeIcon(2, "edit-copy|").isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 2)->iconPath, QString("theme:edit-copy"));
        QVERIFY(e.setKeyThemeIcon(3, "|a| |b|").isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->iconPath, QString("theme:a|b"));
    }
    void aThemeIconNeedsAUsableName()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        for (const char *bad : {"", "   ", "|", " | ", "has space", "a/b", "../x", "theme:x", ".hidden", "-x", "a\\b", "a:b", "x y|z"})
            QVERIFY2(!e.setKeyThemeIcon(2, bad).isEmpty(), bad);
        QVERIFY(keyOf(e.profile(), "a", 2) == nullptr);
        QVERIFY(!e.dirty());
    }
    void iconNamesWithCapitalsAndOtherRealCharactersAreAccepted()
    {
        // names the icon chooser really lists: reverse-DNS ids, Wine's leftovers, programs with a plus in their name
        ProfileEditor e;
        e.setBase(baseProfile());
        int key = 0;
        for (const char *name : {"org.gnome.Calculator", "1CD8_rundll32.0", "KeePassXC", "notepad++", "Upper"}) {
            QVERIFY2(e.setKeyThemeIcon(key, name).isEmpty(), name);
            QCOMPARE(keyOf(e.profile(), "a", key)->iconPath, QString("theme:") + name);
            QVERIFY2(e.setLargeCellThemeIcon(name).isEmpty(), name);
            QCOMPARE(e.profile().largeCellPicture, QString("theme:") + name);
            ++key;
        }
        QVERIFY(e.setKeyThemeIcon(7, "Chromium|org.gnome.Epiphany").isEmpty()); // in a chain too
        QCOMPARE(keyOf(e.profile(), "a", 7)->iconPath, QString("theme:Chromium|org.gnome.Epiphany"));
        QVERIFY(!e.setLargeCellThemeIcon("a/b").isEmpty());
        QVERIFY(!e.setLargeCellThemeIcon("has space").isEmpty());
    }
    void theLargeCellAndBadIndexesTakeNoThemeIcon()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(!e.setKeyThemeIcon(13, "edit-copy").isEmpty());
        QVERIFY(!e.setKeyThemeIcon(14, "edit-copy").isEmpty());
        QVERIFY(!e.setKeyThemeIcon(-1, "edit-copy").isEmpty());
        QVERIFY(!e.dirty());
    }
    void aThemeIconCanBeRemovedLikeAnyOther()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setKeyThemeIcon(2, "edit-copy");
        QVERIFY(e.setKeyIcon(2, "").isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 2) == nullptr);
        QVERIFY(!e.dirty());
    }

    // --- pages: helpers for the page controls ----------------------------------------------------
    void pageReferencesCountsTheKeysThatPointAtAPage()
    {
        DeckProfile p = baseProfile();
        NavAction go;
        go.op = NavAction::Goto;
        go.page = "c";
        NavAction folder = go;
        folder.op = NavAction::Folder;
        NavAction next;
        next.op = NavAction::Next;
        DeckKeySpec k1, k2, k3;
        k1.index = 1;
        k1.nav = go;
        k2.index = 2;
        k2.nav = folder;
        k3.index = 3;
        k3.nav = next;
        p.pages[0].keys += {k1, k2, k3};
        p.pages[1].keys += k1; // another page's key also points at c
        ProfileEditor e;
        e.setBase(p);
        QCOMPARE(e.pageReferences("c"), 3);
        QCOMPARE(e.pageReferences("b"), 0); // "next" has no target
        QCOMPARE(e.pageReferences("zzz"), 0);
        QCOMPARE(e.pageReferences(""), 0); // keys without a target do not point at "no page"
    }
    void pageNameLooksAPageUp()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.pageName("b"), QString("B page"));
        QCOMPARE(e.pageName("zzz"), QString());
    }
    void pageKeyCountCountsWhatIsOnAPage()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.pageKeyCount("a"), 1);
        e.selectPage("a");
        e.setKeyText(5, "x");
        QCOMPARE(e.pageKeyCount("a"), 2);
        QCOMPARE(e.pageKeyCount("b"), 1);
        QCOMPARE(e.pageKeyCount("zzz"), 0);
    }
    void theSelectedPagesRowIsKnown()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QCOMPARE(e.selectedPageRow(), 0);
        e.selectPage("c");
        QCOMPARE(e.selectedPageRow(), 2);
        e.movePage(2, 0);
        QCOMPARE(e.selectedPageRow(), 0);
    }

    // --- key actions -----------------------------------------------------------------------
    void aKeyComboActionIsParsedFromText()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY2(e.setKeyAction(1, "keys", "ctrl+shift+z", false, 1).isEmpty(), "keys");
        const DeckKeySpec *k = keyOf(e.profile(), "a", 1);
        QVERIFY(k && k->action && !k->nav);
        QCOMPARE(k->action->type, Action::Keys);
        QCOMPARE(k->action->keyText(), QString("ctrl+shift+z"));
        QVERIFY(!k->action->hold);
        QCOMPARE(role(e.keys(), 1, "kind").toString(), QString("keys"));
        QCOMPARE(role(e.keys(), 1, "actionText").toString(), QString("ctrl+shift+z"));
        QVERIFY(!role(e.keys(), 1, "summary").toString().isEmpty());
        e.setKeyAction(1, "keys", "space", true, 1);
        QVERIFY(keyOf(e.profile(), "a", 1)->action->hold);
        QCOMPARE(role(e.keys(), 1, "hold").toBool(), true);
    }
    void aBadKeyComboIsRefusedWithAReasonAndChangesNothing()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        const QString err = e.setKeyAction(1, "keys", "ctrl+nonsense", false, 1);
        QVERIFY(!err.isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 1) == nullptr);
        QVERIFY(!e.dirty());
    }
    void clickAndScrollActions()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(1, "click", "middle", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 1)->action->type, Action::Click);
        QCOMPARE(keyOf(e.profile(), "a", 1)->action->mouseButton, int(BTN_MIDDLE));
        QCOMPARE(role(e.keys(), 1, "actionText").toString(), QString("middle"));
        QVERIFY(e.setKeyAction(2, "click", "left", true, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 2)->action->mouseButton, int(BTN_LEFT));
        QVERIFY(keyOf(e.profile(), "a", 2)->action->hold);
        QVERIFY(e.setKeyAction(3, "click", "right", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->mouseButton, int(BTN_RIGHT));
        QVERIFY(!e.setKeyAction(4, "click", "sideways", false, 1).isEmpty());

        QVERIFY(e.setKeyAction(5, "scroll", "down", true, 3).isEmpty());
        const Action *s = &*keyOf(e.profile(), "a", 5)->action;
        QCOMPARE(s->type, Action::Scroll);
        QCOMPARE(s->scrollDirection, int(Action::ScrollDown));
        QCOMPARE(s->notches, 3);
        QVERIFY(s->hold);
        QCOMPARE(role(e.keys(), 5, "actionText").toString(), QString("down"));
        QCOMPARE(role(e.keys(), 5, "amount").toInt(), 3);
        const QList<std::pair<const char *, int>> directions = {{"up", Action::ScrollUp}, {"down", Action::ScrollDown},
                                                                {"left", Action::ScrollLeft}, {"right", Action::ScrollRight}};
        for (const auto &d : directions) {
            QVERIFY2(e.setKeyAction(6, "scroll", d.first, false, 1).isEmpty(), d.first);
            QCOMPARE(keyOf(e.profile(), "a", 6)->action->scrollDirection, d.second);
            QCOMPARE(role(e.keys(), 6, "actionText").toString(), QString(d.first));
        }
        QVERIFY(!e.setKeyAction(6, "scroll", "diagonal", false, 1).isEmpty());
        QVERIFY(!e.setKeyAction(6, "scroll", "up", false, 0).isEmpty());
        QVERIFY(!e.setKeyAction(6, "scroll", "up", false, 999).isEmpty());
    }
    void runAndMacroActionsComeFromText()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(1, "run", "firefox --new-window \"a b\"", false, 1).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 1);
        QCOMPARE(k->action->type, Action::Run);
        QCOMPARE(k->action->program, QString("firefox"));
        QCOMPARE(k->action->args, (QStringList{"--new-window", "a b"}));
        QCOMPARE(role(e.keys(), 1, "kind").toString(), QString("run"));
        QVERIFY(!e.setKeyAction(2, "run", "   ", false, 1).isEmpty());

        QVERIFY(e.setKeyAction(3, "macro", "ctrl+a; wait 100; click left", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->type, Action::Macro);
        QCOMPARE(keyOf(e.profile(), "a", 3)->action->steps.size(), 3);
        QCOMPARE(role(e.keys(), 3, "kind").toString(), QString("macro"));
        QVERIFY(!e.setKeyAction(4, "macro", "wait forever", false, 1).isEmpty());
    }
    void aNotificationIsTypedAsTitleAndBody()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY2(e.setKeyAction(1, "notify", "Build done | All tests passed", false, 1).isEmpty(), "notify");
        const DeckKeySpec *k = keyOf(e.profile(), "a", 1);
        QVERIFY(k && k->action && !k->nav);
        QCOMPARE(k->action->type, Action::Notify);
        QCOMPARE(k->action->title, QString("Build done"));
        QCOMPARE(k->action->message, QString("All tests passed"));
        QCOMPARE(role(e.keys(), 1, "kind").toString(), QString("notify"));
        QCOMPARE(role(e.keys(), 1, "actionText").toString(), QString("Build done | All tests passed"));
        QCOMPARE(role(e.keys(), 1, "summary").toString(), QString("Notify: Build done"));
        QCOMPARE(role(e.keys(), 1, "hold").toBool(), false);
        // hold means nothing for a notification: it is never set
        QVERIFY(e.setKeyAction(1, "notify", "Hi", true, 1).isEmpty());
        QVERIFY(!keyOf(e.profile(), "a", 1)->action->hold);
    }
    void aBadNotificationIsRefusedWithAReasonAndChangesNothing()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(!e.setKeyAction(1, "notify", "", false, 1).isEmpty());
        QVERIFY(!e.setKeyAction(1, "notify", "| no title", false, 1).isEmpty());
        QVERIFY(!e.setKeyAction(1, "notify", QString(101, 't'), false, 1).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 1) == nullptr);
        QVERIFY(!e.dirty());
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void aNotificationSurvivesTheFileFormat()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(2, "notify", "Hello | World", false, 1).isEmpty());
        const auto r = DeckStore::parseProfile(e.toJson().toUtf8());
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == e.profile());
    }
    void pageActionsSetNavigationAndClearAnyAction()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setKeyAction(1, "keys", "a", false, 1);
        QVERIFY(e.setKeyAction(1, "next", "", false, 1).isEmpty());
        const DeckKeySpec *k = keyOf(e.profile(), "a", 1);
        QVERIFY(k->nav && !k->action); // one or the other, never both
        QCOMPARE(k->nav->op, NavAction::Next);
        QCOMPARE(role(e.keys(), 1, "kind").toString(), QString("next"));
        QVERIFY(e.setKeyAction(1, "prev", "", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 1)->nav->op, NavAction::Prev);
        QVERIFY(e.setKeyAction(1, "back", "", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 1)->nav->op, NavAction::Back);
        QVERIFY(e.setKeyAction(1, "goto", "c", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 1)->nav->op, NavAction::Goto);
        QCOMPARE(keyOf(e.profile(), "a", 1)->nav->page, QString("c"));
        QCOMPARE(role(e.keys(), 1, "target").toString(), QString("c"));
        QVERIFY(e.setKeyAction(1, "folder", "b", false, 1).isEmpty());
        QCOMPARE(keyOf(e.profile(), "a", 1)->nav->op, NavAction::Folder);
        e.setKeyAction(1, "keys", "a", false, 1);
        QVERIFY(keyOf(e.profile(), "a", 1)->action && !keyOf(e.profile(), "a", 1)->nav);
        QVERIFY(e.setKeyAction(1, "none", "", false, 1).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 1) == nullptr);
    }
    void gotoAndFolderNeedAnExistingTarget()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(!e.setKeyAction(1, "goto", "zzz", false, 1).isEmpty());
        QVERIFY(!e.setKeyAction(1, "folder", "", false, 1).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 1) == nullptr);
    }
    void anUnknownKindIsRefused()
    {
        ProfileEditor e;
        QVERIFY(!e.setKeyAction(1, "teleport", "", false, 1).isEmpty());
    }
    void theLargeCellCanHaveAnActionOrNavigation()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        QVERIFY(e.setKeyAction(13, "keys", "f5", false, 1).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 13)->action);
        QVERIFY(e.setKeyAction(13, "next", "", false, 1).isEmpty());
        QVERIFY(keyOf(e.profile(), "a", 13)->nav);
        QVERIFY(DeckStore::parseProfile(e.toJson().toUtf8()).ok());
    }
    void anActionKeepsItsLabel()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setKeyText(1, "Undo");
        e.setKeyAction(1, "keys", "ctrl+z", false, 1);
        QCOMPARE(keyOf(e.profile(), "a", 1)->text, QString("Undo"));
        e.setKeyText(1, "Undo!");
        QVERIFY(keyOf(e.profile(), "a", 1)->action.has_value());
    }
    void everyEditLeavesAProfileTheDaemonWouldAccept()
    {
        ProfileEditor e;
        e.setBase(baseProfile());
        e.setKeyAction(1, "folder", "b", false, 1);
        e.addPage("New");
        e.removePage("c");
        e.setKeyAction(2, "run", "kdialog --msgbox hi", false, 1);
        e.setKeyIcon(3, "/x.png");
        e.setStartPage("b");
        e.setWrap(true);
        const auto r = DeckStore::parseProfile(e.toJson().toUtf8());
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == e.profile());
    }
};

QTEST_GUILESS_MAIN(TstProfileEditor)
#include "tst_profileeditor.moc"
