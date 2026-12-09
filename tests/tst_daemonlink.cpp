// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The control panel's side of the D-Bus conversation, against the real daemon objects with a fake device.
#include "daemonlink.h"
#include "deckactions.h"
#include "deckdbus.h"
#include "deckworld.h"
#include "fakeobs.h"
#include "obsactions.h"

#include <QDBusConnection>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
constexpr auto Service = "org.kde.kdeck";

struct BrokenSender : InputSender {
    bool available() override { return false; }
    QString error() const override { return QStringLiteral("Cannot open /dev/uinput: test"); }
    void press(int) override {}
    void release(int) override {}
};

DeckProfile twoPages()
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b")}) {
        DeckPage page;
        page.id = id;
        DeckKeySpec k;
        k.index = 0;
        k.text = id.toUpper();
        page.keys = {k};
        p.pages.append(page);
    }
    p.start = "a";
    return p;
}
} // namespace

class TstDaemonLink : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    World m_world;
    DeckService *m_svc = nullptr;
    DeckDBus *m_bus = nullptr;
    QDBusConnection m_client{QStringLiteral("unconnected")};
    DaemonLink *m_link = nullptr;

    void startDaemon(const DeckProfile *saved = nullptr)
    {
        const QString path = m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction()));
        if (saved)
            QVERIFY(DeckStore::saveProfile(path, *saved));
        m_svc = new DeckService(m_world.hooks(), path);
        m_svc->setReloadDelay(20);
        m_bus = new DeckDBus(m_svc);
        QVERIFY(m_bus->registerOn(QDBusConnection::sessionBus(), Service));
        m_svc->start();
    }

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
        QVERIFY2(QDBusConnection::sessionBus().isConnected(), "run under dbus-run-session");
        m_client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("link"));
        QVERIFY(m_client.isConnected());
    }
    void init()
    {
        m_world = World();
        m_svc = nullptr;
        m_bus = nullptr;
        m_link = new DaemonLink(m_client);
    }
    void cleanup()
    {
        delete m_link;
        m_link = nullptr;
        if (m_bus) {
            QDBusConnection::sessionBus().unregisterService(Service);
            delete m_bus;
        }
        delete m_svc;
        m_svc = nullptr;
        m_bus = nullptr;
    }

    void withoutADaemonNothingIsRunning()
    {
        m_link->start();
        QVERIFY(!m_link->running());
        QVERIFY(!m_link->connected());
        QVERIFY(!m_link->loaded());
        QVERIFY(m_link->profile() == DeckStore::defaultProfile());
    }
    void applyingWithoutADaemonFailsAtOnceWithAnExplanation()
    {
        m_link->start();
        QSignalSpy done(m_link, &DaemonLink::applyFinished);
        m_link->apply(QString::fromUtf8(DeckStore::serializeProfile(twoPages())));
        QCOMPARE(done.count(), 1);
        QCOMPARE(done[0][0].toBool(), false);
        QVERIFY(done[0][1].toString().contains("not running"));
    }
    void itLoadsWhatTheDaemonHas()
    {
        const DeckProfile p = twoPages();
        startDaemon(&p);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QVERIFY(m_link->running());
        QVERIFY(m_link->profile() == p);
        QCOMPARE(m_link->currentPage(), QString("a"));
        QVERIFY(!m_link->connected());
    }
    void aDaemonThatIsAlreadyRunningIsFoundWhenTheLinkStarts()
    {
        const DeckProfile p = twoPages();
        startDaemon(&p);
        delete m_link;
        m_link = new DaemonLink(m_client); // created after the daemon: no owner-change event to help
        QSignalSpy run(m_link, &DaemonLink::runningChanged);
        m_link->start();
        QVERIFY(m_link->running());
        QCOMPARE(run.count(), 1);
        QTRY_VERIFY(m_link->loaded());
        QVERIFY(m_link->profile() == p);
    }
    void whyKeyActionsCannotRunArrives()
    {
        BrokenSender broken;
        startDaemon();
        DeckActions actions(m_svc, &broken);
        m_bus->setActions(&actions);
        Action a;
        a.type = Action::Keys;
        a.keys = {30};
        DeckSettings s;
        s.page = {{0, {}, {}, a}};
        QVERIFY(m_svc->updateSettings(s));
        m_world.paths = {"/dev/hidraw15"};
        m_svc->manager()->scanNow();
        m_link->start();
        QTRY_VERIFY(m_link->connected());
        QSignalSpy err(m_link, &DaemonLink::actionsErrorChanged);
        m_world.last()->inject(keyReport(0, true));
        QTRY_VERIFY(!m_link->actionsError().isEmpty());
        QCOMPARE(m_link->actionsError(), QString("Cannot open /dev/uinput: test"));
        QCOMPARE(err.count(), 1);
        m_bus->setActions(nullptr);
    }
    void aDaemonThatStartsLaterIsPickedUp()
    {
        m_link->start();
        QVERIFY(!m_link->running());
        QSignalSpy run(m_link, &DaemonLink::runningChanged);
        const DeckProfile p = twoPages();
        startDaemon(&p);
        QTRY_VERIFY(m_link->running());
        QTRY_VERIFY(m_link->loaded());
        QVERIFY(m_link->profile() == p);
        QCOMPARE(run.count(), 1);
    }
    void aDaemonThatGoesAwayIsNoticedAndItsStateForgotten()
    {
        m_world.paths = {"/dev/hidraw15"};
        startDaemon();
        m_link->start();
        QTRY_VERIFY(m_link->connected());
        QSignalSpy run(m_link, &DaemonLink::runningChanged);
        QDBusConnection::sessionBus().unregisterService(Service);
        QTRY_VERIFY(!m_link->running());
        QVERIFY(!m_link->connected());
        QVERIFY(m_link->devicePath().isEmpty());
        QVERIFY(m_link->loaded()); // what we last knew of the profile is still there to look at
        QCOMPARE(run.count(), 1);
    }
    void aDaemonThatComesBackIsReloaded()
    {
        const DeckProfile p = twoPages();
        startDaemon(&p);
        m_link->start();
        QTRY_VERIFY(m_link->running());
        QDBusConnection::sessionBus().unregisterService(Service);
        QTRY_VERIFY(!m_link->running());
        QVERIFY(QDBusConnection::sessionBus().registerService(Service));
        QTRY_VERIFY(m_link->running());
        QTRY_COMPARE(m_link->currentPage(), QString("a"));
    }
    void startingTwiceIsHarmless()
    {
        const DeckProfile p = twoPages();
        startDaemon(&p);
        m_link->start();
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy got(m_link, &DaemonLink::profileReceived);
        QVERIFY(m_svc->setBrightness(33));
        QTRY_VERIFY(got.count() >= 1);
        QTest::qWait(100);
        QCOMPARE(got.count(), 1); // one subscription, one announcement
    }
    void theDevicesStateFollows()
    {
        startDaemon();
        m_link->start();
        QTRY_VERIFY(m_link->running());
        QSignalSpy con(m_link, &DaemonLink::connectedChanged);
        m_world.paths = {"/dev/hidraw15"};
        m_svc->manager()->scanNow();
        QTRY_VERIFY(m_link->connected());
        QCOMPARE(m_link->devicePath(), QString("/dev/hidraw15"));
        QVERIFY(con.count() >= 1);
    }
    void profileChangesFromTheDaemonArrive()
    {
        startDaemon();
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy got(m_link, &DaemonLink::profileReceived);
        QVERIFY(m_svc->updateProfile(twoPages()));
        QTRY_VERIFY(got.count() >= 1);
        QVERIFY(m_link->profile() == twoPages());
    }
    void thePageChangesFromTheDaemonArrive()
    {
        const DeckProfile p = twoPages();
        startDaemon(&p);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy page(m_link, &DaemonLink::currentPageChanged);
        NavAction n;
        n.op = NavAction::Next;
        QVERIFY(m_svc->navigate(n));
        QTRY_COMPARE(m_link->currentPage(), QString("b"));
        QCOMPARE(page.count(), 1);
    }
    void errorsFromTheDaemonArrive()
    {
        startDaemon();
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QVERIFY(m_link->lastError().isEmpty());
        QSignalSpy err(m_link, &DaemonLink::lastErrorChanged);
        QFile f(m_svc->path());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{broken");
        f.close();
        QTRY_VERIFY(!m_link->lastError().isEmpty());
        QVERIFY(err.count() >= 1);
    }

    // --- sending ---------------------------------------------------------------------------
    void applyingSendsTheProfileToTheDaemon()
    {
        startDaemon();
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy done(m_link, &DaemonLink::applyFinished);
        m_link->apply(QString::fromUtf8(DeckStore::serializeProfile(twoPages())));
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(done[0][0].toBool(), true);
        QVERIFY(done[0][1].toString().isEmpty());
        QVERIFY(m_svc->profile() == twoPages());
        QVERIFY(DeckStore::loadProfile(m_svc->path()).profile == twoPages()); // and it is on disk
        QTRY_VERIFY(m_link->profile() == twoPages());
    }
    void theDaemonsReasonForRefusingIsPassedOn()
    {
        startDaemon();
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy done(m_link, &DaemonLink::applyFinished);
        m_link->apply(R"({"version":2,"pages":[{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"goto","page":"zz"}}]}]})");
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(done[0][0].toBool(), false);
        QVERIFY(done[0][1].toString().contains("zz"));
        QVERIFY(m_svc->profile() == DeckStore::defaultProfile());
        m_link->apply("{nope");
        QTRY_COMPARE(done.count(), 2);
        QCOMPARE(done[1][0].toBool(), false);
        QVERIFY(!done[1][1].toString().isEmpty());
    }
    // --- OBS ------------------------------------------------------------------------------------------------------------
    void withoutAnObsPartTheLinkHasTheDefaultsAndSetsNothing()
    {
        QCOMPARE(m_link->obsStatus(), QString("stopped"));
        QCOMPARE(m_link->obsHost(), QString("127.0.0.1"));
        QCOMPARE(m_link->obsPort(), 4455);
        QVERIFY(!m_link->obsHasPassword());
        QVERIFY(m_link->obsError().isEmpty());
        QSignalSpy done(m_link, &DaemonLink::obsConnectionSet);
        m_link->setObsConnection("h", 4455, QString(), false); // no daemon at all
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(done[0][0].toBool(), false);
        QVERIFY(!done[0][1].toString().isEmpty());
    }
    void theObsStatusAndTheConnectionArriveAndFollow()
    {
        startDaemon();
        FakeObs fake;
        ObsActions obs(m_svc, m_dir.filePath("link-obs.json"), nowhere());
        obs.client()->setTimings(20, 80, 400, 400);
        m_bus->setObs(&obs);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QCOMPARE(m_link->obsStatus(), QString("stopped"));
        QSignalSpy changed(m_link, &DaemonLink::obsChanged);
        QSignalSpy done(m_link, &DaemonLink::obsConnectionSet);
        m_link->setObsConnection("127.0.0.1", int(fake.port()), "secret", false);
        QTRY_COMPARE(done.count(), 1);
        QVERIFY2(done[0][0].toBool(), qPrintable(done[0][1].toString()));
        QTRY_COMPARE(m_link->obsStatus(), QString("connected"));
        QCOMPARE(m_link->obsPort(), int(fake.port()));
        QVERIFY(m_link->obsHasPassword());
        QVERIFY(changed.count() >= 1);
        // and it follows OBS going away (it comes back within a few ms here, so every status announced is written down)
        QStringList seen;
        connect(m_link, &DaemonLink::obsChanged, this, [&] { seen << m_link->obsStatus(); });
        fake.closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_VERIFY(seen.contains("waiting") || seen.contains("connecting"));
        QTRY_COMPARE(m_link->obsStatus(), QString("connected")); // and OBS being found again
        m_bus->setObs(nullptr);
    }
    // The key editor's choosers ask the daemon, which asks OBS; the answer comes as a signal that says what it answers.
    void whatOBSHasComesBackAsASignalThatSaysWhatWasAsked()
    {
        startDaemon();
        FakeObs fake;
        fake.setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            if (type == "GetSceneList")
                a.data = {{"scenes", QJsonArray{QJsonObject{{"sceneName", "Talk"}, {"sceneIndex", 1}}, QJsonObject{{"sceneName", "Game"}, {"sceneIndex", 0}}}}};
            if (type == "GetSceneItemList")
                a.data = {{"sceneItems", QJsonArray{QJsonObject{{"sourceName", "Webcam"}, {"sceneItemId", 1}}}}};
            return a;
        });
        ObsActions obs(m_svc, m_dir.filePath("link-obs4.json"), nowhere());
        obs.client()->setTimings(20, 80, 400, 400);
        m_bus->setObs(&obs);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy set(m_link, &DaemonLink::obsConnectionSet);
        m_link->setObsConnection("127.0.0.1", int(fake.port()), QString(), false);
        QTRY_COMPARE(set.count(), 1);
        QTRY_COMPARE(m_link->obsStatus(), QString("connected"));
        QSignalSpy ready(m_link, &DaemonLink::obsListReady);
        m_link->obsList("scenes", QString());
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready[0][0].toString(), QString("scenes"));
        QCOMPARE(ready[0][1].toString(), QString());
        QCOMPARE(ready[0][2].toBool(), true);
        QCOMPARE(ready[0][3].toStringList(), (QStringList{"Game", "Talk"}));
        QCOMPARE(ready[0][4].toString(), QString());
        m_link->obsList("sources", "Game"); // the scene it was asked of comes back too: a choice made meanwhile can tell it is stale
        QTRY_COMPARE(ready.count(), 2);
        QCOMPARE(ready[1][0].toString(), QString("sources"));
        QCOMPARE(ready[1][1].toString(), QString("Game"));
        QCOMPARE(ready[1][3].toStringList(), (QStringList{"Webcam"}));
        m_link->obsList("sandwiches", QString()); // refused by the daemon: the reason comes back
        QTRY_COMPARE(ready.count(), 3);
        QCOMPARE(ready[2][2].toBool(), false);
        QVERIFY(ready[2][3].toStringList().isEmpty());
        QVERIFY2(ready[2][4].toString().contains("sandwiches"), qPrintable(ready[2][4].toString()));
        m_bus->setObs(nullptr);
    }
    void aListIsRefusedAtOnceWhenThereIsNoDaemonAndSaysWhy()
    {
        m_link->start();
        QVERIFY(!m_link->running());
        QSignalSpy ready(m_link, &DaemonLink::obsListReady);
        m_link->obsList("scenes", QString());
        QCOMPARE(ready.count(), 1); // not later: nothing is waited for
        QCOMPARE(ready[0][2].toBool(), false);
        QVERIFY(!ready[0][4].toString().isEmpty());
    }
    void keepingThePasswordAndTheReasonOfAWrongOneGoThroughTheLink()
    {
        startDaemon();
        FakeObs fake;
        fake.requirePassword("salt", "challenge", ObsClient::authenticationString("secret", "salt", "challenge"));
        ObsActions obs(m_svc, m_dir.filePath("link-obs3.json"), nowhere());
        obs.client()->setTimings(20, 80, 400, 400);
        m_bus->setObs(&obs);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy done(m_link, &DaemonLink::obsConnectionSet);
        m_link->setObsConnection("127.0.0.1", int(fake.port()), "wrong", false);
        QTRY_COMPARE(m_link->obsStatus(), QString("authfailed"));
        QVERIFY2(m_link->obsError().contains("password", Qt::CaseInsensitive), qPrintable(m_link->obsError())); // why, for the panel to show
        m_link->setObsConnection("127.0.0.1", int(fake.port()), "secret", false);
        QTRY_COMPARE(m_link->obsStatus(), QString("connected"));
        QVERIFY(m_link->obsError().isEmpty());
        // only the address changes: the panel does not know the password and asks to keep it, and it still gets in
        m_link->setObsConnection("localhost", int(fake.port()), QString(), true);
        QTRY_COMPARE(m_link->obsHost(), QString("localhost"));
        QTRY_COMPARE(m_link->obsStatus(), QString("connected"));
        QVERIFY(m_link->obsHasPassword());
        m_bus->setObs(nullptr);
    }
    void whenTheDaemonGoesAwayTheObsStateIsForgotten()
    {
        startDaemon();
        FakeObs fake;
        ObsActions obs(m_svc, m_dir.filePath("link-obs4.json"), nowhere());
        m_bus->setObs(&obs);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        m_link->setObsConnection("127.0.0.1", int(fake.port()), "x", false);
        QTRY_COMPARE(m_link->obsStatus(), QString("connected"));
        QVERIFY(m_link->obsHasPassword());
        m_bus->setObs(nullptr);
        QDBusConnection::sessionBus().unregisterService(Service); // the daemon leaves the bus
        QTRY_COMPARE(m_link->obsStatus(), QString("stopped"));
        QVERIFY(!m_link->obsHasPassword());
        QCOMPARE(m_link->obsPort(), 4455);
    }
    void theDaemonsReasonForRefusingAConnectionIsPassedOn()
    {
        startDaemon();
        ObsActions obs(m_svc, m_dir.filePath("link-obs2.json"), nowhere());
        m_bus->setObs(&obs);
        m_link->start();
        QTRY_VERIFY(m_link->loaded());
        QSignalSpy done(m_link, &DaemonLink::obsConnectionSet);
        m_link->setObsConnection("bad host", 4455, QString(), false);
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(done[0][0].toBool(), false);
        QVERIFY2(done[0][1].toString().contains("host", Qt::CaseInsensitive), qPrintable(done[0][1].toString()));
        QCOMPARE(m_link->obsHost(), QString("127.0.0.1")); // nothing changed
        m_bus->setObs(nullptr);
    }
    void goToPageAndApplyNowReachTheDaemon()
    {
        m_world.paths = {"/dev/hidraw15"};
        const DeckProfile p = twoPages();
        startDaemon(&p);
        m_link->start();
        QTRY_VERIFY(m_link->connected());
        m_link->goToPage("b");
        QTRY_COMPARE(m_svc->currentPage(), QString("b"));
        const int before = int(m_world.last()->written.size());
        m_link->applyNow();
        QTRY_VERIFY(m_world.last()->written.size() > before);
    }
};

QTEST_GUILESS_MAIN(TstDaemonLink)
#include "tst_daemonlink.moc"
