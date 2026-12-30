// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Key events of the deck becoming desktop input, with a fake sender and a fake device.
#include "deckactions.h"
#include "deckworld.h"
#include "fakeobs.h"
#include "audioactions.h"
#include "obsactions.h"

#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <linux/input-event-codes.h>

namespace {

// The sound system, as a stand-in: what it is doing and whether it answers.
struct StandInAudio : AudioBackend {
    bool muted = false, fails = false;
    int toggles = 0;
    void read(Target, Reply r) override { r(true, muted, QString()); }
    void toggle(Target, Reply r) override
    {
        ++toggles;
        if (fails) {
            r(false, false, "no sound system");
            return;
        }
        muted = !muted;
        r(true, muted, QString());
    }
    void watch(bool) override {}
};

struct FakeSender : InputSender {
    bool up = true;
    QList<std::pair<int, bool>> events;
    bool available() override { return up; }
    QString error() const override { return up ? QString() : QStringLiteral("no uinput here"); }
    void press(int code) override { events.append({code, true}); }
    void release(int code) override { events.append({code, false}); }
    QSet<int> down() const
    {
        QSet<int> d;
        for (const auto &e : events) {
            if (e.second)
                d.insert(e.first);
            else
                d.remove(e.first);
        }
        return d;
    }
};
using Events = QList<std::pair<int, bool>>;

// Two pages with a picture on each of the first five keys; key 2 of page a is a "next page" key.
DeckProfile picturePages(const QString &dir)
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    int n = 0;
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b")}) {
        DeckPage page;
        page.id = id;
        for (int i = 0; i < 5; ++i) {
            const QString path = QStringLiteral("%1/q%2.png").arg(dir).arg(n++);
            QImage img(196, 196, QImage::Format_RGB32);
            img.fill(QColor::fromHsv((n * 53) % 360, 200, 70 + (n * 17) % 110));
            img.save(path);
            DeckKeySpec k;
            k.index = i;
            k.iconPath = path;
            if (id == "a" && i == 2)
                k.nav = NavAction{NavAction::Next, {}};
            page.keys.append(k);
        }
        p.pages.append(page);
    }
    p.start = QStringLiteral("a");
    p.feedback.transitionMs = 30;
    return p;
}

Action keysAction(std::initializer_list<int> codes, bool hold = false)
{
    Action a;
    a.type = Action::Keys;
    a.keys = QList<int>(codes);
    a.hold = hold;
    return a;
}
DeckSettings withActions(std::initializer_list<std::pair<int, Action>> list)
{
    DeckSettings s;
    for (const auto &e : list)
        s.page.append({e.first, {}, {}, e.second});
    return s;
}

DeckKeySpec navKey(int index, NavAction::Op op, const QString &page = {})
{
    DeckKeySpec k;
    k.index = index;
    NavAction n;
    n.op = op;
    n.page = page;
    k.nav = n;
    return k;
}
DeckKeySpec actionKey(int index, const Action &a)
{
    DeckKeySpec k;
    k.index = index;
    k.action = a;
    return k;
}
// A key with a normal action and, when given, a long and a double press one. (A Keys action: its key code shows which one ran.)
DeckKeySpec gestureKey(int index, int normalCode, int longCode = 0, int doubleCode = 0)
{
    DeckKeySpec k;
    k.index = index;
    if (normalCode)
        k.action = keysAction({normalCode});
    if (longCode)
        k.longPress.action = keysAction({longCode});
    if (doubleCode)
        k.doublePress.action = keysAction({doubleCode});
    return k;
}
// What was typed, as the key codes that went down, in order.
QList<int> pressedCodes(const QList<std::pair<int, bool>> &events)
{
    QList<int> out;
    for (const auto &e : events)
        if (e.second)
            out << e.first;
    return out;
}
// Sets (or removes) the two environment variables for the time of a test.
struct EnvGuard {
    EnvGuard(const char *a, const char *b)
    {
        set("KDECK_LONG_PRESS_MS", a);
        set("KDECK_DOUBLE_PRESS_MS", b);
    }
    ~EnvGuard()
    {
        qunsetenv("KDECK_LONG_PRESS_MS");
        qunsetenv("KDECK_DOUBLE_PRESS_MS");
    }
    static void set(const char *name, const char *value)
    {
        if (value)
            qputenv(name, value);
        else
            qunsetenv(name);
    }
};

constexpr int LongMs = 120;
constexpr int DoubleMs = 100;
constexpr int Slack = 30;

