// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "klipperclipboard.h"

#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {
const QString Path = QStringLiteral("/klipper");
const QString Interface = QStringLiteral("org.kde.klipper.klipper");
}

KlipperClipboard::KlipperClipboard(const QDBusConnection &bus, const QString &service, int timeoutMs)
    : m_bus(bus)
    , m_service(service)
    , m_timeoutMs(timeoutMs)
{
}

void KlipperClipboard::read(ReadDone done)
{
    const QDBusMessage call = QDBusMessage::createMethodCall(m_service, Path, Interface, QStringLiteral("getClipboardContents"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, m_timeoutMs), &m_calls);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, done] {
        const QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError())
            done(false, QString());
        else
            done(true, reply.value());
    });
}

void KlipperClipboard::write(const QString &text, WriteDone done)
{
    QDBusMessage call = QDBusMessage::createMethodCall(m_service, Path, Interface, QStringLiteral("setClipboardContents"));
    call << text;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, m_timeoutMs), &m_calls);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, done] {
        const QDBusPendingReply<> reply = *watcher;
        watcher->deleteLater();
        done(!reply.isError());
    });
}
