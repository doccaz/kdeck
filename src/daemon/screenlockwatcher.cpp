// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "screenlockwatcher.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {
const QString Path = QStringLiteral("/ScreenSaver");
const QString Interface = QStringLiteral("org.freedesktop.ScreenSaver");
}

ScreenLockWatcher::ScreenLockWatcher(const QDBusConnection &bus, const QString &service, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_service(service)
    , m_watcher(service, bus, QDBusServiceWatcher::WatchForRegistration)
{
    m_bus.connect(m_service, Path, Interface, QStringLiteral("ActiveChanged"), this, SLOT(onActiveChanged(bool)));
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &ScreenLockWatcher::ask);
    ask();
}

// A locker that is not there, or does not answer, changes nothing: at the start that means unlocked, and while the desktop
// restarts it means whatever was last known.
void ScreenLockWatcher::ask()
{
    const quint64 asked = ++m_news;
    auto *call = new QDBusPendingCallWatcher(
        m_bus.asyncCall(QDBusMessage::createMethodCall(m_service, Path, Interface, QStringLiteral("GetActive"))), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, asked](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (!reply.isError() && asked == m_news)
            set(reply.value());
    });
}

void ScreenLockWatcher::onActiveChanged(bool active)
{
    ++m_news;
    set(active);
}

void ScreenLockWatcher::set(bool locked)
{
    if (locked == m_locked)
        return;
    m_locked = locked;
    Q_EMIT lockedChanged(locked);
}
