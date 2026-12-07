// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "systemstats.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {
void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
// "cpu  user nice system idle iowait irq softirq steal guest guest_nice"
QByteArray stat(quint64 user, quint64 nice, quint64 system, quint64 idle, quint64 iowait = 0, quint64 irq = 0, quint64 softirq = 0, quint64 steal = 0)
{
    return QByteArray("cpu  ") + QByteArray::number(user) + ' ' + QByteArray::number(nice) + ' ' + QByteArray::number(system) + ' '
        + QByteArray::number(idle) + ' ' + QByteArray::number(iowait) + ' ' + QByteArray::number(irq) + ' ' + QByteArray::number(softirq) + ' '
        + QByteArray::number(steal) + " 0 0\ncpu0 1 1 1 1 1 1 1 1 0 0\nintr 12345\n";
}
QByteArray meminfo(quint64 totalKb, quint64 availableKb)
{
    return "MemTotal:       " + QByteArray::number(totalKb) + " kB\nMemFree:         1000 kB\nMemAvailable:   " + QByteArray::number(availableKb) + " kB\nBuffers: 5 kB\n";
}
} // namespace

class TstSystemStats : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void memoryIsTheShareThatIsNotAvailable()
    {
        QCOMPARE(SystemStats::memoryPercent(meminfo(1000, 250)), 75);
        QCOMPARE(SystemStats::memoryPercent(meminfo(1000, 1000)), 0);
        QCOMPARE(SystemStats::memoryPercent(meminfo(1000, 0)), 100);
        QCOMPARE(SystemStats::memoryPercent(meminfo(3, 1)), 67); // rounded, not cut
    }
    void memoryNeverFailsLoudly()
    {
        QCOMPARE(SystemStats::memoryPercent(QByteArray()), 0);
        QCOMPARE(SystemStats::memoryPercent("garbage"), 0);
        QCOMPARE(SystemStats::memoryPercent("MemTotal: 0 kB\nMemAvailable: 0 kB\n"), 0);
        QCOMPARE(SystemStats::memoryPercent(meminfo(1000, 5000)), 0); // available above total: not negative
        QCOMPARE(SystemStats::memoryPercent("MemTotal: 1000 kB\n"), 0); // no MemAvailable line
    }
    void cpuTimesAreTheFirstAggregateLine()
    {
        quint64 busy = 0, total = 0;
        QVERIFY(SystemStats::parseCpuTimes(stat(100, 10, 50, 800, 40, 0, 0, 0), &busy, &total));
        QCOMPARE(total, quint64(100 + 10 + 50 + 800 + 40));
        QCOMPARE(busy, quint64(100 + 10 + 50)); // idle and iowait are not busy
        QVERIFY(SystemStats::parseCpuTimes(stat(1, 2, 3, 4, 5, 6, 7, 8), &busy, &total));
        QCOMPARE(total, quint64(36));
        QCOMPARE(busy, quint64(1 + 2 + 3 + 6 + 7 + 8)); // irq, softirq and steal count as busy
        QVERIFY(!SystemStats::parseCpuTimes("cpu0 1 2 3 4\n", &busy, &total)); // not the aggregate line
        QVERIFY(!SystemStats::parseCpuTimes("", &busy, &total));
        QVERIFY(!SystemStats::parseCpuTimes("cpu  1 2 3\n", &busy, &total)); // too few fields
        QVERIFY(!SystemStats::parseCpuTimes("cpu  a b c d e f g h\n", &busy, &total));
        QVERIFY(!SystemStats::parseCpuTimes("cpu0 1 2 3 4 5 6 7 8 0 0\n", &busy, &total)); // a core, even with all its fields
        QVERIFY(!SystemStats::parseCpuTimes("cpu  1 2 3 4 5 6 7\n", &busy, &total));      // one field short of what we read
    }
    void cpuIsTheBusyShareSinceTheLastSample()
    {
        QTemporaryDir d;
        write(d.filePath("stat"), stat(100, 0, 100, 800));
        write(d.filePath("meminfo"), meminfo(1000, 500));
        SystemStats s(d.path(), d.filePath("none"));
        QCOMPARE(s.sample().cpu, 0); // nothing to compare with yet
        write(d.filePath("stat"), stat(150, 0, 150, 900)); // 100 busy of 200 more ticks
        const StatsSample a = s.sample();
        QCOMPARE(a.cpu, 50);
        QCOMPARE(a.mem, 50);
        write(d.filePath("stat"), stat(150, 0, 150, 1000)); // all idle for 100 ticks
        QCOMPARE(s.sample().cpu, 0);
        write(d.filePath("stat"), stat(250, 0, 150, 1000)); // all busy
        QCOMPARE(s.sample().cpu, 100);
    }
    void cpuHandlesNoTimeHavingPassedAndCountersGoingBackwards()
    {
        QTemporaryDir d;
        write(d.filePath("stat"), stat(100, 0, 100, 800));
        SystemStats s(d.path(), d.filePath("none"));
        s.sample();
        QCOMPARE(s.sample().cpu, 0); // the same numbers again: no division by zero
        write(d.filePath("stat"), stat(10, 0, 10, 80)); // a reboot or a wrap: smaller than before
        QCOMPARE(s.sample().cpu, 0);
        write(d.filePath("stat"), stat(60, 0, 10, 130)); // and then it works again from the new base
        QCOMPARE(s.sample().cpu, 50);
    }
    void busyTimeGoingBackwardsWhileTheTotalGrowsIsNotAHugeNumber()
    {
        QTemporaryDir d;
        write(d.filePath("stat"), stat(200, 0, 0, 800));
        SystemStats s(d.path(), d.filePath("none"));
        s.sample();
        write(d.filePath("stat"), stat(150, 0, 0, 950)); // busy went down, total went up
        QCOMPARE(s.sample().cpu, 0);
    }
    void aResultAbove100IsClamped()
    {
        QTemporaryDir d;
        write(d.filePath("stat"), stat(100, 0, 0, 800));
        SystemStats s(d.path(), d.filePath("none"));
        s.sample();
        write(d.filePath("stat"), stat(200, 0, 0, 750)); // busy +100 while the total grew by only 50: inconsistent counters
        QCOMPARE(s.sample().cpu, 100);
    }
    void missingFilesGiveZerosNotAnError()
    {
        QTemporaryDir d;
        SystemStats s(d.path(), d.filePath("none"));
        const StatsSample x = s.sample();
        QCOMPARE(x.cpu, 0);
        QCOMPARE(x.mem, 0);
        QCOMPARE(x.gpu, 0);
    }
    void theGpuIsReadFromTheFirstCardThatReportsIt()
    {
        QTemporaryDir d;
        write(d.filePath("drm/card0/device/other"), "1");
        write(d.filePath("drm/card1/device/gpu_busy_percent"), "37\n");
        write(d.filePath("drm/card2/device/gpu_busy_percent"), "88\n");
        SystemStats s(d.path(), d.filePath("drm"));
        QCOMPARE(s.sample().gpu, 37);
        write(d.filePath("drm/card1/device/gpu_busy_percent"), "250\n");
        QCOMPARE(s.sample().gpu, 100); // clamped
        write(d.filePath("drm/card1/device/gpu_busy_percent"), "oops\n");
        QCOMPARE(s.sample().gpu, 88); // an unreadable card is skipped
        QTemporaryDir none;
        QCOMPARE(SystemStats(d.path(), none.path()).sample().gpu, 0);
    }
};

QTEST_GUILESS_MAIN(TstSystemStats)
#include "tst_systemstats.moc"