// Page a: key 0 = next, key 3 = hold F9.  Page b: key 0 = F5, key 1 = prev, key 13 = goto a.
DeckProfile twoPageProfile()
{
    DeckProfile p = DeckStore::defaultProfile();
    DeckPage a;
    a.id = "a";
    a.keys = {navKey(0, NavAction::Next), actionKey(3, keysAction({KEY_F9}, true))};
    DeckPage b;
    b.id = "b";
    b.keys = {actionKey(0, keysAction({KEY_F5})), navKey(1, NavAction::Prev), navKey(13, NavAction::Goto, "a")};
    p.pages = {a, b};
    p.start = "a";
    return p;
}

} // namespace

class TstDeckActions : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    World world;
    FakeSender sender;
    DeckService *svc = nullptr;
    DeckActions *actions = nullptr;

    void connectDevice()
    {
        world.paths = {"/dev/hidraw15"};
        svc->start();
        QCOMPARE(svc->manager()->state(), DeckManager::Connected);
    }
    void saveFile(const DeckSettings &s) { QVERIFY(DeckStore::save(dir.filePath("deck.json"), s)); }

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
    }
    void init()
    {
        world = World();
        sender = FakeSender();
        QFile::remove(dir.filePath("deck.json"));
        svc = new DeckService(world.hooks(), dir.filePath("deck.json"));
        svc->setReloadDelay(20);
        actions = new DeckActions(svc, &sender);
    }
    void cleanup()
    {
        delete actions;
        delete svc;
        actions = nullptr;
        svc = nullptr;
    }


    // --- OBS keys -----------------------------------------------------------------------------------------------------
    // A key that controls OBS, pressed on the (fake) deck, reaches (a fake) OBS; the engine knows nothing of the connection.
    DeckProfile obsKeyProfile()
    {
        DeckProfile p = DeckStore::defaultProfile();
        DeckPage a;
        a.id = "a";
        DeckKeySpec k;
        k.index = 0;
        k.text = "Rec";
        k.action = Action::fromObs(Action::ObsRecord, {});
        a.keys = {k};
        p.pages = {a};
        p.start = "a";
        return p;
    }
    void anObsKeyPressedOnTheDeckReachesOBS()
    {
        FakeObs obs;
        const QString settings = dir.filePath("obs.json");
        ObsConnection c;
        c.port = obs.port();
        QString err;
        QVERIFY2(ObsSettings::save(settings, c, &err), qPrintable(err));
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), obsKeyProfile()));
        ObsActions obsActions(svc, settings, nowhere());
        obsActions.client()->setTimings(20, 80, 400, 400);
        actions->setObsActions(&obsActions);
        connectDevice();
        QTRY_VERIFY(obsActions.client()->connected());
        auto toggles = [&obs] {
            int n = 0;
            for (const auto &r : obs.requests)
                n += r.first == "ToggleRecord"; // (the state read after connecting is in the list too)
            return n;
        };
        QCOMPARE(toggles(), 0);
        tap(0);
        QTRY_COMPARE(toggles(), 1);
        QVERIFY(actions->error().isEmpty());
        QVERIFY(sender.events.isEmpty()); // nothing was typed or clicked
        // OBS says no: the reason is the actions' error, to be shown like any other
        obs.setScript([](const QString &, const QJsonObject &) {
            FakeObs::Answer a;
            a.code = 702;
            a.comment = "The recording could not be started.";
            return a;
        });
        QSignalSpy changed(actions, &DeckActions::errorChanged);
        tap(0);
        QTRY_COMPARE(actions->error(), QString("The recording could not be started."));
        QVERIFY(changed.count() >= 1);
    }
    void anObsKeyWithoutOBSSaysSoAndOtherKeysStillWork()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), obsKeyProfile()));
        ObsActions obsActions(svc, dir.filePath("none.json"), nowhere()); // nothing listens on the default port
        actions->setObsActions(&obsActions);
        connectDevice();
        QTRY_VERIFY(obsActions.client()->state() != ObsClient::Connected);
        QSignalSpy changed(actions, &DeckActions::errorChanged);
        tap(0);
        QVERIFY2(!actions->error().isEmpty(), "the press must not fail silently");
        QVERIFY2(actions->error().contains("OBS"), qPrintable(actions->error()));
        QCOMPARE(changed.count(), 1);
    }
    void anObsKeyAfterTheObsPartIsGoneSaysSoAndDoesNotCrash()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), obsKeyProfile()));
        auto *obsActions = new ObsActions(svc, dir.filePath("none.json"), nowhere());
        actions->setObsActions(obsActions);
        connectDevice();
        delete obsActions;
        tap(0);
        QVERIFY2(actions->error().contains("not available"), qPrintable(actions->error()));
    }
    void withoutTheObsPartAnObsKeySaysItIsNotSetUp()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), obsKeyProfile()));
        connectDevice();
        tap(0);
        QVERIFY(actions->error().contains("OBS"));
    }

    // --- audio keys (mute the microphone or the speakers) ----------------------------------------------------------------------------
    DeckProfile audioKeyProfile()
    {
        DeckProfile p = DeckStore::defaultProfile();
        DeckPage a;
        a.id = "a";
        DeckKeySpec k;
        k.index = 0;
        k.text = "Mic";
        k.action = Action::fromAudio(Action::AudioMicMute);
        k.looks.append(KeyFace());
        a.keys = {k};
        p.pages = {a};
        p.start = "a";
        return p;
    }
    void anAudioKeyPressedOnTheDeckMutesAndShowsItAndAFailureIsReported()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), audioKeyProfile()));
        StandInAudio audio;
        AudioActions audioActions(svc, &audio);
        actions->setAudioActions(&audioActions);
        connectDevice();
        tap(0);
        QTRY_COMPARE(audio.toggles, 1);
        QVERIFY(audio.muted);
        QVERIFY(actions->error().isEmpty());
        QVERIFY(sender.events.isEmpty()); // nothing was typed or clicked
        QTRY_COMPARE(svc->keyLook("a", 0), 1);
        audio.fails = true;
        tap(0);
        QTRY_COMPARE(actions->error(), QString("no sound system"));
        QCOMPARE(svc->keyLook("a", 0), 1); // the key did not change
    }
    void anAudioKeyAfterTheAudioPartIsGoneSaysSoAndWithoutItNotSetUp()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), audioKeyProfile()));
        connectDevice();
        tap(0);
        QVERIFY2(actions->error().contains("not set up"), qPrintable(actions->error()));
        StandInAudio audio;
        auto *audioActions = new AudioActions(svc, &audio);
        actions->setAudioActions(audioActions);
        delete audioActions;
        tap(0);
        QVERIFY2(actions->error().contains("not available"), qPrintable(actions->error()));
    }

    // --- long press and double press ---------------------------------------------------------------------------
    // One profile with two pages for most of these. Page a: key 5 has F1 (normal), F2 (long) and F3 (double); key 6 has F4 only; key 7
    // has only a double press (F6); key 8 has a normal F7 and a long press that goes to page b. Page b: key 5 has F10 and F11.
    DeckProfile gesturesProfile()
    {
        DeckProfile p = DeckStore::defaultProfile();
        DeckPage a, b;
        a.id = "a";
        b.id = "b";
        DeckKeySpec nav8 = gestureKey(8, KEY_F7);
        nav8.longPress.nav = NavAction{NavAction::Goto, "b"};
        a.keys = {gestureKey(5, KEY_F1, KEY_F2, KEY_F3), actionKey(6, keysAction({KEY_F4})), gestureKey(7, 0, 0, KEY_F6), nav8, navKey(0, NavAction::Goto, "b")};
        b.keys = {gestureKey(5, KEY_F10, KEY_F11), navKey(1, NavAction::Goto, "a")};
        p.pages = {a, b};
        p.start = "a";
        return p;
    }
    void startGestures()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), gesturesProfile()));
        connectDevice();
        actions->gestures()->setTimings({LongMs, DoubleMs});
    }
    void tap(int key) { world.last()->inject(keyReport(key, true)); world.last()->inject(keyReport(key, false)); }
    void down(int key) { world.last()->inject(keyReport(key, true)); }
    void up(int key) { world.last()->inject(keyReport(key, false)); }

    void aKeyWithAGestureActsOnTheTapWhenItComesUpAndAfterTheWait()
    {
        startGestures();
        down(5);
        QVERIFY(sender.events.isEmpty()); // not on the press: it could become a long press
        up(5);
        QVERIFY(sender.events.isEmpty()); // and it could still become a double press
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F1}), DoubleMs + 500);
        QVERIFY(sender.down().isEmpty());
    }
    void aLongPressRunsTheLongActionWhileTheKeyIsStillHeldAndNotTheNormalOne()
    {
        startGestures();
        down(5);
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F2}), LongMs + 500);
        up(5);
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F2})); // nothing else follows the release
    }
    void aDoublePressRunsTheDoubleActionOnceAndNotTheNormalOne()
    {
        startGestures();
        tap(5);
        down(5);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F3})); // at the second press
        up(5);
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F3}));
    }
    void aKeyWithOnlyADoublePressDoesNothingOnATap()
    {
        startGestures();
        tap(7);
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(sender.events.isEmpty());
        tap(7);
        down(7);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F6}));
        up(7);
    }
    void keysWithoutGesturesStillActOnThePressAtOnce()
    {
        startGestures();
        down(6);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F4})); // no waiting for keys that have nothing to wait for
        up(6);
        QVERIFY(sender.down().isEmpty());
    }
    void aGestureMayMoveTheDeck()
    {
        startGestures();
        down(8); // a long press goes to page b
        QTRY_COMPARE_WITH_TIMEOUT(svc->currentPage(), QString("b"), LongMs + 500);
        QVERIFY(sender.events.isEmpty()); // and it did not type anything
        up(8);
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(svc->currentPage(), QString("b"));
        QVERIFY(sender.events.isEmpty()); // the release on the new page does nothing
    }
    void aTapOnAKeyWithAGestureStillRunsTheNormalActionOfTheKey()
    {
        startGestures();
        tap(8);
        QCOMPARE(svc->currentPage(), QString("a")); // tap on a key that has a long press: its F7 runs, at the release
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F7}));
    }
    // A page key moves the deck when it goes down, so the release arrives on the new page, where the same key has gestures.
    void theReleaseOfAPageKeyOnAPageWhereThatKeyHasGesturesDoesNothing()
    {
        startGestures();
        down(0); // key 0 of page a goes to page b ... where key 0 is not special; use key 5, which is, on page b
        QCOMPARE(svc->currentPage(), QString("b"));
        up(0);
        QVERIFY(sender.events.isEmpty());
        // and the same with a key that is a page key on one page and has gestures on the next
        QVERIFY(svc->navigate(NavAction{NavAction::Goto, "a"}));
        sender.events.clear();
        DeckProfile p = gesturesProfile();
        p.pages[0].keys.append(navKey(9, NavAction::Goto, "b")); // page a: key 9 goes to b
        p.pages[1].keys.append(gestureKey(9, KEY_F12, KEY_F9));  // page b: key 9 has gestures
        QVERIFY(svc->updateProfile(p));
        down(9);
        QCOMPARE(svc->currentPage(), QString("b"));
        up(9); // its release must not be taken for a tap of page b's key 9
        QTest::qWait(DoubleMs + LongMs + Slack);
        QVERIFY(sender.events.isEmpty());
    }
    // The detector is reset when what it was configured with changes, so a press made on one page is never acted on as another's.
    void aTapThatWasWaitingWhenThePageChangedIsDropped()
    {
        startGestures();
        down(5);
        up(5); // a tap of page a's key 5 waits for a second press
        QVERIFY(svc->navigate(NavAction{NavAction::Goto, "b"})); // page b's key 5 does other things
        QTest::qWait(DoubleMs + LongMs + Slack);
        QVERIFY(sender.events.isEmpty()); // neither page a's F1 nor page b's F10
    }
    void aLongPressInProgressWhenThePageChangesIsDropped()
    {
        startGestures();
        down(5);
        QTest::qWait(LongMs / 2);
        QVERIFY(svc->navigate(NavAction{NavAction::Goto, "b"}));
        QTest::qWait(LongMs + Slack);
        QVERIFY(sender.events.isEmpty());
        up(5); // and the release of that press is a stray one on page b
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(sender.events.isEmpty());
    }
    void aChangeThatDoesNotTouchTheGesturesDoesNotDisturbOneInProgress()
    {
        startGestures();
        down(5);
        QTest::qWait(LongMs / 3);
        QVERIFY(svc->setBrightness(33)); // a settings change that tells everyone, but changes nothing a gesture depends on
        DeckProfile p = svc->profile();
        p.pages[0].keys[1].action = keysAction({KEY_F5}); // another key of the same page, one without gestures
        QVERIFY(svc->updateProfile(p));
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F2}), LongMs + 500); // the long press still comes
        up(5);
    }
    void editingAGestureActionTakesEffectForTheNextPress()
    {
        startGestures();
        DeckProfile p = svc->profile();
        p.pages[0].keys[0].longPress.action = keysAction({KEY_F8}); // key 5's long press is now F8
        QVERIFY(svc->updateProfile(p));
        down(5);
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F8}), LongMs + 500);
        up(5);
    }
    void theDeviceGoingAwayDropsAGestureInProgress()
    {
        startGestures();
        down(5);
        world.last()->unplug();
        QTest::qWait(LongMs + Slack);
        QVERIFY(sender.events.isEmpty()); // the long press that was coming is not delivered for a deck that is gone
        // and the same for a tap that was waiting for a second press
        world.paths = {"/dev/hidraw15"};
        svc->manager()->scanNow();
        QCOMPARE(svc->manager()->state(), DeckManager::Connected);
        tap(5);
        world.last()->unplug();
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(sender.events.isEmpty());
    }
    void aGestureActionThatFailsIsReportedLikeAKeyPress()
    {
        DeckProfile p = gesturesProfile();
        p.pages[0].keys[0].longPress.action = *Action::fromOpenTarget(QStringLiteral("https://example.com/"));
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), p));
        connectDevice();
        actions->gestures()->setTimings({LongMs, DoubleMs});
        actions->engine()->setLauncher([](const QString &, const QStringList &) { return false; });
        QSignalSpy reported(actions, &DeckActions::errorReported);
        down(5);
        QTRY_COMPARE_WITH_TIMEOUT(reported.count(), 1, LongMs + 500);
        QVERIFY(reported[0][0].toString().contains("example.com"));
        up(5);
    }
    void severalKeysWithGesturesAreIndependent()
    {
        startGestures();
        down(5);
        tap(7); // a tap on another key while key 5 is down
        down(7);
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F6, KEY_F2}), LongMs + 500);
        up(7);
        up(5);
    }

    // --- the screen is locked ------------------------------------------------------------------
    void lockingLetsGoOfAHeldKeyAndKeysDoNothingUntilUnlocked()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        down(3); // hold F9
        QCOMPARE(sender.down(), (QSet<int>{KEY_F9}));
        svc->manager()->setScreenLocked(true);
        QVERIFY(sender.down().isEmpty());
        up(3);
        sender.events.clear();
        tap(0); // a page key
        tap(3);
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(svc->currentPage(), QStringLiteral("a"));
        svc->manager()->setScreenLocked(false);
        down(3);
        QCOMPARE(sender.down(), (QSet<int>{KEY_F9}));
        up(3);
    }
    void aPressHalfWayToALongOrATapIsDroppedByTheLock()
    {
        startGestures();
        down(5); // waiting to become a long press
        svc->manager()->setScreenLocked(true);
        QTest::qWait(LongMs + Slack);
        up(5);
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(sender.events.isEmpty());
        svc->manager()->setScreenLocked(false);
        tap(5); // the next press is a fresh one
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F1}), DoubleMs + 500);
    }
    void aTapStillWaitingForASecondOneIsDroppedByTheLock()
    {
        startGestures();
        tap(5);
        svc->manager()->setScreenLocked(true);
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(sender.events.isEmpty());
    }

    // --- keys that cycle through their looks -----------------------------------------------------------------------
    // Page a: key 5 cycles through three looks and types F1; key 6 has looks but does not cycle; key 7 cycles and has a long press
    // (F2) and a double press (F3); key 8 is a page key (to b) that cycles; key 9 cycles with no action at all. Page b: key 8 is back.
    DeckProfile cyclingProfile()
    {
        DeckProfile p = DeckStore::defaultProfile();
        DeckPage a, b;
        a.id = "a";
        b.id = "b";
        auto looky = [](DeckKeySpec k, bool cycle) {
            k.text = "one";
            k.looks = {{"two", {}}, {"three", {}}};
            k.cycle = cycle;
            return k;
        };
        a.keys = {looky(gestureKey(5, KEY_F1), true), looky(gestureKey(6, KEY_F4), false), looky(gestureKey(7, KEY_F5, KEY_F2, KEY_F3), true),
                  looky(navKey(8, NavAction::Goto, "b"), true), looky(DeckKeySpec{9}, true)};
        b.keys = {navKey(8, NavAction::Goto, "a")};
        p.pages = {a, b};
        p.start = "a";
        return p;
    }
    void startCycling()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), cyclingProfile()));
        connectDevice();
        actions->gestures()->setTimings({LongMs, DoubleMs});
    }
    void aKeyThatCyclesActsOnThePressAndMovesToTheNextLookWhenItComesUp()
    {
        startCycling();
        down(5);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F1})); // the action at once, as for any plain key
        QCOMPARE(svc->keyLook("a", 5), 0);                          // the look waits for the release, so the key stays lit while held
        up(5);
        QCOMPARE(svc->keyLook("a", 5), 1);
        tap(5);
        QCOMPARE(svc->keyLook("a", 5), 2);
        tap(5);
        QCOMPARE(svc->keyLook("a", 5), 0); // round to the first
    }
    void aKeyWithAnActionlessCycleStillMoves()
    {
        startCycling();
        tap(9);
        QCOMPARE(svc->keyLook("a", 9), 1);
        QVERIFY(sender.events.isEmpty());
    }
    void aKeyWithLooksThatDoesNotCycleStaysPut()
    {
        startCycling();
        tap(6);
        QCOMPARE(svc->keyLook("a", 6), 0);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F4}));
    }
    void aReleaseWithoutAPressDoesNotMoveALook()
    {
        startCycling();
        up(5);
        QCOMPARE(svc->keyLook("a", 5), 0);
    }
    void aKeyWithALongAndADoublePressCyclesOnItsTapOnly()
    {
        startCycling();
        down(7); // a long press
        QTRY_COMPARE_WITH_TIMEOUT(pressedCodes(sender.events), (QList<int>{KEY_F2}), LongMs + 500);
        up(7);
        QCOMPARE(svc->keyLook("a", 7), 0);
        tap(7); // a double press
        down(7);
        up(7);
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(svc->keyLook("a", 7), 0);
        sender.events.clear();
        tap(7); // a tap, which comes after the wait
        QCOMPARE(svc->keyLook("a", 7), 0);
        QTRY_COMPARE_WITH_TIMEOUT(svc->keyLook("a", 7), 1, DoubleMs + 500);
        QCOMPARE(pressedCodes(sender.events), (QList<int>{KEY_F5})); // the action first, then the look
    }
    // The page key moves the deck on the press; the look that moves is the one of the key that was pressed, on the page it was on.
    void aPageKeyThatCyclesMovesTheLookOfItsOwnPage()
    {
        startCycling();
        down(8);
        QCOMPARE(svc->currentPage(), QString("b"));
        up(8);
        QCOMPARE(svc->keyLook("a", 8), 1);
        QCOMPARE(svc->keyLook("b", 8), 0); // not the key of the same number on the page that is showing now
    }
    void theDeviceGoingAwayBetweenPressAndReleaseMovesNothing()
    {
        startCycling();
        down(5);
        world.last()->unplug();
        world.paths = {"/dev/hidraw15"};
        svc->manager()->scanNow();
        up(5); // a release that belongs to a press made before: a stray one now
        QCOMPARE(svc->keyLook("a", 5), 0);
    }
    void theLookIsOnTheDeckAfterTheReleaseAndTheHeldKeyWasLit()
    {
        QTemporaryDir icons;
        DeckProfile p = cyclingProfile();
        for (int i = 0; i < 3; ++i) {
            const QString path = icons.filePath(QString("p%1.png").arg(i));
            QImage img(196, 196, QImage::Format_RGB32);
            img.fill(QColor::fromHsv(i * 90, 200, 150));
            img.save(path);
            if (i == 0)
                p.pages[0].keys[0].iconPath = path;
            else
                p.pages[0].keys[0].looks[i - 1].iconPath = path;
        }
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), p));
        connectDevice();
        auto *f = world.last();
        auto resolvedName = [&](int look) {
            DeckSettings s = p.settingsFor("a");
            for (auto &k : s.page)
                if (k.index == 5)
                    k = k.shownAs(look);
            for (const auto &k : DeckStore::toPageKeys(s).keys)
                if (k.index == 5)
                    return k.iconName;
            return QString();
        };
        f->written.clear();
        down(5);
        const auto lit = uploadedKeys(f->written, D200::PartialUpdateButtons);
        QVERIFY(!lit.isEmpty() && lit.first().contains(5));
        QVERIFY(lit.first()[5] != resolvedName(0)); // the highlight of the key
        up(5);
        QTest::qWait(250); // past the highlight's minimum time
        QCOMPARE(deckShows(f->written)[5], resolvedName(1)); // and then its next look, not the old one put back
    }

    // The two times can be set from the environment (for trying them out on a real deck, and for tests): KDECK_LONG_PRESS_MS and
    // KDECK_DOUBLE_PRESS_MS. Anything that is not a sensible number is ignored.
    KeyGestures::Timings timesFor(const char *longMs, const char *doubleMs)
    {
        EnvGuard env(longMs, doubleMs);
        World w2;
        DeckService s2(w2.hooks(), dir.filePath("other.json"));
        FakeSender sender2;
        DeckActions a2(&s2, &sender2);
        return a2.gestures()->timings();
    }
    void theTimesAreTheStudioDefaultsUnlessTheEnvironmentSaysOtherwise()
    {
        auto t = timesFor(nullptr, nullptr);
        QCOMPARE(t.longMs, 600);
        QCOMPARE(t.doubleMs, 300);
        t = timesFor("450", "220");
        QCOMPARE(t.longMs, 450);
        QCOMPARE(t.doubleMs, 220);
        t = timesFor("800", nullptr); // each on its own
        QCOMPARE(t.longMs, 800);
        QCOMPARE(t.doubleMs, 300);
        t = timesFor(nullptr, "150");
        QCOMPARE(t.longMs, 600);
        QCOMPARE(t.doubleMs, 150);
    }
    void nonsenseInTheEnvironmentIsIgnored()
    {
        for (const char *bad : {"", "abc", "12x", "-5", "0", "1e3", "999999999999", "0x20"}) {
            const auto t = timesFor(bad, bad);
            QVERIFY2(t.longMs == 600 && t.doubleMs == 300, bad);
        }
        // just outside each limit (a number that is fine for one of the two can be too small or too big for the other)
        auto t = timesFor("99", "49");
        QVERIFY(t.longMs == 600 && t.doubleMs == 300);
        t = timesFor("5001", "2001");
        QVERIFY(t.longMs == 600 && t.doubleMs == 300);
        t = timesFor("99", "99"); // 99 is too short for a long press, but fine for the wait for a second press
        QVERIFY(t.longMs == 600 && t.doubleMs == 99);
        // the edges that are allowed
        QCOMPARE(timesFor("100", "50").longMs, 100);
        QCOMPARE(timesFor("100", "50").doubleMs, 50);
        QCOMPARE(timesFor("5000", "2000").longMs, 5000);
        QCOMPARE(timesFor("5000", "2000").doubleMs, 2000);
    }

    // --- pages -----------------------------------------------------------------------------
    void aNavigationKeyChangesThePageAndDoesNotTypeAnything()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QCOMPARE(svc->currentPage(), QString("b"));
        QVERIFY(sender.events.isEmpty());
    }
    void theReleaseOfANavigationKeyDoesNotTriggerTheNewPagesKey()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));  // page a, key 0 = next -> now on b
        world.last()->inject(keyReport(0, false)); // arrives on b, where key 0 = F5
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(svc->currentPage(), QString("b"));
    }
    // A hold action would be released by a stray release, so this shows the release really was taken.
    void theReleaseOfANavigationKeyIsNotPassedToAHoldActionOnTheNewPage()
    {
        DeckProfile p = twoPageProfile();
        p.pages[1].keys[0].action = keysAction({KEY_F5}, true);
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), p));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        QVERIFY(sender.events.isEmpty()); // no F5 up without an F5 down
    }
    void anActionOnTheNewPageWorksAtOnce()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        world.last()->inject(keyReport(0, true)); // key 0 on page b
        world.last()->inject(keyReport(0, false));
        QCOMPARE(sender.events, (Events{{KEY_F5, true}, {KEY_F5, false}}));
    }
    void theOldPagesActionsStopWorking()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        world.last()->inject(keyReport(3, true)); // page a had F9 here
        world.last()->inject(keyReport(3, false));
        QVERIFY(sender.events.isEmpty());
    }
    void aPageKeyLightsUpBeforeTheNewPageArrivesAndThePageIsNotUndoneByLettingGo()
    {
        QTemporaryDir icons;
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), picturePages(icons.path())));
        connectDevice();
        auto *f = world.last();
        f->written.clear();
        f->inject(keyReport(2, true));
        QCOMPARE(svc->currentPage(), QString("b"));
        auto pictures = [&] {
            QMap<int, QString> names;
            for (const auto &k : DeckStore::toPageKeys(svc->settings()).keys)
                if (k.index < 5)
                    names.insert(k.index, k.iconName);
            return names;
        };
        const auto sent = uploadedKeys(f->written, D200::PartialUpdateButtons);
        QVERIFY(sent.size() >= 2);
        QCOMPARE(sent[0].keys(), (QList<int>{2})); // the highlight of the key that was pressed, drawn first
        QVERIFY(sent[0][2] != pictures()[2]);
        QTRY_COMPARE_WITH_TIMEOUT(deckShows(f->written).value(4), pictures()[4], 3000); // the wipe has reached the last column
        f->inject(keyReport(2, false));
        QTest::qWait(200);
        QCOMPARE(deckShows(f->written).value(2), pictures()[2]); // the new page's picture, not the old one put back
    }
    void navigationKeysWorkOnPressOnlyAndOnTheLargeCell()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, false)); // a stray release
        QCOMPARE(svc->currentPage(), QString("a"));
        world.last()->inject(keyReport(0, true));
        QCOMPARE(svc->currentPage(), QString("b"));
        world.last()->inject(keyReport(13, true)); // goto a
        QCOMPARE(svc->currentPage(), QString("a"));
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(1, true)); // prev
        QCOMPARE(svc->currentPage(), QString("a"));
    }
    void aHeldKeyIsLetGoWhenThePageChanges()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(3, true)); // hold F9
        QVERIFY(sender.down().contains(KEY_F9));
        world.last()->inject(keyReport(0, true)); // next page while it is held
        QVERIFY(sender.down().isEmpty());
    }
    void aKeyThatIsHeldAcrossAPageChangeIsNotRepeatedByTheNewPage()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        const auto before = sender.events.size();
        world.last()->inject(keyReport(1, true)); // prev: back to a
        world.last()->inject(keyReport(1, false));
        QCOMPARE(sender.events.size(), before);
        QCOMPARE(svc->currentPage(), QString("a"));
    }

    void aNotificationKeyReachesTheNotifierAndNothingIsTyped()
    {
        QList<std::pair<QString, QString>> shown;
        actions->engine()->setNotifier([&shown](const QString &title, const QString &body) {
            shown.append({title, body});
            return true;
        }); // never the real service from a test
        DeckSettings s;
        DeckKeySpec k;
        k.index = 6;
        k.action = *Action::fromNotifyText(QStringLiteral("Build done | passed"));
        s.page = {k};
        saveFile(s);
        connectDevice();
        world.last()->inject(keyReport(6, true));
        world.last()->inject(keyReport(6, false));
        QCOMPARE(shown, (QList<std::pair<QString, QString>>{{QStringLiteral("Build done"), QStringLiteral("passed")}}));
        QVERIFY(sender.events.isEmpty());
        QVERIFY(actions->error().isEmpty());
    }
    void aKeyPressRunsTheActionFromTheSavedFile()
    {
        saveFile(withActions({{2, keysAction({KEY_LEFTCTRL, KEY_Z})}}));
        connectDevice();
        world.last()->inject(keyReport(2, true));
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_Z, true}, {KEY_Z, false}, {KEY_LEFTCTRL, false}}));
    }
    void theLargeCellCanHaveAnAction()
    {
        saveFile(withActions({{13, keysAction({KEY_F5})}}));
        connectDevice();
        world.last()->inject(keyReport(13, true));
        QCOMPARE(sender.events, (Events{{KEY_F5, true}, {KEY_F5, false}}));
    }
    void keysWithoutAnActionDoNothing()
    {
        saveFile(withActions({{2, keysAction({KEY_A})}}));
        connectDevice();
        world.last()->inject(keyReport(3, true));
        world.last()->inject(keyReport(3, false));
        QVERIFY(sender.events.isEmpty());
    }
    void withNoFileNothingHappens()
    {
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.events.isEmpty());
    }
    void anUpdateTakesEffectAtOnce()
    {
        connectDevice();
        world.last()->inject(keyReport(1, true));
        QVERIFY(sender.events.isEmpty());
        QVERIFY(svc->updateSettings(withActions({{1, keysAction({KEY_B})}})));
        world.last()->inject(keyReport(1, true));
        QCOMPARE(sender.events, (Events{{KEY_B, true}, {KEY_B, false}}));
    }
    void anExternalEditOfTheFileTakesEffect()
    {
        connectDevice();
        saveFile(withActions({{4, keysAction({KEY_C})}}));
        QTRY_VERIFY(svc->settings().page.size() == 1);
        world.last()->inject(keyReport(4, true));
        QCOMPARE(sender.events, (Events{{KEY_C, true}, {KEY_C, false}}));
    }
    void aHeldKeyIsReleasedWhenTheKeyComesUp()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        world.last()->inject(keyReport(0, false));
        QVERIFY(sender.down().isEmpty());
    }
    void unpluggingReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT, KEY_SPACE}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(!sender.down().isEmpty());
        world.last()->unplug();
        QVERIFY(sender.down().isEmpty());
    }
    void stoppingTheServiceReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTALT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        svc->stop();
        QVERIFY(sender.down().isEmpty());
    }
    void changingTheSettingsReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTCTRL}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(svc->updateSettings(withActions({{0, keysAction({KEY_A})}})));
        QVERIFY(sender.down().isEmpty());
    }
    void aSettingThatDoesNotTouchTheActionsDoesNotLetGoOfAHeldKey()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        DeckSettings s = svc->settings();
        s.brightness = 40; // only the brightness changes
        QVERIFY(svc->updateSettings(s));
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        world.last()->inject(keyReport(0, false));
        QVERIFY(sender.down().isEmpty());
    }
    void actionsComeBackAfterAReplug()
    {
        saveFile(withActions({{1, keysAction({KEY_D})}}));
        connectDevice();
        world.last()->unplug();
        world.paths = {};
        svc->manager()->scanNow();
        world.paths = {"/dev/hidraw15"};
        svc->manager()->scanNow();
        QCOMPARE(svc->manager()->state(), DeckManager::Connected);
        sender.events.clear();
        world.last()->inject(keyReport(1, true));
        QCOMPARE(sender.events, (Events{{KEY_D, true}, {KEY_D, false}}));
    }
    void aSenderThatCannotWorkIsReported()
    {
        sender.up = false;
        saveFile(withActions({{0, keysAction({KEY_A})}}));
        QSignalSpy err(actions, &DeckActions::errorChanged);
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(actions->error(), QStringLiteral("no uinput here"));
        QCOMPARE(err.count(), 1);
    }
    void destroyingTheGlueReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        delete actions;
        actions = nullptr;
        QVERIFY(sender.down().isEmpty());
    }
};

QTEST_MAIN(TstDeckActions)
#include "tst_deckactions.moc"
