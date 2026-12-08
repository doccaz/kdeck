// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "kwintracker.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QSignalSpy>
#include <QTest>

// Stand-in for KWin's scripting API (org.kde.kwin.Scripting at /Scripting).
class FakeKWin : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Scripting")
public:
    QStringList calls;
    int nextId = 7;
    bool failLoad = false;
    QStringList loaded;

public Q_SLOTS:
    Q_SCRIPTABLE bool unloadScript(const QString &name)
    {
        calls << QStringLiteral("unload:%1").arg(name);
        return loaded.removeAll(name) > 0;
    }
    Q_SCRIPTABLE bool isScriptLoaded(const QString &name) { return loaded.contains(name); }
    Q_SCRIPTABLE int loadScript(const QString &path, const QString &name)
    {
        calls << QStringLiteral("load:%1:%2").arg(path, name);
        if (failLoad) return -1;
        loaded << name;
        return nextId++;
    }
};

class FakeScript : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Script")
public:
    QStringList *calls = nullptr;
    int id = 0;
public Q_SLOTS:
    Q_SCRIPTABLE void run() { if (calls) *calls << QStringLiteral("run:%1").arg(id); }
    Q_SCRIPTABLE void stop() { if (calls) *calls << QStringLiteral("stop:%1").arg(id); }
};

class TstKWinTracker : public QObject
{
    Q_OBJECT
    QString service;
    FakeKWin *kwin = nullptr;
    FakeScript *script7 = nullptr, *script8 = nullptr;
    QDBusConnection bus = QDBusConnection::sessionBus();

    void exportKWin()
    {
        QVERIFY(bus.registerService(service));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting"), kwin, QDBusConnection::ExportScriptableSlots));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting/Script7"), script7, QDBusConnection::ExportScriptableSlots));
        QVERIFY(bus.registerObject(QStringLiteral("/Scripting/Script8"), script8, QDBusConnection::ExportScriptableSlots));
    }
    void unexportKWin()
    {
        bus.unregisterObject(QStringLiteral("/Scripting"), QDBusConnection::UnregisterTree);
        bus.unregisterService(service);
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!bus.isConnected()) QSKIP("no session bus (run via dbus-run-session)");
        service = QStringLiteral("org.kde.KWin.test%1").arg(QCoreApplication::applicationPid());
    }
    void init()
    {
        kwin = new FakeKWin;
        script7 = new FakeScript; script7->id = 7; script7->calls = &kwin->calls;
        script8 = new FakeScript; script8->id = 8; script8->calls = &kwin->calls;
    }
    void cleanup()
    {
        unexportKWin();
        delete script7; delete script8; delete kwin;
    }

    void installsScriptWhenKWinIsAlreadyRunning()
    {
        exportKWin();
        KWinTracker t(bus);
        t.setServiceName(service);
        QSignalSpy spy(&t, &KWinTracker::installedChanged);
        t.start(QStringLiteral("/opt/kdeck/tracker.js"));
        QTRY_VERIFY(t.isInstalled());
        QCOMPARE(spy.count(), 1);
        // stale copy removed first, then load, then run on the script object that load returned
        QCOMPARE(kwin->calls, (QStringList{QStringLiteral("unload:kdeck-tracker"),
                                           QStringLiteral("load:/opt/kdeck/tracker.js:kdeck-tracker"),
                                           QStringLiteral("run:7")}));
    }

    void waitsForKWinToAppear()
    {
        KWinTracker t(bus);
        t.setServiceName(service);
        t.start(QStringLiteral("/opt/kdeck/tracker.js"));
        QTest::qWait(150);
        QVERIFY(!t.isInstalled());
        exportKWin();
        QTRY_VERIFY(t.isInstalled());
        QVERIFY(kwin->calls.contains(QStringLiteral("run:7")));
    }

    void reinstallsAfterKWinRestarts()
    {
        exportKWin();
        KWinTracker t(bus);
        t.setServiceName(service);
        t.start(QStringLiteral("/opt/kdeck/tracker.js"));
        QTRY_VERIFY(t.isInstalled());
        unexportKWin();
        QTRY_VERIFY(!t.isInstalled());
        kwin->calls.clear();
        kwin->loaded.clear();
        exportKWin();
        QTRY_VERIFY(t.isInstalled());
        QVERIFY(kwin->calls.contains(QStringLiteral("run:8"))); // a fresh script id was used
    }

    void stopUnloadsTheScript()
    {
        exportKWin();
        KWinTracker t(bus);
        t.setServiceName(service);
        t.start(QStringLiteral("/opt/kdeck/tracker.js"));
        QTRY_VERIFY(t.isInstalled());
        kwin->calls.clear();
        t.stop();
        QTRY_VERIFY(!t.isInstalled());
        QTRY_VERIFY(kwin->calls.contains(QStringLiteral("unload:kdeck-tracker")));
        QVERIFY(kwin->loaded.isEmpty());
    }

    void loadFailureIsReportedAndNotInstalled()
    {
        kwin->failLoad = true;
        exportKWin();
        KWinTracker t(bus);
        t.setServiceName(service);
        QSignalSpy failed(&t, &KWinTracker::failed);
        t.start(QStringLiteral("/missing/tracker.js"));
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!t.isInstalled());
        QVERIFY(!kwin->calls.contains(QStringLiteral("run:7")));
        QVERIFY2(failed.at(0).at(0).toString().contains(QStringLiteral("refused")), qPrintable(failed.at(0).at(0).toString()));
        QCOMPARE(failed.count(), 1); // the id<0 path must stop there, not go on to run a bogus script object
    }

    void startingTwiceInstallsOnce()
    {
        exportKWin();
        KWinTracker t(bus);
        t.setServiceName(service);
        t.start(QStringLiteral("/opt/kdeck/tracker.js"));
        t.start(QStringLiteral("/opt/kdeck/tracker.js"));
        QTRY_VERIFY(t.isInstalled());
        QTest::qWait(150);
        QCOMPARE(kwin->calls.count(QStringLiteral("run:7")), 1);
        QCOMPARE(kwin->calls.count(QStringLiteral("load:/opt/kdeck/tracker.js:kdeck-tracker")), 1);
    }
};

QTEST_GUILESS_MAIN(TstKWinTracker)
#include "tst_kwintracker.moc"
