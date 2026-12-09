// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// What the daemon does with OBS: keeps the connection when the profile (or the user) wants one, carries out the keys' OBS actions, and
// shows OBS's state on the keys that have a second look. Against a scripted stand-in for OBS (tests/fakeobs.h) and a real DeckService
// with a fake device; real OBS is checked by hand.
#include "deckworld.h"
#include "fakeobs.h"
#include "deckservice.h"
#include "obsactions.h"

#include <QBuffer>
#include <QImage>
#include <QRandomGenerator>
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
struct Listed {
    bool called = false, ok = false;
    QStringList items;
    QString error;
    int times = 0;
};

// What OBS "is doing" in these tests; the fake answers from it, the tests change it and send the matching event.
struct ObsWorld {
    bool record = false, stream = false, cam = false, studio = false;
    QString scene = QStringLiteral("Game");
    QHash<QString, bool> muted;
    // the newer things
    bool replay = false, replayEnabled = true; // OBS refuses the replay buffer's requests when it is not enabled in its settings
    QString preview = QStringLiteral("Talk"), transition = QStringLiteral("Fade"), collection = QStringLiteral("Untitled"), profile = QStringLiteral("Untitled");
    QHash<QString, bool> sourceOn;  // "scene|source" -> shown
    QHash<QString, int> sourceId;   // "scene|source" -> its scene item id
    QByteArray screenshot;          // the PNG a screenshot request gets back
    QSet<QString> missingInputs;    // inputs this collection does not have
    bool itemEvents = true;         // OBS announces a scene item shown or hidden (it does; a test may turn it off to see the answer alone)
};

// A small PNG, and a big one (noise does not compress: a few MB, like a real screenshot).
QByteArray pngBytes(int w, int h, bool noise = false)
{
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(Qt::darkCyan);
    if (noise)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                img.setPixel(x, y, QRandomGenerator::global()->generate());
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}

