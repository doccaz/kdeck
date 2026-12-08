// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "d200client.h"
#include "deckstore.h"
#include "systemstats.h"

#include <QObject>
#include <QMap>
#include <QPointer>
#include <QTimer>

#include <functional>

class D200Transport;

// Headless heart of kdeck-daemon: watches for a D200, runs the client session on it and
// puts the saved settings on the device whenever it (re)appears. No KDE dependencies.
class DeckManager : public QObject
{
    Q_OBJECT
public:
    enum State { NoDevice, Connected };
    Q_ENUM(State)

    struct Hooks {
        std::function<QStringList()> scan;                    // device node paths, best first
        std::function<D200Transport *(const QString &)> open; // nullptr or a closed transport = failed
        std::function<StatsSample()> stats;                   // for the large cell's stats mode; empty = zeros
    };

    explicit DeckManager(Hooks hooks, QObject *parent = nullptr);
    // The real thing: sysfs discovery and HidrawTransport.
    static Hooks systemHooks();

    void setScanInterval(int ms);
    int statsInterval() const { return m_statsTimer.interval(); }
    void setStatsInterval(int ms); // how often the large cell's numbers are refreshed in stats mode, default 2 s
    void start(); // scans now, then every scan interval while no device is connected
    void stop();
    void scanNow();

    State state() const { return m_state; }
    QString devicePath() const { return m_path; }
    D200Client *client() { return &m_client; }

    const DeckSettings &settings() const { return m_settings; }
    // Applies only what changed when connected.
    void setSettings(const DeckSettings &settings);
    // Sends brightness and the page again, changed or not.
    void applyNow();

Q_SIGNALS:
    void stateChanged(DeckManager::State state);
    void errorOccurred(const QString &message);
    void buttonEvent(const D200::ButtonEvent &event);
    void deviceInfoReceived(const QByteArray &text);

private:
    void connectTo(const QString &path);
    void drop();
    void apply();
    // Uploads `keys`. With a known baseline only the keys that differ from what the deck shows go out (0x000D); a full upload
    // (and a new baseline) otherwise. Nothing is sent when nothing differs.
    bool uploadKeys(const QList<D200::PageKey> &keys, bool full, QString *err);
    void sendLargeCell();   // the large cell's mode (and numbers) to the device
    void updateStatsTimer();
    void setState(State s);
    void onClientConnected(bool connected);

    Hooks m_hooks;
    D200Client m_client;
    QTimer m_timer;
    QTimer m_statsTimer;
    DeckSettings m_settings;
    State m_state = NoDevice;
    QString m_path;
    QString m_failedPath;
    QPointer<D200Transport> m_transport;
    bool m_running = false;
    QMap<int, D200::PageKey> m_shown; // what the deck shows per key since the last full upload; empty = unknown
};
