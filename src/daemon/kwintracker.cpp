// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "kwintracker.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

static const QString ScriptingPath = QStringLiteral("/Scripting");
static const QString ScriptingIface = QStringLiteral("org.kde.kwin.Scripting");
static const QString ScriptIface = QStringLiteral("org.kde.kwin.Script");

KWinTracker::KWinTracker(const QDBusConnection &bus, QObject *parent)
    : QObject(parent), m_bus(bus), m_watcher(QString(), bus, QDBusServiceWatcher::WatchForOwnerChange)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &oldOwner, const QString &newOwner) {
                if (!m_started) return;
                if (newOwner.isEmpty()) {
                    setInstalled(false); // KWin went away; its scripts went with it
                } else if (oldOwner.isEmpty() || oldOwner != newOwner) {
                    setInstalled(false);
                    install();
                }
            });
}

void KWinTracker::setInstalled(bool v)
{
    if (m_installed == v) return;
    m_installed = v;
    Q_EMIT installedChanged(v);
}

void KWinTracker::start(const QString &scriptPath)
{
    if (m_started) return;
    m_started = true;
    m_path = scriptPath;
    m_watcher.addWatchedService(m_service);
    if (m_bus.interface() && m_bus.interface()->isServiceRegistered(m_service)) install();
}

void KWinTracker::stop()
{
    if (!m_started) return;
    m_started = false;
    m_watcher.removeWatchedService(m_service);
    if (m_installed) {
        QDBusMessage m = QDBusMessage::createMethodCall(m_service, ScriptingPath, ScriptingIface, QStringLiteral("unloadScript"));
        m << QString::fromLatin1(ScriptName);
        auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] { w->deleteLater(); setInstalled(false); });
    }
}

void KWinTracker::install()
{
    if (m_installing) return;
    m_installing = true;
    const QString name = QString::fromLatin1(ScriptName);

    auto fail = [this](const QString &msg) {
        m_installing = false;
        Q_EMIT failed(msg);
    };

    // 1. drop a stale copy left by a previous daemon instance
    QDBusMessage unload = QDBusMessage::createMethodCall(m_service, ScriptingPath, ScriptingIface, QStringLiteral("unloadScript"));
    unload << name;
    auto *w1 = new QDBusPendingCallWatcher(m_bus.asyncCall(unload), this);
    connect(w1, &QDBusPendingCallWatcher::finished, this, [this, name, fail, w1] {
        w1->deleteLater();
        // 2. load ours
        QDBusMessage load = QDBusMessage::createMethodCall(m_service, ScriptingPath, ScriptingIface, QStringLiteral("loadScript"));
        load << m_path << name;
        auto *w2 = new QDBusPendingCallWatcher(m_bus.asyncCall(load), this);
        connect(w2, &QDBusPendingCallWatcher::finished, this, [this, fail, w2] {
            w2->deleteLater();
            QDBusPendingReply<int> reply = *w2;
            if (reply.isError()) return fail(QStringLiteral("KWin loadScript failed: %1").arg(reply.error().message()));
            const int id = reply.value();
            if (id < 0) return fail(QStringLiteral("KWin refused to load %1").arg(m_path));
            // 3. start it
            QDBusMessage run = QDBusMessage::createMethodCall(m_service, QStringLiteral("/Scripting/Script%1").arg(id),
                                                              ScriptIface, QStringLiteral("run"));
            auto *w3 = new QDBusPendingCallWatcher(m_bus.asyncCall(run), this);
            connect(w3, &QDBusPendingCallWatcher::finished, this, [this, fail, w3] {
                w3->deleteLater();
                QDBusPendingReply<> r = *w3;
                if (r.isError()) return fail(QStringLiteral("KWin could not run the script: %1").arg(r.error().message()));
                m_installing = false;
                setInstalled(true);
            });
        });
    });
}
