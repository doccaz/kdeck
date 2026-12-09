// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// What the daemon does with OBS: keeps the connection when the profile (or the user) wants one, carries out the keys' OBS actions, and
// shows OBS's state on the keys that have a second look. Against a scripted stand-in for OBS (tests/fakeobs.h) and a real DeckService
// with a fake device; real OBS is checked by hand.
#include "deckworld.h"
#include "fakeobs.h"
#include "deckservice.h"
#include "obsactions.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace DeckWorld;

namespace {
struct Got {
    bool called = false;
    QString error;
    int times = 0;
};

// What OBS "is doing" in these tests; the fake answers from it, the tests change it and send the matching event.
struct ObsWorld {
    bool record = false, stream = false, cam = false, studio = false;
    QString scene = QStringLiteral("Game");
    QHash<QString, bool> muted;
};

DeckKeySpec obsKey(int index, Action::ObsOp op, const QString &name = {}, int looks = 2, const QString &text = {})
{
    DeckKeySpec k;
    k.index = index;
    k.text = text.isEmpty() ? Action::obsOpName(op) : text;
    k.action = Action::fromObs(op, name);
    for (int i = 1; i < looks; ++i)
        k.looks.append({k.text + QStringLiteral(" on"), {}});
    return k;
}
} // namespace

class TstObsActions : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    World m_world;
    DeckService *m_svc = nullptr;
    FakeObs *m_obs = nullptr;
    ObsActions *m_act = nullptr;
    ObsWorld m_o;
    QString m_settings;

    FakeObs::Answer answer(const QString &type, const QJsonObject &d)
    {
        FakeObs::Answer a;
        auto fail = [&](const QString &why) {
            a.code = 600;
            a.comment = why;
            return a;
        };
        if (type == "GetRecordStatus") a.data = {{"outputActive", m_o.record}};
        else if (type == "GetStreamStatus") a.data = {{"outputActive", m_o.stream}};
        else if (type == "GetVirtualCamStatus") a.data = {{"outputActive", m_o.cam}};
        else if (type == "GetStudioModeEnabled") a.data = {{"studioModeEnabled", m_o.studio}};
        else if (type == "GetCurrentProgramScene") a.data = {{"sceneName", m_o.scene}, {"currentProgramSceneName", m_o.scene}};
        else if (type == "GetInputMute") a.data = {{"inputMuted", m_o.muted.value(d.value("inputName").toString())}};
        else if (type == "ToggleRecord") { m_o.record = !m_o.record; a.data = {{"outputActive", m_o.record}}; }
        else if (type == "ToggleStream") { m_o.stream = !m_o.stream; a.data = {{"outputActive", m_o.stream}}; }
        else if (type == "ToggleVirtualCam") { m_o.cam = !m_o.cam; a.data = {{"outputActive", m_o.cam}}; }
        else if (type == "SetStudioModeEnabled") m_o.studio = d.value("studioModeEnabled").toBool();
        else if (type == "SetCurrentProgramScene") {
            const QString s = d.value("sceneName").toString();
            if (s == "Nope") return fail("No scene was found by the name of \"Nope\".");
            m_o.scene = s;
        } else if (type == "ToggleInputMute") {
            const QString n = d.value("inputName").toString();
            if (n == "Nope") return fail("No input was found by the name of \"Nope\".");
            m_o.muted[n] = !m_o.muted.value(n);
            a.data = {{"inputMuted", m_o.muted.value(n)}};
        }
        return a;
    }
    void saveProfile(const DeckProfile &p) { QVERIFY(DeckStore::saveProfile(m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())), p)); }
    // Everything on: a profile, a service that has loaded it, OBS, and the daemon part that talks to it.
    void setUp(const DeckProfile &p, bool settingsFile = false, int dropFirst = 0)
    {
        saveProfile(p);
        m_svc = new DeckService(m_world.hooks(), m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())));
        m_obs = new FakeObs;
        m_obs->setScript([this](const QString &t, const QJsonObject &d) { return answer(t, d); });
        m_obs->dropNext(dropFirst);
        m_settings = m_dir.filePath(QString("s%1.json").arg(QTest::currentTestFunction()));
        if (settingsFile) {
            ObsConnection c;
            c.port = m_obs->port();
            QString err;
            QVERIFY2(ObsSettings::save(m_settings, c, &err), qPrintable(err));
        }
        m_svc->start();
        m_act = new ObsActions(m_svc, m_settings, nowhere());
        m_act->client()->setTimings(dropFirst ? 1000 : 20, dropFirst ? 2000 : 80, 400, 400); // a dropped first try is waited out for a second
    }
    // The connection to the fake, for a test whose profile has OBS keys (nothing is saved to the settings file by the user then).
    void pointAtTheFake()
    {
        ObsConnection c;
        c.port = m_obs->port();
        QVERIFY(m_act->setConnection(c).isEmpty());
    }
    Got run(const Action &a)
    {
        Got g;
        m_act->run(a, [&g](const QString &err) {
            g.called = true;
            g.error = err;
            ++g.times;
        });
        return g;
    }
    int look(const char *page, int key) const { return m_svc->keyLook(QString::fromLatin1(page), key); }

    DeckProfile twoPages() const
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a, b;
        a.id = "a";
        b.id = "b";
        a.keys = {obsKey(0, Action::ObsRecord), obsKey(1, Action::ObsScene, "Game"), obsKey(2, Action::ObsScene, "Talk"),
                  obsKey(3, Action::ObsMute, "Mic"), obsKey(4, Action::ObsStudioMode), obsKey(5, Action::ObsStream), obsKey(6, Action::ObsVirtualCam)};
        b.keys = {obsKey(0, Action::ObsScene, "Talk")};
        p.pages = {a, b};
        p.start = "a";
        return p;
    }

