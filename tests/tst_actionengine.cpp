// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Key presses becoming desktop input, with a fake sender: the real uinput path is never touched by tests
// (it would type into live windows).
#include "actionengine.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>
#include <linux/input-event-codes.h>

namespace {

struct FakeSender : InputSender {
    bool up = true;
    QString why = QStringLiteral("no uinput here");
    QList<std::pair<int, bool>> events;  ///< (code, down)
    QList<std::pair<int, int>> scrolls;  ///< (horizontal, vertical) notches
    bool available() override { return up; }
    QString error() const override { return up ? QString() : why; }
    void press(int code) override { events.append({code, true}); }
    void release(int code) override { events.append({code, false}); }
    void scroll(int horizontal, int vertical) override { scrolls.append({horizontal, vertical}); }
    /// What is down right now (presses minus releases).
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

Action keys(std::initializer_list<int> codes, bool hold = false)
{
    Action a;
    a.type = Action::Keys;
    a.keys = QList<int>(codes);
    a.hold = hold;
    return a;
}
Action scrollAction(int direction, int notches = 1, bool hold = false)
{
    Action a;
    a.type = Action::Scroll;
    a.scrollDirection = direction;
    a.notches = notches;
    a.hold = hold;
    return a;
}
Action click(int button, bool hold = false)
{
    Action a;
    a.type = Action::Click;
    a.mouseButton = button;
    a.hold = hold;
    return a;
}
ActionBindings bindings(std::initializer_list<std::pair<int, Action>> list)
{
    ActionBindings b;
    for (const auto &e : list)
        b.set(e.first, e.second);
    return b;
}

} // namespace

class TstActionEngine : public QObject
{
    Q_OBJECT
    FakeSender sender;
    ActionEngine *engine = nullptr;
    QList<std::pair<QString, QStringList>> launched;
    bool launchSucceeds = true;
    QList<std::pair<QString, QString>> notified;
    bool notifySucceeds = true;

    void press(int k) { engine->onKey(k, true); }
    void release(int k) { engine->onKey(k, false); }
    void bind(std::initializer_list<std::pair<int, Action>> list) { engine->setBindings(bindings(list)); }

private Q_SLOTS:
    void init()
    {
        sender = FakeSender();
        launched.clear();
        launchSucceeds = true;
        notified.clear();
        notifySucceeds = true;
        engine = new ActionEngine(&sender, this);
        // nor show a real notification
        engine->setNotifier([this](const QString &title, const QString &body) {
            notified.append({title, body});
            return notifySucceeds;
        });
        // never start a real program from a test (the default launcher would)
        engine->setLauncher([this](const QString &program, const QStringList &args) {
            launched.append({program, args});
            return launchSucceeds;
        });
    }
    void cleanup()
    {
        delete engine;
        engine = nullptr;
    }

