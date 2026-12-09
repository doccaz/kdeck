// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// How a key was pressed (a tap, held for a while, or twice in a row), worked out from nothing but its down and up events and two
// times. The times are shortened here so that the tests are quick; they use the real clock, so every wait has some room.
#include "keygestures.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>

Q_DECLARE_METATYPE(KeyGestures::Gesture)

namespace {
constexpr int LongMs = 120;
constexpr int DoubleMs = 120;
constexpr int Slack = 25; // how late a timer may be before a test calls it wrong
}

class TstKeyGestures : public QObject
{
    Q_OBJECT
    KeyGestures g;
    QList<QPair<int, KeyGestures::Gesture>> got;

    void configure(bool withLong, bool withDouble, int key = 3)
    {
        g.setKeys({{key, {withLong, withDouble}}});
    }
    void press(int key = 3) { g.onKey(key, true); }
    void release(int key = 3) { g.onKey(key, false); }
    QList<KeyGestures::Gesture> gestures() const
    {
        QList<KeyGestures::Gesture> out;
        for (const auto &e : got)
            out << e.second;
        return out;
    }

private Q_SLOTS:
    void initTestCase() { qRegisterMetaType<KeyGestures::Gesture>(); }
    void init()
    {
        got.clear();
        g.disconnect();
        g.reset();
        g.setKeys({});
        g.setTimings({LongMs, DoubleMs});
        connect(&g, &KeyGestures::gesture, this, [this](int key, KeyGestures::Gesture what) { got.append({key, what}); });
    }

    // --- which keys it looks after ------------------------------------------------------------------
    void onlyConfiguredKeysAreHandled()
    {
        configure(true, false, 3);
        QVERIFY(g.handles(3));
        QVERIFY(!g.handles(4));
        press(4); // not its business: nothing happens, however it is pressed
        release(4);
        QTest::qWait(LongMs + DoubleMs + Slack);
        QVERIFY(got.isEmpty());
    }

