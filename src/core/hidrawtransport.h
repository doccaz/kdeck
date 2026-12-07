// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "d200transport.h"

#include <QString>
#include <QStringList>

class QSocketNotifier;

// D200 control channel over /dev/hidrawN (HID interface 0: 1024-byte reports, no
// report ID). Non-blocking, driven by a QSocketNotifier. Needs the udev rule in
// data/70-ulanzi-d200.rules so the logged-in user may open the node.
class HidrawTransport : public D200Transport
{
    Q_OBJECT
public:
    explicit HidrawTransport(QObject *parent = nullptr);
    ~HidrawTransport() override;

    // Device nodes of interface 0 of every 2207:0019 device, ordered by hidraw number.
    static QStringList findDevices(const QString &sysClassHidraw = QStringLiteral("/sys/class/hidraw"),
                                   const QString &devDir = QStringLiteral("/dev"));

    bool open(const QString &path, QString *error = nullptr);
    // Take over an already open descriptor (used by tests with a socketpair).
    bool attach(int fd);
    void close();

    bool isOpen() const override { return m_fd >= 0; }
    bool writeReport(const QByteArray &report) override;

private:
    void onReadable();
    void deviceLost();

    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
};
