// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckactions.h"
#include "deckdbus.h"
#include "deckworld.h"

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

constexpr auto Service = "org.kde.kulanzi";
constexpr auto Path = "/Kulanzi";
constexpr auto Iface = "org.kde.kulanzi.Daemon";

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

} // namespace

class TstDeckDBus : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    World m_world;
    DeckService *m_svc = nullptr;
    DeckDBus *m_bus = nullptr;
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
        delete m_bus;
        delete m_svc;
        m_bus = nullptr;
        m_svc = nullptr;
    }

    // --- surface -----------------------------------------------------------------------
    void theInterfaceIsIntrospectable()
    {
        m_svc->start();
        QProcess p;
        p.start("qdbus6", {Service, Path});
        QTRY_VERIFY2(p.state() == QProcess::NotRunning, "qdbus6 did not finish");
        const QString out = QString::fromUtf8(p.readAllStandardOutput());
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

    // --- key events -----------------------------------------------------------------------------
    void keyEventsBecomeSignals()
    {
        m_world.paths = {"/dev/hidraw15"};
        m_svc->start();
        Keys keys;
        QVERIFY(m_client.connect(Service, Path, Iface, "KeyEvent", &keys, SLOT(onKey(int, bool))));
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
