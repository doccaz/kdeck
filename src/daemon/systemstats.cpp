// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "systemstats.h"

#include <QDir>
#include <QFile>
#include <algorithm>

namespace {
QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

SystemStats::SystemStats(const QString &procDir, const QString &drmDir)
    : m_proc(procDir)
    , m_drm(drmDir)
{
}

int SystemStats::memoryPercent(const QByteArray &meminfo)
{
    auto field = [&](const char *name, quint64 *out) {
        for (const QByteArray &line : meminfo.split('\n')) {
            if (!line.startsWith(name))
                continue;
            const QList<QByteArray> parts = line.mid(int(qstrlen(name))).trimmed().split(' ');
            bool ok = false;
            const quint64 v = parts.value(0).toULongLong(&ok);
            if (ok)
                *out = v;
            return ok;
        }
        return false;
    };
    quint64 total = 0, available = 0;
    if (!field("MemTotal:", &total) || !field("MemAvailable:", &available) || total == 0)
        return 0;
    if (available >= total)
        return 0;
    return int((double(total - available) * 100.0) / double(total) + 0.5);
}

bool SystemStats::parseCpuTimes(const QByteArray &stat, quint64 *busy, quint64 *total)
{
    const QList<QByteArray> lines = stat.split('\n');
    if (lines.isEmpty() || !lines[0].startsWith("cpu "))
        return false;
    const QList<QByteArray> f = lines[0].simplified().split(' ');
    if (f.size() < 9) // "cpu" and at least user nice system idle iowait irq softirq steal
        return false;
    quint64 v[8];
    for (int i = 0; i < 8; ++i) {
        bool ok = false;
        v[i] = f[i + 1].toULongLong(&ok);
        if (!ok)
            return false;
    }
    const quint64 idle = v[3] + v[4];
    *total = v[0] + v[1] + v[2] + v[3] + v[4] + v[5] + v[6] + v[7];
    *busy = *total - idle;
    return true;
}

int SystemStats::gpuPercent() const
{
    const QStringList cards = QDir(m_drm).entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &card : cards) {
        bool ok = false;
        const int v = readAll(m_drm + QLatin1Char('/') + card + QStringLiteral("/device/gpu_busy_percent")).trimmed().toInt(&ok);
        if (ok)
            return std::clamp(v, 0, 100);
    }
    return 0;
}

StatsSample SystemStats::sample()
{
    StatsSample s;
    s.mem = memoryPercent(readAll(m_proc + QStringLiteral("/meminfo")));
    s.gpu = gpuPercent();
    quint64 busy = 0, total = 0;
    if (parseCpuTimes(readAll(m_proc + QStringLiteral("/stat")), &busy, &total)) {
        if (m_havePrevious && total > m_prevTotal && busy >= m_prevBusy)
            s.cpu = std::clamp(int(double(busy - m_prevBusy) * 100.0 / double(total - m_prevTotal) + 0.5), 0, 100);
        m_havePrevious = true;
        m_prevBusy = busy;
        m_prevTotal = total;
    }
    return s;
}
