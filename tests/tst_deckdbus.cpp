// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckactions.h"
#include "deckdbus.h"
#include "deckworld.h"
#include "fakeobs.h"
#include "obsactions.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

constexpr auto Service = "org.kde.kdeck";
constexpr auto Path = "/KDeck";
constexpr auto Iface = "org.kde.kdeck.Daemon";

// Listens for PropertiesChanged on the client connection.
struct Changes : QObject {
    Q_OBJECT
public:
    QStringList names;
    int count = 0;
public Q_SLOTS:
    void onChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
    {
        if (iface != QLatin1String(Iface))
            return;
        ++count;
        names += changed.keys();
    }
};

struct BrokenSender : InputSender {
    bool available() override { return false; }
    QString error() const override { return QStringLiteral("Cannot open /dev/uinput: test"); }
    void press(int) override {}
    void release(int) override {}
};

struct Keys : QObject {
    Q_OBJECT
public:
    QList<QPair<int, bool>> got;
public Q_SLOTS:
    void onKey(int index, bool pressed) { got.append({index, pressed}); }
};

struct Looks : QObject {
    Q_OBJECT
public:
    QList<std::tuple<QString, int, int>> got;
public Q_SLOTS:
    void onLook(const QString &page, int index, int look) { got.append({page, index, look}); }
};

DeckProfile threePages()
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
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

