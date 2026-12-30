// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckmanager.h"

#include <QFile>
#include <QElapsedTimer>
#include <QImage>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QPointer>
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

// Pictures that differ from one another: a solid 196x196 PNG per number, made on first use.
QString iconFile(int n)
{
    static QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("icon%1.png").arg(n));
    if (!QFile::exists(path)) {
        QImage img(196, 196, QImage::Format_RGB32);
        img.fill(QColor::fromHsv((n * 37) % 360, 200, 60 + (n * 11) % 120));
        img.save(path);
    }
    return path;
}
// A page of `count` keys, the first `count` of the 13, key i showing picture shift + i.
DeckSettings picturePage(int shift = 0, int count = 13)
{
    DeckSettings s;
    for (int i = 0; i < count; ++i) {
        DeckKeySpec k;
        k.index = i;
        k.iconPath = iconFile(shift + i);
        s.page.append(k);
    }
    return s;
}
D200::PageKey pageKeyOf(const DeckSettings &s, int index)
{
    for (const auto &k : DeckStore::toPageKeys(s).keys)
        if (k.index == index)
            return k;
    return {};
}
int partials(const FakeD200 *f) { return commands(f->written).count(D200::PartialUpdateButtons); }
// Waits (polling every 5 ms, finer than QTRY) until the fake deck has this many partial updates; false after `ms`.
bool waitForPartials(const FakeD200 *f, int count, int ms)
{
    QElapsedTimer t;
    t.start();
    while (partials(f) < count && t.elapsed() < ms)
        QTest::qWait(5);
    return partials(f) >= count;
}
const quint16 Partial = D200::PartialUpdateButtons;
using Nav = DeckManager::Change;

