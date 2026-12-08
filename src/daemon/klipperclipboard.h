// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "actionengine.h"

#include <QDBusConnection>
#include <QObject>

// The clipboard through Klipper, KDE's clipboard service (it runs inside plasmashell and answers on the session bus as
// org.kde.klipper, /klipper). It reads and sets the Wayland clipboard that other applications paste from, which a program with no
// window cannot do itself (QClipboard needs the focus there). Klipper only deals in text.
//
// Answers always arrive later, from the event loop; a call that gets no answer within the timeout, or that fails (Klipper not
// running), is reported as not ok. Destroying the object drops the answers still on their way. The contents are never logged:
// a clipboard can hold a password.
class KlipperClipboard : public Clipboard
{
public:
    static constexpr int DefaultTimeoutMs = 1500;

    explicit KlipperClipboard(const QDBusConnection &bus = QDBusConnection::sessionBus(),
                              const QString &service = QStringLiteral("org.kde.klipper"), int timeoutMs = DefaultTimeoutMs);

    void read(ReadDone done) override;
    void write(const QString &text, WriteDone done) override;

private:
    QDBusConnection m_bus;
    QString m_service;
    int m_timeoutMs;
    QObject m_calls; // owns the watchers of the calls in flight
};