class TstDeckDBus : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    World m_world;
    DeckService *m_svc = nullptr;
    DeckDBus *m_bus = nullptr;
    ObsActions *m_obs = nullptr;
    QDBusConnection m_client{QStringLiteral("unconnected")};
    Changes m_changes;

    // Calls over the bus from a second connection, spinning the event loop while the service answers.
    QDBusMessage call(const QDBusMessage &msg)
    {
        QDBusPendingCall p = m_client.asyncCall(msg, 10000);
        QDBusPendingCallWatcher w(p);
        QSignalSpy done(&w, &QDBusPendingCallWatcher::finished);
        if (!done.wait(10000) && done.isEmpty())
            return QDBusMessage::createError(QDBusError::Timeout, "timeout");
        return p.reply();
    }
    QDBusMessage method(const char *name, const QVariantList &args = {})
    {
        auto m = QDBusMessage::createMethodCall(Service, Path, Iface, name);
        m.setArguments(args);
        return call(m);
    }
    QVariant prop(const char *name)
    {
        auto m = QDBusMessage::createMethodCall(Service, Path, "org.freedesktop.DBus.Properties", "Get");
        m.setArguments({QString(Iface), QString(name)});
        const auto r = call(m);
        return r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).value<QDBusVariant>().variant() : QVariant();
    }

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
        QVERIFY2(QDBusConnection::sessionBus().isConnected(), "run under dbus-run-session");
        m_client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("client"));
        QVERIFY(m_client.isConnected());
    }
    void init()
    {
        m_world = World();
        m_svc = new DeckService(m_world.hooks(), m_dir.filePath(QString("d%1/deck.json").arg(QTest::currentTestFunction())));
        m_svc->setReloadDelay(20);
        m_bus = new DeckDBus(m_svc);
        QVERIFY(m_bus->registerOn(QDBusConnection::sessionBus(), Service));
        m_changes.names.clear();
        m_changes.count = 0;
        QVERIFY(m_client.connect(Service, Path, "org.freedesktop.DBus.Properties", "PropertiesChanged", &m_changes,
                                 SLOT(onChanged(QString, QVariantMap, QStringList))));
    }
    void cleanup()
    {
        m_client.disconnect(Service, Path, "org.freedesktop.DBus.Properties", "PropertiesChanged", &m_changes,
                            SLOT(onChanged(QString, QVariantMap, QStringList)));
        QDBusConnection::sessionBus().unregisterService(Service);
        delete m_obs;
        m_obs = nullptr;
        delete m_bus;
        delete m_svc;
        m_bus = nullptr;
        m_svc = nullptr;
    }

    // --- surface -----------------------------------------------------------------------
    void theInterfaceIsIntrospectable()
    {
        m_svc->start();
        // what a tool such as qdbus6 or D-Spy asks (asked here through Qt, so no such tool has to be installed)
        const QDBusMessage reply = call(QDBusMessage::createMethodCall(Service, Path, "org.freedesktop.DBus.Introspectable", "Introspect"));
        QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
        const QString out = reply.arguments().value(0).toString();
        QVERIFY2(out.contains("SetBrightness") && out.contains("SetSettings") && out.contains("ApplyNow")
                     && out.contains("KeyEvent") && out.contains("Connected") && out.contains("Settings"),
                 qPrintable(out));
    }
    void theNameCanOnlyBeClaimedOnce()
    {
        DeckDBus second(m_svc);
        QVERIFY(!second.registerOn(QDBusConnection::sessionBus(), Service));
    }

    void aNameOwnedByAnotherProcessIsNotStolenOrFaked()
    {
        QDBusConnection::sessionBus().unregisterService(Service);
        delete m_bus; // frees the object path too
        m_bus = nullptr;
        QVERIFY(m_client.registerService(Service)); // "another process" owns the name now
        DeckDBus mine(m_svc);
        QVERIFY(!mine.registerOn(QDBusConnection::sessionBus(), Service));
        m_client.unregisterService(Service);
    }

    // --- properties ------------------------------------------------------------------------
    void initialProperties()
    {
        m_svc->start();
        QCOMPARE(prop("Connected").toBool(), false);
        QCOMPARE(prop("DevicePath").toString(), QString());
        QCOMPARE(prop("Brightness").toInt(), 86);
        QCOMPARE(prop("LastError").toString(), QString());
        const auto r = DeckStore::parse(prop("Settings").toString().toUtf8());
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.settings == DeckSettings{});
    }
    void aDeviceAppearingIsAnnounced()
    {
        m_svc->start();
        m_world.paths = {"/dev/hidraw15"};
        m_svc->manager()->scanNow();
        QTRY_VERIFY(m_changes.names.contains("Connected"));
        QVERIFY(m_changes.names.contains("DevicePath"));
        QCOMPARE(prop("Connected").toBool(), true);
        QCOMPARE(prop("DevicePath").toString(), QString("/dev/hidraw15"));
    }
    void anUnplugIsAnnounced()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        QTRY_COMPARE(prop("Connected").toBool(), true);
        m_changes.names.clear();
        m_world.last()->unplug();
        QTRY_VERIFY(m_changes.names.contains("Connected"));
        QCOMPARE(prop("Connected").toBool(), false);
    }
    void errorsAreExposedAndAnnounced()
    {
        QFile f(m_dir.filePath("derrorsAreExposedAndAnnounced/deck.json"));
        QVERIFY(QDir().mkpath(m_dir.filePath("derrorsAreExposedAndAnnounced")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{broken");
        f.close();
        m_svc->start();
        QTRY_VERIFY(m_changes.names.contains("LastError"));
        QVERIFY(prop("LastError").toString().contains("deck.json"));
    }

    void clearingTheErrorIsAnnouncedToo()
    {
        QDir().mkpath(m_dir.filePath("dclearingTheErrorIsAnnouncedToo"));
        QFile f(m_dir.filePath("dclearingTheErrorIsAnnouncedToo/deck.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{broken");
        f.close();
        m_svc->start();
        QTRY_VERIFY(!prop("LastError").toString().isEmpty());
        m_changes.names.clear();
        DeckSettings e;
        e.brightness = 61;
        QVERIFY(DeckStore::save(m_dir.filePath("dclearingTheErrorIsAnnouncedToo/deck.json"), e));
        QTRY_VERIFY(m_changes.names.contains("LastError"));
        QCOMPARE(prop("LastError").toString(), QString());
        QCOMPARE(prop("Brightness").toInt(), 61);
    }
    void aFailedSaveIsAFailedErrorNotInvalidArgs()
    {
        auto *svc = new DeckService(m_world.hooks(), "/proc/nonexistent/deck.json");
        DeckDBus bus(svc);
        QDBusConnection::sessionBus().unregisterService(Service);
        delete m_bus; // free the name and the object path for this one
        m_bus = nullptr;
        QVERIFY(bus.registerOn(QDBusConnection::sessionBus(), Service));
        const auto r = method("SetBrightness", {10});
        QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.Failed"));
        const auto p = method("SetProfile", {QString::fromUtf8(DeckStore::serializeProfile(threePages()))});
        QCOMPARE(p.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(p.errorName(), QString("org.freedesktop.DBus.Error.Failed"));
        QDBusConnection::sessionBus().unregisterService(Service);
        delete svc;
    }

    // --- actions ---------------------------------------------------------------------------------
    void withoutAnActionEngineTheActionsErrorIsEmpty()
    {
        m_svc->start();
        QCOMPARE(prop("ActionsError").toString(), QString());
    }
    void anActionThatCannotRunIsExposedAndAnnounced()
    {
        BrokenSender broken;
        DeckActions actions(m_svc, &broken);
        m_bus->setActions(&actions);
        Action a;
        a.type = Action::Keys;
        a.keys = {30};
        DeckSettings s;
        s.page = {{0, {}, {}, a}};
        QVERIFY(m_svc->updateSettings(s));
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        QTRY_COMPARE(prop("Connected").toBool(), true);
        m_changes.names.clear();
        m_world.last()->inject(keyReport(0, true));
        QTRY_VERIFY(m_changes.names.contains("ActionsError"));
        QCOMPARE(prop("ActionsError").toString(), QString("Cannot open /dev/uinput: test"));
        m_bus->setActions(nullptr);
    }

    // --- methods -----------------------------------------------------------------------------
    void setBrightnessAppliesAndAnnounces()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        QTRY_COMPARE(prop("Connected").toBool(), true);
        m_changes.names.clear();
        const auto r = method("SetBrightness", {30});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(r.arguments().value(0).toBool(), true);
        QCOMPARE(m_svc->settings().brightness, 30);
        QCOMPARE(prop("Brightness").toInt(), 30);
        QTRY_VERIFY(m_changes.names.contains("Brightness"));
        QVERIFY(m_changes.names.contains("Settings"));
        QCOMPARE(m_world.last()->written.last().mid(8, 2), QByteArray("30"));
    }
    void anOutOfRangeBrightnessIsADBusError()
    {
        m_svc->start();
        for (int bad : {-1, 101}) {
            const auto r = method("SetBrightness", {bad});
            QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
            QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
            QVERIFY(!r.errorMessage().isEmpty());
        }
        QCOMPARE(m_svc->settings().brightness, 86);
    }
    void setSettingsTakesTheFileFormat()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        QTRY_COMPARE(prop("Connected").toBool(), true);
        DeckSettings s;
        s.brightness = 12;
        s.page = {{3, "Hi", {}}};
        const auto r = method("SetSettings", {QString::fromUtf8(DeckStore::serialize(s))});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QVERIFY(m_svc->settings() == s);
        QVERIFY(DeckStore::parse(prop("Settings").toString().toUtf8()).settings == s);
    }
    void setSettingsRefusesBadInputWithAnExplanation()
    {
        m_svc->start();
        const auto bad = method("SetSettings", {QString("{nope")});
        QCOMPARE(bad.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(bad.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
        QVERIFY(!bad.errorMessage().isEmpty());
        const auto dup = method("SetSettings", {QString(R"({"version":1,"page":[{"index":1},{"index":1}]})")});
        QCOMPARE(dup.type(), QDBusMessage::ErrorMessage);
        QVERIFY(dup.errorMessage().contains("twice"));
        QVERIFY(m_svc->settings() == DeckSettings{});
    }
    void applyNowResendsToTheDevice()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        QTRY_COMPARE(prop("Connected").toBool(), true);
        const int before = int(m_world.last()->written.size());
        const auto r = method("ApplyNow");
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QVERIFY(m_world.last()->written.size() > before);
    }

    // --- pages ----------------------------------------------------------------------------------
    void theProfileAndTheCurrentPageAreProperties()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dtheProfileAndTheCurrentPageAreProperties/deck.json"), threePages()));
        m_svc->start();
        QCOMPARE(prop("CurrentPage").toString(), QString("a"));
        const auto r = DeckStore::parseProfile(prop("Profile").toString().toUtf8());
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile == threePages());
        QCOMPARE(prop("Settings").toString().contains("\"A\""), true); // Settings = the current page
    }
    void goToPageChangesThePageAndAnnouncesIt()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dgoToPageChangesThePageAndAnnouncesIt/deck.json"), threePages()));
        m_svc->start();
        const auto r = method("GoToPage", {QString("c")});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(r.arguments().value(0).toBool(), true);
        QCOMPARE(m_svc->currentPage(), QString("c"));
        QCOMPARE(prop("CurrentPage").toString(), QString("c"));
        QTRY_VERIFY(m_changes.names.contains("CurrentPage"));
        QTRY_VERIFY(m_changes.names.contains("Settings")); // what the deck shows changed too
        // goto forgets folders: there is nothing to go back to
        QVERIFY(!method("Navigate", {QString("back"), QString()}).arguments().value(0).toBool());
        QCOMPARE(m_svc->currentPage(), QString("c"));
    }
    void theFocusedWindowReportedOverTheBusSwitchesThePage()
    {
        DeckProfile p = threePages();
        p.apps = {{"org.kde.kdenlive", {}, "c"}};
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dtheFocusedWindowReportedOverTheBusSwitchesThePage/deck.json"), p));
        m_svc->setWindowDelay(5);
        m_svc->start();
        QCOMPARE(m_svc->currentPage(), QString("a"));
        // what data/kdeck-tracker.js sends: desktop file, window class, caption
        const auto r = method("ActiveWindowChanged", {QString("org.kde.kdenlive"), QString("kdenlive"), QString("Project - Kdenlive")});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(m_svc->currentPage(), QString("c"));
        QTRY_VERIFY(m_changes.names.contains("CurrentPage"));
        method("ActiveWindowChanged", {QString("org.kde.kate"), QString("kate"), QString("x")});
        QTRY_COMPARE(m_svc->currentPage(), QString("a"));
    }
    void goToPageRefusesAnUnknownPage()
    {
        m_svc->start();
        const auto r = method("GoToPage", {QString("ghost")});
        QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
        QVERIFY(r.errorMessage().contains("ghost"));
    }
    void goToThePageWeAreOnIsFine()
    {
        m_svc->start();
        const auto r = method("GoToPage", {QString("main")});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(r.arguments().value(0).toBool(), true); // nothing moved, and that is fine
    }
    void navigateRunsPageActions()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dnavigateRunsPageActions/deck.json"), threePages()));
        m_svc->start();
        auto moved = [&](const char *op, const QString &page = {}) {
            const auto r = method("Navigate", {QString(op), page});
            [&] { QCOMPARE(r.type(), QDBusMessage::ReplyMessage); }();
            return r.arguments().value(0).toBool();
        };
        QVERIFY(moved("next"));
        QCOMPARE(m_svc->currentPage(), QString("b"));
        QVERIFY(moved("prev"));
        QCOMPARE(m_svc->currentPage(), QString("a"));
        QVERIFY(!moved("prev")); // already on the first page: nothing moved
        QVERIFY(moved("folder", "c"));
        QCOMPARE(m_svc->currentPage(), QString("c"));
        QVERIFY(moved("back"));
        QCOMPARE(m_svc->currentPage(), QString("a")); // where the folder was opened, not the page before c
        QVERIFY(!moved("back"));
        QVERIFY(moved("goto", "c"));
        QCOMPARE(m_svc->currentPage(), QString("c"));
    }
    void navigateRefusesWhatItCannotUse()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dnavigateRefusesWhatItCannotUse/deck.json"), threePages()));
        m_svc->start();
        for (const QVariantList &args : {QVariantList{QString("teleport"), QString()}, QVariantList{QString("goto"), QString()},
                                         QVariantList{QString("folder"), QString("ghost")}, QVariantList{QString("next"), QString("a")}}) {
            const auto r = method("Navigate", args);
            QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
            QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
        }
        QCOMPARE(m_svc->currentPage(), QString("a"));
    }
    void setProfileTakesTheFileFormat()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        QTRY_COMPARE(prop("Connected").toBool(), true);
        const auto r = method("SetProfile", {QString::fromUtf8(DeckStore::serializeProfile(threePages()))});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QVERIFY(m_svc->profile() == threePages());
        QTRY_VERIFY(m_changes.names.contains("Profile"));
    }
    void setProfileRefusesBadInputWithAnExplanation()
    {
        m_svc->start();
        const auto bad = method("SetProfile", {QString("{nope")});
        QCOMPARE(bad.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(bad.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
        const auto dangling = method("SetProfile", {QString(R"({"version":2,"pages":[{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"goto","page":"zz"}}]}]})")});
        QCOMPARE(dangling.type(), QDBusMessage::ErrorMessage);
        QVERIFY(dangling.errorMessage().contains("zz"));
        QVERIFY(m_svc->profile() == DeckStore::defaultProfile());
    }
    void setSettingsEditsTheCurrentPageOnly()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dsetSettingsEditsTheCurrentPageOnly/deck.json"), threePages()));
        m_svc->start();
        method("GoToPage", {QString("b")});
        DeckSettings s = m_svc->settings();
        s.page = {{4, "New", {}}};
        const auto r = method("SetSettings", {QString::fromUtf8(DeckStore::serialize(s))});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(m_svc->profile().pages[1].keys[0].text, QString("New"));
        QCOMPARE(m_svc->profile().pages[0].keys[0].text, QString("A"));
    }
    void profileChangesAreAnnouncedWhenAnotherPageIsEdited()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dprofileChangesAreAnnouncedWhenAnotherPageIsEdited/deck.json"), threePages()));
        m_svc->start();
        DeckProfile p = threePages();
        p.pages[2].keys[0].text = "Sea";
        QVERIFY(m_svc->updateProfile(p));
        QTRY_VERIFY(m_changes.names.contains("Profile"));
        QVERIFY(!m_changes.names.contains("CurrentPage"));
    }

    // --- the looks of a key ---------------------------------------------------------------------------------------
    DeckProfile withLooks()
    {
        DeckProfile p = threePages();
        p.pages[0].keys[0].looks = {{"A2", {}}, {"A3", {}}};
        p.pages[1].keys[0].looks = {{"B2", {}}};
        return p;
    }
    void setKeyLookChangesWhatTheKeyShowsAndKeyLookReadsItBack()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("dsetKeyLookChangesWhatTheKeyShowsAndKeyLookReadsItBack/deck.json"), withLooks()));
        m_svc->start();
        QCOMPARE(method("KeyLook", {QString("a"), 0}).arguments().value(0).toInt(), 0);
        const auto r = method("SetKeyLook", {QString("a"), 0, 2});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(r.arguments().value(0).toBool(), true);
        QCOMPARE(m_svc->keyLook("a", 0), 2);
        QCOMPARE(method("KeyLook", {QString("a"), 0}).arguments().value(0).toInt(), 2);
        // the profile and the settings that a script reads are the key's own, never the look that shows
        const auto prof = DeckStore::parseProfile(prop("Profile").toString().toUtf8());
        QVERIFY(prof.ok());
        QCOMPARE(prof.profile.pages[0].keys[0].text, QString("A"));
        const auto seen = DeckStore::parse(prop("Settings").toString().toUtf8());
        QVERIFY(seen.ok());
        QCOMPARE(seen.settings.page[0].text, QString("A")); // its own look, with the list of looks beside it
        QCOMPARE(seen.settings.page[0].looks.size(), 2);
        QCOMPARE(m_svc->manager()->settings().page[0].text, QString("A3")); // that is what the deck is given
    }
    void aLookIsAnnouncedWithItsPageAndKey()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("daLookIsAnnouncedWithItsPageAndKey/deck.json"), withLooks()));
        m_svc->start();
        Looks looks;
        QVERIFY(m_client.connect(Service, Path, Iface, "KeyLookChanged", &looks, SLOT(onLook(QString, int, int))));
        prop("Connected");
        method("SetKeyLook", {QString("a"), 0, 1});
        method("SetKeyLook", {QString("a"), 0, 1}); // the same: nothing to announce
        method("SetKeyLook", {QString("b"), 0, 1}); // a page that is not showing is announced too
        QTRY_COMPARE(looks.got.size(), 2);
        QCOMPARE(looks.got[0], std::make_tuple(QString("a"), 0, 1));
        QCOMPARE(looks.got[1], std::make_tuple(QString("b"), 0, 1));
        m_client.disconnect(Service, Path, Iface, "KeyLookChanged", &looks, SLOT(onLook(QString, int, int)));
    }
    void aLookThatCannotBeSetIsRefusedWithAReason()
    {
        QVERIFY(DeckStore::saveProfile(m_dir.filePath("daLookThatCannotBeSetIsRefusedWithAReason/deck.json"), withLooks()));
        m_svc->start();
        struct Bad {
            QString page;
            int index, look;
            const char *mentions;
        };
        for (const Bad &b : {Bad{"ghost", 0, 1, "ghost"}, Bad{"a", 9, 1, "key"}, Bad{"a", 0, 3, "look"}, Bad{"a", 0, -1, "look"}, Bad{"c", 0, 1, "has no looks"}}) {
            const auto r = method("SetKeyLook", {b.page, b.index, b.look});
            QVERIFY2(r.type() == QDBusMessage::ErrorMessage, qPrintable(b.page));
            QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
            QVERIFY2(r.errorMessage().contains(b.mentions), qPrintable(r.errorMessage()));
        }
        QCOMPARE(m_svc->keyLook("a", 0), 0);
    }
    void keyLookOfAnythingThatIsNotThereIsTheFirst()
    {
        m_svc->start();
        const auto r = method("KeyLook", {QString("ghost"), 5});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(r.arguments().value(0).toInt(), 0);
    }

    // --- OBS ------------------------------------------------------------------------------------------------------------
    // The connection to OBS Studio as the control panel sees it: a status, why, where, and whether there is a password (never the
    // password itself).
    void withoutObsTheObsPropertiesAreQuietAndSettingItSaysWhy()
    {
        QCOMPARE(prop("ObsStatus").toString(), QString("stopped"));
        QCOMPARE(prop("ObsError").toString(), QString());
        QCOMPARE(prop("ObsHost").toString(), QString("127.0.0.1"));
        QCOMPARE(prop("ObsPort").toInt(), 4455);
        QCOMPARE(prop("ObsHasPassword").toBool(), false);
        const auto r = method("SetObsConnection", {QString("h"), 4455, QString(), false});
        QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
    }
    void theObsConnectionIsSetOverTheBusAndTheSecretNeverComesBack()
    {
        const QString file = m_dir.filePath("obs-dbus.json");
        FakeObs obs;
        m_obs = new ObsActions(m_svc, file, nowhere());
        m_bus->setObs(m_obs);
        QCOMPARE(prop("ObsStatus").toString(), QString("stopped")); // nothing wants OBS yet
        const auto r = method("SetObsConnection", {QString("127.0.0.1"), int(obs.port()), QString("hunter2"), false});
        QCOMPARE(r.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(r.arguments().value(0).toBool(), true);
        QCOMPARE(prop("ObsHost").toString(), QString("127.0.0.1"));
        QCOMPARE(prop("ObsPort").toInt(), int(obs.port()));
        QCOMPARE(prop("ObsHasPassword").toBool(), true);
        QTRY_VERIFY(m_changes.names.contains("ObsStatus"));
        // the fake wants no password: the client sent none to prove, and OBS let it in
        QTRY_COMPARE(prop("ObsStatus").toString(), QString("connected"));
        QCOMPARE(prop("ObsError").toString(), QString());
        // nowhere on the bus is the password
        QVERIFY(!prop("Profile").toString().contains("hunter2"));
        QVERIFY(!prop("Settings").toString().contains("hunter2"));
        QVERIFY(!prop("ObsError").toString().contains("hunter2"));
        // it is in the file, which only its owner can read
        bool exists = false;
        QString err;
        QCOMPARE(ObsSettings::load(file, &exists, &err).password, QString("hunter2"));
        QVERIFY(!(QFile::permissions(file) & (QFile::ReadGroup | QFile::ReadOther)));
    }
    void keepingThePasswordWhenOnlyTheAddressChanges()
    {
        const QString file = m_dir.filePath("obs-keep.json");
        FakeObs obs;
        m_obs = new ObsActions(m_svc, file, nowhere());
        m_bus->setObs(m_obs);
        QVERIFY(method("SetObsConnection", {QString("127.0.0.1"), int(obs.port()), QString("first"), false}).arguments().value(0).toBool());
        // the panel cannot show the password, so it asks to keep it: the value given is then ignored
        QVERIFY(method("SetObsConnection", {QString("localhost"), int(obs.port()), QString("ignored"), true}).arguments().value(0).toBool());
        QCOMPARE(prop("ObsHost").toString(), QString("localhost"));
        bool exists = false;
        QString err;
        QCOMPARE(ObsSettings::load(file, &exists, &err).password, QString("first"));
        // and without keeping, an empty one removes it
        QVERIFY(method("SetObsConnection", {QString("localhost"), int(obs.port()), QString(), false}).arguments().value(0).toBool());
        QCOMPARE(prop("ObsHasPassword").toBool(), false);
        QCOMPARE(ObsSettings::load(file, &exists, &err).password, QString());
    }
    void aConnectionThatCannotBeUsedIsRefusedWithAReason()
    {
        const QString file = m_dir.filePath("obs-bad.json");
        m_obs = new ObsActions(m_svc, file, nowhere());
        m_bus->setObs(m_obs);
        struct Bad {
            QString host;
            int port;
            const char *mentions;
        };
        for (const Bad &b : {Bad{"bad host", 4455, "host"}, Bad{"h", 0, "port"}, Bad{"h", 70000, "port"}, Bad{"h", -1, "port"}, Bad{"", 4455, "host"}}) {
            const auto r = method("SetObsConnection", {b.host, b.port, QString(), false});
            QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
            QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
            QVERIFY2(r.errorMessage().contains(b.mentions, Qt::CaseInsensitive), qPrintable(r.errorMessage()));
        }
        QVERIFY(!QFile::exists(file));
        QCOMPARE(prop("ObsHost").toString(), QString("127.0.0.1")); // nothing changed
    }
    // The lists the panel's choosers show: OBS's scenes, inputs, ... asked of OBS. The reply is delayed, so a slow OBS never holds the bus.
    void whatOBSHasIsListedOverTheBusWithoutHoldingItUp()
    {
        const QString file = m_dir.filePath("obs-lists.json");
        FakeObs obs;
        obs.setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            if (type == "GetSceneList")
                a.data = {{"scenes", QJsonArray{QJsonObject{{"sceneName", "Talk"}, {"sceneIndex", 1}}, QJsonObject{{"sceneName", "Game"}, {"sceneIndex", 0}}}}};
            if (type == "GetProfileList")
                a.data = {{"currentProfileName", "Main"}, {"profiles", QJsonArray{"Main", "Other"}}};
            return a;
        });
        obs.delay("GetProfileList", 500);
        m_obs = new ObsActions(m_svc, file, nowhere());
        m_obs->client()->setTimings(20, 80, 400, 2000);
        m_bus->setObs(m_obs);
        QVERIFY(method("SetObsConnection", {QString("127.0.0.1"), int(obs.port()), QString(), false}).arguments().value(0).toBool());
        QTRY_COMPARE(prop("ObsStatus").toString(), QString("connected"));
        const auto scenes = method("ObsList", {QString("scenes"), QString()});
        QCOMPARE(scenes.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(scenes.arguments().value(0).toStringList(), (QStringList{"Game", "Talk"}));
        // a slow answer is waited for off the bus: it keeps answering meanwhile
        auto slow = QDBusMessage::createMethodCall(Service, Path, Iface, "ObsList");
        slow.setArguments({QString("profiles"), QString()});
        QDBusPendingCall pending = m_client.asyncCall(slow, 10000);
        QDBusPendingCallWatcher watcher(pending);
        QElapsedTimer clock;
        clock.start();
        QCOMPARE(prop("ObsStatus").toString(), QString("connected")); // the bus is not held up
        QVERIFY2(clock.elapsed() < 300, qPrintable(QString::number(clock.elapsed())));
        QSignalSpy done(&watcher, &QDBusPendingCallWatcher::finished);
        QVERIFY(done.wait(5000) || !done.isEmpty());
        QVERIFY(clock.elapsed() >= 400); // it came after OBS answered
        QDBusPendingReply<QStringList> reply = pending;
        QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
        QCOMPARE(reply.value(), (QStringList{"Main", "Other"}));
    }
    void aListThatCannotBeMadeIsRefusedWithAReason()
    {
        // no OBS part at all
        auto r = method("ObsList", {QString("scenes"), QString()});
        QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.NotSupported"));
        m_obs = new ObsActions(m_svc, m_dir.filePath("obs-lists2.json"), nowhere());
        m_bus->setObs(m_obs);
        r = method("ObsList", {QString("sandwiches"), QString()});
        QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
        QVERIFY2(r.errorMessage().contains("sandwiches"), qPrintable(r.errorMessage()));
        r = method("ObsList", {QString("sources"), QString("  ")});
        QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.InvalidArgs"));
        QVERIFY2(r.errorMessage().contains("scene", Qt::CaseInsensitive), qPrintable(r.errorMessage()));
        // OBS not connected: why
        r = method("ObsList", {QString("scenes"), QString()});
        QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(r.errorName(), QString("org.freedesktop.DBus.Error.Failed"));
        QVERIFY2(r.errorMessage().contains("OBS"), qPrintable(r.errorMessage()));
    }
    void aWrongPasswordShowsAsThatOnTheStatus()
    {
        const QString file = m_dir.filePath("obs-wrong.json");
        FakeObs obs;
        obs.requirePassword("salt", "challenge", "something else");
        m_obs = new ObsActions(m_svc, file, nowhere());
        m_bus->setObs(m_obs);
        QVERIFY(method("SetObsConnection", {QString("127.0.0.1"), int(obs.port()), QString("wrong"), false}).arguments().value(0).toBool());
        QTRY_COMPARE(prop("ObsStatus").toString(), QString("authfailed"));
        QVERIFY(prop("ObsError").toString().contains("password", Qt::CaseInsensitive));
    }

    // --- key events -----------------------------------------------------------------------------
    void keyEventsBecomeSignals()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        Keys keys;
        QVERIFY(m_client.connect(Service, Path, Iface, "KeyEvent", &keys, SLOT(onKey(int, bool))));
        prop("Connected"); // a round trip on the same connection: the bus has the match rule before we inject
        m_world.last()->inject(keyReport(4, true));
        m_world.last()->inject(keyReport(4, false));
        m_world.last()->inject(keyReport(13, true));
        QTRY_COMPARE(keys.got.size(), 3);
        QCOMPARE(keys.got[0], qMakePair(4, true));
        QCOMPARE(keys.got[1], qMakePair(4, false));
        QCOMPARE(keys.got[2], qMakePair(13, true));
        m_client.disconnect(Service, Path, Iface, "KeyEvent", &keys, SLOT(onKey(int, bool)));
    }
};

QTEST_MAIN(TstDeckDBus)
#include "tst_deckdbus.moc"
