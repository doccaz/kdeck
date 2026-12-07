// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckmanager.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

Q_DECLARE_METATYPE(DeckManager::State)

#include "deckworld.h"

namespace {

DeckSettings withPage()
{
    DeckSettings s;
    s.brightness = 70;
    s.page = {{0, "Mute", {}}, {1, "Cam", {}}};
    return s;
}

} // namespace

class TstDeckManager : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
    }

    // --- discovery and connect ----------------------------------------------------
    void staysIdleWithoutADevice()
    {
        World w;
        DeckManager m(w.hooks());
        m.start();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        QCOMPARE(w.scans, 1);
        QCOMPARE(w.opens, 0);
        QVERIFY(m.devicePath().isEmpty());
    }
    void aDeviceThatAppearsIsConnectedAndConfigured()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        QSignalSpy st(&m, &DeckManager::stateChanged);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(m.state(), DeckManager::Connected);
        QCOMPARE(m.devicePath(), QString("/dev/hidraw15"));
        QCOMPARE(st.count(), 1);
        QCOMPARE(st[0][0].value<DeckManager::State>(), DeckManager::Connected);
        // label style, keep-alive, brightness, page
        QCOMPARE(commands(w.last()->written), (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness, D200::SetButtons}));
        QCOMPARE(w.last()->written[2].mid(8, 2), QByteArray("70"));
    }
    void stateChangedIsEmittedOnlyAfterTheDeviceIsConfigured()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        int writtenAtSignal = -1;
        connect(&m, &DeckManager::stateChanged, this, [&] { writtenAtSignal = int(w.last()->written.size()); });
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(writtenAtSignal, 4);
    }
    void anEmptyPageSkipsTheUpload()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(commands(w.last()->written), (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness}));
    }
    void theSavedLabelStyleIsUsedForTheSession()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s;
        s.labelStyle.fontName = "Roboto";
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QVERIFY(w.last()->written[0].mid(8, 150).contains("\"FontName\":\"Roboto\""));
    }
    void theFirstOfSeveralDevicesIsUsed()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15", "/dev/hidraw20"};
        m.start();
        QCOMPARE(m.devicePath(), QString("/dev/hidraw15"));
    }
    void scanningWhileConnectedDoesNothing()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        m.scanNow();
        m.scanNow();
        QCOMPARE(w.opens, 1);
        QCOMPARE(w.scans, 1);
    }
    void aLateDeviceIsFoundByTheTimer()
    {
        World w;
        DeckManager m(w.hooks());
        m.setScanInterval(10);
        m.start();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        w.paths = {"/dev/hidraw15"};
        QTRY_COMPARE(m.state(), DeckManager::Connected);
    }
    void startingTwiceIsHarmless()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        m.start();
        QCOMPARE(w.opens, 1);
    }

    // --- open failures ---------------------------------------------------------------
    void aFailedOpenIsReportedOncePerAppearance()
    {
        World w;
        w.failOpen = true;
        DeckManager m(w.hooks());
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        w.paths = {"/dev/hidraw15"};
        m.start();
        m.scanNow();
        m.scanNow();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        QCOMPARE(w.opens, 3); // keeps retrying
        QCOMPARE(err.count(), 1);
        QVERIFY(err[0][0].toString().contains("/dev/hidraw15"));
        w.paths = {}; // unplugged ...
        m.scanNow();
        w.paths = {"/dev/hidraw15"}; // ... and plugged again
        m.scanNow();
        QCOMPARE(err.count(), 2);
        w.failOpen = false;
        m.scanNow();
        QCOMPARE(m.state(), DeckManager::Connected);
    }
    void aTransportThatIsNotOpenCountsAsAFailure()
    {
        FakeD200 *dead = nullptr;
        DeckManager m({[] { return QStringList{"/dev/x"}; }, [&dead](const QString &) -> D200Transport * {
                           dead = new FakeD200;
                           dead->unplug();
                           return dead;
                       }});
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        m.start();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        QCOMPARE(err.count(), 1);
    }

    // --- unplug and replug -----------------------------------------------------------
    void unplugGoesBackToNoDevice()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        QSignalSpy st(&m, &DeckManager::stateChanged);
        w.paths = {};
        w.last()->unplug();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        QCOMPARE(st.count(), 1);
        QCOMPARE(st[0][0].value<DeckManager::State>(), DeckManager::NoDevice);
        QVERIFY(m.devicePath().isEmpty());
    }
    void replugReconfiguresTheDevice()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        QPointer<FakeD200> first = w.last();
        first->unplug();
        w.paths = {};
        m.scanNow();
        w.paths = {"/dev/hidraw15"};
        m.scanNow();
        QCOMPARE(m.state(), DeckManager::Connected);
        QCOMPARE(w.made.size(), 2);
        QVERIFY(w.last() != first.data());
        QCOMPARE(commands(w.last()->written), (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness, D200::SetButtons}));
    }
    void aReplugWithTheSamePathBeforeAnyScanStillWorks()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        w.last()->unplug();
        m.scanNow(); // the path is already back
        QCOMPARE(m.state(), DeckManager::Connected);
        QCOMPARE(w.opens, 2);
    }
    void theDroppedTransportReceivesNothingMore()
    {
        World w;
        DeckManager m(w.hooks());
        m.client()->setKeepAliveInterval(10);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QPointer<FakeD200> first = w.last();
        first->unplug();
        const int n = int(first->written.size());
        QTest::qWait(60);
        // the object may be gone (deleteLater) or still alive; either way nothing was added
        if (first)
            QCOMPARE(int(first->written.size()), n);
    }

    // --- settings -----------------------------------------------------------------------
    void settingsChangedWhileConnectedSendOnlyWhatChanged()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();

        DeckSettings s = withPage();
        m.setSettings(s); // identical
        QVERIFY(f->written.isEmpty());

        s.brightness = 30;
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetBrightness}));
        f->written.clear();

        s.labelStyle.size = 14;
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetLabelStyle}));
        f->written.clear();

        s.page.append({2, "Mic", {}});
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
        QCOMPARE(m.settings().page.size(), 3);
    }
    void changingOnlyAnActionDoesNotRedrawThePage()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        Action a;
        a.type = Action::Keys;
        a.keys = {30};
        s.page[0].action = a;
        m.setSettings(s);
        QVERIFY(f->written.isEmpty()); // an action is not drawn on the device
        s.page.append({13, {}, {}, a}); // the large cell: an action only
        m.setSettings(s);
        QVERIFY(f->written.isEmpty());
        s.page[1].text = "Camera";
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
    }
    // The device merges uploads, so emptying the page has to send blanks or the old pictures stay.
    void clearingAllVisibleContentUploadsBlanks()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings s = withPage();
        s.page.clear(); // nothing left to draw
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
        f->written.clear();
        m.setSettings(s); // and then it stays quiet
        QVERIFY(f->written.isEmpty());
    }
    void aPageThatNeverShowedAnythingIsNeverUploadedEvenWhenApplied()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        m.applyNow();
        QVERIFY(!commands(f->written).contains(D200::SetButtons)); // the factory theme is left alone
    }
    void aPageOfOnlyActionKeysIsNotUploaded()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s;
        Action a;
        a.type = Action::Keys;
        a.keys = {30};
        s.page = {{2, {}, {}, a}, {13, {}, {}, a}};
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(commands(w.last()->written), (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness}));
    }
    void settingsGivenBeforeConnectingAreJustStored()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        QCOMPARE(m.settings().brightness, 70);
        QCOMPARE(w.opens, 0);
    }
    void applyNowResendsEverything()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        m.applyNow();
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetBrightness, D200::SetButtons}));
    }
    void applyNowWithoutADeviceDoesNothing()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        m.applyNow();
        QCOMPARE(w.opens, 0);
    }
    void aBadIconIsReportedButTheDeviceStaysUsable()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s;
        s.brightness = 55;
        s.page = {{0, "x", "/nonexistent/icon.png"}};
        m.setSettings(s);
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(m.state(), DeckManager::Connected);
        QCOMPARE(err.count(), 1);
        QVERIFY(err[0][0].toString().contains("/nonexistent/icon.png"));
        QVERIFY(commands(w.last()->written).contains(D200::SetBrightness));
        QVERIFY(!commands(w.last()->written).contains(D200::SetButtons));
    }

    // --- forwarding -----------------------------------------------------------------------
    void keyEventsAndDeviceInfoAreForwarded()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        QSignalSpy keys(&m, &DeckManager::buttonEvent);
        QSignalSpy info(&m, &DeckManager::deviceInfoReceived);
        w.last()->inject(keyReport(4, true));
        QCOMPARE(keys.count(), 1);
        QCOMPARE(keys[0][0].value<D200::ButtonEvent>().index, 4);
        w.last()->inject(QByteArray(QByteArray::fromHex("7c7c0303f6030000") + "{}").leftJustified(1024, '\0', true));
        QCOMPARE(info.count(), 1);
    }

    void theManagerOwnsItsTransport()
    {
        World w;
        {
            DeckManager m(w.hooks());
            w.paths = {"/dev/hidraw15"};
            m.start();
            QVERIFY(w.last());
        }
        QVERIFY(w.last() == nullptr); // destroyed with the manager
    }

    // --- stop ----------------------------------------------------------------------------------
    void stopDisconnectsAndStopsScanning()
    {
        World w;
        DeckManager m(w.hooks());
        m.setScanInterval(10);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QSignalSpy st(&m, &DeckManager::stateChanged);
        m.stop();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        QCOMPARE(st.count(), 1);
        QVERIFY(!m.client()->isStarted());
        const int scans = w.scans;
        QTest::qWait(60);
        QCOMPARE(w.scans, scans);
        QCOMPARE(w.opens, 1);
    }
    void startAfterStopWorksAgain()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        m.stop();
        m.start();
        QCOMPARE(m.state(), DeckManager::Connected);
        QCOMPARE(w.opens, 2);
    }
    void stopWhileIdleIsQuiet()
    {
        World w;
        DeckManager m(w.hooks());
        QSignalSpy st(&m, &DeckManager::stateChanged);
        m.stop();
        QCOMPARE(st.count(), 0);
    }
};

QTEST_MAIN(TstDeckManager)
#include "tst_deckmanager.moc"
