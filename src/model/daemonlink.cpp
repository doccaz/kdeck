// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "daemonlink.h"

#include <KLocalizedString>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

namespace {
const QString ServiceName = QStringLiteral("org.kde.kdeck");
const QString ObjectPath = QStringLiteral("/KDeck");
const QString Iface = QStringLiteral("org.kde.kdeck.Daemon");
}

DaemonLink::DaemonLink(const QDBusConnection &bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_watcher(ServiceName, bus, QDBusServiceWatcher::WatchForOwnerChange)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &newOwner) {
        if (newOwner.isEmpty()) {
            setRunning(false);
            forgetDevice();
        } else {
            setRunning(true);
            fetchAll();
        }
    });
}

void DaemonLink::start()
{
    if (m_started)
        return;
    m_started = true;
    // Subscribe first, so nothing announced while the first answer is on its way is missed.
    m_bus.connect(ServiceName, ObjectPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    if (m_bus.interface() && m_bus.interface()->isServiceRegistered(ServiceName)) {
        setRunning(true);
        fetchAll();
    }
}

void DaemonLink::setRunning(bool on)
{
    if (m_running == on)
        return;
    m_running = on;
    Q_EMIT runningChanged();
}

void DaemonLink::forgetDevice()
{
    if (m_connected || !m_devicePath.isEmpty()) {
        m_connected = false;
        m_devicePath.clear();
        Q_EMIT connectedChanged();
    }
}

void DaemonLink::fetchAll()
{
    auto msg = QDBusMessage::createMethodCall(ServiceName, ObjectPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    msg << Iface;
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *self;
        if (reply.isValid())
            take(reply.value());
    });
}

void DaemonLink::take(const QVariantMap &p)
{
    auto str = [&](const char *key, QString &dst, void (DaemonLink::*sig)()) {
        const auto it = p.constFind(QLatin1String(key));
        if (it != p.constEnd() && dst != it->toString()) {
            dst = it->toString();
            Q_EMIT(this->*sig)();
        }
    };
    if (p.contains(QStringLiteral("Connected")) || p.contains(QStringLiteral("DevicePath"))) {
        const bool c = p.value(QStringLiteral("Connected"), m_connected).toBool();
        const QString d = p.value(QStringLiteral("DevicePath"), m_devicePath).toString();
        if (c != m_connected || d != m_devicePath) {
            m_connected = c;
            m_devicePath = d;
            Q_EMIT connectedChanged();
        }
    }
    str("LastError", m_lastError, &DaemonLink::lastErrorChanged);
    str("ActionsError", m_actionsError, &DaemonLink::actionsErrorChanged);
    str("CurrentPage", m_currentPage, &DaemonLink::currentPageChanged);
    if (p.contains(QStringLiteral("Profile"))) {
        const auto r = DeckStore::parseProfile(p.value(QStringLiteral("Profile")).toString().toUtf8());
        if (r.ok()) {
            m_profile = r.profile;
            m_loaded = true;
            Q_EMIT profileReceived();
        }
    }
}

void DaemonLink::onPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface == Iface)
        take(changed);
}

void DaemonLink::call(const char *method, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(ServiceName, ObjectPath, Iface, QLatin1String(method));
    msg.setArguments(args);
    m_bus.asyncCall(msg);
}

void DaemonLink::goToPage(const QString &id) { call("GoToPage", {id}); }
void DaemonLink::applyNow() { call("ApplyNow", {}); }

void DaemonLink::apply(const QString &json)
{
    if (!m_running) {
        Q_EMIT applyFinished(false, i18n("The KDeck daemon is not running"));
        return;
    }
    auto msg = QDBusMessage::createMethodCall(ServiceName, ObjectPath, Iface, QStringLiteral("SetProfile"));
    msg << json;
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        QDBusPendingReply<bool> reply = *self;
        if (reply.isError())
            Q_EMIT applyFinished(false, reply.error().message());
        else
            Q_EMIT applyFinished(true, QString());
    });
}
