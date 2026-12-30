// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "screenlockwatcher.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QSignalSpy>
#include <QTest>

// Stand-in for the screen locker (org.freedesktop.ScreenSaver at /ScreenSaver).
class FakeLocker : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")
public:
    bool active = false;
    bool holdReply = false;
    int asked = 0;
    QDBusMessage held;

public Q_SLOTS:
    Q_SCRIPTABLE bool GetActive()
    {
        ++asked;
        if (holdReply) {
            setDelayedReply(true);
            held = message();
        }
        return active;
    }

Q_SIGNALS:
    Q_SCRIPTABLE void ActiveChanged(bool active);
};

class TstScreenLockWatcher : public QObject
{
    Q_OBJECT
    QString service;
    FakeLocker *locker = nullptr;
    QDBusConnection bus = QDBusConnection::sessionBus();
    // the locker has a connection of its own, as the real one does: a call to oneself never crosses the bus
    QDBusConnection lockerBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("locker"));

    void exportLocker()
    {
        QVERIFY(lockerBus.registerObject(QStringLiteral("/ScreenSaver"), locker,
                                   QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals));
        QVERIFY(lockerBus.registerService(service));
    }
    void unexportLocker()
    {
        lockerBus.unregisterObject(QStringLiteral("/ScreenSaver"));
        lockerBus.unregisterService(service);
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!bus.isConnected())
            QSKIP("no session bus (run via dbus-run-session)");
        service = QStringLiteral("org.freedesktop.ScreenSaver.test%1").arg(QCoreApplication::applicationPid());
    }
    void init() { locker = new FakeLocker; }
    void cleanup()
    {
        unexportLocker();
        delete locker;
    }
    void aScreenAlreadyLockedIsNoticedAtTheStart()
    {
        locker->active = true;
        exportLocker();
        ScreenLockWatcher w(bus, service);
        QSignalSpy spy(&w, &ScreenLockWatcher::lockedChanged);
        QTRY_VERIFY(w.isLocked());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy[0][0].toBool(), true);
    }
    void lockingAndUnlockingAreReportedOnce()
    {
        exportLocker();
        ScreenLockWatcher w(bus, service);
        QSignalSpy spy(&w, &ScreenLockWatcher::lockedChanged);
        QTRY_COMPARE(locker->asked, 1);
        Q_EMIT locker->ActiveChanged(true);
        Q_EMIT locker->ActiveChanged(true);
        QTRY_VERIFY(w.isLocked());
        Q_EMIT locker->ActiveChanged(false);
        QTRY_VERIFY(!w.isLocked());
        QCOMPARE(spy.count(), 2);
    }
    void aSignalBeatsAnOlderAnswer()
    {
        locker->holdReply = true;
        exportLocker();
        ScreenLockWatcher w(bus, service);
        QTRY_COMPARE(locker->asked, 1);
        Q_EMIT locker->ActiveChanged(true);
        QTRY_VERIFY(w.isLocked());
        QVERIFY(lockerBus.send(locker->held.createReply(false))); // what was true when it was asked
        QTest::qWait(100);
        QVERIFY(w.isLocked());
    }
    void withoutALockerTheScreenCountsAsUnlockedAndALaterOneIsAsked()
    {
        ScreenLockWatcher w(bus, service);
        QTest::qWait(50);
        QVERIFY(!w.isLocked());
        locker->active = true;
        exportLocker();
        QTRY_VERIFY(w.isLocked());
    }
    void aLockerThatGoesAwayLeavesTheStateAndItsReturnIsAsked()
    {
        locker->active = true;
        exportLocker();
        ScreenLockWatcher w(bus, service);
        QTRY_VERIFY(w.isLocked());
        unexportLocker();
        QTest::qWait(100);
        QVERIFY(w.isLocked()); // the screen may well still be locked while the desktop restarts
        locker->active = false;
        exportLocker();
        QTRY_VERIFY(!w.isLocked());
    }
};

QTEST_GUILESS_MAIN(TstScreenLockWatcher)
#include "tst_screenlockwatcher.moc"
