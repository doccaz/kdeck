// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QString>

// What the large cell can show in "stats" mode, as percentages 0..100.
struct StatsSample {
    int cpu = 0;
    int mem = 0;
    int gpu = 0;
};

// Reads the load from /proc (and the GPU's busy percentage from /sys/class/drm where the driver offers it).
// Anything that cannot be read counts as 0: a sampler must never get in the way of the deck.
class SystemStats
{
public:
    explicit SystemStats(const QString &procDir = QStringLiteral("/proc"), const QString &drmDir = QStringLiteral("/sys/class/drm"));

    // CPU is the busy share since the previous call (0 on the first); memory is the share that is not available.
    StatsSample sample();

    static int memoryPercent(const QByteArray &meminfo);
    // The aggregate "cpu" line of /proc/stat.
    static bool parseCpuTimes(const QByteArray &stat, quint64 *busy, quint64 *total);

private:
    int gpuPercent() const;

    QString m_proc, m_drm;
    bool m_havePrevious = false;
    quint64 m_prevBusy = 0, m_prevTotal = 0;
};
