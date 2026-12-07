// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckstore.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>

// The control panel's view of the daemon (org.kde.kulanzi.Daemon on the session bus): whether it runs, the device
// state, the profile and the page it shows. All calls are asynchronous, so the panel never blocks on the daemon.
class DaemonLink : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)       // the daemon is on the bus
    Q_PROPERTY(bool loaded READ loaded NOTIFY profileReceived)        // we have its profile at least once
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged) // the deck is plugged in and set up
    Q_PROPERTY(QString devicePath READ devicePath NOTIFY connectedChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString actionsError READ actionsError NOTIFY actionsErrorChanged)
    Q_PROPERTY(QString currentPage READ currentPage NOTIFY currentPageChanged)
public:
    explicit DaemonLink(const QDBusConnection &bus = QDBusConnection::sessionBus(), QObject *parent = nullptr);

    void start(); // watches for the daemon and loads its state; harmless to call again

    bool running() const { return m_running; }
    bool loaded() const { return m_loaded; }
    bool connected() const { return m_connected; }
    QString devicePath() const { return m_devicePath; }
    QString lastError() const { return m_lastError; }
    QString actionsError() const { return m_actionsError; }
    QString currentPage() const { return m_currentPage; }
    const DeckProfile &profile() const { return m_profile; }

    // Sends a whole profile (the file format, version 2). The result comes with applyFinished.
    Q_INVOKABLE void apply(const QString &json);
    Q_INVOKABLE void goToPage(const QString &id);
    Q_INVOKABLE void applyNow();

Q_SIGNALS:
    void runningChanged();
    void connectedChanged();
    void lastErrorChanged();
    void actionsErrorChanged();
    void currentPageChanged();
    void profileReceived();                                  // the daemon's profile arrived or changed
    void applyFinished(bool ok, const QString &error);

private Q_SLOTS:
    void onPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void setRunning(bool on);
    void fetchAll();
    void take(const QVariantMap &props);
    void forgetDevice();
    void call(const char *method, const QVariantList &args);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    bool m_started = false;
    bool m_running = false;
    bool m_loaded = false;
    bool m_connected = false;
    QString m_devicePath, m_lastError, m_actionsError, m_currentPage;
    DeckProfile m_profile = DeckStore::defaultProfile();
};
