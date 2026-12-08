// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Key events of the deck becoming desktop input, with a fake sender and a fake device.
#include "deckactions.h"
#include "deckworld.h"

#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <linux/input-event-codes.h>

namespace {

struct FakeSender : InputSender {
    bool up = true;
    QList<std::pair<int, bool>> events;
    bool available() override { return up; }
    QString error() const override { return up ? QString() : QStringLiteral("no uinput here"); }
    void press(int code) override { events.append({code, true}); }
    void release(int code) override { events.append({code, false}); }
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

// Two pages with a picture on each of the first five keys; key 2 of page a is a "next page" key.
DeckProfile picturePages(const QString &dir)
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    int n = 0;
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b")}) {
        DeckPage page;
        page.id = id;
        for (int i = 0; i < 5; ++i) {
            const QString path = QStringLiteral("%1/q%2.png").arg(dir).arg(n++);
            QImage img(196, 196, QImage::Format_RGB32);
            img.fill(QColor::fromHsv((n * 53) % 360, 200, 70 + (n * 17) % 110));
            img.save(path);
            DeckKeySpec k;
            k.index = i;
            k.iconPath = path;
            if (id == "a" && i == 2)
                k.nav = NavAction{NavAction::Next, {}};
            page.keys.append(k);
        }
        p.pages.append(page);
    }
    p.start = QStringLiteral("a");
    p.feedback.transitionMs = 30;
    return p;
}

Action keysAction(std::initializer_list<int> codes, bool hold = false)
{
    Action a;
    a.type = Action::Keys;
    a.keys = QList<int>(codes);
    a.hold = hold;
    return a;
}
DeckSettings withActions(std::initializer_list<std::pair<int, Action>> list)
{
    DeckSettings s;
    for (const auto &e : list)
        s.page.append({e.first, {}, {}, e.second});
    return s;
}

DeckKeySpec navKey(int index, NavAction::Op op, const QString &page = {})
{
    DeckKeySpec k;
    k.index = index;
    NavAction n;
    n.op = op;
    n.page = page;
    k.nav = n;
    return k;
}
DeckKeySpec actionKey(int index, const Action &a)
{
    DeckKeySpec k;
    k.index = index;
    k.action = a;
    return k;
}
// Page a: key 0 = next, key 3 = hold F9.  Page b: key 0 = F5, key 1 = prev, key 13 = goto a.
DeckProfile twoPageProfile()
{
    DeckProfile p = DeckStore::defaultProfile();
    DeckPage a;
    a.id = "a";
    a.keys = {navKey(0, NavAction::Next), actionKey(3, keysAction({KEY_F9}, true))};
    DeckPage b;
    b.id = "b";
    b.keys = {actionKey(0, keysAction({KEY_F5})), navKey(1, NavAction::Prev), navKey(13, NavAction::Goto, "a")};
    p.pages = {a, b};
    p.start = "a";
    return p;
}

} // namespace

