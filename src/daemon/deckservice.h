// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckmanager.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

// DeckManager plus the settings file: loads deck.json at start, saves every accepted change
// atomically, and follows edits made by someone else (the KCM, a text editor) while running.
// A broken file never stops the daemon: it starts from defaults, reports the problem and keeps
// a copy of the broken file the first time it overwrites it.
class DeckService : public QObject
{
    Q_OBJECT
public:
    explicit DeckService(DeckManager::Hooks hooks, const QString &path = DeckStore::defaultPath(), QObject *parent = nullptr);

    DeckManager *manager() { return &m_manager; }
    const DeckSettings &settings() const { return m_manager.settings(); }
    QString path() const { return m_path; }
    QString lastError() const { return m_lastError; }
    void setReloadDelay(int ms); // debounce for file changes, default 150 ms

    void start(); // creates the directory, loads the file, starts scanning for the device
    void stop();

    // Validates, applies to the device, saves. False (and nothing changes) when invalid.
    bool updateSettings(const DeckSettings &settings, QString *error = nullptr);
    bool setBrightness(int percent);

Q_SIGNALS:
    void settingsChanged();
    void lastErrorChanged(); // set or cleared
    void errorOccurred(const QString &message);
    void stateChanged(DeckManager::State state);
    void buttonEvent(const D200::ButtonEvent &event);
    void deviceInfoReceived(const QByteArray &text);

private:
    void arm();
    void reload();
    void report(const QString &message);
    void setLastError(const QString &message);

    DeckManager m_manager;
    QString m_path;
    QString m_lastError;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    bool m_running = false;
    bool m_fileBroken = false; // the file on disk failed to load and has not been replaced since
};