    // --- a key with a long press ----------------------------------------------------------------------
    void aShortPressOfAKeyWithALongPressIsATapWhenItComesUp()
    {
        configure(true, false);
        press();
        QVERIFY(got.isEmpty()); // nothing yet: it could still become a long press
        release();
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap})); // at once, with no double press to wait for
        QTest::qWait(LongMs + Slack);
        QCOMPARE(got.size(), 1); // and the long press never comes
    }
    void aKeyHeldLongEnoughIsALongPressAtTheMomentTheTimeIsUp()
    {
        configure(true, false);
        QElapsedTimer clock;
        clock.start();
        press();
        QTest::qWait(LongMs / 2);
        QVERIFY(got.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, LongMs + 500);
        QVERIFY2(clock.elapsed() >= LongMs - 5, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Long}));
        release(); // the release after a long press does nothing
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(got.size(), 1);
    }
    void aLongPressIsReportedOnceHoweverLongTheKeyStaysDown()
    {
        configure(true, false);
        press();
        QTest::qWait(LongMs * 3);
        QCOMPARE(got.size(), 1);
    }

    // --- a key with a double press ---------------------------------------------------------------------
    void aSinglePressOfAKeyWithADoublePressIsATapOnlyAfterTheWait()
    {
        configure(false, true);
        QElapsedTimer clock;
        clock.start();
        press();
        release();
        QVERIFY(got.isEmpty()); // it may still become a double press
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, DoubleMs + 500);
        QVERIFY2(clock.elapsed() >= DoubleMs - 5, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap}));
    }
    void twoQuickPressesAreADoublePressAtTheSecondPressNotATap()
    {
        configure(false, true);
        press();
        release();
        QTest::qWait(DoubleMs / 3);
        press(); // the second press, inside the window
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Double})); // at once, before the second release
        release();
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(got.size(), 1); // no tap follows
    }
    void aSecondPressAfterTheWindowStartsAFreshSequence()
    {
        configure(false, true);
        press();
        release();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, DoubleMs + 500); // the tap
        press();
        release();
        QCOMPARE(got.size(), 1); // this one is waiting again
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 2, DoubleMs + 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap, KeyGestures::Tap}));
    }
    void threeQuickPressesAreADoublePressAndThenANewSequence()
    {
        configure(false, true);
        press();
        release();
        press(); // double
        release();
        press(); // starts again
        release();
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Double}));
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 2, DoubleMs + 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Double, KeyGestures::Tap}));
    }
    void aDoublePressOnlyKeyHasNoLongPressHoweverLongItIsHeld()
    {
        configure(false, true);
        press();
        QTest::qWait(LongMs * 3);
        QVERIFY(got.isEmpty()); // no long press configured: nothing fires while it is held
        release();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, DoubleMs + 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap}));
    }

    // --- both ------------------------------------------------------------------------------------------
    void aKeyWithBothSortsOutTapDoubleAndLong()
    {
        configure(true, true);
        press(); // a tap, after the wait
        release();
        QVERIFY(got.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, DoubleMs + 500);
        press(); // a double press
        release();
        press();
        release();
        QCOMPARE(got.size(), 2);
        QTest::qWait(DoubleMs + Slack);
        press(); // a long press
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 3, LongMs + 500);
        release();
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap, KeyGestures::Double, KeyGestures::Long}));
    }
    void theSecondPressOfADoublePressHeldLongIsNotAlsoALongPress()
    {
        configure(true, true);
        press();
        release();
        press(); // double, and then it is held on
        QTest::qWait(LongMs * 2);
        release();
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Double}));
    }
    void aLongPressNeverBecomesATapOrStartsADoublePress()
    {
        configure(true, true);
        press();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, LongMs + 500);
        release();
        press(); // right after a long press: a new press, not the second of a pair
        release();
        QCOMPARE(got.size(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 2, DoubleMs + 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Long, KeyGestures::Tap}));
    }

    // --- events that make no sense ---------------------------------------------------------------------
    // A page key moves the deck when it goes down, so its release arrives on the new page, where the same key may have gestures.
    void aReleaseWithoutAPressDoesNothing()
    {
        configure(true, true);
        release();
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(got.isEmpty());
        configure(true, false);
        release();
        QVERIFY(got.isEmpty()); // not a tap either
    }
    void aStrayReleaseWhileWaitingForASecondPressDoesNotCountAsOne()
    {
        configure(false, true);
        press();
        release();
        release(); // nonsense
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap}));
    }
    void aSecondDownWhileAlreadyDownIsIgnoredAndDoesNotRestartTheTimer()
    {
        configure(true, false);
        QElapsedTimer clock;
        clock.start();
        press();
        QTest::qWait(LongMs / 2);
        press(); // a duplicate: the long press is still due at the first press's time
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, LongMs + 500);
        QVERIFY2(clock.elapsed() < LongMs + LongMs / 2 - 5, qPrintable(QString::number(clock.elapsed())));
    }

    // --- a timer that belonged to a gesture that is over must not act on the next one -------------------------
    void aLongPressTimerLeftOverFromATapDoesNotFireInTheNextPress()
    {
        configure(true, false);
        g.setTimings({200, 60});
        press();
        release(); // a tap: the long press timer must go with it
        QCOMPARE(got.size(), 1);
        QTest::qWait(120);
        press(); // a new press 120 ms later; the old timer would have run out at 200, i.e. 80 ms into this one
        QTest::qWait(130);
        QCOMPARE(got.size(), 1); // no long press yet (it is due 200 ms after THIS press)
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 2, 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap, KeyGestures::Long}));
    }
    // On a key with a double press and no long press nothing restarts the timer when the key goes down, so a timer that belonged
    // to a finished gesture would fire in the middle of the next one and be taken for a long press the key does not have.
    void theWaitForASecondPressLeftOverFromADoublePressIsNotALongPressOfAThirdOne()
    {
        configure(false, true);
        g.setTimings({200, 60});
        press();
        release();
        press(); // double
        release();
        press(); // a third press, held: the wait of the first pair would run out at 60 ms
        QTest::qWait(150);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Double})); // and nothing else, this key has no long press
        release();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 2, 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Double, KeyGestures::Tap}));
    }
    void aResetDuringTheWaitDoesNotLeaveATimerThatFiresInTheNextPress()
    {
        configure(false, true);
        g.setTimings({200, 100});
        press();
        release(); // waiting for a second press
        g.reset();
        QTest::qWait(40);
        press(); // the old wait would run out 60 ms from now
        QTest::qWait(150);
        QVERIFY(got.isEmpty()); // no phantom long press (and no tap: the key is still held)
        release();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap}));
    }
    void aResetDuringALongPressWaitLeavesNoTimerBehind()
    {
        configure(true, false);
        g.setTimings({200, 60});
        press();
        g.reset();
        QTest::qWait(120);
        press(); // the old timer would run out 80 ms from now
        QTest::qWait(130);
        QVERIFY(got.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Long}));
    }

    // The reason for the gesture is usually a page change, which replaces the configuration while the signal is still being delivered.
    void aHandlerMayReplaceTheConfigurationWhileItIsBeingTold()
    {
        auto reconfigure = [this] { g.setKeys({{3, {true, true}}, {4, {false, true}}}); };
        // a tap, delivered at the release
        configure(true, false);
        connect(&g, &KeyGestures::gesture, this, [&](int, KeyGestures::Gesture) { reconfigure(); });
        press();
        release();
        QCOMPARE(got.size(), 1);
        // a double press, delivered at the second press
        configure(false, true);
        press();
        release();
        press();
        QCOMPARE(got.size(), 2);
        release();
        // a long press, delivered by the timer
        configure(true, false);
        press();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 3, LongMs + 500);
        // a tap, delivered by the timer that waits for a second press
        configure(false, true);
        press();
        release();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 4, DoubleMs + 500);
        QTest::qWait(DoubleMs + Slack); // and nothing comes out of the states that were thrown away
        QCOMPARE(got.size(), 4);
    }
    void aHandlerMayResetWhileItIsBeingTold()
    {
        configure(true, true);
        connect(&g, &KeyGestures::gesture, this, [&](int, KeyGestures::Gesture) { g.reset(); });
        press();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, LongMs + 500);
        release();
        press();
        release();
        press(); // double: the handler resets
        QCOMPARE(got.size(), 2);
        QTest::qWait(DoubleMs + Slack);
        QCOMPARE(got.size(), 2);
    }

    // --- several keys, and changes of the configuration -----------------------------------------------------
    void keysAreIndependent()
    {
        g.setKeys({{1, {false, true}}, {2, {true, false}}});
        g.onKey(1, true);
        g.onKey(1, false); // key 1 waits for a second press
        g.onKey(2, true);
        g.onKey(2, false); // key 2 is a tap at once
        QCOMPARE(got.size(), 1);
        QCOMPARE(got[0], (QPair<int, KeyGestures::Gesture>{2, KeyGestures::Tap}));
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 2, DoubleMs + 500);
        QCOMPARE(got[1], (QPair<int, KeyGestures::Gesture>{1, KeyGestures::Tap}));
    }
    void reconfiguringDropsWhatWasInProgressWithoutDeliveringIt()
    {
        configure(false, true);
        press();
        release(); // a tap is waiting
        configure(false, true); // the configuration was replaced (another page)
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(got.isEmpty()); // that press was made on the old configuration
        configure(true, false);
        press(); // a long press is coming
        configure(true, false);
        QTest::qWait(LongMs + Slack);
        QVERIFY(got.isEmpty());
        release(); // and the release of a press made before is a stray one
        QVERIFY(got.isEmpty());
    }
    void resetDropsWhatWasInProgress()
    {
        configure(true, true);
        press();
        g.reset();
        QTest::qWait(LongMs + Slack);
        QVERIFY(got.isEmpty());
        press();
        release();
        g.reset();
        QTest::qWait(DoubleMs + Slack);
        QVERIFY(got.isEmpty());
        // and it works again afterwards, from a clean start: a tap, not the second half of a pair
        press();
        release();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, DoubleMs + 500);
        QCOMPARE(gestures(), (QList<KeyGestures::Gesture>{KeyGestures::Tap}));
    }
    void timesCanBeChanged()
    {
        configure(true, false);
        g.setTimings({40, 40});
        QElapsedTimer clock;
        clock.start();
        press();
        QTRY_COMPARE_WITH_TIMEOUT(got.size(), 1, 500);
        QVERIFY2(clock.elapsed() < LongMs, qPrintable(QString::number(clock.elapsed()))); // 40 ms, not 120
    }
    void silly_times_are_kept_sane()
    {
        configure(true, true);
        g.setTimings({0, -5}); // nonsense: the defaults are put back rather than a timer that fires at once
        QCOMPARE(g.timings().longMs, 600);
        QCOMPARE(g.timings().doubleMs, 300);
    }
};

QTEST_GUILESS_MAIN(TstKeyGestures)
#include "tst_keygestures.moc"