private Q_SLOTS:
    void init()
    {
        m_world = World();
        m_o = ObsWorld();
    }
    void cleanup()
    {
        delete m_act;
        m_act = nullptr;
        delete m_obs;
        m_obs = nullptr;
        delete m_svc;
        m_svc = nullptr;
    }

    // --- when it connects ---------------------------------------------------------------------------------------------
    // No test may find the real OBS of the person running it: the connection to fall back to is injected (see nowhere() in fakeobs.h).
    void theFallbackConnectionIsUsedUntilThereIsAUsableFile()
    {
        DeckProfile p = DeckStore::defaultProfile();
        saveProfile(p);
        m_svc = new DeckService(m_world.hooks(), m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())));
        ObsConnection other;
        other.host = "obs.example";
        other.port = 4777;
        other.password = "pw";
        const QString file = m_dir.filePath("fallback.json");
        auto *none = new ObsActions(m_svc, file, other); // no file: the fallback
        QCOMPARE(none->host(), QString("obs.example"));
        QCOMPARE(int(none->port()), 4777);
        QVERIFY(none->hasPassword());
        delete none;
        QFile bad(file); // a file that cannot be used: the fallback too (and the reason is kept)
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not json");
        bad.close();
        auto *broken = new ObsActions(m_svc, file, other);
        QCOMPARE(broken->host(), QString("obs.example"));
        QVERIFY(!broken->settingsError().isEmpty());
        delete broken;
        ObsConnection mine;
        mine.host = "mine.local";
        mine.port = 4455;
        QString err;
        QVERIFY(ObsSettings::save(file, mine, &err)); // a good file wins
        auto *file1 = new ObsActions(m_svc, file, other);
        QCOMPARE(file1->host(), QString("mine.local"));
        QVERIFY(!file1->hasPassword());
        QVERIFY(file1->settingsError().isEmpty());
        delete file1;
        // the default fallback is OBS's own place
        auto *dflt = new ObsActions(m_svc, m_dir.filePath("nothing-here.json"));
        QCOMPARE(dflt->host(), QString("127.0.0.1"));
        QCOMPARE(int(dflt->port()), 4455);
        delete dflt;
    }
    void aProfileWithoutObsKeysDoesNotTouchObs()
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a;
        a.id = "a";
        DeckKeySpec k;
        k.index = 0;
        k.text = "x";
        a.keys = {k};
        p.pages = {a};
        p.start = "a";
        setUp(p);
        pointAtTheFake(); // saves a settings file, which is the user's wish: that is the other case, below
        QFile::remove(m_settings);
        delete m_act;
        m_act = new ObsActions(m_svc, m_settings, nowhere());
        QTest::qWait(150);
        QCOMPARE(m_act->client()->state(), ObsClient::Stopped);
        QCOMPARE(m_obs->connections(), 0);
        QVERIFY(!m_act->usesObs());
    }
    void aProfileWithAnObsKeyConnects()
    {
        setUp(twoPages(), true);
        QVERIFY(m_act->usesObs());
        QTRY_VERIFY(m_act->client()->connected());
        QCOMPARE(m_act->status(), QString("connected"));
    }
    // The real daemon builds this part BEFORE the service loads the profile from the file: a profile with OBS keys that was saved
    // earlier must still make it connect after a restart, with no settings file and nothing else to start it.
    void aProfileThatWasSavedEarlierMakesItConnectWhenTheServiceStarts()
    {
        saveProfile(twoPages());
        m_svc = new DeckService(m_world.hooks(), m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())));
        m_settings = m_dir.filePath("never-written.json");
        m_act = new ObsActions(m_svc, m_settings, nowhere());
        QVERIFY2(!m_act->usesObs(), "the service has not read the file yet");
        QCOMPARE(m_act->client()->state(), ObsClient::Stopped);
        m_svc->start();
        QVERIFY(m_act->usesObs());
        // asserted before any event loop runs: the attempt has only begun, so nothing reaches OBS's default port from a test
        QCOMPARE(m_act->client()->state(), ObsClient::Connecting);
        QVERIFY(!QFile::exists(m_settings)); // and no settings file was needed
    }
    void aFirstRunProfileWithObsKeysAlsoConnects()
    {
        m_svc = new DeckService(m_world.hooks(), m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())));
        QVERIFY(m_svc->setFirstRunProfile(twoPages()));
        m_act = new ObsActions(m_svc, m_dir.filePath("never-written2.json"), nowhere());
        QCOMPARE(m_act->client()->state(), ObsClient::Stopped);
        m_svc->start();
        QCOMPARE(m_act->client()->state(), ObsClient::Connecting);
    }
    void anObsKeyOnALongPressOrAFolderPageAlsoCounts()
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a, b;
        a.id = "a";
        b.id = "b";
        b.folder = true;
        DeckKeySpec k;
        k.index = 0;
        k.text = "x";
        k.longPress.action = Action::fromObs(Action::ObsRecord, {});
        DeckKeySpec j;
        j.index = 1;
        j.text = "y";
        a.keys = {j};
        b.keys = {k};
        p.pages = {a, b};
        p.start = "a";
        setUp(p, true);
        QVERIFY(m_act->usesObs());
        QTRY_VERIFY(m_act->client()->connected());
    }
    void theUsersSettingsFileAloneMakesItConnect()
    {
        DeckProfile p = DeckStore::defaultProfile();
        setUp(p, true);
        QVERIFY(!m_act->usesObs());
        QTRY_VERIFY(m_act->client()->connected()); // the panel's connection test works before any key uses OBS
    }
    void addingAndRemovingTheLastObsKeyStartsAndStopsIt()
    {
        DeckProfile none = DeckStore::defaultProfile();
        none.pages.clear();
        DeckPage a;
        a.id = "a";
        DeckKeySpec k;
        k.index = 0;
        k.text = "x";
        a.keys = {k};
        none.pages = {a};
        none.start = "a";
        setUp(none);
        pointAtTheFake();
        QFile::remove(m_settings); // the settings file is what the panel wrote; only the profile counts for this test
        delete m_act;
        m_act = new ObsActions(m_svc, m_settings, nowhere());
        m_act->client()->setTimings(20, 80, 400, 400);
        // the settings file is gone, so the port is the default: nothing listens there, and nothing is tried
        QCOMPARE(m_act->client()->state(), ObsClient::Stopped);
        QCOMPARE(m_act->status(), QString("stopped"));
        DeckProfile with = none;
        with.pages[0].keys.append(obsKey(1, Action::ObsRecord));
        QVERIFY(m_svc->updateProfile(with));
        QVERIFY(m_act->usesObs());
        QVERIFY(m_act->client()->state() != ObsClient::Stopped);
        QVERIFY(m_svc->updateProfile(none));
        QVERIFY(!m_act->usesObs());
        QCOMPARE(m_act->client()->state(), ObsClient::Stopped);
    }

    // --- carrying out the actions --------------------------------------------------------------------------------------
    void theTogglesAskOBSToToggle()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        struct Case {
            Action::ObsOp op;
            const char *request;
        };
        for (const Case &c : {Case{Action::ObsRecord, "ToggleRecord"}, Case{Action::ObsStream, "ToggleStream"}, Case{Action::ObsVirtualCam, "ToggleVirtualCam"}}) {
            m_obs->requests.clear();
            Got g = run(*Action::fromObs(c.op, {}));
            QTRY_VERIFY(g.called);
            QVERIFY2(g.error.isEmpty(), qPrintable(g.error));
            QCOMPARE(m_obs->requests.size(), 1);
            QCOMPARE(m_obs->requests[0].first, QString(c.request));
        }
        QVERIFY(m_o.record && m_o.stream && m_o.cam);
    }
    void aSceneKeySetsTheProgramSceneAndAMuteKeyTogglesTheInput()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->requests.clear();
        Got g = run(*Action::fromObs(Action::ObsScene, "Talk"));
        QTRY_VERIFY(g.called);
        QVERIFY2(g.error.isEmpty(), qPrintable(g.error));
        QCOMPARE(m_obs->requests.last().first, QString("SetCurrentProgramScene"));
        QCOMPARE(m_obs->requests.last().second.value("sceneName").toString(), QString("Talk"));
        Got h = run(*Action::fromObs(Action::ObsMute, "Mic"));
        QTRY_VERIFY(h.called);
        QCOMPARE(m_obs->requests.last().first, QString("ToggleInputMute"));
        QCOMPARE(m_obs->requests.last().second.value("inputName").toString(), QString("Mic"));
        QVERIFY(m_o.muted.value("Mic"));
    }
    void studioModeIsReadFirstAndThenFlipped()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        for (bool before : {false, true}) {
            m_o.studio = before;
            m_obs->requests.clear();
            Got g = run(*Action::fromObs(Action::ObsStudioMode, {}));
            QTRY_VERIFY(g.called);
            QVERIFY2(g.error.isEmpty(), qPrintable(g.error));
            QCOMPARE(m_o.studio, !before);
            QCOMPARE(m_obs->requests.size(), 2);
            QCOMPARE(m_obs->requests[0].first, QString("GetStudioModeEnabled"));
            QCOMPARE(m_obs->requests[1].first, QString("SetStudioModeEnabled"));
            QCOMPARE(m_obs->requests[1].second.value("studioModeEnabled").toBool(), !before);
        }
    }
    void whatOBSRefusesIsReportedInItsOwnWords()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        Got g = run(*Action::fromObs(Action::ObsScene, "Nope"));
        QTRY_VERIFY(g.called);
        QVERIFY2(g.error.contains("Nope"), qPrintable(g.error));
        Got h = run(*Action::fromObs(Action::ObsMute, "Nope"));
        QTRY_VERIFY(h.called);
        QVERIFY2(h.error.contains("Nope"), qPrintable(h.error));
        QCOMPARE(g.times, 1);
    }
    void whenOBSIsNotThereThePressSaysWhy()
    {
        setUp(twoPages());
        ObsConnection c;
        c.port = m_obs->port();
        delete m_obs; // nothing listens on that port any more
        m_obs = nullptr;
        QVERIFY(m_act->setConnection(c).isEmpty());
        QTRY_COMPARE(m_act->client()->state(), ObsClient::Waiting);
        QCOMPARE(m_act->status(), QString("waiting"));
        QVERIFY(!m_act->statusError().isEmpty()); // the panel shows why
        const Got g = run(*Action::fromObs(Action::ObsRecord, {}));
        QVERIFY2(g.called, "an answer that is already known comes at once");
        QVERIFY(!g.error.isEmpty());
        QVERIFY2(g.error.contains("OBS"), qPrintable(g.error));
        QCOMPARE(g.times, 1);
    }
    void aWrongPasswordIsReportedAsThatOnPress()
    {
        setUp(twoPages());
        m_obs->requirePassword("salt", "challenge", "not what the client computes");
        pointAtTheFake();
        QTRY_COMPARE(m_act->client()->state(), ObsClient::AuthFailed);
        QCOMPARE(m_act->status(), QString("authfailed"));
        const Got g = run(*Action::fromObs(Action::ObsRecord, {}));
        QVERIFY(g.called);
        QVERIFY2(g.error.contains("password", Qt::CaseInsensitive), qPrintable(g.error));
    }

    // --- showing OBS on the keys ---------------------------------------------------------------------------------------
    void theKeysShowWhatOBSIsDoingAsSoonAsTheyConnect()
    {
        m_o.record = true;
        m_o.scene = "Game";
        m_o.muted["Mic"] = true;
        m_o.studio = true;
        setUp(twoPages(), true);
        QTRY_COMPARE(look("a", 0), 1); // recording
        QCOMPARE(look("a", 1), 1);     // Game is live
        QCOMPARE(look("a", 2), 0);     // Talk is not
        QCOMPARE(look("a", 3), 1);     // Mic is muted
        QCOMPARE(look("a", 4), 1);     // Studio Mode
        QCOMPARE(look("a", 5), 0);     // not streaming
        QCOMPARE(look("a", 6), 0);
        QCOMPARE(look("b", 0), 0);     // a page that is not showing is kept right too
    }
    void eventsMoveTheLooks()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 1), 1);
        m_obs->sendEvent("RecordStateChanged", {{"outputActive", true}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STARTED"}});
        QTRY_COMPARE(look("a", 0), 1);
        m_obs->sendEvent("RecordStateChanged", {{"outputActive", false}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STOPPED"}});
        QTRY_COMPARE(look("a", 0), 0);
        m_obs->sendEvent("StreamStateChanged", {{"outputActive", true}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STARTED"}});
        QTRY_COMPARE(look("a", 5), 1);
        m_obs->sendEvent("VirtualcamStateChanged", {{"outputActive", true}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STARTED"}});
        QTRY_COMPARE(look("a", 6), 1);
        m_obs->sendEvent("StudioModeStateChanged", {{"studioModeEnabled", true}});
        QTRY_COMPARE(look("a", 4), 1);
        m_obs->sendEvent("InputMuteStateChanged", {{"inputName", "Mic"}, {"inputMuted", true}});
        QTRY_COMPARE(look("a", 3), 1);
        m_obs->sendEvent("InputMuteStateChanged", {{"inputName", "Other"}, {"inputMuted", true}}); // not an input of any key
        m_obs->sendEvent("CurrentProgramSceneChanged", {{"sceneName", "Talk"}});
        QTRY_COMPARE(look("a", 2), 1);
        QCOMPARE(look("a", 1), 0);
        QCOMPARE(look("b", 0), 1); // the other page's Talk key too
        QCOMPARE(look("a", 3), 1); // nothing else moved
        // a scene is its exact name: OBS has scenes that differ only in case
        m_obs->sendEvent("CurrentProgramSceneChanged", {{"sceneName", "game"}});
        QTRY_COMPARE(look("a", 2), 0);
        QCOMPARE(look("a", 1), 0);
        m_obs->sendEvent("CurrentProgramSceneChanged", {{"sceneName", "Game"}});
        QTRY_COMPARE(look("a", 1), 1);
    }
    // OBS announces an output's life: STARTING, STARTED, STOPPING, STOPPED (a stream also RECONNECTING and RECONNECTED, a recording
    // PAUSED and RESUMED). Only the settled ones say what the key shows; the ones in between must not make it blink on, off and on.
    void onlyTheSettledStatesOfAnOutputChangeTheKey()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 1), 1);
        QSignalSpy looks(m_svc, &DeckService::keyLookChanged);
        auto event = [&](const char *type, bool active, const char *state) {
            m_obs->sendEvent(type, {{"outputActive", active}, {"outputState", QString(QString("OBS_WEBSOCKET_OUTPUT_") + QString::fromLatin1(state))}});
            QTest::qWait(60);
        };
        event("RecordStateChanged", false, "STARTING");
        QCOMPARE(look("a", 0), 0);
        event("RecordStateChanged", true, "STARTED");
        QCOMPARE(look("a", 0), 1);
        event("RecordStateChanged", false, "STOPPING"); // some versions say inactive here: the key stays on until it has stopped
        QCOMPARE(look("a", 0), 1);
        event("RecordStateChanged", true, "STOPPING");
        QCOMPARE(look("a", 0), 1);
        event("RecordStateChanged", false, "STOPPED");
        QCOMPARE(look("a", 0), 0);
        // a recording that is paused is still a recording
        event("RecordStateChanged", true, "STARTED");
        event("RecordStateChanged", true, "PAUSED");
        QCOMPARE(look("a", 0), 1);
        event("RecordStateChanged", true, "RESUMED");
        QCOMPARE(look("a", 0), 1);
        // a stream that is reconnecting is still the stream
        event("StreamStateChanged", true, "STARTED");
        QCOMPARE(look("a", 5), 1);
        event("StreamStateChanged", false, "RECONNECTING");
        QCOMPARE(look("a", 5), 1);
        event("StreamStateChanged", true, "RECONNECTED");
        QCOMPARE(look("a", 5), 1);
        event("StreamStateChanged", false, "STOPPED");
        QCOMPARE(look("a", 5), 0);
        // the camera
        event("VirtualcamStateChanged", false, "STARTING");
        QCOMPARE(look("a", 6), 0);
        event("VirtualcamStateChanged", true, "STARTED");
        QCOMPARE(look("a", 6), 1);
        event("VirtualcamStateChanged", false, "STOPPING");
        QCOMPARE(look("a", 6), 1);
        event("VirtualcamStateChanged", false, "STOPPED");
        QCOMPARE(look("a", 6), 0);
        // a state this program does not know changes nothing; a bare outputActive (no state at all) is believed
        event("RecordStateChanged", false, "STOPPED");
        QCOMPARE(look("a", 0), 0);
        event("RecordStateChanged", true, "PAUSED"); // each of the two says "a recording is going", also from the key being off
        QCOMPARE(look("a", 0), 1);
        event("RecordStateChanged", false, "STOPPED");
        event("RecordStateChanged", true, "RESUMED");
        QCOMPARE(look("a", 0), 1);
        event("RecordStateChanged", false, "STOPPED");
        QCOMPARE(look("a", 0), 0);
        event("RecordStateChanged", true, "SOMETHING_NEW");
        QCOMPARE(look("a", 0), 0);
        m_obs->sendEvent("RecordStateChanged", {{"outputActive", true}});
        QTRY_COMPARE(look("a", 0), 1);
        // and in all of that no key blinked: a look changed exactly once for each real change (record on and off, five more times;
        // the stream on and off; the camera on and off), never for a state in between
        QCOMPARE(looks.count(), 13);
    }
    void aPressShowsItsResultWithoutWaitingForTheEvent()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 1), 1);
        Got g = run(*Action::fromObs(Action::ObsRecord, {}));
        QTRY_VERIFY(g.called);
        QCOMPARE(look("a", 0), 1); // from the answer; no event was sent
        Got h = run(*Action::fromObs(Action::ObsMute, "Mic"));
        QTRY_VERIFY(h.called);
        QCOMPARE(look("a", 3), 1);
    }
    void whenOBSGoesAwayTheKeysShowOff()
    {
        m_o.record = true;
        setUp(twoPages(), true);
        QTRY_COMPARE(look("a", 0), 1);
        m_obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_COMPARE(look("a", 0), 0);
        QCOMPARE(look("a", 1), 0);
        QCOMPARE(look("b", 0), 0);
        // and back on again, from what OBS says then (it was recording all the time)
        QTRY_COMPARE(look("a", 0), 1);
        QCOMPARE(look("a", 1), 1);
    }
    // The one that hides in the seam between this and #20: DeckService forgets a look when its key's face is edited.
    void editingTheProfileWhileRecordingKeepsTheRecordKeyOn()
    {
        m_o.record = true;
        setUp(twoPages(), true);
        QTRY_COMPARE(look("a", 0), 1);
        DeckProfile p = m_svc->profile();
        p.pages[0].keys[0].text = "Rec"; // a new label for the record key itself
        p.pages[0].keys[0].looks[0].text = "Recording";
        QVERIFY(m_svc->updateProfile(p));
        QTRY_COMPARE(look("a", 0), 1);
        // and an edit elsewhere does not disturb it
        p.pages[0].keys[6].text = "Cam";
        QVERIFY(m_svc->updateProfile(p));
        QCOMPARE(look("a", 0), 1);
        QCOMPARE(look("a", 1), 1);
    }
    void aKeyWithOnlyOneLookHasNothingToShow()
    {
        DeckProfile p = twoPages();
        p.pages[0].keys[0] = obsKey(0, Action::ObsRecord, {}, 1);
        m_o.record = true;
        setUp(p, true);
        QTRY_COMPARE(look("a", 1), 1);
        QCOMPARE(look("a", 0), 0); // no second look to move to; nothing is stored for it
    }
    void onlyTheNormalPressOfAKeyShowsStateAndOtherKeysAreLeftAlone()
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a;
        a.id = "a";
        DeckKeySpec held = obsKey(0, Action::ObsRecord); // OBS on the normal press: follows
        held.action.reset();
        held.longPress.action = Action::fromObs(Action::ObsRecord, {}); // OBS only on the long press: does not
        DeckKeySpec plain;
        plain.index = 1;
        plain.text = "plain";
        plain.looks = {{"plain 2", {}}};
        plain.cycle = true; // an ordinary key that cycles by itself: not ours to touch
        a.keys = {held, plain};
        p.pages = {a};
        p.start = "a";
        m_o.record = true;
        setUp(p, true);
        QTRY_VERIFY(m_act->client()->connected());
        QTest::qWait(150);
        QCOMPARE(look("a", 0), 0);
        QCOMPARE(look("a", 1), 0);
        QVERIFY(m_svc->setKeyLook("a", 1, 1)); // the user's own look on an ordinary key survives OBS events
        m_obs->sendEvent("RecordStateChanged", {{"outputActive", false}});
        QTest::qWait(100);
        QCOMPARE(look("a", 1), 1);
    }
    void changingTheConnectionIsSavedAndUsedAndTheSecretIsNeverGivenBack()
    {
        setUp(twoPages());
        ObsConnection c;
        c.port = m_obs->port();
        c.password = "hunter2";
        m_obs->requirePassword("s", "c", ObsClient::authenticationString("hunter2", "s", "c"));
        QVERIFY(m_act->setConnection(c).isEmpty());
        QTRY_VERIFY(m_act->client()->connected());
        bool exists = false;
        QString err;
        const ObsConnection saved = ObsSettings::load(m_settings, &exists, &err);
        QVERIFY(exists);
        QCOMPARE(saved.password, QString("hunter2"));
        QCOMPARE(int(saved.port), int(m_obs->port()));
        QVERIFY(m_act->hasPassword());
        QCOMPARE(m_act->host(), QString("127.0.0.1"));
        QCOMPARE(int(m_act->port()), int(m_obs->port()));
        // a connection that cannot be used is refused and changes nothing
        ObsConnection bad = c;
        bad.host = "bad host";
        QVERIFY(!m_act->setConnection(bad).isEmpty());
        QVERIFY(m_act->client()->connected());
        QCOMPARE(m_act->host(), QString("127.0.0.1"));
    }
    // Saving the connection again is "try now": the person has just enabled OBS's server and is waiting for the status to change.
    void savingTheSameConnectionAgainWhileNotConnectedTriesAtOnce()
    {
        setUp(twoPages(), true, 1); // OBS drops the first connection: the next try is the client's default wait (1 s) away
        QTRY_COMPARE(m_act->client()->state(), ObsClient::Waiting);
        QCOMPARE(m_obs->connections(), 1);
        ObsConnection c;
        c.port = m_obs->port();
        QVERIFY(m_act->setConnection(c).isEmpty()); // the very same host, port and password
        QTRY_VERIFY_WITH_TIMEOUT(m_act->client()->connected(), 600); // not after the 1 s
        QCOMPARE(m_obs->connections(), 2);
    }
    void savingTheSameConnectionAgainWhileConnectedKeepsIt()
    {
        setUp(twoPages(), true);
        QTRY_VERIFY(m_act->client()->connected());
        const int before = m_obs->connections();
        ObsConnection c;
        c.port = m_obs->port();
        QVERIFY(m_act->setConnection(c).isEmpty());
        QTest::qWait(200);
        QVERIFY(m_act->client()->connected());
        QCOMPARE(m_obs->connections(), before);
    }
    void theStatusIsAnnouncedWhenItChanges()
    {
        setUp(twoPages(), true);
        QSignalSpy spy(m_act, &ObsActions::statusChanged);
        QTRY_VERIFY(m_act->client()->connected());
        QVERIFY(spy.count() >= 1);
        const int before = spy.count();
        m_obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_VERIFY(spy.count() > before);
    }
};

QTEST_MAIN(TstObsActions)
#include "tst_obsactions.moc"