    // ---- keys and clicks --------------------------------------------------------------------
    void aTapPressesTheKeysInOrderAndReleasesThemBackwardsAtOnce()
    {
        bind({{0, keys({KEY_LEFTCTRL, KEY_Z})}});
        press(0);
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_Z, true}, {KEY_Z, false}, {KEY_LEFTCTRL, false}}));
        release(0);
        QCOMPARE(sender.events.size(), 4); // letting go adds nothing
    }
    void aHoldKeepsTheKeysDownUntilTheKeyComesUp()
    {
        bind({{1, keys({KEY_LEFTSHIFT, KEY_SPACE}, true)}});
        press(1);
        QCOMPARE(sender.events, (Events{{KEY_LEFTSHIFT, true}, {KEY_SPACE, true}}));
        QCOMPARE(sender.down(), (QSet<int>{KEY_LEFTSHIFT, KEY_SPACE}));
        release(1);
        QCOMPARE(sender.events.mid(2), (Events{{KEY_SPACE, false}, {KEY_LEFTSHIFT, false}}));
        QVERIFY(sender.down().isEmpty());
    }
    void clicksWorkAsTapAndAsHold()
    {
        bind({{0, click(BTN_MIDDLE)}, {1, click(BTN_LEFT, true)}});
        press(0);
        QCOMPARE(sender.events, (Events{{BTN_MIDDLE, true}, {BTN_MIDDLE, false}}));
        press(1);
        QVERIFY(sender.down().contains(BTN_LEFT));
        release(1);
        QVERIFY(sender.down().isEmpty());
    }
    void aSecondPressOfAHeldKeyAndAStrayReleaseDoNothing()
    {
        bind({{0, keys({KEY_A}, true)}});
        release(0); // never pressed
        QVERIFY(sender.events.isEmpty());
        press(0);
        press(0); // a duplicate down event
        QCOMPARE(sender.events.size(), 1);
        release(0);
        release(0);
        QCOMPARE(sender.events.size(), 2);
    }
    void aKeyWithoutAnActionDoesNothing()
    {
        bind({{0, keys({KEY_A})}});
        press(5);
        release(5);
        QVERIFY(sender.events.isEmpty());
        QVERIFY(sender.scrolls.isEmpty());
    }
    void theLargeCellIsJustAnotherKey()
    {
        bind({{13, keys({KEY_F5})}});
        press(13);
        QCOMPARE(sender.events, (Events{{KEY_F5, true}, {KEY_F5, false}}));
    }
    void aSharedModifierStaysDownUntilTheLastKeyThatNeedsItIsReleased()
    {
        bind({{0, keys({KEY_LEFTCTRL, KEY_Z}, true)}, {1, keys({KEY_LEFTCTRL, KEY_X}, true)}});
        press(0);
        press(1);
        QCOMPARE(sender.events.count({KEY_LEFTCTRL, true}), 1); // pressed once, not twice
        release(0);
        QVERIFY(sender.down().contains(KEY_LEFTCTRL)); // still needed by key 1
        QVERIFY(!sender.down().contains(KEY_Z));
        release(1);
        QVERIFY(sender.down().isEmpty());
    }
    void newBindingsReplaceTheOldOnes()
    {
        bind({{0, keys({KEY_A})}});
        bind({{0, keys({KEY_B})}});
        press(0);
        QCOMPARE(sender.events, (Events{{KEY_B, true}, {KEY_B, false}}));
        bind({});
        sender.events.clear();
        press(0);
        QVERIFY(sender.events.isEmpty());
    }

    // ---- scrolling -----------------------------------------------------------------------------
    void aScrollTapScrollsOnceInTheRightDirection()
    {
        bind({{0, scrollAction(Action::ScrollDown, 3)},
              {1, scrollAction(Action::ScrollUp)},
              {2, scrollAction(Action::ScrollRight, 2)},
              {3, scrollAction(Action::ScrollLeft)}});
        press(0); release(0);
        QCOMPARE(sender.scrolls, (QList<std::pair<int, int>>{{0, -3}}));
        press(1); release(1);
        QCOMPARE(sender.scrolls.last(), (std::pair<int, int>{0, 1}));
        press(2); release(2);
        QCOMPARE(sender.scrolls.last(), (std::pair<int, int>{2, 0}));
        press(3); release(3);
        QCOMPARE(sender.scrolls.last(), (std::pair<int, int>{-1, 0}));
        QCOMPARE(sender.scrolls.size(), 4);
        QVERIFY(sender.events.isEmpty()); // scrolling presses no keys
    }
    void aScrollHoldKeepsScrollingUntilTheKeyComesUp()
    {
        engine->setScrollRepeatInterval(15);
        bind({{0, scrollAction(Action::ScrollDown, 1, true)}});
        press(0);
        QCOMPARE(sender.scrolls.size(), 1); // at once
        QTRY_VERIFY_WITH_TIMEOUT(sender.scrolls.size() >= 4, 1000); // and again while held
        release(0);
        const int n = sender.scrolls.size();
        QTest::qWait(100);
        QCOMPARE(sender.scrolls.size(), n); // stopped
    }
    void aScrollHoldStopsWhenThingsGoWrong()
    {
        engine->setScrollRepeatInterval(15);
        const auto b = bindings({{0, scrollAction(Action::ScrollUp, 1, true)}});
        for (int reason = 0; reason < 2; ++reason) {
            engine->setBindings(b);
            sender.scrolls.clear();
            press(0);
            QTRY_VERIFY_WITH_TIMEOUT(sender.scrolls.size() >= 2, 500);
            if (reason == 0)
                engine->releaseAll(); // the device went away
            else
                engine->setBindings({}); // the configuration changed
            const int n = sender.scrolls.size();
            QTest::qWait(80);
            QCOMPARE(sender.scrolls.size(), n);
        }
    }
    void twoScrollsHeldTogetherKeepRepeatingUntilBothAreReleased()
    {
        engine->setScrollRepeatInterval(15);
        bind({{0, scrollAction(Action::ScrollUp, 1, true)}, {1, scrollAction(Action::ScrollDown, 1, true)}});
        press(0);
        press(1);
        release(0);
        sender.scrolls.clear();
        QTRY_VERIFY_WITH_TIMEOUT(sender.scrolls.size() >= 3, 1000); // key 1 still repeating
        for (const auto &s : sender.scrolls)
            QCOMPARE(s.second, -1);
        release(1);
        sender.scrolls.clear();
        QTest::qWait(80);
        QVERIFY(sender.scrolls.isEmpty());
    }

    void aReleasedScrollDoesNotComeBackWhenAnotherOneStarts()
    {
        engine->setScrollRepeatInterval(15);
        bind({{0, scrollAction(Action::ScrollUp, 1, true)}, {1, scrollAction(Action::ScrollDown, 1, true)}});
        press(0);
        engine->releaseAll(); // the device went away while key 0 was held
        sender.scrolls.clear();
        press(1);
        QTRY_VERIFY_WITH_TIMEOUT(sender.scrolls.size() >= 3, 1000);
        for (const auto &s : sender.scrolls)
            QCOMPARE(s.second, -1); // only key 1's direction
        release(1);
    }

    // ---- running a program ------------------------------------------------------------------------
    void aNotifyActionShowsTheNotificationAndNeedsNoWorkingSender()
    {
        sender.up = false; // no /dev/uinput: a notification does not need it
        bind({{4, *Action::fromNotifyText(QStringLiteral("Build done | All tests passed"))}});
        press(4);
        QCOMPARE(notified, (QList<std::pair<QString, QString>>{{QStringLiteral("Build done"), QStringLiteral("All tests passed")}}));
        QVERIFY(engine->error().isEmpty());
        QVERIFY(sender.events.isEmpty());
        QVERIFY(launched.isEmpty());
        release(4);
        QCOMPARE(notified.size(), 1); // once per press
    }
    void aNotificationThatCannotBeShownIsReportedAndRecovers()
    {
        bind({{4, *Action::fromNotifyText(QStringLiteral("Hi"))}});
        QSignalSpy err(engine, &ActionEngine::errorChanged);
        notifySucceeds = false;
        press(4);
        QVERIFY(!engine->error().isEmpty());
        QVERIFY(engine->error().contains(QStringLiteral("notification")));
        QCOMPARE(err.count(), 1);
        notifySucceeds = true;
        press(4);
        QVERIFY(engine->error().isEmpty());
        QCOMPARE(err.count(), 2);
    }
    void aNotificationDoesNotDisturbWhatIsHeld()
    {
        bind({{1, keys({KEY_LEFTSHIFT}, true)}, {2, *Action::fromNotifyText(QStringLiteral("Hi"))}});
        press(1);
        press(2);
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        release(1);
        QVERIFY(sender.down().isEmpty());
        QCOMPARE(notified.size(), 1);
    }
    void aRunActionLaunchesTheProgramWithItsArgumentsAndNoShell()
    {
        bind({{0, *Action::fromCommandText(QStringLiteral("notify-send \"two words\" $HOME; ls"))}});
        press(0);
        QCOMPARE(launched.size(), 1);
        QCOMPARE(launched.at(0).first, QStringLiteral("notify-send"));
        QCOMPARE(launched.at(0).second, (QStringList{QStringLiteral("two words"), QStringLiteral("$HOME;"), QStringLiteral("ls")})); // literal
        release(0);
        QCOMPARE(launched.size(), 1); // only on the press
        QVERIFY(sender.events.isEmpty()); // and it needs no input device
    }
    void aRunActionNeedsNoWorkingSender()
    {
        sender.up = false;
        bind({{0, *Action::fromCommandText(QStringLiteral("true"))}});
        press(0);
        QCOMPARE(launched.size(), 1);
        QVERIFY(engine->error().isEmpty());
    }
    void aRunActionThatCannotStartIsReportedAndRecovers()
    {
        bind({{0, *Action::fromCommandText(QStringLiteral("/no/such/program"))}});
        launchSucceeds = false;
        QSignalSpy changed(engine, &ActionEngine::errorChanged);
        press(0);
        QVERIFY(engine->error().contains(QStringLiteral("/no/such/program")));
        QCOMPARE(changed.count(), 1);
        release(0);
        launchSucceeds = true;
        press(0);
        QVERIFY(engine->error().isEmpty());
        QCOMPARE(changed.count(), 2);
    }

    // ---- macros -------------------------------------------------------------------------------------
    void aMacroPlaysItsStepsInOrderWithItsPauses()
    {
        bind({{0, *Action::fromMacroText(QStringLiteral("ctrl+a; wait 40; click left; scroll down 2; f5"))}});
        QElapsedTimer clock;
        clock.start();
        press(0);
        // the first step goes out at once, then the pause, then the rest
        QCOMPARE(sender.events.mid(0, 4), (Events{{KEY_LEFTCTRL, true}, {KEY_A, true}, {KEY_A, false}, {KEY_LEFTCTRL, false}}));
        QVERIFY(!sender.events.contains({BTN_LEFT, true}));
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_F5, false}), 2000);
        QVERIFY2(clock.elapsed() >= 35, "the pause was skipped");
        QCOMPARE(sender.events.mid(4), (Events{{BTN_LEFT, true}, {BTN_LEFT, false}, {KEY_F5, true}, {KEY_F5, false}}));
        QCOMPARE(sender.scrolls, (QList<std::pair<int, int>>{{0, -2}}));
        QVERIFY(sender.down().isEmpty());
    }
    void aMacroReallyWaitsForTheTimeItWasToldTo()
    {
        bind({{0, *Action::fromMacroText(QStringLiteral("a; wait 250; b"))}});
        press(0);
        QTest::qWait(120);
        QVERIFY2(!sender.events.contains({KEY_B, true}), "the second step came before the pause was over");
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_B, true}), 1500);
    }
    void aMacroRunsOnceNoMatterHowManyTimesTheKeyIsPressedMeanwhile()
    {
        bind({{0, *Action::fromMacroText(QStringLiteral("a; wait 60; b"))}});
        press(0);
        release(0);
        press(0); // while it is still waiting
        release(0);
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.contains({KEY_B, false}), 2000);
        QTest::qWait(100);
        QCOMPARE(sender.events.count({KEY_A, true}), 1);
        QCOMPARE(sender.events.count({KEY_B, true}), 1);
        press(0); // once it has finished it can run again
        QTRY_COMPARE_WITH_TIMEOUT(sender.events.count({KEY_A, true}), 2, 500);
    }
    void aMacroStopsWhenThingsGoWrong()
    {
        const auto b = bindings({{0, *Action::fromMacroText(QStringLiteral("a; wait 80; b"))}});
        for (int reason = 0; reason < 2; ++reason) {
            engine->setBindings(b);
            sender.events.clear();
            press(0);
            QCOMPARE(sender.events.count({KEY_A, true}), 1);
            if (reason == 0)
                engine->releaseAll();
            else
                engine->setBindings({});
            QTest::qWait(150);
            QVERIFY2(!sender.events.contains({KEY_B, true}), qPrintable(QStringLiteral("macro went on after reason %1").arg(reason)));
            release(0);
        }
    }
    void aMacroStopsWhenTheEngineGoesAway()
    {
        bind({{0, *Action::fromMacroText(QStringLiteral("a; wait 60; b"))}});
        press(0);
        delete engine;
        engine = nullptr;
        QTest::qWait(150);
        QVERIFY(!sender.events.contains({KEY_B, true})); // no timer outlived it
    }
    void aMacroWithoutAWorkingSenderDoesNothingAndSaysWhy()
    {
        sender.up = false;
        bind({{0, *Action::fromMacroText(QStringLiteral("a; wait 20; b"))}});
        press(0);
        QTest::qWait(80);
        QVERIFY(sender.events.isEmpty());
        QVERIFY(engine->error().contains(QStringLiteral("uinput")));
    }

    // ---- nothing stays stuck --------------------------------------------------------------------------
    void releaseAllLetsGoOfEverythingHeld()
    {
        bind({{0, keys({KEY_LEFTCTRL, KEY_Z}, true)}, {1, click(BTN_LEFT, true)}});
        press(0);
        press(1);
        QVERIFY(!sender.down().isEmpty());
        engine->releaseAll();
        QVERIFY(sender.down().isEmpty());
        const int n = sender.events.size();
        release(0); // the real release arrives later and is harmless
        release(1);
        QCOMPARE(sender.events.size(), n);
    }
    void changingTheBindingsReleasesWhatIsHeld()
    {
        bind({{0, keys({KEY_LEFTSHIFT}, true)}});
        press(0);
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        bind({{0, keys({KEY_A})}});
        QVERIFY(sender.down().isEmpty());
    }
    void destroyingTheEngineReleasesWhatIsHeld()
    {
        bind({{0, keys({KEY_LEFTALT, KEY_TAB}, true)}});
        press(0);
        QVERIFY(!sender.down().isEmpty());
        delete engine;
        engine = nullptr;
        QVERIFY(sender.down().isEmpty());
    }

    // ---- no working sender ---------------------------------------------------------------------------------
    void withoutAWorkingSenderNothingIsSentAndTheReasonIsReported()
    {
        sender.up = false;
        bind({{0, keys({KEY_A})}, {1, scrollAction(Action::ScrollUp)}});
        QSignalSpy changed(engine, &ActionEngine::errorChanged);
        press(0);
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(engine->error(), QStringLiteral("no uinput here"));
        QCOMPARE(changed.count(), 1);
        press(1);
        QVERIFY(sender.scrolls.isEmpty());
        QCOMPARE(changed.count(), 1); // the same reason is not announced twice
        sender.up = true; // the udev rule got fixed
        release(0);
        press(0);
        QCOMPARE(sender.events, (Events{{KEY_A, true}, {KEY_A, false}}));
        QVERIFY(engine->error().isEmpty());
        QCOMPARE(changed.count(), 2);
    }
};

QTEST_GUILESS_MAIN(TstActionEngine)
#include "tst_actionengine.moc"
