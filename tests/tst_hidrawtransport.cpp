// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "fakeD200.h"
#include "hidrawtransport.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <sys/socket.h>
#include <unistd.h>

namespace {

QByteArray report(char fill) { return QByteArray(1024, fill); }

// Builds a sysfs-like tree: <root>/sys/class/hidraw/hidrawN/device -> a HID device
// directory whose parent holds bInterfaceNumber, like the real /sys.
struct FakeSys {
    QTemporaryDir dir;
    QString classDir() const { return dir.filePath("sys/class/hidraw"); }
    QString devDir() const { return dir.filePath("dev"); }

    void add(int n, const QString &hidId, int iface)
    {
        const QString usbIf = dir.filePath(QString("sys/devices/usb/1-1:1.%1_%2").arg(iface).arg(n));
        const QString hid = usbIf + QString("/0003:%1.%2").arg(hidId).arg(n, 4, 10, QChar('0'));
        QVERIFY(QDir().mkpath(hid));
        write(usbIf + "/bInterfaceNumber", QString("%1\n").arg(iface, 2, 10, QChar('0')));
        write(hid + "/uevent", QString("DRIVER=hid-generic\nHID_ID=0003:%1\nHID_NAME=x\n").arg(hidId));
        QVERIFY(QDir().mkpath(classDir() + QString("/hidraw%1").arg(n)));
        QVERIFY(QFile::link(hid, classDir() + QString("/hidraw%1/device").arg(n)));
    }
    static void write(const QString &p, const QString &c)
    {
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(c.toUtf8());
    }
};

} // namespace

