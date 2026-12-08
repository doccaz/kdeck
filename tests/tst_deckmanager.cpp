// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckmanager.h"

#include <QFile>
#include <QRegularExpression>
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

// The picture file names in the last upload with this command, and the one a key has in a settings object.
QStringList uploadedIcons(const QList<QByteArray> &reports, quint16 command)
{
    QStringList out;
    for (const QString &e : lastUploadEntries(reports, command))
        if (e.startsWith("icons/"))
            out << e.mid(6);
    out.sort();
    return out;
}
QString iconOf(const DeckSettings &s, int index)
{
    for (const auto &k : DeckStore::toPageKeys(s).keys)
        if (k.index == index)
            return k.iconName;
    return {};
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
        // Count messages, not reports: the page upload spans several 1024-byte reports once key labels are painted into pictures.
        QList<quint16> sentAtSignal;
        bool signalled = false;
        connect(&m, &DeckManager::stateChanged, this, [&] { sentAtSignal = commands(w.last()->written); signalled = true; });
        w.paths = {"/dev/hidraw15"};
        m.start();
        QVERIFY(signalled);
        // everything was sent before the signal, the page last
        QCOMPARE(sentAtSignal, (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness, D200::SetButtons}));
    }
    // --- the large cell ----------------------------------------------------------------------------
    void theLargeCellShowsTheTimeByDefault()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        const QStringList sw = smallWindows(w.last()->written);
        QVERIFY(!sw.isEmpty());
        for (const QString &s : sw)
            QVERIFY2(s.startsWith("1|"), qPrintable(s)); // mode 1: the clock, over the black picture
    }
    void theChosenModeIsSentWhenTheSessionStarts()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s;
        s.largeCell = D200::SmallWindow::Background;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        const QStringList sw = smallWindows(w.last()->written);
        QVERIFY(!sw.isEmpty());
        QVERIFY2(QRegularExpression("^2\\|0\\|0\\|\\d\\d:\\d\\d:\\d\\d\\|0$").match(sw.first()).hasMatch(), qPrintable(sw.first()));
    }
    void statsModeSendsTheLoadFromTheSampler()
    {
        World w;
        auto hooks = w.hooks();
        hooks.stats = [] { return StatsSample{42, 63, 17}; };
        DeckManager m(hooks);
        DeckSettings s;
        s.largeCell = D200::SmallWindow::Stats;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        const QStringList sw = smallWindows(w.last()->written);
        QVERIFY(!sw.isEmpty());
        QVERIFY2(QRegularExpression("^0\\|42\\|63\\|\\d\\d:\\d\\d:\\d\\d\\|17$").match(sw.last()).hasMatch(), qPrintable(sw.last()));
    }
    void changingTheModeWhileConnectedSendsOnlyThat()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings s = withPage();
        s.largeCell = D200::SmallWindow::Background;
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SmallWindowData})); // no page upload, no brightness
        QVERIFY(smallWindows(f->written).first().startsWith("2|"));
        f->written.clear();
        s.brightness = 20;
        m.setSettings(s);
        QVERIFY(smallWindows(f->written).isEmpty()); // an unrelated change leaves the cell alone
    }
    void statsAreRefreshedWhileTheModeIsStatsAndOnlyThen()
    {
        World w;
        auto hooks = w.hooks();
        int calls = 0;
        hooks.stats = [&calls] { ++calls; return StatsSample{calls, calls * 2, 0}; };
        DeckManager m(hooks);
        m.setStatsInterval(20);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QTest::qWait(150);
        QCOMPARE(calls, 0); // background: nothing is sampled
        DeckSettings s;
        s.largeCell = D200::SmallWindow::Stats;
        m.setSettings(s);
        auto *f = w.last();
        QTRY_VERIFY(calls >= 3);
        const QStringList sw = smallWindows(f->written);
        QVERIFY(sw.size() >= 3);
        QVERIFY(sw.at(sw.size() - 1) != sw.at(sw.size() - 2)); // the numbers move
        s.largeCell = D200::SmallWindow::Clock;
        m.setSettings(s);
        const int calmed = calls;
        f->written.clear();
        QTest::qWait(150);
        QCOMPARE(calls, calmed); // the timer is off again
        QVERIFY(smallWindows(f->written).isEmpty());
    }
    void theStatsRefreshIntervalDefaultsToTwoSecondsAndIgnoresNonsense()
    {
        World w;
        DeckManager m(w.hooks());
        QCOMPARE(m.statsInterval(), 2000);
        m.setStatsInterval(500);
        QCOMPARE(m.statsInterval(), 500);
        m.setStatsInterval(0);
        m.setStatsInterval(-5);
        QCOMPARE(m.statsInterval(), 500);
    }
    void theRealHooksIncludeTheSystemSampler()
    {
        const auto hooks = DeckManager::systemHooks();
        QVERIFY(hooks.scan);
        QVERIFY(hooks.open);
        QVERIFY(hooks.stats);
        const StatsSample s = hooks.stats();
        for (int v : {s.cpu, s.mem, s.gpu}) {
            QVERIFY(v >= 0);
            QVERIFY(v <= 100);
        }
        QVERIFY(hooks.stats().mem > 0); // a running machine always uses some memory
    }
    void noStatsAreSampledWithoutADevice()
    {
        World w;
        auto hooks = w.hooks();
        int calls = 0;
        hooks.stats = [&calls] { ++calls; return StatsSample{}; };
        DeckManager m(hooks);
        m.setStatsInterval(20);
        DeckSettings s;
        s.largeCell = D200::SmallWindow::Stats;
        m.setSettings(s);
        m.start();
        QTest::qWait(150);
        QCOMPARE(calls, 0);
    }
    void statsStopWhenTheDeviceGoesAndResumeWhenItReturns()
    {
        World w;
        auto hooks = w.hooks();
        int calls = 0;
        hooks.stats = [&calls] { ++calls; return StatsSample{1, 2, 3}; };
        DeckManager m(hooks);
        m.setStatsInterval(20);
        DeckSettings s;
        s.largeCell = D200::SmallWindow::Stats;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QTRY_VERIFY(calls >= 2);
        w.last()->unplug();
        w.paths = {};
        m.scanNow();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        const int atUnplug = calls;
        QTest::qWait(150);
        QCOMPARE(calls, atUnplug); // nothing to draw on: no sampling
        w.paths = {"/dev/hidraw15"};
        m.scanNow();
        QCOMPARE(m.state(), DeckManager::Connected);
        QTRY_VERIFY(calls > atUnplug + 1);
        QVERIFY(smallWindows(w.last()->written).first().startsWith("0|"));
    }
    void stoppingTheManagerStopsTheSampling()
    {
        World w;
        auto hooks = w.hooks();
        int calls = 0;
        hooks.stats = [&calls] { ++calls; return StatsSample{}; };
        DeckManager m(hooks);
        m.setStatsInterval(20);
        DeckSettings s;
        s.largeCell = D200::SmallWindow::Stats;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QTRY_VERIFY(calls >= 2);
        m.stop();
        const int c = calls;
        QTest::qWait(150);
        QCOMPARE(calls, c);
    }
    void anEmptyPageStillSendsTheLargeCellsBlackPictureAndNothingElse()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(commands(w.last()->written), (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness, D200::SetButtons}));
        const QStringList entries = lastUploadEntries(w.last()->written);
        QCOMPARE(entries.size(), 2); // the picture and the manifest: no key was touched, the factory theme stays
        QVERIFY(entries.contains("manifest.json"));
        const QString bigName = DeckStore::toPageKeys(DeckSettings{}).keys.last().iconName; // the large cell's picture, not a small blank
        QVERIFY2(entries.contains("icons/" + bigName), qPrintable(entries.join(",")));
        QVERIFY(std::any_of(entries.cbegin(), entries.cend(), [](const QString &e) { return e.startsWith("icons/") && e.endsWith(".png"); }));
    }
    void aPageWithKeysSendsThemAndTheLargeCellPictureInOneUpload()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(commands(w.last()->written).count(D200::SetButtons), 1);
        const QStringList entries = lastUploadEntries(w.last()->written);
        QVERIFY(entries.size() >= 3); // manifest, then pictures
        int icons = 0;
        for (const QString &e : entries)
            icons += e.startsWith("icons/");
        // With a graphical application (this test has one) each labelled key's text is painted into its own picture, so the two
        // labelled keys ("Mute", "Cam"), the blank shared by the other eleven keys and the large cell's picture make four.
        QCOMPARE(icons, 4);
        const QString bigName = DeckStore::toPageKeys(withPage()).keys.last().iconName;
        QVERIFY2(entries.contains("icons/" + bigName), qPrintable(entries.join(",")));
    }
    // --- uploading only what changed ---------------------------------------------------------------
    void theFirstUploadOfASessionIsFullAndLaterOnesAreDifferences()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        QCOMPARE(commands(f->written).count(D200::SetButtons), 1);
        QCOMPARE(commands(f->written).count(D200::PartialUpdateButtons), 0);
        f->written.clear();
        s.page[1].text = "Webcam";
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::PartialUpdateButtons}));
        QCOMPARE(uploadedIcons(f->written, D200::PartialUpdateButtons), (QStringList{iconOf(s, 1)}));
    }
    void aChangeThatLeavesTheDeckAsItWasSendsNothing()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        s.page[1].text = "Webcam";
        m.setSettings(s);
        f->written.clear();
        s.page[1].text = "Cam"; // back to the first picture, which is no longer what the deck shows
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::PartialUpdateButtons}));
        f->written.clear();
        s.page[1].text = "Cam";
        s.page[0].action = Action{}; // still no visible change
        m.setSettings(s);
        QVERIFY(f->written.isEmpty());
    }
    void aChangedLabelStyleUploadsEveryKeyAgain()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        s.labelStyle.size = 14;
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetLabelStyle, D200::SetButtons}));
    }
    void applyNowIsAFullUploadAgain()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        m.applyNow();
        QVERIFY(commands(f->written).contains(D200::SetButtons));
        QVERIFY(!commands(f->written).contains(D200::PartialUpdateButtons));
    }
    void aReplugStartsWithAFullUploadAgain()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        s.page[1].text = "Webcam";
        m.setSettings(s); // the manager now has a baseline
        w.paths = {};
        w.last()->unplug();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        w.paths = {"/dev/hidraw15"};
        m.scanNow();
        QCOMPARE(m.state(), DeckManager::Connected);
        QCOMPARE(commands(w.last()->written).count(D200::SetButtons), 1);
        QCOMPARE(commands(w.last()->written).count(D200::PartialUpdateButtons), 0);
        // and the full upload carries the picture that was only a difference before
        QVERIFY(uploadedIcons(w.last()->written, D200::SetButtons).contains(iconOf(s, 1)));
    }
    void afterAFailedUploadTheNextOneIsFull()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        f->setFailWrites(true);
        s.page[1].text = "Webcam";
        m.setSettings(s);
        QCOMPARE(err.count(), 1);
        f->setFailWrites(false);
        f->written.clear();
        s.page[0].text = "Mic"; // the deck may or may not have taken the failed one, so everything goes again
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
    }
    void aSettingsChangeThatDrawsTheSamePicturesSendsNothing()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        // A theme icon the theme does not have draws nothing, so the key looks as before although its setting changed.
        s.page[0].iconPath = "theme:no-such-icon-in-any-theme-xyz";
        QVERIFY(!DeckStore::samePageContent(withPage(), s));
        QCOMPARE(iconOf(s, 0), iconOf(withPage(), 0));
        m.setSettings(s);
        QVERIFY(f->written.isEmpty());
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

        s.labelStyle.fontName = "DejaVu Sans";
        s.labelStyle.size = 14;
        m.setSettings(s);
        // style first, then the page: the deck paints labels from the style that is current at upload time
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetLabelStyle, D200::SetButtons}));
        QVERIFY(f->written[0].contains("\"FontName\":\"DejaVu Sans\""));
        f->written.clear();

        s.page.append({2, "Mic", {}});
        m.setSettings(s);
        // only the key that changed goes out, as a partial update
        QCOMPARE(commands(f->written), (QList<quint16>{D200::PartialUpdateButtons}));
        QCOMPARE(uploadedIcons(f->written, D200::PartialUpdateButtons), (QStringList{iconOf(s, 2)}));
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
        QCOMPARE(commands(f->written), (QList<quint16>{D200::PartialUpdateButtons}));
        QCOMPARE(uploadedIcons(f->written, D200::PartialUpdateButtons), (QStringList{iconOf(s, 1)}));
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
        QCOMPARE(commands(f->written), (QList<quint16>{D200::PartialUpdateButtons}));
        // both keys that showed something go back to the shared blank
        QCOMPARE(uploadedIcons(f->written, D200::PartialUpdateButtons), (QStringList{iconOf(s, 0)}));
        f->written.clear();
        m.setSettings(s); // and then it stays quiet
        QVERIFY(f->written.isEmpty());
    }
    void applyingAPageThatNeverShowedAnythingTouchesNoKeyAndSendsOnlyTheLargeCellPicture()
    {
        World w;
        DeckManager m(w.hooks());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        m.applyNow();
        QCOMPARE(commands(f->written).count(D200::SetButtons), 1);
        QCOMPARE(lastUploadEntries(f->written).size(), 2); // the picture and the manifest: the factory theme on the keys stays
    }
    void aPageOfOnlyActionKeysTouchesNoKeyButStillGetsTheLargeCellPicture()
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
        // nothing visible: only the large cell's picture goes out
        QCOMPARE(commands(w.last()->written), (QList<quint16>{D200::SetLabelStyle, D200::SmallWindowData, D200::SetBrightness, D200::SetButtons}));
        QCOMPARE(lastUploadEntries(w.last()->written).size(), 2);
        QVERIFY(lastUploadEntries(w.last()->written).contains("icons/" + DeckStore::toPageKeys(DeckSettings{}).keys.last().iconName));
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
