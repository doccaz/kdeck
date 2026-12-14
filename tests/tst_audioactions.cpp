// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// What the daemon does with the system's sound: carries out the keys that mute the microphone or the speakers, and shows whether they are
// muted on the keys that have a second look. Against a scripted stand-in for the sound system and a real DeckService with a fake device;
// the real PipeWire is checked by hand. WpctlBackend is tested with a stand-in for the wpctl program.
#include "audioactions.h"
#include "deckservice.h"
#include "deckworld.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace DeckWorld;

namespace {
// The sound system as the tests want it: the state of the two things, what was asked of it, and whether it answers.
class FakeAudio : public AudioBackend
{
public:
    bool muted[2] = {false, false};
    bool failRead = false;
    QString failToggle; // when set, toggling fails with this
    int reads = 0, toggles = 0;
    bool watching = false;
    int watchCalls = 0;
    QList<Target> toggled;

    void read(Target t, Reply r) override
    {
        ++reads;
        if (failRead)
            r(false, false, QStringLiteral("no sound system"));
        else
            r(true, muted[t], QString());
    }
    void toggle(Target t, Reply r) override
    {
        ++toggles;
        toggled.append(t);
        if (!failToggle.isEmpty()) {
            r(false, false, failToggle);
            return;
        }
        muted[t] = !muted[t];
        r(true, muted[t], QString());
    }
    void watch(bool on) override
    {
        watching = on;
        ++watchCalls;
    }
    // Something else (a keyboard's mute key, the volume applet) changes the sound.
    void changeElsewhere(Target t, bool nowMuted)
    {
        muted[t] = nowMuted;
        Q_EMIT changed();
    }
};

DeckKeySpec audioKey(int index, Action::AudioOp op, int looks = 2)
{
    DeckKeySpec k;
    k.index = index;
    k.text = QStringLiteral("Mute");
    k.action = Action::fromAudio(op);
    for (int i = 1; i < looks; ++i) {
        KeyFace f;
        f.badge = QStringLiteral("muted"); // the look is the key with the badge on it
        k.looks.append(f);
    }
    return k;
}
struct Got {
    bool called = false;
    QString error;
    int times = 0;
};
} // namespace

class TstAudioActions : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    World m_world;
    DeckService *m_svc = nullptr;
    FakeAudio *m_audio = nullptr;
    AudioActions *m_act = nullptr;

    void setUp(const DeckProfile &p, bool muteMic = false, bool muteSpeakers = false)
    {
        const QString path = m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction()));
        QVERIFY(DeckStore::saveProfile(path, p));
        m_svc = new DeckService(m_world.hooks(), path);
        m_audio = new FakeAudio;
        m_audio->muted[AudioBackend::Microphone] = muteMic;
        m_audio->muted[AudioBackend::Speakers] = muteSpeakers;
        m_svc->start();
        m_act = new AudioActions(m_svc, m_audio);
    }
    DeckProfile profile(const QList<DeckKeySpec> &keys, const QList<DeckKeySpec> &second = {}) const
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a, b;
        a.id = "a";
        b.id = "b";
        a.keys = keys;
        b.keys = second;
        p.pages = second.isEmpty() ? QList<DeckPage>{a} : QList<DeckPage>{a, b};
        p.start = "a";
        return p;
    }
    int look(const char *page, int key) const { return m_svc->keyLook(QString::fromLatin1(page), key); }
    Got run(const Action &a)
    {
        auto g = std::make_shared<Got>();
        m_act->run(a, [g](const QString &err) {
            g->called = true;
            g->error = err;
            ++g->times;
        });
        for (int i = 0; i < 400 && !g->called; ++i)
            QTest::qWait(5);
        return *g;
    }
    void waitForLook(const char *page, int key, int want)
    {
        for (int i = 0; i < 400 && look(page, key) != want; ++i)
            QTest::qWait(5);
    }