class TstDeckActions : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    World world;
    FakeSender sender;
    DeckService *svc = nullptr;
    DeckActions *actions = nullptr;

    void connectDevice()
    {
        world.paths = {"/dev/hidraw15"};
        svc->start();
        QCOMPARE(svc->manager()->state(), DeckManager::Connected);
    }
    void saveFile(const DeckSettings &s) { QVERIFY(DeckStore::save(dir.filePath("deck.json"), s)); }

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
    }
    void init()
    {
        world = World();
        sender = FakeSender();
        QFile::remove(dir.filePath("deck.json"));
        svc = new DeckService(world.hooks(), dir.filePath("deck.json"));
        svc->setReloadDelay(20);
        actions = new DeckActions(svc, &sender);
    }
    void cleanup()
    {
        delete actions;
        delete svc;
        actions = nullptr;
        svc = nullptr;
    }


    // --- pages -----------------------------------------------------------------------------
    void aNavigationKeyChangesThePageAndDoesNotTypeAnything()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QCOMPARE(svc->currentPage(), QString("b"));
        QVERIFY(sender.events.isEmpty());
    }
    void theReleaseOfANavigationKeyDoesNotTriggerTheNewPagesKey()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));  // page a, key 0 = next -> now on b
        world.last()->inject(keyReport(0, false)); // arrives on b, where key 0 = F5
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(svc->currentPage(), QString("b"));
    }
    // A hold action would be released by a stray release, so this shows the release really was taken.
    void theReleaseOfANavigationKeyIsNotPassedToAHoldActionOnTheNewPage()
    {
        DeckProfile p = twoPageProfile();
        p.pages[1].keys[0].action = keysAction({KEY_F5}, true);
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), p));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        QVERIFY(sender.events.isEmpty()); // no F5 up without an F5 down
    }
    void anActionOnTheNewPageWorksAtOnce()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        world.last()->inject(keyReport(0, true)); // key 0 on page b
        world.last()->inject(keyReport(0, false));
        QCOMPARE(sender.events, (Events{{KEY_F5, true}, {KEY_F5, false}}));
    }
    void theOldPagesActionsStopWorking()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        world.last()->inject(keyReport(3, true)); // page a had F9 here
        world.last()->inject(keyReport(3, false));
        QVERIFY(sender.events.isEmpty());
    }
    void aPageKeyLightsUpBeforeTheNewPageArrivesAndThePageIsNotUndoneByLettingGo()
    {
        QTemporaryDir icons;
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), picturePages(icons.path())));
        connectDevice();
        auto *f = world.last();
        f->written.clear();
        f->inject(keyReport(2, true));
        QCOMPARE(svc->currentPage(), QString("b"));
        auto pictures = [&] {
            QMap<int, QString> names;
            for (const auto &k : DeckStore::toPageKeys(svc->settings()).keys)
                if (k.index < 5)
                    names.insert(k.index, k.iconName);
            return names;
        };
        const auto sent = uploadedKeys(f->written, D200::PartialUpdateButtons);
        QVERIFY(sent.size() >= 2);
        QCOMPARE(sent[0].keys(), (QList<int>{2})); // the highlight of the key that was pressed, drawn first
        QVERIFY(sent[0][2] != pictures()[2]);
        QTRY_COMPARE_WITH_TIMEOUT(deckShows(f->written).value(4), pictures()[4], 3000); // the wipe has reached the last column
        f->inject(keyReport(2, false));
        QTest::qWait(200);
        QCOMPARE(deckShows(f->written).value(2), pictures()[2]); // the new page's picture, not the old one put back
    }
    void navigationKeysWorkOnPressOnlyAndOnTheLargeCell()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, false)); // a stray release
        QCOMPARE(svc->currentPage(), QString("a"));
        world.last()->inject(keyReport(0, true));
        QCOMPARE(svc->currentPage(), QString("b"));
        world.last()->inject(keyReport(13, true)); // goto a
        QCOMPARE(svc->currentPage(), QString("a"));
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(1, true)); // prev
        QCOMPARE(svc->currentPage(), QString("a"));
    }
    void aHeldKeyIsLetGoWhenThePageChanges()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(3, true)); // hold F9
        QVERIFY(sender.down().contains(KEY_F9));
        world.last()->inject(keyReport(0, true)); // next page while it is held
        QVERIFY(sender.down().isEmpty());
    }
    void aKeyThatIsHeldAcrossAPageChangeIsNotRepeatedByTheNewPage()
    {
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), twoPageProfile()));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        world.last()->inject(keyReport(0, false));
        const auto before = sender.events.size();
        world.last()->inject(keyReport(1, true)); // prev: back to a
        world.last()->inject(keyReport(1, false));
        QCOMPARE(sender.events.size(), before);
        QCOMPARE(svc->currentPage(), QString("a"));
    }

    void aNotificationKeyReachesTheNotifierAndNothingIsTyped()
    {
        QList<std::pair<QString, QString>> shown;
        actions->engine()->setNotifier([&shown](const QString &title, const QString &body) {
            shown.append({title, body});
            return true;
        }); // never the real service from a test
        DeckSettings s;
        DeckKeySpec k;
        k.index = 6;
        k.action = *Action::fromNotifyText(QStringLiteral("Build done | passed"));
        s.page = {k};
        saveFile(s);
        connectDevice();
        world.last()->inject(keyReport(6, true));
        world.last()->inject(keyReport(6, false));
        QCOMPARE(shown, (QList<std::pair<QString, QString>>{{QStringLiteral("Build done"), QStringLiteral("passed")}}));
        QVERIFY(sender.events.isEmpty());
        QVERIFY(actions->error().isEmpty());
    }
    void aKeyPressRunsTheActionFromTheSavedFile()
    {
        saveFile(withActions({{2, keysAction({KEY_LEFTCTRL, KEY_Z})}}));
        connectDevice();
        world.last()->inject(keyReport(2, true));
        QCOMPARE(sender.events, (Events{{KEY_LEFTCTRL, true}, {KEY_Z, true}, {KEY_Z, false}, {KEY_LEFTCTRL, false}}));
    }
    void theLargeCellCanHaveAnAction()
    {
        saveFile(withActions({{13, keysAction({KEY_F5})}}));
        connectDevice();
        world.last()->inject(keyReport(13, true));
        QCOMPARE(sender.events, (Events{{KEY_F5, true}, {KEY_F5, false}}));
    }
    void keysWithoutAnActionDoNothing()
    {
        saveFile(withActions({{2, keysAction({KEY_A})}}));
        connectDevice();
        world.last()->inject(keyReport(3, true));
        world.last()->inject(keyReport(3, false));
        QVERIFY(sender.events.isEmpty());
    }
    void withNoFileNothingHappens()
    {
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.events.isEmpty());
    }
    void anUpdateTakesEffectAtOnce()
    {
        connectDevice();
        world.last()->inject(keyReport(1, true));
        QVERIFY(sender.events.isEmpty());
        QVERIFY(svc->updateSettings(withActions({{1, keysAction({KEY_B})}})));
        world.last()->inject(keyReport(1, true));
        QCOMPARE(sender.events, (Events{{KEY_B, true}, {KEY_B, false}}));
    }
    void anExternalEditOfTheFileTakesEffect()
    {
        connectDevice();
        saveFile(withActions({{4, keysAction({KEY_C})}}));
        QTRY_VERIFY(svc->settings().page.size() == 1);
        world.last()->inject(keyReport(4, true));
        QCOMPARE(sender.events, (Events{{KEY_C, true}, {KEY_C, false}}));
    }
    void aHeldKeyIsReleasedWhenTheKeyComesUp()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        world.last()->inject(keyReport(0, false));
        QVERIFY(sender.down().isEmpty());
    }
    void unpluggingReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT, KEY_SPACE}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(!sender.down().isEmpty());
        world.last()->unplug();
        QVERIFY(sender.down().isEmpty());
    }
    void stoppingTheServiceReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTALT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        svc->stop();
        QVERIFY(sender.down().isEmpty());
    }
    void changingTheSettingsReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTCTRL}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(svc->updateSettings(withActions({{0, keysAction({KEY_A})}})));
        QVERIFY(sender.down().isEmpty());
    }
    void aSettingThatDoesNotTouchTheActionsDoesNotLetGoOfAHeldKey()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        DeckSettings s = svc->settings();
        s.brightness = 40; // only the brightness changes
        QVERIFY(svc->updateSettings(s));
        QVERIFY(sender.down().contains(KEY_LEFTSHIFT));
        world.last()->inject(keyReport(0, false));
        QVERIFY(sender.down().isEmpty());
    }
    void actionsComeBackAfterAReplug()
    {
        saveFile(withActions({{1, keysAction({KEY_D})}}));
        connectDevice();
        world.last()->unplug();
        world.paths = {};
        svc->manager()->scanNow();
        world.paths = {"/dev/hidraw15"};
        svc->manager()->scanNow();
        QCOMPARE(svc->manager()->state(), DeckManager::Connected);
        sender.events.clear();
        world.last()->inject(keyReport(1, true));
        QCOMPARE(sender.events, (Events{{KEY_D, true}, {KEY_D, false}}));
    }
    void aSenderThatCannotWorkIsReported()
    {
        sender.up = false;
        saveFile(withActions({{0, keysAction({KEY_A})}}));
        QSignalSpy err(actions, &DeckActions::errorChanged);
        connectDevice();
        world.last()->inject(keyReport(0, true));
        QVERIFY(sender.events.isEmpty());
        QCOMPARE(actions->error(), QStringLiteral("no uinput here"));
        QCOMPARE(err.count(), 1);
    }
    void destroyingTheGlueReleasesWhatIsHeld()
    {
        saveFile(withActions({{0, keysAction({KEY_LEFTSHIFT}, true)}}));
        connectDevice();
        world.last()->inject(keyReport(0, true));
        delete actions;
        actions = nullptr;
        QVERIFY(sender.down().isEmpty());
    }
};

QTEST_MAIN(TstDeckActions)
#include "tst_deckactions.moc"
