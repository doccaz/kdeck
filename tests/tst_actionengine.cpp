// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Key presses becoming desktop input, with a fake sender: the real uinput path is never touched by tests
// (it would type into live windows).
#include "actionengine.h"

#include <QDir>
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

// The desktop's clipboard, answering later like the real one. Every call is logged as "<what>@<key events so far>" so that the order
// of clipboard calls and key presses can be checked together.
struct FakeClipboard : Clipboard {
    const FakeSender *sender = nullptr;
    QString contents;
    bool readOk = true;
    bool writeOk = true;
    bool answers = true;             ///< false: the service never answers
    bool immediate = false;          ///< answer inside the call instead of later
    int reads = 0;
    QString replaceOnSecondRead;     ///< what "the user copies" before the second read (null = nothing)
    bool answerTwice = false;        ///< every answer comes a second time, with other contents for a read
    std::function<void(const QString &)> onWrite;
    QStringList log;
    QString at(const QString &what) const { return what + QLatin1Char('@') + QString::number(sender ? sender->events.size() : 0); }
    void read(ReadDone done) override
    {
        log << at(QStringLiteral("read"));
        if (++reads == 2 && !replaceOnSecondRead.isNull())
            contents = replaceOnSecondRead;
        if (!answers)
            return;
        const bool ok = readOk;
        const QString now = contents;
        if (immediate)
            done(ok, now);
        else
            QTimer::singleShot(0, [done, ok, now] { done(ok, now); });
        if (answerTwice)
            QTimer::singleShot(1, [done, ok] { done(ok, QStringLiteral("DUPLICATE ANSWER")); });
    }
    void write(const QString &text, WriteDone done) override
    {
        log << at(QStringLiteral("write:") + text);
        if (writeOk)
            contents = text;
        if (onWrite)
            onWrite(text);
        if (!answers)
            return;
        const bool ok = writeOk;
        if (immediate)
            done(ok);
        else
            QTimer::singleShot(0, [done, ok] { done(ok); });
        if (answerTwice)
            QTimer::singleShot(1, [done, ok] { done(ok); });
    }
};