private Q_SLOTS:
    void cleanup()
    {
        delete m_act;
        delete m_audio;
        delete m_svc;
        m_act = nullptr;
        m_audio = nullptr;
        m_svc = nullptr;
    }

    // --- carrying out the keys ----------------------------------------------------------------------------------------------------------
    void aMuteKeyTogglesTheRightThingAndTheKeyFollows()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute), audioKey(1, Action::AudioSpeakerMute)}));
        QCOMPARE(look("a", 0), 0);
        const Got g = run(*Action::fromAudio(Action::AudioMicMute));
        QVERIFY(g.called && g.error.isEmpty());
        QCOMPARE(m_audio->toggled, (QList<AudioBackend::Target>{AudioBackend::Microphone}));
        QVERIFY(m_audio->muted[AudioBackend::Microphone]);
        QCOMPARE(look("a", 0), 1); // the key shows it at once, from the answer, without waiting to be told
        QCOMPARE(look("a", 1), 0); // the speakers are not touched
        run(*Action::fromAudio(Action::AudioSpeakerMute));
        QCOMPARE(m_audio->toggled.last(), AudioBackend::Speakers);
        QCOMPARE(look("a", 1), 1);
        run(*Action::fromAudio(Action::AudioMicMute)); // and back
        QCOMPARE(look("a", 0), 0);
        QCOMPARE(look("a", 1), 1);
    }
    void aFailureIsReportedAndLeavesTheKeyAsItWas()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute)}));
        m_audio->failToggle = QStringLiteral("wpctl could not be started");
        const Got g = run(*Action::fromAudio(Action::AudioMicMute));
        QVERIFY(g.called);
        QCOMPARE(g.error, QString("wpctl could not be started"));
        QCOMPARE(look("a", 0), 0);
        QCOMPARE(g.times, 1); // told once
    }
    void anActionThatIsNotAudioIsRefused()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute)}));
        const Got g = run(*Action::fromOpenTarget("https://kde.org"));
        QVERIFY(g.called && !g.error.isEmpty());
        QCOMPARE(m_audio->toggles, 0);
    }

    // --- showing the state --------------------------------------------------------------------------------------------------------------
    void keysShowTheStateFoundAtStartAndFollowChangesMadeElsewhere()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute), audioKey(1, Action::AudioSpeakerMute)}), /*muteMic*/ true);
        waitForLook("a", 0, 1);
        QCOMPARE(look("a", 0), 1); // already muted when the daemon came up
        QCOMPARE(look("a", 1), 0);
        m_audio->changeElsewhere(AudioBackend::Microphone, false); // a keyboard's mute key, say
        waitForLook("a", 0, 0);
        QCOMPARE(look("a", 0), 0);
        m_audio->changeElsewhere(AudioBackend::Speakers, true);
        waitForLook("a", 1, 1);
        QCOMPARE(look("a", 1), 1);
        QCOMPARE(look("a", 0), 0);
    }
    void aBurstOfChangesIsReadOnceNotOnceEach()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute)}));
        QTest::qWait(50);
        const int before = m_audio->reads;
        for (int i = 0; i < 12; ++i) { // announcements a few ms apart, as the sound server sends them for one change
            Q_EMIT m_audio->changed();
            QTest::qWait(8);
        }
        QTest::qWait(400);
        QVERIFY2(m_audio->reads - before <= 2, qPrintable(QString::number(m_audio->reads - before))); // (the mic: one read; not twenty)
    }
    void onlyAKeyWithASecondLookAndANormalPressShowsAnything()
    {
        DeckKeySpec plain = audioKey(0, Action::AudioMicMute, 1); // no second look: nothing to show it with
        DeckKeySpec onLong = audioKey(1, Action::AudioMicMute, 2);
        KeyBinding b;
        b.action = onLong.action;
        onLong.action.reset();
        onLong.longPress = b; // the action is on the long press: it shows nothing
        setUp(profile({plain, onLong, audioKey(2, Action::AudioMicMute)}), true);
        waitForLook("a", 2, 1);
        QCOMPARE(look("a", 0), 0);
        QCOMPARE(look("a", 1), 0);
        QCOMPARE(look("a", 2), 1);
    }
    void everyPageShowsItNotOnlyTheOneOnTheDeck()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute)}, {audioKey(0, Action::AudioMicMute), audioKey(1, Action::AudioSpeakerMute)}), true, true);
        waitForLook("b", 0, 1);
        QCOMPARE(look("a", 0), 1);
        QCOMPARE(look("b", 0), 1);
        QCOMPARE(look("b", 1), 1);
    }
    void aSoundSystemThatCannotBeReadAtAllLeavesTheKeysAloneInsteadOfGuessing()
    {
        DeckProfile p = profile({audioKey(0, Action::AudioMicMute)});
        const QString path = m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction()));
        QVERIFY(DeckStore::saveProfile(path, p));
        m_svc = new DeckService(m_world.hooks(), path);
        m_audio = new FakeAudio;
        m_audio->failRead = true; // there is no wpctl, say
        m_svc->start();
        QVERIFY(m_svc->setKeyLook("a", 0, 1)); // the person (or a script) chose this look
        m_act = new AudioActions(m_svc, m_audio);
        Q_EMIT m_audio->changed();
        QTest::qWait(300);
        QCOMPARE(look("a", 0), 1); // not forced to "unmuted" on a guess
    }
    void aLookThatCannotBeReadLeavesTheKeysAlone()
    {
        setUp(profile({audioKey(0, Action::AudioMicMute)}), true);
        waitForLook("a", 0, 1);
        m_audio->failRead = true;
        Q_EMIT m_audio->changed();
        QTest::qWait(300);
        QCOMPARE(look("a", 0), 1); // not known now: it stays as it was, and nothing breaks
    }

    // --- only while something uses it -----------------------------------------------------------------------------------------------------
    void theSoundSystemIsNotWatchedOrReadWhenNoKeyUsesIt()
    {
        DeckKeySpec other;
        other.index = 0;
        other.text = "Plain";
        setUp(profile({other}));
        QTest::qWait(100);
        QVERIFY(!m_audio->watching);
        QCOMPARE(m_audio->reads, 0);
        QVERIFY(!m_act->usesAudio());
    }
    void itIsWatchedWhileTheProfileHasAKeyAndLetGoWhenItHasNone()
    {
        setUp(profile({audioKey(0, Action::AudioSpeakerMute)}));
        QVERIFY(m_act->usesAudio());
        QVERIFY(m_audio->watching);
        DeckProfile none = profile({});
        QVERIFY(DeckStore::saveProfile(m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())), none));
        for (int i = 0; i < 200 && m_audio->watching; ++i)
            QTest::qWait(10);
        QVERIFY(!m_audio->watching);
        QVERIFY(!m_act->usesAudio());
        // and a key that is put back starts it again
        QVERIFY(DeckStore::saveProfile(m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())), profile({audioKey(0, Action::AudioMicMute)})));
        for (int i = 0; i < 200 && !m_audio->watching; ++i)
            QTest::qWait(10);
        QVERIFY(m_audio->watching);
    }
    void aKeyOnALongPressAloneStillCountsAsUsingTheSound()
    {
        DeckKeySpec k;
        k.index = 0;
        k.text = "x";
        KeyBinding b;
        b.action = Action::fromAudio(Action::AudioMicMute);
        k.doublePress = b;
        setUp(profile({k}));
        QVERIFY(m_act->usesAudio()); // it has to be able to run
    }
};

