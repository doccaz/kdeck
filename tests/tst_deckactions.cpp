// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Key events of the deck becoming desktop input, with a fake sender and a fake device.
#include "deckactions.h"
#include "deckworld.h"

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