Action textAction(const QString &text, bool enter = false, const QString &paste = QString())
{
    return *Action::fromTypedText(text, enter, paste);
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
    FakeClipboard clip;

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
        clip = FakeClipboard();
        clip.sender = &sender;
        clip.contents = QStringLiteral("mine");
        engine = new ActionEngine(&sender, this);
        engine->setClipboard(&clip);
        engine->setTextTimings({5, 10, 10, 200}); // fast, so the tests do not wait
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

    // --- abandoning everything (the screen was locked) ------------------------------------------
    void abandonStopsAMacroAndReleasesWhatIsHeld()
    {
        bind({{0, *Action::fromMacroText(QStringLiteral("a; wait 40; b"))}});
        press(0);
        engine->abandon();
        const int sent = sender.events.size();
        QTest::qWait(80);
        QCOMPARE(sender.events.size(), sent);
    }
    void abandonStopsATextBeforeItIsPastedAndGivesTheClipboardBack()
    {
        engine->setTextTimings({60, 10, 10, 200});
        bind({{0, textAction(QStringLiteral("secret"), true)}, {1, textAction(QStringLiteral("queued"))}});
        press(0);
        press(1);
        QTRY_COMPARE(clip.contents, QStringLiteral("secret"));
        QTest::qWait(20); // the write is acknowledged, the paste is still 40 ms away
        engine->abandon();
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        QTest::qWait(120);
        QVERIFY(sender.events.isEmpty()); // nothing was pasted, no Enter, and the waiting text is gone
        QCOMPARE(clip.contents, QStringLiteral("mine"));
        press(0); // and the engine is not stuck
        QTRY_VERIFY(!sender.events.isEmpty());
    }
    void abandonBeforeTheClipboardAnswersSendsNothing()
    {
        bind({{0, textAction(QStringLiteral("secret"))}});
        press(0); // the answer to the read is still on its way
        engine->abandon();
        QTest::qWait(60);
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void abandonWhileTheTextIsGoingOnTheClipboardTakesItBackOff()
    {
        clip.onWrite = [this](const QString &text) {
            if (text == QLatin1String("secret"))
                clip.answers = false; // the write is never acknowledged
        };
        bind({{0, textAction(QStringLiteral("secret"))}});
        press(0);
        QTRY_COMPARE(clip.contents, QStringLiteral("secret"));
        clip.answers = true;
        engine->abandon();
        QCOMPARE(clip.contents, QStringLiteral("mine"));
        QVERIFY(sender.events.isEmpty());
    }

    // ---- trigger: an action run as a tap, for a long or a double press ------------------------------------------
    void aTriggeredKeysActionIsATapAndNothingStaysDown()
    {
        engine->trigger(keys({KEY_LEFTCTRL, KEY_C}));
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_C, true}, {KEY_C, false}, {KEY_LEFTCTRL, false}}));
        QVERIFY(sender.down().isEmpty());
    }
    void aTriggeredClickAndScrollLeaveNothingDownAndNothingRepeating()
    {
        engine->trigger(click(BTN_LEFT));
        QCOMPARE(sender.events, (Events{{BTN_LEFT, true}, {BTN_LEFT, false}}));
        engine->trigger(scrollAction(Action::ScrollDown, 2));
        QCOMPARE(sender.scrolls, (QList<std::pair<int, int>>{{0, -2}})); // one scroll of two notches
        QTest::qWait(300);
        QCOMPARE(int(sender.scrolls.size()), 1); // it does not repeat, whatever a hold would have done
        QVERIFY(sender.down().isEmpty());
    }
    // The file never lets a gesture hold, but the engine must not rely on that: a hold run under an index that no key will ever
    // release would leave its keys down for good.
    void aHoldHandedToTriggerIsRunAsATapAndCannotGetStuck()
    {
        engine->trigger(keys({KEY_LEFTSHIFT}, true));
        QCOMPARE(sender.events, (Events{{KEY_LEFTSHIFT, true}, {KEY_LEFTSHIFT, false}}));
        QVERIFY(sender.down().isEmpty());
        engine->trigger(click(BTN_RIGHT, true));
        QVERIFY(sender.down().isEmpty());
        sender.events.clear();
        engine->trigger(scrollAction(Action::ScrollUp, 1, true));
        QCOMPARE(int(sender.scrolls.size()), 1);
        QTest::qWait(300);
        QCOMPARE(int(sender.scrolls.size()), 1); // a held scroll would keep going
        engine->releaseAll();
        QVERIFY(sender.down().isEmpty());
        QVERIFY(sender.events.isEmpty()); // and nothing was left to release
    }
    void triggerRunsTheOtherKindsOfActionToo()
    {
        engine->trigger(*Action::fromCommandText(QStringLiteral("true")));
        QCOMPARE(int(launched.size()), 1);
        engine->trigger(*Action::fromOpenTarget(QStringLiteral("https://example.com/")));
        QCOMPARE(int(launched.size()), 2);
        QCOMPARE(launched[1].first, QStringLiteral("xdg-open"));
        engine->trigger(*Action::fromNotifyText(QStringLiteral("Title | body")));
        QCOMPARE(int(notified.size()), 1);
        engine->trigger(*Action::fromMacroText(QStringLiteral("f5; f6")));
        QCOMPARE(sender.events, (Events{{KEY_F5, true}, {KEY_F5, false}, {KEY_F6, true}, {KEY_F6, false}}));
        engine->trigger(textAction(QStringLiteral("hello")));
        QTRY_COMPARE(sender.events.size(), qsizetype(4 + 4));
        QVERIFY(sender.down().isEmpty());
    }
    void anInvalidActionIsNotRunByTrigger()
    {
        Action nothing;
        nothing.type = Action::Keys; // no keys at all
        engine->trigger(nothing);
        QVERIFY(sender.events.isEmpty());
        Action odd;
        odd.type = Action::Open;
        odd.target = QStringLiteral("ftp://example.com/x"); // not an address the editor would have accepted
        engine->trigger(odd);
        Action emptyRun;
        emptyRun.type = Action::Run; // no program
        engine->trigger(emptyRun);
        QVERIFY(launched.isEmpty()); // neither was started
    }
    void triggerReportsAProblemLikeAKeyPressDoes()
    {
        launchSucceeds = false;
        QSignalSpy reported(engine, &ActionEngine::errorReported);
        engine->trigger(*Action::fromOpenTarget(QStringLiteral("https://example.com/")));
        QCOMPARE(reported.count(), 1);
        QVERIFY(engine->error().contains("example.com"));
        sender.up = false;
        engine->trigger(keys({KEY_A}));
        QVERIFY(!engine->error().isEmpty()); // no input device
    }
    void triggerDoesNotDisturbAKeyThatIsBeingHeld()
    {
        bind({{0, keys({KEY_LEFTSHIFT}, true)}});
        press(0);
        engine->trigger(keys({KEY_F5}));
        QCOMPARE(sender.down(), (QSet<int>{KEY_LEFTSHIFT}));
        release(0);
        QVERIFY(sender.down().isEmpty());
    }

    // ---- sending text --------------------------------------------------------------------------
    // Paste shortcut: ctrl+v is KEY_LEFTCTRL then KEY_V, released backwards.
    static Events pasteEvents() { return Events{{KEY_LEFTCTRL, true}, {KEY_V, true}, {KEY_V, false}, {KEY_LEFTCTRL, false}}; }
    void textIsPastedThroughTheClipboardAndTheClipboardIsPutBack()
    {
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_COMPARE(clip.log.size(), 4);
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        // save, set, (paste), look again, put back: the paste sits between the set and the second read
        QCOMPARE(clip.log, (QStringList{"read@0", "write:hello@0", "read@4", "write:mine@4"}));
        QCOMPARE(sender.events, pasteEvents());
        QVERIFY(engine->error().isEmpty());
        QVERIFY(sender.down().isEmpty());
    }
    void enterComesAfterThePasteAndBeforeTheClipboardIsPutBack()
    {
        bind({{0, textAction(QStringLiteral("hi"), true)}});
        press(0);
        QTRY_COMPARE(clip.log.size(), 4);
        Events expected = pasteEvents();
        expected << std::pair<int, bool>{KEY_ENTER, true} << std::pair<int, bool>{KEY_ENTER, false};
        QCOMPARE(sender.events, expected);
        QCOMPARE(clip.log, (QStringList{"read@0", "write:hi@0", "read@6", "write:mine@6"}));
    }
    void withoutEnterNoEnterIsSent()
    {
        bind({{0, textAction(QStringLiteral("hi"), false)}});
        press(0);
        QTRY_COMPARE(clip.log.size(), 4);
        for (const auto &e : sender.events)
            QVERIFY(e.first != KEY_ENTER);
    }
    void theTerminalShortcutIsPressedInOrderAndReleasedBackwards()
    {
        bind({{0, textAction(QStringLiteral("ls"), false, QStringLiteral("ctrl+shift+v"))}});
        press(0);
        QTRY_COMPARE(clip.log.size(), 4);
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_LEFTSHIFT, true}, {KEY_V, true}, {KEY_V, false}, {KEY_LEFTSHIFT, false}, {KEY_LEFTCTRL, false}}));
    }
    void textGoesToTheClipboardExactlyAsWritten()
    {
        const QString odd = QStringLiteral("line one\n\tline two  \U0001F468‍\U0001F469‍\U0001F467 \U0001F1E7\U0001F1F7 ❤️ café");
        bind({{0, textAction(odd)}});
        press(0);
        QTRY_COMPARE(clip.log.size(), 4);
        QCOMPARE(clip.log.value(1), QStringLiteral("write:") + odd + QStringLiteral("@0"));
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void anEmptyClipboardIsPutBackEmptyNotLeftHoldingTheText()
    {
        clip.contents.clear();
        bind({{0, textAction(QStringLiteral("secret phrase"))}});
        press(0);
        QTRY_COMPARE(clip.log.size(), 4);
        QTRY_VERIFY(clip.contents.isEmpty());
    }
    void ifTheUserCopiedSomethingMeanwhileItIsNotOverwritten()
    {
        clip.replaceOnSecondRead = QStringLiteral("copied by the user");
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_COMPARE(clip.reads, 2);
        QTest::qWait(60);
        QCOMPARE(clip.contents, QStringLiteral("copied by the user"));
        QCOMPARE(clip.log.size(), 3); // read, write, read: no write to put back
    }
    void aClipboardThatCannotBeReadMeansNothingIsTyped()
    {
        clip.readOk = false;
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_VERIFY(!engine->error().isEmpty());
        QVERIFY2(engine->error().contains("read the clipboard"), qPrintable(engine->error()));
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(clip.log, (QStringList{"read@0"}));
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void aClipboardThatCannotBeWrittenMeansNothingIsTyped()
    {
        clip.writeOk = false;
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_VERIFY(!engine->error().isEmpty());
        QVERIFY2(engine->error().contains("put the text"), qPrintable(engine->error()));
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void aClipboardServiceThatNeverAnswersIsGivenUpOnAndLaterTextsStillWork()
    {
        clip.answers = false;
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_VERIFY_WITH_TIMEOUT(!engine->error().isEmpty(), 1500);
        QVERIFY2(engine->error().contains("did not answer"), qPrintable(engine->error()));
        QVERIFY(sender.events.isEmpty());
        clip.answers = true;
        clip.log.clear();
        press(0);
        QTRY_VERIFY(sender.events == pasteEvents());
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        QVERIFY(engine->error().isEmpty());
    }
    void withoutAClipboardServiceTextActionsSayWhy()
    {
        engine->setClipboard(nullptr);
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QVERIFY2(engine->error().contains("clipboard service"), qPrintable(engine->error()));
        QVERIFY(sender.events.isEmpty());
    }
    void withoutAnInputDeviceTheClipboardIsNotTouched()
    {
        sender.up = false;
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QCOMPARE(engine->error(), QStringLiteral("no uinput here"));
        QVERIFY(clip.log.isEmpty());
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void ifTheInputDeviceGoesAwayAfterTheTextIsSetTheClipboardIsPutBackAndTheReasonIsReported()
    {
        clip.onWrite = [this](const QString &text) {
            if (text == QStringLiteral("hello"))
                sender.up = false; // the device vanishes right after the text is on the clipboard
        };
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        QVERIFY(sender.events.isEmpty());
        QTRY_COMPARE(engine->error(), QStringLiteral("no uinput here"));
    }
    void textsPressedInQuickSuccessionRunOneAfterTheOtherInOrder()
    {
        bind({{0, textAction(QStringLiteral("A"))}, {1, textAction(QStringLiteral("B"))}, {2, textAction(QStringLiteral("C"))}});
        press(0);
        press(1);
        press(2);
        QTRY_VERIFY_WITH_TIMEOUT(clip.log.size() == 12, 3000);
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        QStringList writes;
        for (const QString &l : std::as_const(clip.log))
            if (l.startsWith("write:"))
                writes << l.section('@', 0, 0);
        // each text saves the clipboard the previous one put back, never the previous text
        QCOMPARE(writes, (QStringList{"write:A", "write:mine", "write:B", "write:mine", "write:C", "write:mine"}));
        QCOMPARE(sender.events.size(), 12);
    }
    void tooManyWaitingTextsAreDroppedWithAnError()
    {
        bind({{0, textAction(QStringLiteral("T"))}});
        for (int i = 0; i < 4 + 1; ++i)
            press(0); // one running, three waiting, one too many
        QVERIFY2(engine->error().contains("Too many"), qPrintable(engine->error()));
        QTRY_VERIFY_WITH_TIMEOUT(sender.events.size() == 16, 4000);
        QTest::qWait(150);
        QCOMPARE(sender.events.size(), 16); // exactly four texts were sent
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void otherKeysWorkWhileATextIsBeingSent()
    {
        bind({{0, textAction(QStringLiteral("hello"))}, {1, keys({KEY_A})}});
        press(0);
        press(1);
        QCOMPARE(sender.events, (Events{{KEY_A, true}, {KEY_A, false}})); // at once, not queued behind the text
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
    }
    void releasingEverythingMidwayLeavesNothingStuckAndStillPutsTheClipboardBack()
    {
        bind({{0, textAction(QStringLiteral("hello"), true)}});
        press(0);
        engine->releaseAll(); // the device went away, say
        QTRY_COMPARE(clip.log.size(), 4);
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        QVERIFY(sender.down().isEmpty());
    }
    void destroyingTheEngineMidwayPutsTheClipboardBack()
    {
        clip.immediate = true;
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QCOMPARE(clip.contents, QStringLiteral("hello")); // set, waiting to paste
        delete engine;
        engine = nullptr;
        QCOMPARE(clip.contents, QStringLiteral("mine"));
    }
    void aServiceThatAnswersTwiceDoesNotConfuseTheSequence()
    {
        clip.answerTwice = true;
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_VERIFY_WITH_TIMEOUT(clip.log.size() >= 4, 3000);
        QTest::qWait(100);
        QTRY_COMPARE(clip.contents, QStringLiteral("mine")); // never "DUPLICATE ANSWER"
        QCOMPARE(sender.events, pasteEvents());             // pasted once
        QCOMPARE(clip.log.size(), 4);
    }
    void answersThatArriveAfterAGiveUpDoNotDisturbTheNextText()
    {
        // a service so slow that its answer comes after the engine gave up: the late answer must be ignored
        engine->setTextTimings({5, 10, 10, 30});
        QList<std::function<void()>> late;
        struct Slow : Clipboard {
            QList<std::function<void()>> *late;
            QString *contents;
            void read(ReadDone d) override { late->append([d] { d(true, QStringLiteral("STALE ANSWER FROM THE OLD RUN")); }); }
            void write(const QString &t, WriteDone d) override { *contents = t; late->append([d] { d(true); }); }
        } slow;
        slow.late = &late;
        QString held = QStringLiteral("mine");
        slow.contents = &held;
        engine->setClipboard(&slow);
        bind({{0, textAction(QStringLiteral("hello"))}});
        press(0);
        QTRY_VERIFY(!engine->error().isEmpty()); // gave up
        engine->setClipboard(&clip);
        press(0); // a new text
        for (const auto &f : std::as_const(late))
            f(); // the old answers arrive now
        QTRY_VERIFY(sender.events == pasteEvents());
        QTRY_COMPARE(clip.contents, QStringLiteral("mine"));
        QCOMPARE(sender.events.size(), 4); // pasted once, by the new text only
    }

    // ---- open a web address or a file, start an application --------------------------------------
    static Action openAction(const QString &target) { return *Action::fromOpenTarget(target); }
    void openHandsExactlyTheTargetAsOneArgumentToXdgOpen()
    {
        const QStringList targets = {QStringLiteral("https://example.com/a?b=1&c=2"), QStringLiteral("https://example.com/a;b|c$(d)`e`&f>g"),
                                     QStringLiteral("mailto:someone@example.com"), QStringLiteral("/home/user/My Documents/a b.pdf")};
        for (const QString &target : targets) {
            launched.clear();
            bind({{0, openAction(target)}});
            press(0);
            release(0);
            QCOMPARE(launched.size(), 1);
            QCOMPARE(launched[0].first, QStringLiteral("xdg-open"));
            QCOMPARE(launched[0].second, QStringList{target}); // one argument, unchanged: nothing is split or interpreted
        }
    }
    void aHomePathIsExpandedWhenTheKeyIsPressed()
    {
        bind({{0, openAction(QStringLiteral("~/Documents/a b.pdf"))}, {1, openAction(QStringLiteral("~"))}});
        press(0);
        press(1);
        QCOMPARE(launched.size(), 2);
        QCOMPARE(launched[0].second, QStringList{QDir::homePath() + QStringLiteral("/Documents/a b.pdf")});
        QCOMPARE(launched[1].second, QStringList{QDir::homePath()});
    }
    void aTildeInTheMiddleOfATargetIsLeftAlone()
    {
        const QStringList targets = {QStringLiteral("https://example.com/~user/page"), QStringLiteral("/home/user/backup~"), QStringLiteral("/srv/~root/x"),
                                     QStringLiteral("mailto:a~b@example.com")};
        for (const QString &target : targets) {
            launched.clear();
            bind({{0, openAction(target)}});
            press(0);
            release(0);
            QCOMPARE(launched.value(0).second, QStringList{target});
        }
    }
    void openNeedsNoInputDevice()
    {
        sender.up = false;
        bind({{0, openAction(QStringLiteral("https://example.com/"))}});
        press(0);
        QCOMPARE(launched.size(), 1);
        QVERIFY(engine->error().isEmpty());
    }
    void openThatCannotStartSaysSo()
    {
        launchSucceeds = false;
        bind({{0, openAction(QStringLiteral("https://example.com/"))}});
        press(0);
        QVERIFY2(engine->error().contains("Could not open https://example.com/"), qPrintable(engine->error()));
        launchSucceeds = true;
        release(0);
        press(0);
        QVERIFY(engine->error().isEmpty());
    }
    void launchStartsTheDesktopFileWithGio()
    {
        engine->setAppLocator([](const QString &id) { return id == "firefox" ? QStringLiteral("/usr/share/applications/firefox.desktop") : QString(); });
        bind({{0, *Action::fromLaunchId(QStringLiteral("firefox"))}});
        press(0);
        QCOMPARE(launched.size(), 1);
        QCOMPARE(launched[0].first, QStringLiteral("gio"));
        QCOMPARE(launched[0].second, (QStringList{"launch", "/usr/share/applications/firefox.desktop"}));
        QVERIFY(engine->error().isEmpty());
    }
    void launchFallsBackToGtkLaunchWhenGioCannotStart()
    {
        engine->setAppLocator([](const QString &) { return QStringLiteral("/x/firefox.desktop"); });
        QStringList programs, arguments;
        engine->setLauncher([&programs, &arguments](const QString &program, const QStringList &args) {
            programs << program;
            arguments << args.join('|');
            return program == QLatin1String("gtk-launch");
        });
        bind({{0, *Action::fromLaunchId(QStringLiteral("firefox"))}});
        press(0);
        QCOMPARE(programs, (QStringList{"gio", "gtk-launch"}));
        QCOMPARE(arguments, (QStringList{"launch|/x/firefox.desktop", "firefox"})); // gtk-launch gets the id, not the path
        QVERIFY(engine->error().isEmpty());
    }
    void launchThatNoToolCanStartSaysSo()
    {
        engine->setAppLocator([](const QString &) { return QStringLiteral("/x/firefox.desktop"); });
        launchSucceeds = false;
        bind({{0, *Action::fromLaunchId(QStringLiteral("firefox"))}});
        press(0);
        QVERIFY2(engine->error().contains("Could not start firefox"), qPrintable(engine->error()));
    }
    void anApplicationThatIsNotInstalledIsNotLaunched()
    {
        engine->setAppLocator([](const QString &) { return QString(); });
        bind({{0, *Action::fromLaunchId(QStringLiteral("nosuchapp"))}});
        press(0);
        QVERIFY(launched.isEmpty());
        QVERIFY2(engine->error().contains("nosuchapp is not installed"), qPrintable(engine->error()));
    }
    void launchNeedsNoInputDeviceAndHoldsNothing()
    {
        sender.up = false;
        engine->setAppLocator([](const QString &) { return QStringLiteral("/x/a.desktop"); });
        bind({{0, *Action::fromLaunchId(QStringLiteral("a"))}});
        press(0);
        release(0);
        QCOMPARE(launched.size(), 1);
        QVERIFY(sender.events.isEmpty());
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
    // --- OBS ----------------------------------------------------------------------------------------------------------
    // An OBS action is handed to whatever the daemon installed (it talks to OBS and answers later); the engine only reports the
    // answer. It needs no input device.
    void anObsActionIsHandedToTheRunnerOncePerPressAndNeedsNoSender()
    {
        sender.up = false;
        QList<Action> ran;
        QList<std::function<void(const QString &)>> done;
        engine->setObsRunner([&](const Action &a, std::function<void(const QString &)> d) {
            ran.append(a);
            done.append(std::move(d));
        });
        bind({{4, *Action::fromObs(Action::ObsScene, "Game")}});
        press(4);
        QCOMPARE(ran.size(), 1);
        QCOMPARE(ran[0].type, Action::Obs);
        QCOMPARE(ran[0].obsOp, Action::ObsScene);
        QCOMPARE(ran[0].target, QString("Game"));
        QVERIFY(engine->error().isEmpty()); // nothing is wrong while OBS has not answered
        release(4);
        QCOMPARE(ran.size(), 1);
        QVERIFY(sender.events.isEmpty());
        QVERIFY(launched.isEmpty());
        done[0](QString()); // OBS did it
        QVERIFY(engine->error().isEmpty());
    }
    void anObsFailureIsReportedWhenItComesAndTheNextSuccessClearsIt()
    {
        QList<std::function<void(const QString &)>> done;
        engine->setObsRunner([&](const Action &, std::function<void(const QString &)> d) { done.append(std::move(d)); });
        bind({{4, *Action::fromObs(Action::ObsRecord, {})}});
        QSignalSpy reported(engine, &ActionEngine::errorReported);
        QSignalSpy changed(engine, &ActionEngine::errorChanged);
        press(4);
        release(4);
        done[0]("OBS is not connected");
        QCOMPARE(engine->error(), QString("OBS is not connected"));
        QCOMPARE(reported.size(), 1);
        QCOMPARE(reported[0][0].toString(), QString("OBS is not connected"));
        press(4);
        release(4);
        done[1]("OBS is not connected"); // the same reason again is reported again
        QCOMPARE(reported.size(), 2);
        press(4);
        release(4);
        done[2](QString());
        QVERIFY(engine->error().isEmpty());
        QCOMPARE(reported.size(), 2); // and clearing it reports nothing
        QCOMPARE(changed.size(), 2);
    }
    void withoutARunnerAnObsActionSaysSo()
    {
        bind({{4, *Action::fromObs(Action::ObsStream, {})}});
        QSignalSpy reported(engine, &ActionEngine::errorReported);
        press(4);
        QVERIFY(!engine->error().isEmpty());
        QVERIFY2(engine->error().contains("OBS"), qPrintable(engine->error()));
        QCOMPARE(reported.size(), 1);
    }
    // An Audio action is carried out by the daemon's audio runner: no input device, and the answer comes later, as for OBS.
    void anAudioActionGoesToTheAudioRunnerAndItsFailureIsReported()
    {
        sender.up = false;
        QList<Action> ran;
        QList<std::function<void(const QString &)>> done;
        engine->setAudioRunner([&](const Action &a, std::function<void(const QString &)> d) {
            ran.append(a);
            done.append(std::move(d));
        });
        bind({{4, *Action::fromAudio(Action::AudioMicMute)}});
        QSignalSpy reported(engine, &ActionEngine::errorReported);
        press(4);
        QCOMPARE(ran.size(), 1);
        QCOMPARE(ran[0].type, Action::Audio);
        QCOMPARE(ran[0].audioOp, Action::AudioMicMute);
        QVERIFY(engine->error().isEmpty());
        release(4);
        QCOMPARE(ran.size(), 1);
        done[0]("wpctl could not be started");
        QCOMPARE(engine->error(), QString("wpctl could not be started"));
        QCOMPARE(reported.size(), 1);
        press(4);
        done[1](QString()); // the next success clears it
        QVERIFY(engine->error().isEmpty());
    }
    void anAudioActionWithoutARunnerSaysSo()
    {
        sender.up = false; // no input device is needed either
        bind({{4, *Action::fromAudio(Action::AudioSpeakerMute)}});
        QSignalSpy reported(engine, &ActionEngine::errorReported);
        press(4);
        QVERIFY2(engine->error().contains("audio", Qt::CaseInsensitive), qPrintable(engine->error()));
        QCOMPARE(reported.size(), 1);
    }
    void anAudioAnswerAfterTheEngineIsGoneIsIgnored()
    {
        std::function<void(const QString &)> done;
        engine->setAudioRunner([&](const Action &, std::function<void(const QString &)> d) { done = std::move(d); });
        bind({{4, *Action::fromAudio(Action::AudioMicMute)}});
        press(4);
        QVERIFY(done);
        delete engine;
        engine = nullptr;
        done("late");
    }
    void anObsAnswerAfterTheEngineIsGoneIsIgnored()
    {
        std::function<void(const QString &)> done;
        engine->setObsRunner([&](const Action &, std::function<void(const QString &)> d) { done = std::move(d); });
        bind({{4, *Action::fromObs(Action::ObsRecord, {})}});
        press(4);
        QVERIFY(done);
        delete engine;
        engine = nullptr;
        done("late"); // must not touch the engine that is not there
    }
    void anObsActionDoesNotDisturbWhatIsHeld()
    {
        engine->setObsRunner([](const Action &, std::function<void(const QString &)> d) { d(QString()); });
        bind({{3, *Action::fromKeyText("shift", true)}, {4, *Action::fromObs(Action::ObsMute, "Mic")}});
        press(3);
        press(4);
        release(4);
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        release(3);
        QVERIFY(sender.down().isEmpty());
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

    void aFailureIsReportedEveryTimeAndAClearedErrorNever()
    {
        bind({{0, *Action::fromOpenTarget(QStringLiteral("https://example.com/"))}});
        launchSucceeds = false;
        QSignalSpy changed(engine, &ActionEngine::errorChanged);
        QSignalSpy reported(engine, &ActionEngine::errorReported);
        press(0);
        release(0);
        press(0); // the same key fails for the same reason again
        release(0);
        QCOMPARE(changed.count(), 1);  // the error itself did not change
        QCOMPARE(reported.count(), 2); // but the person pressed twice and must be told twice
        QCOMPARE(reported[0][0].toString(), reported[1][0].toString());
        QVERIFY(reported[0][0].toString().contains("example.com"));
        launchSucceeds = true;
        press(0); // recovers: the error is cleared, nothing is reported
        QVERIFY(engine->error().isEmpty());
        QCOMPARE(reported.count(), 2);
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