// A deck manager with a gap between partial updates, connected to a fake deck that has a page of six pictures on it.
struct Gapped {
    World w;
    std::unique_ptr<DeckManager> m;
    FakeD200 *f = nullptr;
    DeckSettings s;
    explicit Gapped(int gap = 100)
    {
        auto h = w.hooks();
        h.uploadGapMs = gap;
        m = std::make_unique<DeckManager>(h);
        s = picturePage(0, 6);
        m->setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m->start();
        f = w.last();
        f->written.clear();
    }
    void change(int key, int picture)
    {
        s.page[key].iconPath = iconFile(picture);
        m->setSettings(s);
    }
};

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
        // With a graphical application (this test has one) each labelled key's text is painted into its own picture. Every key has its
        // own file, also the eleven blank ones, which share no file (see DeckStore::toPageKeys), and so does the large cell: fourteen.
        QCOMPARE(icons, 14);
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
        // both keys that showed something go back to a blank, each in its own file
        QStringList blanks{iconOf(s, 0), iconOf(s, 1)};
        blanks.sort();
        QCOMPARE(uploadedIcons(f->written, D200::PartialUpdateButtons), blanks);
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

    // --- press feedback ----------------------------------------------------------------------------
    void aHeldKeyShowsAHighlightAndReleasingItPutsTheKeyBack()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(7, true));
        QCOMPARE(commands(f->written), (QList<quint16>{Partial}));
        auto sent = uploadedKeys(f->written, Partial);
        QCOMPARE(sent[0].keys(), (QList<int>{7}));
        QCOMPARE(sent[0][7], DeckStore::pressedLook(pageKeyOf(s, 7)).iconName);
        QVERIFY(sent[0][7] != iconOf(s, 7));
        f->inject(keyReport(7, false));
        QTRY_COMPARE_WITH_TIMEOUT(partials(f), 2, 1000);
        sent = uploadedKeys(f->written, Partial);
        QCOMPARE(sent[1].keys(), (QList<int>{7}));
        QCOMPARE(sent[1][7], iconOf(s, 7));
        QCOMPARE(deckShows(f->written)[7], iconOf(s, 7));
    }
    // --- the deck loses a partial update that comes too soon after another -------------------------------------------------------
    // Measured on the real deck (2026-12-09, strace of the writes): two single-picture updates 34 ms apart (end of one to start of the
    // next) lost the second, one after 68 ms and longer was drawn. The manager therefore keeps at least `uploadGapMs` (100 ms) between
    // two partial updates and sends what is waiting then as ONE update that carries the latest of every key. (The tests of everything
    // else run with no gap, see World::hooks().)
    // The same limit, met from the other paths that draw: the highlight of a held key and what it comes back to, and the rest of a page that was
    // still wiping in. A deck that loses an update that is too close to the one before it (see lossyDeckShows) must end up showing what the manager
    // believes it shows. (Found by reading the code after a key was once seen stuck on the wrong text until Apply: found 2026-12-12.)
    void aQuickTapWhileTheKeysStateChangesDoesNotLeaveTheKeyShowingTheOldPicture()
    {
        Gapped g;
        QTest::qWait(150);
        g.f->written.clear();
        g.f->inject(keyReport(2, true)); // 0 ms: the key lights up (an upload)
        QTest::qWait(20);
        g.change(2, 50);                 // 20 ms: what the key means changes (say OBS answers): it waits for the gap, until 100 ms
        QTest::qWait(40);
        g.f->inject(keyReport(2, false)); // 60 ms: let go; the highlight is kept to 80 ms and the key is drawn again then
        QTest::qWait(400);
        QCOMPARE(lossyDeckShows(g.f)[2], iconOf(g.s, 2));
    }
    void anEditThatWaitsForTheGapIsNotLostToAnotherKeysHighlightMeanwhile()
    {
        Gapped g;
        QTest::qWait(150);
        g.f->written.clear();
        g.f->inject(keyReport(2, true)); // 0 ms: a key lights up
        QTest::qWait(20);
        g.change(3, 60);                 // 20 ms: another key's state changes: it waits until 100 ms
        QTest::qWait(65);
        g.f->inject(keyReport(5, true)); // 85 ms: a third key lights up, 15 ms before the edit would go: the edit must wait again
        QTest::qWait(30);
        g.f->inject(keyReport(2, false));
        g.f->inject(keyReport(5, false));
        QTest::qWait(500);
        const QMap<int, QString> shown = lossyDeckShows(g.f);
        for (int i : {2, 3, 5})
            QCOMPARE(shown.value(i), iconOf(g.s, i));
    }
    void aKeyDoesNotStayLitWhenAnotherWasPressedJustBeforeItLetGo()
    {
        Gapped g;
        QTest::qWait(150);
        g.f->written.clear();
        g.f->inject(keyReport(2, true)); // 0 ms
        QTest::qWait(40);
        g.f->inject(keyReport(3, true)); // 40 ms
        QTest::qWait(30);
        g.f->inject(keyReport(2, false)); // 70 ms: the first key is drawn again at 80 ms, 40 ms after the second one lit up
        QTest::qWait(30);
        g.f->inject(keyReport(3, false));
        QTest::qWait(500);
        const QMap<int, QString> shown = lossyDeckShows(g.f);
        for (int i : {2, 3})
            QCOMPARE(shown.value(i), iconOf(g.s, i));
    }
    void aPressDuringAPageWipeDoesNotLoseColumnsOfTheNewPage()
    {
        Gapped g;
        QTest::qWait(150);
        g.s = picturePage(100, 6); // a new page, all of it different
        g.f->written.clear();
        g.m->setSettings(g.s, Nav::Navigation); // the first column now, the others every 100 ms
        QTest::qWait(30);
        g.f->inject(keyReport(0, true)); // a key is pressed while the page is still arriving: the rest of it goes up at once
        QTest::qWait(30);
        g.f->inject(keyReport(0, false));
        QTest::qWait(500);
        const QMap<int, QString> shown = lossyDeckShows(g.f);
        for (int i = 0; i < 6; ++i)
            QCOMPARE(shown.value(i), iconOf(g.s, i));
    }
    void aFastTransitionSettingStillLeavesTheGapBetweenColumns()
    {
        Gapped g;
        QTest::qWait(150);
        g.s = picturePage(100, 6);
        g.s.feedback.transitionMs = Feedback::MinTransitionMs; // 30 ms between columns was asked for: faster than the deck can draw
        g.m->setSettings(g.s); // (the setting itself)
        QTest::qWait(150);
        g.s = picturePage(200, 6);
        g.s.feedback.transitionMs = Feedback::MinTransitionMs;
        g.f->written.clear();
        g.m->setSettings(g.s, Nav::Navigation);
        QTest::qWait(600);
        const QMap<int, QString> shown = lossyDeckShows(g.f);
        for (int i = 0; i < 6; ++i)
            QCOMPARE(shown.value(i), iconOf(g.s, i));
        const auto times = uploadTimes(g.f);
        QVERIFY(times.size() >= 2);
        for (int i = 1; i < times.size(); ++i)
            QVERIFY2(times[i].at - times[i - 1].at >= 90, qPrintable(QString::number(times[i].at - times[i - 1].at))); // about the gap, with timer jitter
    }
    void aSecondEditSoonAfterTheFirstWaitsForTheGap()
    {
        Gapped g;
        QTest::qWait(150); // the full upload of connecting is behind us
        QElapsedTimer clock;
        clock.start();
        g.change(1, 100);
        QCOMPARE(partials(g.f), 1); // nothing recent: at once
        g.change(2, 101);           // 0 ms later
        QCOMPARE(partials(g.f), 1); // held back
        QTRY_COMPARE_WITH_TIMEOUT(partials(g.f), 2, 1000);
        QVERIFY2(clock.elapsed() >= 95, qPrintable(QString::number(clock.elapsed())));
        const auto sent = uploadedKeys(g.f->written, Partial);
        QCOMPARE(sent[0].keys(), (QList<int>{1}));
        QCOMPARE(sent[1].keys(), (QList<int>{2}));
        QCOMPARE(deckShows(g.f->written)[1], iconOf(g.s, 1));
        QCOMPARE(deckShows(g.f->written)[2], iconOf(g.s, 2));
    }
    // An edit in the middle of the gap waits only for what is left of it: the update goes out when the gap is over (counted from the last
    // update), not a whole gap after the edit. The gap is 400 ms here so that a busy machine cannot blur the difference (the right time
    // is 400 ms after the first update, the wrong one 600).
    void anEditInTheMiddleOfTheGapWaitsOnlyForWhatIsLeftOfIt()
    {
        Gapped g(400);
        QTest::qWait(500);
        QElapsedTimer clock;
        clock.start();
        g.change(1, 100);
        QTest::qWait(200);
        g.change(2, 101);
        QCOMPARE(partials(g.f), 1); // 200 ms behind the last update: still held
        QVERIFY(waitForPartials(g.f, 2, 3000));
        QVERIFY2(clock.elapsed() >= 380, qPrintable(QString::number(clock.elapsed())));
        QVERIFY2(clock.elapsed() < 540, qPrintable(QString::number(clock.elapsed()))); // not 600, which is a gap after the edit
    }
    void aBurstDoesNotKeepPushingTheUpdateBack()
    {
        Gapped g(400);
        QTest::qWait(500);
        QElapsedTimer clock;
        clock.start();
        g.change(0, 100);
        for (int i = 1; i <= 4; ++i) { // an edit every 80 ms for 320 ms
            QTest::qWait(80);
            g.change(i, 100 + i);
        }
        QVERIFY(waitForPartials(g.f, 2, 3000));
        QVERIFY2(clock.elapsed() < 600, qPrintable(QString::number(clock.elapsed()))); // at the end of the gap (400), not a gap after the last edit (320 + 400)
        QCOMPARE(uploadedKeys(g.f->written, Partial)[1].keys(), (QList<int>{1, 2, 3, 4}));
    }
    // The highlight of a pressed key is an update too, and an edit right behind it is as likely to be lost.
    void anEditRightBehindAPressHighlightWaits()
    {
        Gapped g;
        QTest::qWait(150);
        g.f->inject(keyReport(4, true)); // the key lights up: an update
        QCOMPARE(partials(g.f), 1);
        g.change(1, 100);
        QCOMPARE(partials(g.f), 1);
        QTRY_COMPARE_WITH_TIMEOUT(partials(g.f), 2, 1000);
        QCOMPARE(uploadedKeys(g.f->written, Partial)[1].keys().contains(1), true);
    }
    void editsThatWaitAreSentTogetherAsOneUpdateWithTheLatestOfEachKey()
    {
        Gapped g;
        QTest::qWait(150);
        g.change(0, 100);
        QCOMPARE(partials(g.f), 1);
        g.change(1, 101); // three more while the gap runs: one key changes twice
        g.change(2, 102);
        g.change(1, 103);
        QTRY_COMPARE_WITH_TIMEOUT(partials(g.f), 2, 1000);
        QTest::qWait(250);
        QCOMPARE(partials(g.f), 2); // one update for all of it
        const auto sent = uploadedKeys(g.f->written, Partial);
        QCOMPARE(sent[1].keys(), (QList<int>{1, 2}));
        QCOMPARE(sent[1][1], iconOf(g.s, 1)); // picture 103: the one in between was never drawn
        QCOMPARE(sent[1][2], iconOf(g.s, 2));
    }
    void anEditAfterTheGapHasPassedIsSentAtOnce()
    {
        Gapped g;
        QTest::qWait(150);
        g.change(1, 100);
        QTest::qWait(160);
        g.change(2, 101);
        QCOMPARE(partials(g.f), 2); // no wait
    }
    void whatChangesBackWhileWaitingIsNotSentAtAll()
    {
        Gapped g;
        QTest::qWait(150);
        const int original = 2; // key 2 shows picture 2
        g.change(1, 100);
        g.change(2, 150);     // held back...
        g.change(2, original); // ...and put back: the deck already shows it
        QTest::qWait(300);
        QCOMPARE(partials(g.f), 1);
    }
    void theDeckEndsUpShowingTheLatestSettings()
    {
        Gapped g;
        QTest::qWait(150);
        for (int round = 0; round < 6; ++round) { // a burst of edits, as quick as a script can make them
            g.change(round % 6, 200 + round);
            QTest::qWait(round % 3 == 0 ? 0 : 20);
        }
        QTest::qWait(600);
        const auto shown = deckShows(g.f->written);
        for (int key = 0; key < 6; ++key)
            QCOMPARE(shown[key], iconOf(g.s, key));
        // and never two updates closer than the gap
    }
    void aNewPageRightBehindAnEditEndsUpShownWhole()
    {
        Gapped g;
        QTest::qWait(150);
        g.change(1, 100);
        g.s = picturePage(50, 6); // a different page for the same keys, right behind that edit
        g.m->setSettings(g.s, Nav::Navigation);
        QTRY_VERIFY_WITH_TIMEOUT(deckShows(g.f->written)[3] == iconOf(g.s, 3), 1000);
        QTest::qWait(250);
        for (int key = 0; key < 6; ++key)
            QCOMPARE(deckShows(g.f->written)[key], iconOf(g.s, key)); // the page, whole, and not the edit that came before it
    }
    void aStyleChangeRedrawsTheWholePageAtOnceEvenRightAfterAnEdit()
    {
        Gapped g;
        QTest::qWait(150);
        g.change(1, 100);
        const int before = commands(g.f->written).count(D200::SetButtons);
        g.s.labelStyle.size = g.s.labelStyle.size + 2;
        g.m->setSettings(g.s);
        QCOMPARE(commands(g.f->written).count(D200::SetButtons), before + 1); // a full upload, with no wait
    }
    void losingTheDeckWhileAnEditWaitsSendsNothingAndTheNextSessionStartsFull()
    {
        Gapped g;
        QTest::qWait(150);
        g.change(1, 100);
        g.change(2, 101); // waiting
        // The manager deletes the transport of a deck it lost (deleteLater), so the fake is watched through a QPointer: reading it after
        // the event loop has run would be reading freed memory (it looked empty here and crashed on another machine).
        QPointer<FakeD200> lost(g.f);
        g.f = nullptr;
        g.w.paths = {};
        g.m->stop();
        if (lost)
            lost->written.clear();
        QTest::qWait(250);
        QVERIFY2(!lost || lost->written.isEmpty(), "nothing is written to a deck that is gone");
        g.w.paths = {"/dev/hidraw15"};
        g.m->start();
        auto *f2 = g.w.last();
        QVERIFY(f2 && f2 != lost.data());
        QCOMPARE(commands(f2->written).count(D200::SetButtons), 1); // a full upload
        for (int key = 0; key < 6; ++key)
            QCOMPARE(deckShows(f2->written)[key], iconOf(g.s, key));
        f2->written.clear();
        QTest::qWait(250);
        QVERIFY2(f2->written.isEmpty(), "the edit that was waiting is not sent again");
    }
    // The manager says when a new picture would cut something short: a key held with its highlight on, and a page that is still coming in.
    void theManagerSaysWhenItIsBusyDrawingAHeldKeyOrAPageComingIn()
    {
        World w;
        DeckSettings s = picturePage(0, 6);
        s.feedback.transition = Feedback::TransitionWipe;
        DeckManager m(w.hooks());
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        QVERIFY(!m.busyDrawing());
        f->inject(keyReport(2, true));
        QVERIFY(m.busyDrawing()); // held: its highlight is on the deck
        f->inject(keyReport(2, false));
        QTRY_VERIFY(!m.busyDrawing());
        DeckSettings next = picturePage(100, 6);
        next.feedback.transition = Feedback::TransitionWipe;
        m.setSettings(next, DeckManager::Change::Navigation);
        QVERIFY(m.busyDrawing()); // the columns are on their way
        QTRY_VERIFY(!m.busyDrawing());
    }
    void withNoGapEveryEditGoesOutAtOnce()
    {
        Gapped g(0);
        g.change(1, 100);
        g.change(2, 101);
        QCOMPARE(partials(g.f), 2);
    }
    void aQuickTapStaysLitLongEnoughToBeSeen()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        QElapsedTimer clock;
        clock.start();
        f->inject(keyReport(2, true));
        f->inject(keyReport(2, false)); // let go at once
        QCOMPARE(partials(f), 1);       // still lit
        QTRY_COMPARE_WITH_TIMEOUT(partials(f), 2, 1000);
        QVERIFY2(clock.elapsed() >= 75, qPrintable(QString::number(clock.elapsed())));
    }
    void aKeyHeldLongIsPutBackTheMomentItIsReleased()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(2, true));
        QTest::qWait(150);
        f->inject(keyReport(2, false));
        QCOMPARE(partials(f), 2); // no wait
    }
    void theKeyIsLitBeforeAnyoneElseHearsOfThePress()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        int uploadsWhenHeard = -1;
        connect(&m, &DeckManager::buttonEvent, this, [&] { uploadsWhenHeard = partials(f); });
        f->inject(keyReport(5, true));
        QCOMPARE(uploadsWhenHeard, 1);
    }
    void withPressFeedbackOffTheDeckIsLeftAlone()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.press = Feedback::PressNone;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(7, true));
        f->inject(keyReport(7, false));
        QTest::qWait(150);
        QVERIFY(f->written.isEmpty());
    }
    void turningPressFeedbackOffAndOnTakesEffectAtOnce()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        s.feedback.press = Feedback::PressNone;
        m.setSettings(s);
        QVERIFY(f->written.isEmpty()); // changing it uploads nothing
        f->inject(keyReport(1, true));
        f->inject(keyReport(1, false));
        QCOMPARE(partials(f), 0);
        s.feedback.press = Feedback::PressHighlight;
        m.setSettings(s);
        f->inject(keyReport(1, true));
        QCOMPARE(partials(f), 1);
    }
    void theLargeCellAnEmptyKeyAndAnUnknownKeyDoNotLightUp()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage(0, 3)); // keys 0..2 show something, the rest are empty
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        for (int key : {13, 9, 12}) {
            f->inject(keyReport(key, true));
            f->inject(keyReport(key, false));
        }
        QTest::qWait(150);
        QVERIFY(f->written.isEmpty());
        f->inject(keyReport(1, true)); // a key with a picture does
        QCOMPARE(partials(f), 1);
    }
    void whenNothingWasDrawnThereIsNothingToLightUp()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(DeckSettings()); // an empty page: only the large cell's picture goes out
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(3, true));
        f->inject(keyReport(3, false));
        QTest::qWait(150);
        QVERIFY(f->written.isEmpty());
    }
    void aPageChangeWhileAKeyIsLitDrawsThatKeyAgainEvenIfItsPictureIsTheSame()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(2, true));
        DeckSettings next = s;
        next.page[5].iconPath = iconFile(40);
        m.setSettings(next);
        const auto sent = uploadedKeys(f->written, Partial);
        QCOMPARE(sent.size(), 2);
        QCOMPARE(sent[1].keys(), (QList<int>{2, 5})); // key 2 did not change, but the deck shows it lit
        QCOMPARE(sent[1][2], iconOf(next, 2));
        f->inject(keyReport(2, false));
        QTest::qWait(150);
        QCOMPARE(partials(f), 2); // nothing to put back: the page's own picture is already there
        QCOMPARE(deckShows(f->written)[2], iconOf(next, 2));
    }
    void aKeyThatChangesWhileHeldIsNotPutBackToItsOldPicture()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->inject(keyReport(4, true));
        DeckSettings next = s;
        next.page[4].iconPath = iconFile(50);
        m.setSettings(next);
        f->inject(keyReport(4, false));
        QTest::qWait(150);
        QCOMPARE(deckShows(f->written)[4], iconOf(next, 4));
    }
    void aSecondPressBeforeTheKeyIsPutBackKeepsItLit()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(6, true));
        f->inject(keyReport(6, false)); // a restore is pending
        f->inject(keyReport(6, true));  // pressed again: still lit, no second highlight
        QTest::qWait(150);
        QCOMPARE(partials(f), 1); // the pending restore was voided
        f->inject(keyReport(6, false));
        QCOMPARE(partials(f), 2); // held for over 80 ms: back at once
        QTest::qWait(150);
        QCOMPARE(partials(f), 2);
        QCOMPARE(deckShows(f->written)[6], iconOf(picturePage(), 6));
    }
    void anEarlierReleaseDoesNotPutTheKeyBackWhileALaterPressHasItLit()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(6, true));
        f->inject(keyReport(6, false)); // a restore is due at 80 ms
        QTest::qWait(50);
        f->inject(keyReport(6, true));  // pressed again: lit for a fresh 80 ms
        f->inject(keyReport(6, false)); // its own restore is due at about 130 ms
        QTest::qWait(55);               // about 105 ms: the first restore's time has passed, the second one's has not
        QCOMPARE(partials(f), 1);       // still lit
        QTRY_COMPARE_WITH_TIMEOUT(partials(f), 2, 1000);
    }
    void aKeyThatShowsOnlyWordsLightsUpToo()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s;
        s.page = {{3, "Mute", {}}}; // the words are painted into a black picture
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(3, true));
        QCOMPARE(partials(f), 1);
        QCOMPARE(uploadedKeys(f->written, Partial)[0].keys(), (QList<int>{3}));
        QVERIFY(uploadedKeys(f->written, Partial)[0][3] != iconOf(s, 3));
        f->inject(keyReport(3, false));
        QTRY_COMPARE_WITH_TIMEOUT(partials(f), 2, 1000);
        QCOMPARE(deckShows(f->written)[3], iconOf(s, 3));
    }
    void severalKeysHeldAtOnceAreEachLitAndEachPutBack()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(1, true));
        f->inject(keyReport(8, true));
        QCOMPARE(partials(f), 2);
        QTest::qWait(100);
        f->inject(keyReport(8, false));
        f->inject(keyReport(1, false));
        QCOMPARE(partials(f), 4);
        QCOMPARE(deckShows(f->written)[1], iconOf(s, 1));
        QCOMPARE(deckShows(f->written)[8], iconOf(s, 8));
    }
    void aWriteThatFailsWhileLightingAKeyIsReportedAndTheNextUploadIsFull()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        f->setFailWrites(true);
        f->inject(keyReport(3, true));
        QCOMPARE(err.count(), 1);
        f->setFailWrites(false);
        f->written.clear();
        f->inject(keyReport(3, false));
        QTest::qWait(150);
        QVERIFY(f->written.isEmpty()); // nothing to put back: the deck's state is unknown
        s.page[0].iconPath = iconFile(60);
        m.setSettings(s);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
    }
    void aWriteThatFailsWhilePuttingAKeyBackIsReportedToo()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(picturePage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        f->inject(keyReport(3, true));
        QTest::qWait(100);
        f->setFailWrites(true);
        f->inject(keyReport(3, false));
        QCOMPARE(err.count(), 1);
    }
    void aDeviceThatGoesWhileAKeyIsLitLeavesNothingBehind()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        w.last()->inject(keyReport(3, true));
        w.last()->inject(keyReport(3, false)); // a restore is pending
        w.last()->unplug();
        QCOMPARE(m.state(), DeckManager::NoDevice);
        m.start(); // the same device comes back
        QCOMPARE(m.state(), DeckManager::Connected);
        auto *f = w.last();
        f->written.clear();
        QTest::qWait(150);
        QVERIFY(f->written.isEmpty()); // the old restore must not draw on the new session
        QCOMPARE(deckShows(f->written).size(), 0);
    }

    // --- page transitions --------------------------------------------------------------------------
    // The first row changes: one key in each of the five columns, so a wipe has five steps of one picture (36 ms apart at least).
    void aNavigationArrivesColumnByColumnFromTheLeft()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 30;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        QElapsedTimer clock;
        clock.start();
        m.setSettings(next, Nav::Navigation);
        QCOMPARE(uploadedKeys(f->written, Partial).size(), 1); // the first column goes at once
        QCOMPARE(uploadedKeys(f->written, Partial)[0].keys(), (QList<int>{0}));
        QTRY_COMPARE_WITH_TIMEOUT(uploadedKeys(f->written, Partial).size(), 5, 3000);
        const auto sent = uploadedKeys(f->written, Partial);
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(sent[i].keys(), (QList<int>{i}));
            QCOMPARE(sent[i][i], iconOf(next, i));
        }
        QVERIFY2(clock.elapsed() >= 4 * 30, qPrintable(QString::number(clock.elapsed()))); // paced, not all at once
        QCOMPARE(commands(f->written).count(D200::SetButtons), 0);
    }
    void anEditIsOnTheDeckAtOnceWhateverTheTransition()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        m.setSettings(next); // an edit, a reload
        QCOMPARE(uploadedKeys(f->written, Partial).size(), 1);
        QCOMPARE(uploadedKeys(f->written, Partial)[0].keys(), (QList<int>{0, 1, 2, 3, 4}));
    }
    void withTheTransitionOffANavigationIsOneUpload()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transition = Feedback::TransitionNone;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        m.setSettings(next, Nav::Navigation);
        QCOMPARE(uploadedKeys(f->written, Partial).size(), 1);
        QCOMPARE(uploadedKeys(f->written, Partial)[0].keys(), (QList<int>{0, 1, 2, 3, 4}));
    }
    void aChangeInOneColumnIsOneUploadNotAWipe()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        for (int i : {0, 5, 10})
            next.page[i].iconPath = iconFile(80 + i);
        m.setSettings(next, Nav::Navigation);
        QCOMPARE(uploadedKeys(f->written, Partial).size(), 1);
        QCOMPARE(uploadedKeys(f->written, Partial)[0].keys(), (QList<int>{0, 5, 10}));
        QTest::qWait(300);
        QCOMPARE(partials(f), 1);
    }
    void aColumnNeverArrivesFasterThanTheDeckCanDrawItsPictures()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 30; // the fastest the setting allows
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        for (int i : {0, 5, 10, 1, 6, 11}) // two columns of three pictures each
            next.page[i].iconPath = iconFile(90 + i);
        QElapsedTimer clock;
        clock.start();
        m.setSettings(next, Nav::Navigation);
        QTRY_COMPARE_WITH_TIMEOUT(uploadedKeys(f->written, Partial).size(), 2, 3000);
        QVERIFY2(clock.elapsed() >= 85, qPrintable(QString::number(clock.elapsed()))); // three pictures: 3 x 30 ms
    }
    void theLargeCellArrivesWithTheColumnItStartsIn()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 30;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        next.page[0].iconPath = iconFile(95);
        next.page[3].iconPath = iconFile(96);
        QImage big(458, 196, QImage::Format_RGB32);
        big.fill(Qt::darkGreen);
        QTemporaryDir dir;
        QVERIFY(big.save(dir.filePath("big.png")));
        next.largeCellPicture = dir.filePath("big.png");
        m.setSettings(next, Nav::Navigation);
        QTRY_COMPARE_WITH_TIMEOUT(uploadedKeys(f->written, Partial).size(), 2, 3000);
        const auto sent = uploadedKeys(f->written, Partial);
        QCOMPARE(sent[0].keys(), (QList<int>{0}));
        QCOMPARE(sent[1].keys(), (QList<int>{3, 13}));
    }
    void aNewNavigationEndsTheWipeThatWasStillArriving()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings a = s, b = s;
        for (int i = 0; i < 5; ++i) {
            a.page[i].iconPath = iconFile(100 + i);
            b.page[i].iconPath = iconFile(110 + i);
        }
        m.setSettings(a, Nav::Navigation);
        QTRY_COMPARE_WITH_TIMEOUT(uploadedKeys(f->written, Partial).size(), 2, 3000); // columns 0 and 1 of A are up
        m.setSettings(b, Nav::Navigation);                                           // B takes over
        QTRY_VERIFY_WITH_TIMEOUT(deckShows(f->written).value(4) == iconOf(b, 4), 4000);
        QTest::qWait(300);
        for (int i = 0; i < 5; ++i)
            QCOMPARE(deckShows(f->written)[i], iconOf(b, i));
        // none of A's later columns was ever drawn
        for (const auto &one : uploadedKeys(f->written, Partial))
            for (int i = 2; i < 5; ++i)
                QVERIFY2(one.value(i) != iconOf(a, i), qPrintable(QString::number(i)));
    }
    void anEditEndsTheWipeAndPutsTheWholePageOnTheDeck()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        DeckSettings a = s;
        for (int i = 0; i < 5; ++i)
            a.page[i].iconPath = iconFile(100 + i);
        m.setSettings(a, Nav::Navigation);
        DeckSettings edited = s; // back to the first page's pictures, with one key changed: a leftover step of the wipe would undo it
        edited.page[12].iconPath = iconFile(120);
        m.setSettings(edited); // an edit while the wipe is still going: the page is complete at once
        for (int i = 0; i < 5; ++i)
            QCOMPARE(deckShows(f->written)[i], iconOf(edited, i));
        QCOMPARE(deckShows(f->written)[12], iconOf(edited, 12));
        const int before = partials(f);
        QTest::qWait(500);
        QCOMPARE(partials(f), before); // no steps left over
    }
    void applyingAgainEndsTheWipeWithAFullUpload()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        DeckSettings a = s;
        for (int i = 0; i < 5; ++i)
            a.page[i].iconPath = iconFile(100 + i);
        m.setSettings(a, Nav::Navigation);
        f->written.clear();
        m.applyNow();
        QCOMPARE(commands(f->written).count(D200::SetButtons), 1);
        QTest::qWait(500);
        QCOMPARE(partials(f), 0);
        for (int i = 0; i < 5; ++i)
            QCOMPARE(deckShows(f->written)[i], iconOf(a, i));
    }
    void aWriteThatFailsInTheMiddleOfAWipeEndsItAndTheNextUploadIsFull()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 100;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        QSignalSpy err(&m, &DeckManager::errorOccurred);
        DeckSettings a = s;
        for (int i = 0; i < 5; ++i)
            a.page[i].iconPath = iconFile(100 + i);
        m.setSettings(a, Nav::Navigation);
        f->setFailWrites(true);
        QTRY_COMPARE_WITH_TIMEOUT(err.count(), 1, 2000);
        f->setFailWrites(false);
        f->written.clear();
        QTest::qWait(400);
        QVERIFY(f->written.isEmpty()); // the wipe ended with the failure
        DeckSettings b = a;
        b.page[0].iconPath = iconFile(130);
        m.setSettings(b, Nav::Navigation); // nothing is known about the deck: no wipe, everything goes
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
    }
    void aDeviceThatGoesInTheMiddleOfAWipeEndsItAndTheNextSessionStartsClean()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 100;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        DeckSettings a = s;
        for (int i = 0; i < 5; ++i)
            a.page[i].iconPath = iconFile(100 + i);
        m.setSettings(a, Nav::Navigation);
        w.last()->unplug();
        m.start();
        auto *f = w.last();
        f->written.clear();
        QTest::qWait(500);
        QCOMPARE(partials(f), 0); // the old wipe does not carry on in the new session
    }
    void aNavigationWithNothingKnownAboutTheDeckIsAFullUpload()
    {
        World w;
        DeckManager m(w.hooks());
        const DeckSettings s = picturePage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->setFailWrites(true);
        DeckSettings a = s;
        a.page[0].iconPath = iconFile(140);
        m.setSettings(a); // fails: the deck's state is unknown now
        f->setFailWrites(false);
        f->written.clear();
        DeckSettings b = a;
        for (int i = 0; i < 5; ++i)
            b.page[i].iconPath = iconFile(150 + i);
        m.setSettings(b, Nav::Navigation);
        QCOMPARE(commands(f->written), (QList<quint16>{D200::SetButtons}));
    }
    void aPressWhileAWipeIsArrivingFirstFinishesThePageAndLightsTheNewPicture()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        m.setSettings(next, Nav::Navigation); // column 0 is up, columns 1..4 are due
        QMap<int, QString> shownWhenHeard;
        connect(&m, &DeckManager::buttonEvent, this, [&] { shownWhenHeard = deckShows(f->written); });
        f->inject(keyReport(4, true)); // the person taps a key of the last column at once
        const auto sent = uploadedKeys(f->written, Partial);
        QCOMPARE(sent.size(), 3);
        QCOMPARE(sent[1].keys(), (QList<int>{1, 2, 3, 4})); // the rest of the page, in one go
        QCOMPARE(sent[2].keys(), (QList<int>{4}));          // then the highlight ...
        QCOMPARE(sent[2][4], DeckStore::pressedLook(pageKeyOf(next, 4)).iconName); // ... of the NEW picture
        for (int i = 0; i < 4; ++i)
            QCOMPARE(shownWhenHeard[i], iconOf(next, i)); // all in place before anyone is told of the press
        QTest::qWait(500);
        QCOMPARE(partials(f), 3); // no column is left to arrive
        f->inject(keyReport(4, false));
        QCOMPARE(deckShows(f->written)[4], iconOf(next, 4));
    }
    void aSecondNavigationRightAfterTheFirstFindsTheFirstPageWhole()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        DeckSettings a = s, b = s;
        for (int i = 0; i < 5; ++i) {
            a.page[i].iconPath = iconFile(70 + i);
            b.page[i].iconPath = iconFile(80 + i);
        }
        m.setSettings(a, Nav::Navigation);
        f->inject(keyReport(2, true)); // the page key that goes on
        m.setSettings(b, Nav::Navigation);
        QTRY_VERIFY_WITH_TIMEOUT(deckShows(f->written).value(4) == iconOf(b, 4), 3000);
        QTest::qWait(300);
        for (int i = 0; i < 5; ++i)
            QVERIFY2(i == 2 || deckShows(f->written)[i] == iconOf(b, i), qPrintable(QString::number(i)));
    }
    void aReleaseWhileAWipeIsArrivingDoesNotEndIt()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        f->inject(keyReport(9, true)); // the key that opened the page is still held
        m.setSettings(next, Nav::Navigation);
        f->inject(keyReport(9, false));
        QCOMPARE(uploadedKeys(f->written, Partial).size(), 2); // the highlight and column 0, nothing else yet
        QTRY_VERIFY_WITH_TIMEOUT(deckShows(f->written).value(4) == iconOf(next, 4), 3000);
    }
    // What the deck was seen to do wrong (2026-12-08): page one shows picture P on key 10, page two shows P on key 0 and something
    // else on key 10. Going to page two leaves key 0 black on the real deck when both keys use one picture file in one update.
    void aPictureThatMovesToAnotherKeyIsNeverSharedWithTheKeyThatLetsGoOfIt()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings one = picturePage();
        one.page[10].iconPath = iconFile(200); // key 10 shows picture 200
        one.feedback.transitionMs = 30;
        m.setSettings(one);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        DeckSettings two = one;
        two.page[0].iconPath = iconFile(200); // key 0 now shows the picture key 10 showed
        two.page[10].iconPath = iconFile(201);
        m.setSettings(two, Nav::Navigation);
        QTRY_VERIFY_WITH_TIMEOUT(deckShows(f->written).value(10) == iconOf(two, 10), 3000);
        const auto sent = uploadedKeys(f->written, Partial);
        QVERIFY(!sent.isEmpty());
        // the file key 10 had before is not the file key 0 gets now: nothing for the deck to take away from under it
        QVERIFY(iconOf(one, 10) != iconOf(two, 0));
        for (const auto &upload : sent)
            if (upload.contains(0))
                QCOMPARE(upload[0], iconOf(two, 0));
        QCOMPARE(deckShows(f->written)[0], iconOf(two, 0));
    }
    void noTwoKeysEverShowTheSameFileOnTheDeckWhateverIsDone()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage(0, 3);
        for (int i = 0; i < 3; ++i)
            s.page[i].iconPath = iconFile(300); // three keys with one picture
        s.feedback.transitionMs = 30;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        auto unique = [&] {
            const QMap<int, QString> shown = deckShows(f->written);
            QSet<QString> names;
            for (auto it = shown.cbegin(); it != shown.cend(); ++it) {
                if (names.contains(it.value()))
                    return false;
                names.insert(it.value());
            }
            return true;
        };
        QVERIFY(unique());
        s.page[1].iconPath = iconFile(301); // one of the three changes
        m.setSettings(s);
        QVERIFY(unique());
        f->inject(keyReport(0, true)); // a lit key
        QVERIFY(unique());
        f->inject(keyReport(0, false));
        QTest::qWait(150);
        QVERIFY(unique());
        s.page[2].iconPath = iconFile(302);
        m.setSettings(s, Nav::Navigation);
        QTest::qWait(300);
        QVERIFY(unique());
        QCOMPARE(deckShows(f->written)[0], iconOf(s, 0));
    }
    void aKeyLitWhenTheWipeStartsIsDrawnWithItsColumnAndNotPutBackAfterwards()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 40;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(12, true)); // key 12 is in column 2 and does not change
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        m.setSettings(next, Nav::Navigation);
        QTRY_COMPARE_WITH_TIMEOUT(uploadedKeys(f->written, Partial).size(), 6, 3000); // the highlight and five columns
        const auto sent = uploadedKeys(f->written, Partial);
        QCOMPARE(sent[3].keys(), (QList<int>{2, 12}));
        QCOMPARE(sent[3][12], iconOf(next, 12));
        f->inject(keyReport(12, false));
        QTest::qWait(150);
        QCOMPARE(partials(f), 6);
        QCOMPARE(deckShows(f->written)[12], iconOf(next, 12));
    }
    void aKeyReleasedBeforeItsColumnArrivesIsPutBackAsItWasAndThenGetsTheNewPicture()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = picturePage();
        s.feedback.transitionMs = 150;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        auto *f = w.last();
        f->written.clear();
        f->inject(keyReport(3, true)); // key 3: column 3, which arrives late
        DeckSettings next = s;
        for (int i = 0; i < 5; ++i)
            next.page[i].iconPath = iconFile(70 + i);
        m.setSettings(next, Nav::Navigation);
        f->inject(keyReport(3, false));
        QTRY_VERIFY_WITH_TIMEOUT(partials(f) >= 7, 4000); // the highlight, column 0, the restore and columns 1..4
        QTest::qWait(200);
        QCOMPARE(deckShows(f->written)[3], iconOf(next, 3));
        QCOMPARE(deckShows(f->written)[4], iconOf(next, 4));
        // the restore drew the picture the deck was showing for that key, not the new one
        bool restored = false;
        for (const auto &one : uploadedKeys(f->written, Partial))
            restored = restored || (one.keys() == QList<int>{3} && one[3] == iconOf(s, 3));
        QVERIFY(restored);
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
    // --- dark while the screen is locked ------------------------------------------
    static QList<QByteArray> brightness(const FakeD200 *f) { return payloads(f->written, D200::SetBrightness); }
    void lockingDarkensTheDeckAndUnlockingRestoresTheConfiguredBrightness()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        w.last()->written.clear();
        QSignalSpy spy(&m, &DeckManager::screenLockedChanged);
        m.setScreenLocked(true);
        m.setScreenLocked(true); // said twice, sent once
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"0"}));
        QCOMPARE(spy.count(), 1);
        m.setScreenLocked(false);
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"0", "70"}));
        QCOMPARE(spy.count(), 2);
    }
    void aBrightnessEditWhileLockedIsKeptForTheUnlock()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        m.setScreenLocked(true);
        w.last()->written.clear();
        s.brightness = 40;
        m.setSettings(s);
        QVERIFY(brightness(w.last()).isEmpty());
        m.setScreenLocked(false);
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"40"}));
    }
    void aDeckPluggedInOrResentWhileLockedStaysDark()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        m.setScreenLocked(true);
        w.paths = {"/dev/hidraw15"};
        m.start();
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"0"}));
        m.applyNow();
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"0", "0"}));
    }
    void withTheSwitchOffTheLockLeavesTheLightAloneAndTheSwitchActsAtOnce()
    {
        World w;
        DeckManager m(w.hooks());
        DeckSettings s = withPage();
        s.feedback.blankOnLock = false;
        m.setSettings(s);
        w.paths = {"/dev/hidraw15"};
        m.start();
        w.last()->written.clear();
        m.setScreenLocked(true);
        QVERIFY(brightness(w.last()).isEmpty());
        s.feedback.blankOnLock = true;
        m.setSettings(s);
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"0"}));
        s.feedback.blankOnLock = false;
        m.setSettings(s);
        QCOMPARE(brightness(w.last()), (QList<QByteArray>{"0", "70"}));
    }
    void stoppingWhileDarkRestoresTheLight()
    {
        World w;
        DeckManager m(w.hooks());
        m.setSettings(withPage());
        w.paths = {"/dev/hidraw15"};
        m.start();
        m.setScreenLocked(true);
        FakeD200 *f = w.last();
        f->written.clear();
        m.stop();
        QCOMPARE(brightness(f), (QList<QByteArray>{"70"}));
    }
    void aPressWhileLockedIsNotPassedOnButAReleaseIs()
    {
        for (bool blank : {true, false}) { // the lock holds keys back whatever the light does
            World w;
            DeckManager m(w.hooks());
            DeckSettings s = withPage();
            s.feedback.blankOnLock = blank;
            m.setSettings(s);
            w.paths = {"/dev/hidraw15"};
            m.start();
            QSignalSpy keys(&m, &DeckManager::buttonEvent);
            m.setScreenLocked(true);
            w.last()->written.clear();
            w.last()->inject(keyReport(0, true));
            QCOMPARE(keys.count(), 0);
            QVERIFY(w.last()->written.isEmpty()); // no highlight either
            w.last()->inject(keyReport(0, false));
            QCOMPARE(keys.count(), 1);
            m.setScreenLocked(false);
            w.last()->inject(keyReport(0, true));
            QCOMPARE(keys.count(), 2);
        }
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