class TstHidrawTransport : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // --- discovery ---------------------------------------------------------
    void findsInterfaceZeroOfTheD200()
    {
        FakeSys s;
        s.add(15, "00002207:00000019", 0);
        s.add(16, "00002207:00000019", 1);
        QCOMPARE(HidrawTransport::findDevices(s.classDir(), s.devDir()), QStringList{s.devDir() + "/hidraw15"});
    }
    void ignoresOtherDevices()
    {
        FakeSys s;
        s.add(3, "0000046D:0000C548", 0);
        s.add(13, "0000256F:0000C63A", 0);
        s.add(15, "00002207:00000018", 0); // other product id
        s.add(16, "00001207:00000019", 0); // other vendor id
        QVERIFY(HidrawTransport::findDevices(s.classDir(), s.devDir()).isEmpty());
    }
    void nearMissProductIdsAreIgnored()
    {
        FakeSys s;
        s.add(4, "00002207:0000001a", 0);
        s.add(5, "00002207:00000019", 0);
        QCOMPARE(HidrawTransport::findDevices(s.classDir(), s.devDir()), QStringList{s.devDir() + "/hidraw5"});
    }
    void twoDevicesComeOutInNumericOrder()
    {
        FakeSys s;
        s.add(21, "00002207:00000019", 0);
        s.add(9, "00002207:00000019", 0);
        s.add(10, "00002207:00000019", 0);
        QCOMPARE(HidrawTransport::findDevices(s.classDir(), s.devDir()),
                 (QStringList{s.devDir() + "/hidraw9", s.devDir() + "/hidraw10", s.devDir() + "/hidraw21"}));
    }
    void missingSysfsGivesNothing()
    {
        QVERIFY(HidrawTransport::findDevices("/nonexistent/path", "/dev").isEmpty());
    }

    // --- open --------------------------------------------------------------
    void openFailureReportsWhy()
    {
        HidrawTransport t;
        QString err;
        QVERIFY(!t.open("/nonexistent/hidraw99", &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(!t.isOpen());
    }

    // --- I/O over a message-preserving socketpair (same boundaries as hidraw) ----
    void writesExactlyOneReport()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        QVERIFY(t.isOpen());
        QVERIFY(t.writeReport(report('a')));
        char buf[4096];
        const ssize_t n = ::recv(sv[1], buf, sizeof buf, MSG_DONTWAIT);
        QCOMPARE(n, ssize_t(1024));
        QCOMPARE(QByteArray(buf, 1024), report('a'));
        ::close(sv[1]);
    }
    void refusesReportsOfTheWrongSize()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        QVERIFY(!t.writeReport(QByteArray(1023, 'a')));
        QVERIFY(!t.writeReport(QByteArray(1025, 'a')));
        QVERIFY(!t.writeReport({}));
        char buf[8];
        QCOMPARE(::recv(sv[1], buf, sizeof buf, MSG_DONTWAIT), ssize_t(-1)); // nothing was sent
        QVERIFY(t.isOpen());
        ::close(sv[1]);
    }
    void deliversEachReportSeparately()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        QSignalSpy spy(&t, &D200Transport::reportReceived);
        QCOMPARE(::send(sv[1], report('x').constData(), 1024, 0), ssize_t(1024));
        QCOMPARE(::send(sv[1], report('y').constData(), 1024, 0), ssize_t(1024));
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy[0][0].toByteArray(), report('x'));
        QCOMPARE(spy[1][0].toByteArray(), report('y'));
        ::close(sv[1]);
    }
    void deviceGoneEmitsClosedOnceAndStopsWrites()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        QSignalSpy closed(&t, &D200Transport::closed);
        ::close(sv[1]);
        QTRY_COMPARE(closed.count(), 1);
        QVERIFY(!t.isOpen());
        QVERIFY(!t.writeReport(report('a')));
        QTest::qWait(50);
        QCOMPARE(closed.count(), 1);
    }
    void failedWriteToAGoneDeviceReportsItToo()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        QSignalSpy closed(&t, &D200Transport::closed);
        ::close(sv[1]);
        QVERIFY(!t.writeReport(report('a'))); // before the event loop noticed
        QCOMPARE(closed.count(), 1);          // reported straight from the failed write
        QTest::qWait(50);
        QCOMPARE(closed.count(), 1);
        QVERIFY(!t.isOpen());
    }
    void explicitCloseIsSilentAndIdempotent()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        QSignalSpy closed(&t, &D200Transport::closed);
        t.close();
        t.close();
        QVERIFY(!t.isOpen());
        QTest::qWait(30);
        QCOMPARE(closed.count(), 0);
        QVERIFY(!t.writeReport(report('a')));
        ::close(sv[1]);
    }
    void attachingAgainReplacesTheOldDescriptor()
    {
        int a[2], b[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, a), 0);
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, b), 0);
        HidrawTransport t;
        QVERIFY(t.attach(a[0]));
        QVERIFY(t.attach(b[0]));
        QVERIFY(t.writeReport(report('z')));
        char buf[2048];
        QCOMPARE(::recv(b[1], buf, sizeof buf, MSG_DONTWAIT), ssize_t(1024));
        QCOMPARE(::recv(a[1], buf, sizeof buf, MSG_DONTWAIT), ssize_t(0)); // old one was closed
        ::close(a[1]);
        ::close(b[1]);
    }
    void attachRejectsABadDescriptor()
    {
        HidrawTransport t;
        QVERIFY(!t.attach(-1));
        QVERIFY(!t.isOpen());
    }
    void closingFromAReportHandlerIsSafe()
    {
        int sv[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv), 0);
        HidrawTransport t;
        QVERIFY(t.attach(sv[0]));
        connect(&t, &D200Transport::reportReceived, &t, [&] { t.close(); });
        QSignalSpy spy(&t, &D200Transport::reportReceived);
        ::send(sv[1], report('1').constData(), 1024, 0);
        ::send(sv[1], report('2').constData(), 1024, 0);
        QTRY_VERIFY(!t.isOpen());
        QCOMPARE(spy.count(), 1); // the second report was not delivered after close
        ::close(sv[1]);
    }

    // --- the test double -----------------------------------------------------
    void fakeRecordsWritesAndPlaysTheDevice()
    {
        FakeD200 f;
        QSignalSpy rx(&f, &D200Transport::reportReceived);
        QVERIFY(f.writeReport(report('a')));
        QVERIFY(!f.writeReport(QByteArray(10, 'a')));
        QCOMPARE(f.written.size(), 1);
        f.inject(report('b'));
        QCOMPARE(rx.count(), 1);
        f.setFailWrites(true);
        QVERIFY(!f.writeReport(report('c')));
        f.setFailWrites(false);
        QSignalSpy closed(&f, &D200Transport::closed);
        f.unplug();
        QCOMPARE(closed.count(), 1);
        QVERIFY(!f.isOpen());
        QVERIFY(!f.writeReport(report('d')));
    }
};

QTEST_MAIN(TstHidrawTransport)
#include "tst_hidrawtransport.moc"