// --- the real backend, with stand-ins for wpctl and pactl -------------------------------------------------------------------------------------
class TstWpctlBackend : public QObject
{
    Q_OBJECT
    struct Call {
        QString program;
        QStringList args;
    };
    QList<Call> calls;
    // what `pactl list short sources` and `... sinks` say (names only; the other columns are as pactl writes them)
    QStringList sources, sinks;
    QHash<QString, bool> muted; // by device name
    QString wpctlOutput = QStringLiteral("Volume: 0.25\n"); // for the default device, when the devices cannot be listed
    bool listFails = false, startFails = false, setFails = false;
    int wpctlExit = 0;

    static QString shortList(const QStringList &names)
    {
        QString out;
        int i = 10;
        for (const QString &n : names)
            out += QString("%1\t%2\tPipeWire\ts16le 2ch 48000Hz\tSUSPENDED\n").arg(i++).arg(n);
        return out;
    }
    WpctlBackend::Runner runner()
    {
        return [this](const QString &program, const QStringList &args, std::function<void(bool started, int code, const QString &out)> done) {
            calls.append({program, args});
            bool ok = !startFails;
            int code = 0;
            QString out;
            if (program == "wpctl") {
                code = wpctlExit;
                out = wpctlOutput;
            } else if (args.value(0) == "list") {
                if (listFails)
                    code = 1;
                out = shortList(args.value(2) == "sources" ? sources : sinks);
            } else if (args.value(0).startsWith("get-")) {
                const QString n = args.value(1);
                if (!muted.contains(n)) {
                    code = 1;
                    out = "Failure: No such entity\n";
                } else
                    out = muted[n] ? "Mute: yes\n" : "Mute: no\n";
            } else if (args.value(0).startsWith("set-")) {
                if (setFails) {
                    code = 1;
                    out = "Failure: Access denied\n";
                } else
                    muted[args.value(1)] = args.value(2) == "1";
            }
            QTimer::singleShot(0, [done, ok, code, out] { done(ok, code, out); });
        };
    }
    struct Result {
        bool called = false, ok = false, muted = false;
        QString error;
    };
    Result readWait(WpctlBackend &b, AudioBackend::Target t)
    {
        auto r = std::make_shared<Result>();
        b.read(t, [r](bool ok, bool muted, const QString &err) { *r = {true, ok, muted, err}; });
        for (int i = 0; i < 200 && !r->called; ++i)
            QTest::qWait(5);
        return *r;
    }
    Result toggleWait(WpctlBackend &b, AudioBackend::Target t)
    {
        auto r = std::make_shared<Result>();
        b.toggle(t, [r](bool ok, bool muted, const QString &err) { *r = {true, ok, muted, err}; });
        for (int i = 0; i < 200 && !r->called; ++i)
            QTest::qWait(5);
        return *r;
    }
    int countCalls(const QString &program, const QString &verb)
    {
        int n = 0;
        for (const Call &c : calls)
            n += c.program == program && c.args.value(0) == verb;
        return n;
    }

private Q_SLOTS:
    void init()
    {
        calls.clear();
        sources = {"alsa_output.pci.monitor", "alsa_input.pci.analog", "alsa_output.usb.monitor", "alsa_input.usb.analog"};
        sinks = {"alsa_output.pci.analog", "alsa_output.usb.analog"};
        muted = {{"alsa_input.pci.analog", false}, {"alsa_input.usb.analog", false}, {"alsa_output.pci.analog", false}, {"alsa_output.usb.analog", false}};
        wpctlOutput = QStringLiteral("Volume: 0.25\n");
        listFails = startFails = setFails = false;
        wpctlExit = 0;
    }
    void theListOfDevicesLeavesOutMonitorsAndTakesNames()
    {
        QCOMPARE(WpctlBackend::parseDeviceNames(shortList(sources)), (QStringList{"alsa_input.pci.analog", "alsa_input.usb.analog"}));
        QCOMPARE(WpctlBackend::parseDeviceNames(shortList(sinks)), (QStringList{"alsa_output.pci.analog", "alsa_output.usb.analog"}));
        QVERIFY(WpctlBackend::parseDeviceNames(QString()).isEmpty());
        QVERIFY(WpctlBackend::parseDeviceNames("garbage without tabs\n").isEmpty());
    }
    void theMuteAnswerIsReadFromPactlsEnglishOnly()
    {
        bool m = false;
        QVERIFY(WpctlBackend::parseMute("Mute: yes\n", &m) && m);
        QVERIFY(WpctlBackend::parseMute("Mute: no\n", &m) && !m);
        QVERIFY(!WpctlBackend::parseMute("Mute: maybe\n", &m));
        QVERIFY(!WpctlBackend::parseMute("Failure: No such entity\n", &m));
    }
    void readingLooksAtEveryRealDeviceAndIsMutedOnlyWhenAllAre()
    {
        WpctlBackend b(runner());
        Result r = readWait(b, AudioBackend::Microphone);
        QVERIFY(r.ok && !r.muted);
        QCOMPARE(countCalls("pactl", "get-source-mute"), 2);
        muted["alsa_input.pci.analog"] = true; // the internal one is muted, the one in use is not
        QVERIFY(!readWait(b, AudioBackend::Microphone).muted);
        muted["alsa_input.usb.analog"] = true;
        QVERIFY(readWait(b, AudioBackend::Microphone).muted);
        // speakers are asked with the sink verb and their own list
        calls.clear();
        r = readWait(b, AudioBackend::Speakers);
        QVERIFY(r.ok && !r.muted);
        QCOMPARE(countCalls("pactl", "get-sink-mute"), 2);
        QCOMPARE(countCalls("pactl", "get-source-mute"), 0);
        QCOMPARE(calls.first().args, (QStringList{"list", "short", "sinks"}));
    }
    void togglingMutesEveryDeviceNotOnlyTheDefaultOne()
    {
        WpctlBackend b(runner());
        muted["alsa_input.pci.analog"] = true; // one is already muted, the other is live: the key mutes, it does not unmute
        const Result r = toggleWait(b, AudioBackend::Microphone);
        QVERIFY(r.called && r.ok && r.muted);
        QVERIFY(muted["alsa_input.pci.analog"] && muted["alsa_input.usb.analog"]);
        QVERIFY(!muted["alsa_output.usb.analog"]); // speakers are not touched by the microphone key
        QCOMPARE(countCalls("pactl", "set-source-mute"), 2);
        QCOMPARE(countCalls("wpctl", "set-mute"), 0);
    }
    void togglingWhenAllAreMutedUnmutesAll()
    {
        WpctlBackend b(runner());
        for (auto it = muted.begin(); it != muted.end(); ++it)
            it.value() = true;
        const Result r = toggleWait(b, AudioBackend::Speakers);
        QVERIFY(r.ok && !r.muted);
        QVERIFY(!muted["alsa_output.pci.analog"] && !muted["alsa_output.usb.analog"]);
        QVERIFY(muted["alsa_input.usb.analog"]); // microphones stay as they were
        QCOMPARE(countCalls("pactl", "set-sink-mute"), 2);
    }
    void whenTheDevicesCannotBeListedTheDefaultOneThroughWpctlIsUsed()
    {
        WpctlBackend b(runner());
        listFails = true;
        QVERIFY(!readWait(b, AudioBackend::Microphone).muted);
        QCOMPARE(calls.last().program, QString("wpctl"));
        QCOMPARE(calls.last().args, (QStringList{"get-volume", "@DEFAULT_AUDIO_SOURCE@"}));
        wpctlOutput = QStringLiteral("Volume: 0.40 [MUTED]\n");
        const Result r = readWait(b, AudioBackend::Speakers);
        QVERIFY(r.ok && r.muted);
        QCOMPARE(calls.last().args, (QStringList{"get-volume", "@DEFAULT_AUDIO_SINK@"}));
        calls.clear();
        const Result t = toggleWait(b, AudioBackend::Microphone);
        QVERIFY(t.ok && t.muted);
        QCOMPARE(calls[1].program, QString("wpctl")); // (calls[0] is the get-volume of the toggle's own look)
        bool setSeen = false;
        for (const Call &c : calls)
            setSeen = setSeen || (c.program == "wpctl" && c.args.value(0) == "set-mute" && c.args.value(1) == "@DEFAULT_AUDIO_SOURCE@");
        QVERIFY(setSeen);
    }
    void aListWithNoRealDeviceFallsBackToTheDefaultToo()
    {
        WpctlBackend b(runner());
        sources = {"alsa_output.pci.monitor"};
        readWait(b, AudioBackend::Microphone);
        QCOMPARE(calls.last().program, QString("wpctl"));
    }
    void aProgramThatCannotBeStartedOrFailsSaysWhy()
    {
        WpctlBackend b(runner());
        muted.remove("alsa_input.usb.analog"); // pactl cannot find it
        Result r = readWait(b, AudioBackend::Microphone);
        QVERIFY(r.called && !r.ok);
        QVERIFY2(r.error.contains("No such entity"), qPrintable(r.error)); // its own words come through
        muted["alsa_input.usb.analog"] = false;
        setFails = true;
        r = toggleWait(b, AudioBackend::Microphone);
        QVERIFY(r.called && !r.ok);
        QVERIFY2(r.error.contains("Access denied"), qPrintable(r.error));
        QCOMPARE(countCalls("pactl", "get-source-mute"), 4); // it did not go on to read again after a failed change
        startFails = true;
        r = readWait(b, AudioBackend::Microphone);
        QVERIFY(r.called && !r.ok);
        QVERIFY2(r.error.contains("pactl") || r.error.contains("wpctl"), qPrintable(r.error));
        r = toggleWait(b, AudioBackend::Speakers);
        QVERIFY(r.called && !r.ok);
    }
    void anAnswerWeDoNotUnderstandIsAnErrorNotAGuess()
    {
        WpctlBackend b(runner());
        listFails = true;
        wpctlOutput = QStringLiteral("something else entirely\n");
        const Result r = readWait(b, AudioBackend::Microphone);
        QVERIFY(r.called && !r.ok);
    }
    void changesAreAnnouncedWhileWatchingAndOnlyForSourcesSinksAndTheServer()
    {
        {
            WpctlBackend b(runner());
            // a stand-in for `pactl subscribe` that only talks about a card: not news about the sound we follow
            b.setSubscribeCommand(QStringLiteral("sh"), {"-c", "echo \"Event 'change' on card #1\"; sleep 2"});
            QSignalSpy spy(&b, &AudioBackend::changed);
            b.watch(true);
            QTest::qWait(500);
            QCOMPARE(spy.size(), 0);
            b.watch(false);
        }
        for (const char *what : {"source #5", "sink #2", "server"}) {
            WpctlBackend b(runner());
            b.setSubscribeCommand(QStringLiteral("sh"), {"-c", QString("echo \"Event 'change' on %1\"; sleep 2").arg(what)});
            QSignalSpy spy(&b, &AudioBackend::changed);
            b.watch(true);
            QTRY_VERIFY_WITH_TIMEOUT(spy.size() >= 1, 1500);
            b.watch(false);
            spy.clear();
            QTest::qWait(300);
            QCOMPARE(spy.size(), 0); // nothing once let go
        }
    }
    void withoutPactlItAsksAgainNowAndThen()
    {
        WpctlBackend b(runner());
        b.setSubscribeCommand(QStringLiteral("/nonexistent/pactl"), {});
        QSignalSpy spy(&b, &AudioBackend::changed);
        b.watch(true);
        QTRY_VERIFY_WITH_TIMEOUT(spy.size() >= 1, 4000); // by polling
        b.watch(false);
        spy.clear();
        QTest::qWait(3000);
        QCOMPARE(spy.size(), 0);
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int status = 0;
    {
        TstAudioActions t;
        status |= QTest::qExec(&t, argc, argv);
    }
    {
        TstWpctlBackend t;
        status |= QTest::qExec(&t, argc, argv);
    }
    return status;
}
#include "tst_audioactions.moc"
