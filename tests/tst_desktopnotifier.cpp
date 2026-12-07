// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The built-in notification action, against a stand-in for the desktop's notification service on a private bus.
#include "deckactions.h"
#include "deckworld.h"
#include "desktopnotifier.h"

#include <QDBusConnection>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
constexpr auto Service = "org.freedesktop.Notifications";

struct Got {
    QString app, icon, summary, body;
    uint replaces = 99;
    QStringList actions;
    QVariantMap hints;
    int timeout = 0;
};

struct QuietSender : InputSender {
    bool available() override { return true; }
    QString error() const override { return QString(); }
    void press(int) override {}
    void release(int) override {}
};

// What a notification daemon exposes: Notify() with the standard signature, returning an id.
class FakeNotificationService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QList<Got> got;
public Q_SLOTS:
    uint Notify(const QString &app, uint replaces, const QString &icon, const QString &summary, const QString &body, const QStringList &actions,
                const QVariantMap &hints, int timeout)
    {
        got.append({app, icon, summary, body, replaces, actions, hints, timeout});
        Q_EMIT received();
        return 7;
    }
Q_SIGNALS:
    void received();
};
} // namespace

class TstDesktopNotifier : public QObject
{
    Q_OBJECT
    QDBusConnection m_client{QStringLiteral("unconnected")};

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY2(QDBusConnection::sessionBus().isConnected(), "run under dbus-run-session");
        m_client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("notifier-client"));
        QVERIFY(m_client.isConnected());
    }
    void withoutANotificationServiceItReportsFailure()
    {
        QVERIFY(!showDesktopNotification(QStringLiteral("Hi"), QStringLiteral("there"), m_client));
    }
    void aNotificationReachesTheServiceWithTheStandardArguments()
    {
        FakeNotificationService svc;
        QVERIFY(QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/freedesktop/Notifications"), &svc, QDBusConnection::ExportAllSlots));
        QVERIFY(QDBusConnection::sessionBus().registerService(Service));
        QSignalSpy spy(&svc, &FakeNotificationService::received);
        QVERIFY(showDesktopNotification(QStringLiteral("Build done"), QStringLiteral("All tests passed"), m_client));
        QTRY_COMPARE(spy.count(), 1);
        const Got g = svc.got.first();
        QCOMPARE(g.app, QStringLiteral("Kulanzi"));
        QCOMPARE(g.summary, QStringLiteral("Build done"));
        QCOMPARE(g.body, QStringLiteral("All tests passed"));
        QCOMPARE(g.replaces, 0u); // always a new notification
        QCOMPARE(g.timeout, -1);  // the server's default
        QVERIFY(g.actions.isEmpty());
        QVERIFY(!g.icon.isEmpty());
        QCOMPARE(g.hints.value(QStringLiteral("desktop-entry")).toString(), QStringLiteral("org.kde.kulanzi"));
        // a title alone is fine
        QVERIFY(showDesktopNotification(QStringLiteral("Just a title"), QString(), m_client));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(svc.got.last().body, QString());
        QDBusConnection::sessionBus().unregisterService(Service);
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/org/freedesktop/Notifications"));
    }
    // The whole path: a key of the (fake) deck, the daemon's own default notifier, the (fake) notification service.
    void aKeyOnTheDeckShowsANotificationThroughTheDefaultNotifier()
    {
        FakeNotificationService svc;
        QVERIFY(QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/freedesktop/Notifications"), &svc, QDBusConnection::ExportAllSlots));
        QVERIFY(QDBusConnection::sessionBus().registerService(Service));
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
        QTemporaryDir dir;
        DeckProfile p = DeckStore::defaultProfile();
        DeckKeySpec k;
        k.index = 3;
        k.action = *Action::fromNotifyText(QStringLiteral("Hello from the deck | it works"));
        p.pages[0].keys = {k};
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), p));
        World world;
        world.paths = {"/dev/hidraw15"};
        QuietSender sender;
        DeckService service(world.hooks(), dir.filePath("deck.json"));
        DeckActions actions(&service, &sender);
        service.start();
        QSignalSpy spy(&svc, &FakeNotificationService::received);
        world.last()->inject(keyReport(3, true));
        world.last()->inject(keyReport(3, false));
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(svc.got.first().summary, QStringLiteral("Hello from the deck"));
        QCOMPARE(svc.got.first().body, QStringLiteral("it works"));
        QVERIFY(actions.error().isEmpty());
        service.stop();
        QDBusConnection::sessionBus().unregisterService(Service);
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/org/freedesktop/Notifications"));
    }
    void withNoServiceTheKeyReportsWhyInsteadOfFailingSilently()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
        QTemporaryDir dir;
        DeckProfile p = DeckStore::defaultProfile();
        DeckKeySpec k;
        k.index = 3;
        k.action = *Action::fromNotifyText(QStringLiteral("Nobody is listening"));
        p.pages[0].keys = {k};
        QVERIFY(DeckStore::saveProfile(dir.filePath("deck.json"), p));
        World world;
        world.paths = {"/dev/hidraw15"};
        QuietSender sender;
        DeckService service(world.hooks(), dir.filePath("deck.json"));
        DeckActions actions(&service, &sender);
        service.start();
        world.last()->inject(keyReport(3, true));
        QVERIFY(actions.error().contains(QStringLiteral("notification")));
        service.stop();
    }
    void aServiceThatDisappearsIsReportedAgain()
    {
        {
            FakeNotificationService svc;
            QVERIFY(QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/freedesktop/Notifications"), &svc, QDBusConnection::ExportAllSlots));
            QVERIFY(QDBusConnection::sessionBus().registerService(Service));
            QVERIFY(showDesktopNotification(QStringLiteral("x"), QString(), m_client));
            QDBusConnection::sessionBus().unregisterService(Service);
            QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/org/freedesktop/Notifications"));
        }
        QTRY_VERIFY(!showDesktopNotification(QStringLiteral("x"), QString(), m_client));
    }
};

QTEST_GUILESS_MAIN(TstDesktopNotifier)
#include "tst_desktopnotifier.moc"