DeckKeySpec obsKey(int index, Action::ObsOp op, const QString &name = {}, int looks = 2, const QString &text = {}, const QString &scene = {})
{
    DeckKeySpec k;
    k.index = index;
    k.text = text.isEmpty() ? Action::obsOpName(op) : text;
    k.action = Action::fromObs(op, name, scene);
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
        else if (type == "GetInputMute") {
            if (m_o.missingInputs.contains(d.value("inputName").toString()))
                return fail("No input was found by that name.");
            a.data = {{"inputMuted", m_o.muted.value(d.value("inputName").toString())}};
        }
        else if (type == "ToggleRecord") { m_o.record = !m_o.record; a.data = {{"outputActive", m_o.record}}; }
        else if (type == "ToggleStream") { m_o.stream = !m_o.stream; a.data = {{"outputActive", m_o.stream}}; }
        else if (type == "ToggleVirtualCam") { m_o.cam = !m_o.cam; a.data = {{"outputActive", m_o.cam}}; }
        else if (type == "SetStudioModeEnabled") m_o.studio = d.value("studioModeEnabled").toBool();
        else if (type == "SetCurrentProgramScene") {
            const QString s = d.value("sceneName").toString();
            if (s == "Nope") return fail("No scene was found by the name of \"Nope\".");
            m_o.scene = s;
        } else if (type == "GetReplayBufferStatus" || type == "ToggleReplayBuffer") {
            if (!m_o.replayEnabled)
                return replyCode(504, "The replay buffer is not enabled.");
            if (type == "ToggleReplayBuffer")
                m_o.replay = !m_o.replay;
            a.data = {{"outputActive", m_o.replay}};
        } else if (type == "SaveReplayBuffer") {
            if (!m_o.replay)
                return replyCode(501, "The replay buffer is not active.");
        } else if (type == "TriggerStudioModeTransition") {
            if (!m_o.studio)
                return replyCode(506, "Studio mode is not active.");
        } else if (type == "GetCurrentPreviewScene") {
            if (!m_o.studio)
                return replyCode(506, "Studio mode is not active.");
            a.data = {{"sceneName", m_o.preview}, {"currentPreviewSceneName", m_o.preview}};
        } else if (type == "SetCurrentPreviewScene") {
            if (!m_o.studio)
                return replyCode(506, "Studio mode is not active.");
            if (d.value("sceneName").toString() == "Nope")
                return fail("No scene was found by the name of \"Nope\".");
            m_o.preview = d.value("sceneName").toString();
        } else if (type == "GetSceneTransitionList") {
            a.data = {{"currentSceneTransitionName", m_o.transition}, {"transitions", QJsonArray{QJsonObject{{"transitionName", "Cut"}}, QJsonObject{{"transitionName", "Fade"}}}}};
        } else if (type == "SetCurrentSceneTransition") {
            if (d.value("transitionName").toString() == "Nope")
                return fail("No transition was found by the name of \"Nope\".");
            m_o.transition = d.value("transitionName").toString();
        } else if (type == "GetSceneCollectionList") {
            a.data = {{"currentSceneCollectionName", m_o.collection}, {"sceneCollections", QJsonArray{"Untitled", "Streaming"}}};
        } else if (type == "SetCurrentSceneCollection") {
            const QString name = d.value("sceneCollectionName").toString();
            if (name == "Nope")
                return fail("No scene collection was found by the name of \"Nope\".");
            m_obs->sendEvent("CurrentSceneCollectionChanging", {{"sceneCollectionName", m_o.collection}});
            m_o.collection = name;
            m_obs->sendEvent("CurrentSceneCollectionChanged", {{"sceneCollectionName", name}});
        } else if (type == "GetProfileList") {
            a.data = {{"currentProfileName", m_o.profile}, {"profiles", QJsonArray{"Untitled", "Main"}}};
        } else if (type == "SetCurrentProfile") {
            const QString name = d.value("profileName").toString();
            if (name == "Nope")
                return fail("No profile was found by the name of \"Nope\".");
            m_obs->sendEvent("CurrentProfileChanging", {{"profileName", m_o.profile}});
            m_o.profile = name;
            m_obs->sendEvent("CurrentProfileChanged", {{"profileName", name}});
        } else if (type == "GetSceneList") {
            // newest first, as OBS answers: the index says where each stands in OBS's own list
            a.data = {{"currentProgramSceneName", m_o.scene}, {"scenes", QJsonArray{QJsonObject{{"sceneName", "Talk"}, {"sceneIndex", 1}}, QJsonObject{{"sceneName", "Game"}, {"sceneIndex", 0}}}}};
        } else if (type == "GetInputList") {
            a.data = {{"inputs", QJsonArray{QJsonObject{{"inputName", "Mic/Aux"}, {"inputKind", "pulse_input_capture"}}, QJsonObject{{"inputName", "Desktop Audio"}, {"inputKind", "pulse_output_capture"}}}}};
        } else if (type == "GetSceneItemList") {
            if (d.value("sceneName").toString() == "Nope")
                return fail("No scene was found by the name of \"Nope\".");
            a.data = {{"sceneItems", QJsonArray{QJsonObject{{"sceneItemId", 3}, {"sourceName", "Webcam"}, {"sceneItemEnabled", true}},
                                                 QJsonObject{{"sceneItemId", 4}, {"sourceName", "Overlay"}, {"sceneItemEnabled", false}},
                                                 QJsonObject{{"sceneItemId", 5}, {"sourceName", "Webcam"}, {"sceneItemEnabled", true}}}}}; // the same source twice
        } else if (type == "GetSceneItemId") {
            const QString key = d.value("sceneName").toString() + "|" + d.value("sourceName").toString();
            if (!m_o.sourceId.contains(key))
                return fail("No scene items were found matching the request.");
            a.data = {{"sceneItemId", m_o.sourceId.value(key)}};
        } else if (type == "GetSceneItemEnabled" || type == "SetSceneItemEnabled") {
            QString key;
            for (auto it = m_o.sourceId.begin(); it != m_o.sourceId.end(); ++it)
                if (it.value() == d.value("sceneItemId").toInt() && it.key().startsWith(d.value("sceneName").toString() + "|"))
                    key = it.key();
            if (key.isEmpty())
                return fail("No scene item was found with that id.");
            if (type == "SetSceneItemEnabled") {
                m_o.sourceOn[key] = d.value("sceneItemEnabled").toBool();
                if (m_o.itemEvents)
                    m_obs->sendEvent("SceneItemEnableStateChanged", {{"sceneName", d.value("sceneName")}, {"sceneItemId", d.value("sceneItemId")}, {"sceneItemEnabled", m_o.sourceOn[key]}});
            } else {
                a.data = {{"sceneItemEnabled", m_o.sourceOn.value(key)}};
            }
        } else if (type == "GetSourceScreenshot") {
            if (d.value("sourceName").toString() != m_o.scene)
                return fail("No source was found by that name.");
            a.data = {{"imageData", QString(QString("data:image/png;base64,") + QString::fromLatin1(m_o.screenshot.toBase64()))}};
        } else if (type == "ToggleInputMute") {
            const QString n = d.value("inputName").toString();
            if (n == "Nope") return fail("No input was found by the name of \"Nope\".");
            m_o.muted[n] = !m_o.muted.value(n);
            a.data = {{"inputMuted", m_o.muted.value(n)}};
        }
        return a;
    }
    FakeObs::Answer replyCode(int code, const char *comment)
    {
        FakeObs::Answer a;
        a.code = code;
        a.comment = comment;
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
        m_o.screenshot = pngBytes(64, 32);
        m_o.sourceId["Game|Webcam"] = 3;
        m_o.sourceOn["Game|Webcam"] = false;
        m_o.sourceId["Talk|Overlay"] = 5;
        m_o.sourceOn["Talk|Overlay"] = false;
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
    // --- the newer actions ---------------------------------------------------------------------------------------------------
    // Keys 0-9 of page "a": every new op, each with a second look. Four of them are momentary (they have no state to show).
    DeckProfile newOpsProfile() const
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a;
        a.id = "a";
        a.keys = {obsKey(0, Action::ObsReplayBuffer),
                  obsKey(1, Action::ObsSaveReplay),
                  obsKey(2, Action::ObsTransition),
                  obsKey(3, Action::ObsSceneTransition, "Fade"),
                  obsKey(4, Action::ObsPreviewScene, "Game"),
                  obsKey(5, Action::ObsScreenshot),
                  obsKey(6, Action::ObsSceneCollection, "Streaming"),
                  obsKey(7, Action::ObsProfile, "Main"),
                  obsKey(8, Action::ObsSource, "Webcam", 2, {}, "Game"),
                  obsKey(9, Action::ObsSource, "Overlay", 2, {}, "Talk"),
                  obsKey(10, Action::ObsMute, "Mic")};
        DeckKeySpec held; // a source that only a long press controls: it is not followed, and its id is found when it is pressed
        held.index = 11;
        held.text = "Held";
        held.longPress.action = Action::fromObs(Action::ObsSource, "Overlay", "Talk");
        a.keys.append(held);
        p.pages = {a};
        p.start = "a";
        return p;
    }
    int countRequests(const char *type) const
    {
        int n = 0;
        for (const auto &r : m_obs->requests)
            n += r.first == type;
        return n;
    }
    bool asked(const char *type) const { return countRequests(type) > 0; }
    Got runOp(Action::ObsOp op, const QString &name = {}, const QString &scene = {})
    {
        Got g = run(*Action::fromObs(op, name, scene));
        for (int i = 0; i < 400 && !g.called; ++i)
            QTest::qWait(5);
        return g;
    }

    void theNewOpsAskOBSForTheRightThings()
    {
        m_o.studio = true; // the Studio Mode ones need it
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        struct Case {
            Action::ObsOp op;
            QString name, scene;
            const char *request;
            const char *field;
        };
        for (const Case &c : {Case{Action::ObsReplayBuffer, {}, {}, "ToggleReplayBuffer", nullptr}, Case{Action::ObsSaveReplay, {}, {}, "SaveReplayBuffer", nullptr},
                              Case{Action::ObsTransition, {}, {}, "TriggerStudioModeTransition", nullptr},
                              Case{Action::ObsSceneTransition, "Cut", {}, "SetCurrentSceneTransition", "transitionName"},
                              Case{Action::ObsPreviewScene, "Talk", {}, "SetCurrentPreviewScene", "sceneName"},
                              Case{Action::ObsSceneCollection, "Streaming", {}, "SetCurrentSceneCollection", "sceneCollectionName"},
                              Case{Action::ObsProfile, "Main", {}, "SetCurrentProfile", "profileName"}}) {
            m_obs->requests.clear();
            const Got g = runOp(c.op, c.name, c.scene);
            QVERIFY2(g.called && g.error.isEmpty(), qPrintable(QString("%1: %2").arg(c.request, g.error)));
            // (the request by its type, not the last one: after a switch of collection or profile everything is read again)
            int found = 0;
            for (const auto &r : std::as_const(m_obs->requests))
                if (r.first == c.request) {
                    ++found;
                    if (c.field)
                        QCOMPARE(r.second.value(c.field).toString(), c.name);
                }
            QCOMPARE(found, 1);
        }
        QVERIFY(m_o.transition == "Cut" && m_o.preview == "Talk" && m_o.collection == "Streaming" && m_o.profile == "Main");
    }
    void aSourceIsShownOrHiddenByReadingItsStateAndSettingTheOpposite()
    {
        m_o.sourceId["Game|Webcam"] = 3;
        m_o.sourceOn["Game|Webcam"] = true;
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 8), 1); // shown: read at connect
        m_obs->requests.clear();
        Got g = runOp(Action::ObsSource, "Webcam", "Game");
        QVERIFY2(g.called && g.error.isEmpty(), qPrintable(g.error));
        QVERIFY(!m_o.sourceOn["Game|Webcam"]); // hidden now
        // the scene is always named, and the id is the one it was resolved to
        for (const auto &r : std::as_const(m_obs->requests))
            if (r.first == "GetSceneItemEnabled" || r.first == "SetSceneItemEnabled") {
                QCOMPARE(r.second.value("sceneName").toString(), QString("Game"));
                QCOMPARE(r.second.value("sceneItemId").toInt(), 3);
            }
        QCOMPARE(countRequests("GetSceneItemId"), 0); // the id was remembered from connecting
        QCOMPARE(countRequests("GetSceneItemEnabled"), 1);
        QCOMPARE(countRequests("SetSceneItemEnabled"), 1);
        QTRY_COMPARE(look("a", 8), 0);
        g = runOp(Action::ObsSource, "Webcam", "Game"); // and back
        QVERIFY2(g.error.isEmpty(), qPrintable(g.error));
        QVERIFY(m_o.sourceOn["Game|Webcam"]);
        QTRY_COMPARE(look("a", 8), 1);
        // a source that is not there says so in OBS's words
        const Got bad = runOp(Action::ObsSource, "Nothing", "Game");
        QVERIFY2(bad.error.contains("scene item", Qt::CaseInsensitive), qPrintable(bad.error));
    }
    void whatOBSRefusesForTheMomentaryOpsIsSaidInItsOwnWords()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        const Got save = runOp(Action::ObsSaveReplay); // the buffer is not running
        QVERIFY2(save.error.contains("replay buffer", Qt::CaseInsensitive), qPrintable(save.error));
        const Got transition = runOp(Action::ObsTransition); // Studio Mode is off
        QVERIFY2(transition.error.contains("studio mode", Qt::CaseInsensitive), qPrintable(transition.error));
        const Got preview = runOp(Action::ObsPreviewScene, "Game");
        QVERIFY2(preview.error.contains("studio mode", Qt::CaseInsensitive), qPrintable(preview.error));
        m_o.replayEnabled = false;
        const Got toggle = runOp(Action::ObsReplayBuffer);
        QVERIFY2(toggle.error.contains("not enabled", Qt::CaseInsensitive), qPrintable(toggle.error));
        QVERIFY(!runOp(Action::ObsSceneTransition, "Nope").error.isEmpty());
        QVERIFY(!runOp(Action::ObsSceneCollection, "Nope").error.isEmpty());
        QVERIFY(!runOp(Action::ObsProfile, "Nope").error.isEmpty());
    }

    // --- showing their state ---------------------------------------------------------------------------------------------------
    void theNewStateIsReadWhenConnecting()
    {
        m_o.replay = true;
        m_o.studio = true;
        m_o.preview = "Game";
        m_o.transition = "Fade";
        m_o.collection = "Streaming";
        m_o.profile = "Main";
        m_o.sourceId["Game|Webcam"] = 3;
        m_o.sourceOn["Game|Webcam"] = true;
        m_o.sourceId["Talk|Overlay"] = 5;
        m_o.sourceOn["Talk|Overlay"] = false;
        setUp(newOpsProfile(), true);
        QTRY_COMPARE(look("a", 0), 1); // replay buffer running
        QCOMPARE(look("a", 3), 1);     // Fade is the transition
        QCOMPARE(look("a", 4), 1);     // Game is the preview scene
        QCOMPARE(look("a", 6), 1);     // the Streaming collection
        QCOMPARE(look("a", 7), 1);     // the Main profile
        QCOMPARE(look("a", 8), 1);     // the webcam in Game is shown
        QCOMPARE(look("a", 9), 0);     // the overlay in Talk is not
        for (int momentary : {1, 2, 5})
            QCOMPARE(look("a", momentary), 0); // nothing to show on those
    }
    void onlyWhatTheProfileUsesIsAskedAtConnect()
    {
        DeckProfile p = DeckStore::defaultProfile();
        p.pages.clear();
        DeckPage a;
        a.id = "a";
        a.keys = {obsKey(0, Action::ObsRecord)};
        p.pages = {a};
        p.start = "a";
        setUp(p, true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_VERIFY(asked("GetRecordStatus"));
        QTest::qWait(150);
        for (const char *never : {"GetReplayBufferStatus", "GetCurrentPreviewScene", "GetSceneTransitionList", "GetSceneCollectionList", "GetProfileList",
                                  "GetSceneItemId", "GetSceneItemEnabled"})
            QVERIFY2(!asked(never), never); // no key asks for them: nothing to read, nothing to go wrong
    }
    void aReplayBufferThatIsNotEnabledIsNotAnErrorWhileReading()
    {
        m_o.replayEnabled = false;
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_VERIFY(asked("GetReplayBufferStatus"));
        QTest::qWait(100);
        QCOMPARE(look("a", 0), 0);
        QCOMPARE(m_act->status(), QString("connected")); // an unavailable feature is not a broken connection
        QVERIFY(m_act->statusError().isEmpty());
    }
    void eventsMoveTheLooksOfTheNewOps()
    {
        m_o.studio = true;
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 3), 1);
        m_obs->sendEvent("ReplayBufferStateChanged", {{"outputActive", true}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STARTED"}});
        QTRY_COMPARE(look("a", 0), 1);
        m_obs->sendEvent("ReplayBufferStateChanged", {{"outputActive", false}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STOPPING"}});
        QTest::qWait(60);
        QCOMPARE(look("a", 0), 1); // only a settled state counts, as for the other outputs
        m_obs->sendEvent("ReplayBufferStateChanged", {{"outputActive", false}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STOPPED"}});
        QTRY_COMPARE(look("a", 0), 0);
        m_obs->sendEvent("CurrentSceneTransitionChanged", {{"transitionName", "Cut"}});
        QTRY_COMPARE(look("a", 3), 0);
        m_obs->sendEvent("CurrentSceneTransitionChanged", {{"transitionName", "Fade"}});
        QTRY_COMPARE(look("a", 3), 1);
        m_obs->sendEvent("CurrentPreviewSceneChanged", {{"sceneName", "Game"}});
        QTRY_COMPARE(look("a", 4), 1);
        m_obs->sendEvent("CurrentPreviewSceneChanged", {{"sceneName", "Talk"}});
        QTRY_COMPARE(look("a", 4), 0);
        // (a changed profile or collection is read again from OBS, so the world is changed first, as OBS would have it)
        m_o.profile = "Main";
        m_obs->sendEvent("CurrentProfileChanged", {{"profileName", "Main"}});
        QTRY_COMPARE(look("a", 7), 1);
        m_o.profile = "Other";
        m_obs->sendEvent("CurrentProfileChanged", {{"profileName", "Other"}});
        QTRY_COMPARE(look("a", 7), 0);
        m_o.collection = "Streaming";
        m_obs->sendEvent("CurrentSceneCollectionChanged", {{"sceneCollectionName", "Streaming"}});
        QTRY_COMPARE(look("a", 6), 1);
    }
    void aMomentaryKeyIsLeftAloneByOBSAndItsOwnLookSurvives()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QVERIFY(m_svc->setKeyLook("a", 1, 1)); // the person's own look on a key that shows no state
        QVERIFY(m_svc->setKeyLook("a", 5, 1));
        m_obs->sendEvent("ReplayBufferStateChanged", {{"outputActive", true}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STARTED"}});
        m_obs->sendEvent("CurrentSceneTransitionChanged", {{"transitionName", "Cut"}});
        QTRY_COMPARE(look("a", 0), 1);
        QCOMPARE(look("a", 1), 1);
        QCOMPARE(look("a", 5), 1);
        m_obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway); // even losing OBS leaves them
        QTRY_COMPARE(look("a", 0), 0);
        QCOMPARE(look("a", 1), 1);
    }
    void theSourceKeysFollowTheEventsOfAnyScene()
    {
        m_o.sourceId["Game|Webcam"] = 3;
        m_o.sourceId["Talk|Overlay"] = 5;
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_VERIFY(asked("GetSceneItemEnabled"));
        m_obs->sendEvent("SceneItemEnableStateChanged", {{"sceneName", "Game"}, {"sceneItemId", 3}, {"sceneItemEnabled", true}});
        QTRY_COMPARE(look("a", 8), 1);
        QCOMPARE(look("a", 9), 0);
        m_obs->sendEvent("SceneItemEnableStateChanged", {{"sceneName", "Talk"}, {"sceneItemId", 5}, {"sceneItemEnabled", true}});
        QTRY_COMPARE(look("a", 9), 1);
        // the same id in ANOTHER scene is another item
        m_obs->sendEvent("SceneItemEnableStateChanged", {{"sceneName", "Other"}, {"sceneItemId", 3}, {"sceneItemEnabled", false}});
        QTest::qWait(80);
        QCOMPARE(look("a", 8), 1);
        m_obs->sendEvent("SceneItemEnableStateChanged", {{"sceneName", "Game"}, {"sceneItemId", 3}, {"sceneItemEnabled", false}});
        QTRY_COMPARE(look("a", 8), 0);
    }
    void sourceIdsAreResolvedAgainWhenTheItemsOfAScenesChange()
    {
        m_o.sourceId["Game|Webcam"] = 3;
        m_o.sourceOn["Game|Webcam"] = true;
        setUp(newOpsProfile(), true);
        QTRY_COMPARE(look("a", 8), 1);
        const int before = countRequests("GetSceneItemId");
        QVERIFY(before >= 1);
        // the webcam is taken out and put in again: it has another id now
        m_o.sourceId["Game|Webcam"] = 9;
        m_obs->sendEvent("SceneItemRemoved", {{"sceneName", "Game"}, {"sourceName", "Webcam"}, {"sceneItemId", 3}});
        m_obs->sendEvent("SceneItemCreated", {{"sceneName", "Game"}, {"sourceName", "Webcam"}, {"sceneItemId", 9}, {"sceneItemIndex", 0}});
        QTRY_VERIFY(countRequests("GetSceneItemId") > before);
        m_obs->sendEvent("SceneItemEnableStateChanged", {{"sceneName", "Game"}, {"sceneItemId", 9}, {"sceneItemEnabled", false}});
        QTRY_COMPARE(look("a", 8), 0);
        // and a scene that is renamed
        const int again = countRequests("GetSceneItemId");
        m_obs->sendEvent("SceneNameChanged", {{"oldSceneName", "Game"}, {"sceneName", "Gaming"}});
        QTRY_VERIFY(countRequests("GetSceneItemId") > again);
    }
    void studioModeGoingOffTakesThePreviewAwayAndOnReadsItAgain()
    {
        m_o.studio = true;
        m_o.preview = "Game";
        setUp(newOpsProfile(), true);
        QTRY_COMPARE(look("a", 4), 1);
        m_o.studio = false;
        m_obs->sendEvent("StudioModeStateChanged", {{"studioModeEnabled", false}});
        QTRY_COMPARE(look("a", 4), 0);
        m_o.studio = true;
        m_o.preview = "Game";
        const int before = countRequests("GetCurrentPreviewScene");
        m_obs->sendEvent("StudioModeStateChanged", {{"studioModeEnabled", true}});
        QTRY_VERIFY(countRequests("GetCurrentPreviewScene") > before);
        QTRY_COMPARE(look("a", 4), 1);
    }

    // --- changing scene collection or profile ------------------------------------------------------------------------------------
    // OBS's own documentation: any request while it changes scene collection is undefined behaviour and can crash it. So between its
    // "changing" and "changed" events nothing is sent, and after them everything (scenes, inputs, scene item ids) is read again.
    void nothingIsSentWhileOBSChangesSceneCollectionAndEverythingIsReadAgainAfter()
    {
        m_o.sourceId["Game|Webcam"] = 3;
        m_o.sourceOn["Game|Webcam"] = true;
        setUp(newOpsProfile(), true);
        QTRY_COMPARE(look("a", 8), 1);
        m_obs->requests.clear();
        m_obs->sendEvent("CurrentSceneCollectionChanging", {{"sceneCollectionName", "Untitled"}});
        QTest::qWait(60);
        // a press during the change fails at once and sends nothing
        const Got g = run(*Action::fromObs(Action::ObsScene, "Talk"));
        QVERIFY2(g.called, "an answer that is already known comes at once");
        QVERIFY2(g.error.contains("switching", Qt::CaseInsensitive) || g.error.contains("changing", Qt::CaseInsensitive), qPrintable(g.error));
        const Got src = run(*Action::fromObs(Action::ObsSource, "Webcam", "Game"));
        QVERIFY(src.called && !src.error.isEmpty());
        // events that come from the change itself send nothing either
        m_obs->sendEvent("SceneItemRemoved", {{"sceneName", "Game"}, {"sourceName", "Webcam"}, {"sceneItemId", 3}});
        m_obs->sendEvent("SceneNameChanged", {{"oldSceneName", "Game"}, {"sceneName", "Gaming"}});
        QTest::qWait(150);
        QCOMPARE(m_obs->requests.size(), 0);
        // the new collection: another state, and all of it read again
        m_o.collection = "Streaming";
        m_o.record = true;
        m_o.sourceOn["Game|Webcam"] = false;
        m_obs->sendEvent("CurrentSceneCollectionChanged", {{"sceneCollectionName", "Streaming"}});
        QTRY_COMPARE(look("a", 6), 1);
        QTRY_VERIFY(asked("GetSceneItemId")); // the ids of a collection are not the ids of the one before
        QTRY_COMPARE(look("a", 8), 0);
        QVERIFY(asked("GetRecordStatus"));
        // and a press works again
        QVERIFY(runOp(Action::ObsScene, "Talk").error.isEmpty());
    }
    void aProfileChangeIsHandledTheSameWay()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 7), 0);
        m_obs->requests.clear();
        m_obs->sendEvent("CurrentProfileChanging", {{"profileName", "Untitled"}});
        QTest::qWait(60);
        QVERIFY(runOp(Action::ObsRecord).error.contains("switching", Qt::CaseInsensitive));
        QCOMPARE(m_obs->requests.size(), 0);
        m_o.profile = "Main";
        m_obs->sendEvent("CurrentProfileChanged", {{"profileName", "Main"}});
        QTRY_COMPARE(look("a", 7), 1);
        QVERIFY(runOp(Action::ObsRecord).error.isEmpty());
    }
    void switchingFromTheKeyItselfWorksAndTheKeysFollow()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_COMPARE(look("a", 6), 0);
        const Got g = runOp(Action::ObsSceneCollection, "Streaming"); // the fake sends Changing, Changed, then the answer
        QVERIFY2(g.error.isEmpty(), qPrintable(g.error));
        QTRY_COMPARE(look("a", 6), 1);
        QVERIFY(runOp(Action::ObsProfile, "Main").error.isEmpty());
        QTRY_COMPARE(look("a", 7), 1);
        QVERIFY(runOp(Action::ObsRecord).error.isEmpty()); // nothing is stuck "switching"
    }
    void aCollectionChangeThatTakesLongerThanAnAnswerNormallyDoesIsWaitedFor()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->delay("SetCurrentSceneCollection", 700); // the tests' usual wait for an answer is 400 ms
        const Got g = runOp(Action::ObsSceneCollection, "Streaming");
        for (int i = 0; i < 600 && !g.called; ++i)
            QTest::qWait(10);
        QVERIFY2(g.called && g.error.isEmpty(), qPrintable(g.error));
        QCOMPARE(m_o.collection, QString("Streaming"));
    }
    void lostConnectionWhileSwitchingDoesNotLeaveItStuck()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->sendEvent("CurrentSceneCollectionChanging", {{"sceneCollectionName", "Untitled"}});
        QTest::qWait(60);
        m_obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway); // OBS exits in the middle of it
        QTRY_VERIFY(!m_act->client()->connected());
        QTRY_VERIFY(m_act->client()->connected()); // and comes back
        QVERIFY(runOp(Action::ObsRecord).error.isEmpty());
    }

    // A chain of requests that was under way when a switch began must not go on: its next request would be one more sent during the change.
    void aChainOfRequestsInFlightStopsWhenASwitchBegins()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_VERIFY(asked("GetSceneItemEnabled"));
        m_obs->delay("GetSceneItemId", 300);
        m_obs->requests.clear();
        m_obs->sendEvent("SceneNameChanged", {{"oldSceneName", "Game"}, {"sceneName", "Gaming"}}); // the ids are looked up again...
        QTRY_VERIFY(asked("GetSceneItemId"));
        m_obs->sendEvent("CurrentSceneCollectionChanging", {{"sceneCollectionName", "Untitled"}}); // ...and a switch begins before they are answered
        QTest::qWait(500);
        QVERIFY2(!asked("GetSceneItemEnabled"), "the answer arrived during the switch: no request may follow it");
    }
    void whatTheOldCollectionHadIsNotKeptWhenTheNewOneDoesNotHaveIt()
    {
        m_o.muted["Mic"] = true;
        setUp(newOpsProfile(), true);
        QTRY_COMPARE(look("a", 10), 1); // muted
        m_o.missingInputs.insert("Mic"); // the new collection has no such input
        m_o.collection = "Streaming";
        m_obs->sendEvent("CurrentSceneCollectionChanging", {{"sceneCollectionName", "Untitled"}});
        m_obs->sendEvent("CurrentSceneCollectionChanged", {{"sceneCollectionName", "Streaming"}});
        QTRY_COMPARE(look("a", 10), 0); // not left "muted" from the other one
    }
    void aPreviewEventOutsideStudioModeShowsNothing()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->sendEvent("CurrentPreviewSceneChanged", {{"sceneName", "Game"}});
        QTest::qWait(100);
        QCOMPARE(look("a", 4), 0);
    }
    // What OBS answers to a press is news too: the key is right even if the event never comes.
    void theAnswerToAPressMovesTheKeyWithoutAnyEvent()
    {
        m_o.itemEvents = false;
        m_o.transition = "Fade";
        m_o.sourceOn["Game|Webcam"] = true;
        setUp(newOpsProfile(), true);
        QTRY_COMPARE(look("a", 3), 1); // Fade is in use
        QTRY_COMPARE(look("a", 8), 1);
        QVERIFY(runOp(Action::ObsReplayBuffer).error.isEmpty());
        QCOMPARE(look("a", 0), 1);
        QVERIFY(runOp(Action::ObsSceneTransition, "Cut").error.isEmpty());
        QCOMPARE(look("a", 3), 0);
        QVERIFY(runOp(Action::ObsSource, "Webcam", "Game").error.isEmpty());
        QCOMPARE(look("a", 8), 0);
        QVERIFY(runOp(Action::ObsPreviewScene, "Game").error.contains("studio mode", Qt::CaseInsensitive)); // refused: the key does not move
        QCOMPARE(look("a", 4), 0);
        m_o.studio = true;
        QVERIFY(runOp(Action::ObsPreviewScene, "Game").error.isEmpty());
        QCOMPARE(look("a", 4), 0); // not in Studio Mode as far as we know: the key waits for the event that says so
        QVERIFY(runOp(Action::ObsSceneCollection, "Streaming").error.isEmpty());
        QTRY_COMPARE(look("a", 6), 1);
        QVERIFY(runOp(Action::ObsProfile, "Main").error.isEmpty());
        QTRY_COMPARE(look("a", 7), 1);
    }
    void aSourceOnlyALongPressControlsHasItsIdFoundWhenPressedAndKeptAfter()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        QTRY_VERIFY(asked("GetSceneItemEnabled"));
        // the profile has "Overlay" in "Talk" on key 9, but this action is the long press of key 11: the same source, and its id is known
        // already; use another source to see the lookup
        m_o.sourceId["Talk|Chat"] = 8;
        m_o.sourceOn["Talk|Chat"] = false;
        m_obs->requests.clear();
        QVERIFY(runOp(Action::ObsSource, "Chat", "Talk").error.isEmpty());
        QCOMPARE(countRequests("GetSceneItemId"), 1); // looked up: no key follows it
        QVERIFY(m_o.sourceOn["Talk|Chat"]);
        QVERIFY(runOp(Action::ObsSource, "Chat", "Talk").error.isEmpty());
        QCOMPARE(countRequests("GetSceneItemId"), 1); // and remembered
        QVERIFY(!m_o.sourceOn["Talk|Chat"]);
    }
    void aSlowScreenshotIsWaitedFor()
    {
        m_o.screenshot = pngBytes(32, 16);
        setUp(newOpsProfile(), true);
        m_act->setScreenshotFolder(m_dir.filePath("slowshots"));
        m_act->setNotifier([](const QString &, const QString &) {});
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->delay("GetSourceScreenshot", 700); // the tests' usual wait is 400 ms
        const Got g = runOp(Action::ObsScreenshot);
        for (int i = 0; i < 400 && !g.called; ++i)
            QTest::qWait(10);
        QVERIFY2(g.called && g.error.isEmpty(), qPrintable(g.error));
        QCOMPARE(shotsIn(m_dir.filePath("slowshots")).size(), 1);
    }

    // --- the lists the panel's choosers show -------------------------------------------------------------------------------------
    Listed listOf(const char *kind, const QString &scene = {})
    {
        Listed l;
        m_act->list(QString::fromLatin1(kind), scene, [&l](bool ok, const QStringList &items, const QString &error) {
            l.called = true;
            l.ok = ok;
            l.items = items;
            l.error = error;
            ++l.times;
        });
        for (int i = 0; i < 400 && !l.called; ++i)
            QTest::qWait(5);
        return l;
    }
    void whatOBSHasIsListedInItsOwnOrderForEveryKindOfName()
    {
        m_o.collection = "Untitled";
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        auto expect = [&](const char *kind, const QString &scene, const QStringList &want) {
            const Listed l = listOf(kind, scene);
            QVERIFY2(l.called && l.ok, kind);
            QCOMPARE(l.items, want);
            QCOMPARE(l.times, 1);
        };
        expect("scenes", {}, {"Game", "Talk"}); // by the index OBS gives, not the order of the answer
        expect("inputs", {}, {"Mic/Aux", "Desktop Audio"});
        expect("transitions", {}, {"Cut", "Fade"});
        expect("collections", {}, {"Untitled", "Streaming"});
        expect("profiles", {}, {"Untitled", "Main"});
        expect("sources", "Game", {"Webcam", "Overlay"}); // a source in a scene twice is listed once
        // the sources of the scene that was asked for
        m_obs->requests.clear();
        (void)listOf("sources", "Talk");
        QCOMPARE(m_obs->requests.last().first, QString("GetSceneItemList"));
        QCOMPARE(m_obs->requests.last().second.value("sceneName").toString(), QString("Talk"));
    }
    void aListThatCannotBeMadeSaysWhy()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        const Listed unknown = listOf("sandwiches");
        QVERIFY2(unknown.called && !unknown.ok && !unknown.error.isEmpty(), "an unknown kind is refused");
        const Listed noScene = listOf("sources");
        QVERIFY2(!noScene.ok && noScene.error.contains("scene", Qt::CaseInsensitive), qPrintable(noScene.error));
        const Listed badScene = listOf("sources", "Nope"); // OBS's own words
        QVERIFY2(!badScene.ok && badScene.error.contains("Nope"), qPrintable(badScene.error));
        QVERIFY(badScene.items.isEmpty());
        // while OBS switches nothing is asked
        m_obs->sendEvent("CurrentSceneCollectionChanging", {{"sceneCollectionName", "Untitled"}});
        QTest::qWait(60);
        m_obs->requests.clear();
        const Listed busy = listOf("scenes");
        QVERIFY2(!busy.ok && busy.error.contains("switching", Qt::CaseInsensitive), qPrintable(busy.error));
        QCOMPARE(m_obs->requests.size(), 0);
    }
    void withoutOBSAListFailsAtOnceAndOnlyOnce()
    {
        setUp(newOpsProfile());
        ObsConnection c;
        c.port = m_obs->port();
        delete m_obs;
        m_obs = nullptr;
        QVERIFY(m_act->setConnection(c).isEmpty());
        QTRY_COMPARE(m_act->client()->state(), ObsClient::Waiting);
        Listed l;
        m_act->list("scenes", {}, [&l](bool ok, const QStringList &items, const QString &error) {
            l.called = true;
            l.ok = ok;
            l.items = items;
            l.error = error;
            ++l.times;
        });
        QVERIFY2(l.called, "an answer that is already known comes at once");
        QVERIFY(!l.ok && l.items.isEmpty());
        QVERIFY2(l.error.contains("OBS"), qPrintable(l.error));
        QCOMPARE(l.times, 1);
    }
    void aNameThatCouldNeverBeUsedIsLeftOutOfTheList()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            if (type == "GetProfileList") {
                QJsonArray names;
                for (const QString &n : {QStringLiteral("Good"), QString(Action::maxObsNameLength() + 1, QLatin1Char('x')), QString(QStringLiteral("bad") + QChar(1) + QStringLiteral("name")),
                                         QStringLiteral("  "), QStringLiteral("Good"), QStringLiteral("Also good")})
                    names.append(n);
                a.data = {{"currentProfileName", "x"}, {"profiles", names}};
            }
            return a;
        });
        const Listed l = listOf("profiles");
        QVERIFY(l.ok);
        QCOMPARE(l.items, (QStringList{"Good", "Also good"})); // too long, with a control character, blank, and the repeat: none of them
    }
    void aHugeListIsCutShort()
    {
        setUp(newOpsProfile(), true);
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            if (type == "GetSceneCollectionList") {
                QJsonArray many;
                for (int i = 0; i < 5000; ++i)
                    many.append(QString("Collection %1").arg(i));
                a.data = {{"currentSceneCollectionName", "x"}, {"sceneCollections", many}};
            }
            return a;
        });
        const Listed l = listOf("collections");
        QVERIFY(l.ok);
        QCOMPARE(l.items.size(), ObsActions::MaxListed);
        QCOMPARE(l.items.first(), QString("Collection 0"));
    }

    // --- the screenshot ------------------------------------------------------------------------------------------------------------
    QStringList shotsIn(const QString &dir) const { return QDir(dir).entryList({"*.png"}, QDir::Files, QDir::Name); }
    void aScreenshotOfTheProgramSceneIsSavedHereUnderOurOwnName()
    {
        m_o.screenshot = pngBytes(64, 32);
        setUp(newOpsProfile(), true);
        const QString dir = m_dir.filePath("shots");
        QStringList notes;
        m_act->setScreenshotFolder(dir);
        m_act->setNotifier([&notes](const QString &title, const QString &body) { notes << title + " | " + body; });
        QTRY_VERIFY(m_act->client()->connected());
        m_obs->requests.clear();
        const Got g = runOp(Action::ObsScreenshot);
        QVERIFY2(g.called && g.error.isEmpty(), qPrintable(g.error));
        // OBS was asked for the program scene, as a PNG, and was not asked to write a file on ITS machine
        QVERIFY(asked("GetSourceScreenshot"));
        QVERIFY(!asked("SaveSourceScreenshot"));
        for (const auto &r : std::as_const(m_obs->requests))
            if (r.first == "GetSourceScreenshot") {
                QCOMPARE(r.second.value("sourceName").toString(), QString("Game"));
                QCOMPARE(r.second.value("imageFormat").toString(), QString("png"));
            }
        const QStringList files = shotsIn(dir);
        QCOMPARE(files.size(), 1);
        QVERIFY2(files[0].startsWith("KDeck-OBS-") && files[0].endsWith(".png"), qPrintable(files[0]));
        QImage saved(dir + "/" + files[0]);
        QCOMPARE(saved.size(), QSize(64, 32));
        QCOMPARE(notes.size(), 1); // the person is told where it went
        QVERIFY2(notes[0].contains(files[0]), qPrintable(notes[0]));
        // a second one the same second does not overwrite the first
        QVERIFY(runOp(Action::ObsScreenshot).error.isEmpty());
        QVERIFY(runOp(Action::ObsScreenshot).error.isEmpty());
        QCOMPARE(shotsIn(dir).size(), 3);
    }
    void theProgramSceneIsAskedForWhenTheStateDoesNotKnowItYet()
    {
        m_o.screenshot = pngBytes(8, 8);
        setUp(newOpsProfile(), true);
        m_act->setScreenshotFolder(m_dir.filePath("shots2"));
        m_act->setNotifier([](const QString &, const QString &) {});
        QTRY_VERIFY(m_act->client()->connected());
        m_o.scene = "Talk";
        // (OBS's scene changed behind our back and the event has not come: the screenshot is of the scene that IS live)
        m_obs->requests.clear();
        QVERIFY(runOp(Action::ObsScreenshot).error.isEmpty());
        QVERIFY(asked("GetCurrentProgramScene"));
        for (const auto &r : std::as_const(m_obs->requests))
            if (r.first == "GetSourceScreenshot")
                QCOMPARE(r.second.value("sourceName").toString(), QString("Talk"));
    }
    void whatCameBackThatIsNotAPictureIsRefusedAndNothingIsSaved()
    {
        setUp(newOpsProfile(), true);
        const QString dir = m_dir.filePath("shots3");
        m_act->setScreenshotFolder(dir);
        m_act->setNotifier([](const QString &, const QString &) {});
        QTRY_VERIFY(m_act->client()->connected());
        m_o.screenshot = "this is not a PNG at all";
        const Got junk = runOp(Action::ObsScreenshot);
        QVERIFY2(junk.error.contains("picture", Qt::CaseInsensitive) || junk.error.contains("image", Qt::CaseInsensitive), qPrintable(junk.error));
        m_o.screenshot = pngBytes(16385, 1); // one side beyond what is reasonable
        const Got wide = runOp(Action::ObsScreenshot);
        QVERIFY2(!wide.error.isEmpty(), "a picture beyond the limit must be refused");
        QCOMPARE(shotsIn(dir).size(), 0);
        m_o.screenshot = pngBytes(16384, 1); // and the limit itself is fine
        QVERIFY2(runOp(Action::ObsScreenshot).error.isEmpty(), "the limit itself is allowed");
        QCOMPARE(shotsIn(dir).size(), 1);
    }
    void aBigScreenshotComesThroughWhole()
    {
        m_o.screenshot = pngBytes(2400, 1400, true); // noise: several MB, like a 4K screen
        QVERIFY2(m_o.screenshot.size() > 4 * 1024 * 1024, qPrintable(QString::number(m_o.screenshot.size())));
        setUp(newOpsProfile(), true);
        const QString dir = m_dir.filePath("shots4");
        m_act->setScreenshotFolder(dir);
        m_act->setNotifier([](const QString &, const QString &) {});
        QTRY_VERIFY(m_act->client()->connected());
        const Got g = runOp(Action::ObsScreenshot);
        for (int i = 0; i < 1500 && !g.called; ++i)
            QTest::qWait(10);
        QVERIFY2(g.called && g.error.isEmpty(), qPrintable(g.error));
        QCOMPARE(QImage(dir + "/" + shotsIn(dir).first()).size(), QSize(2400, 1400));
    }
    void aScreenshotWithoutOBSOrWithoutAFolderToWriteSaysSo()
    {
        setUp(newOpsProfile(), true);
        m_act->setNotifier([](const QString &, const QString &) {});
        QTRY_VERIFY(m_act->client()->connected());
        QFile blocker(m_dir.filePath("notadir"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        m_act->setScreenshotFolder(m_dir.filePath("notadir/inside")); // cannot be made: a file is in the way
        const Got g = runOp(Action::ObsScreenshot);
        QVERIFY2(!g.error.isEmpty(), "a screenshot that could not be saved must say so");
        m_obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_VERIFY(!m_act->client()->connected());
        m_act->setScreenshotFolder(m_dir.filePath("shots5"));
        const Got none = run(*Action::fromObs(Action::ObsScreenshot, {}));
        QVERIFY(none.called && !none.error.isEmpty());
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
