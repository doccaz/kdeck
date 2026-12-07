// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QObject>

// A channel that moves whole 1024-byte HID reports to and from the D200.
// Implemented by HidrawTransport for the real device and by FakeD200 in tests.
class D200Transport : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    virtual bool isOpen() const = 0;
    // Exactly one 1024-byte report. False when closed, wrong size or the write failed.
    virtual bool writeReport(const QByteArray &report) = 0;

Q_SIGNALS:
    void reportReceived(const QByteArray &report);
    // The device went away (unplug or read error). Not emitted by an explicit close().
    void closed();
};
