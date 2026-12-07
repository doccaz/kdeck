// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckmanager.h"
#include "navigator.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

// DeckManager plus the settings file: loads deck.json at start, saves every accepted change
// atomically, and follows edits made by someone else (the KCM, a text editor) while running.
// The file holds a profile with several pages; the service shows one of them (the Navigator says which)
// and settings() is what that page puts on the device. Moving between pages never writes the file.
// A broken file never stops the daemon: it starts from defaults, reports the problem and keeps
// a copy of the broken file the first time it overwrites it.
class DeckService : public QObject
{
    Q_OBJECT
public:
    explicit DeckService(DeckManager::Hooks hooks, const QString &path = DeckStore::defaultPath(), QObject *parent = nullptr);

    DeckManager *manager() { return &m_manager; }
    // What the device shows now: the shared values plus the keys of the current page.
    const DeckSettings &settings() const { return m_manager.settings(); }
    const DeckProfile &profile() const { return m_profile; }
    QString currentPage() const { return m_nav.current(); }
    QString path() const { return m_path; }
    QString lastError() const { return m_lastError; }
    void setReloadDelay(int ms); // debounce for file changes, default 150 ms

    // What to show when there is no deck.json yet (a ready-made profile instead of an empty deck). It is only shown,
    // not written: the file appears when the user first changes something. False for a profile that is not valid.
    bool setFirstRunProfile(const DeckProfile &profile);

    void start(); // creates the directory, loads the file, starts scanning for the device
    void stop();

    // Validates, applies to the device, saves. False (and nothing changes) when invalid.
    // updateSettings edits the shared values and the keys of the CURRENT page; updateProfile replaces everything.
    bool updateSettings(const DeckSettings &settings, QString *error = nullptr);
    bool updateProfile(const DeckProfile &profile, QString *error = nullptr);
    // Runs a page action. True when the page changed (the device is redrawn if its content differs).
    bool navigate(const NavAction &action);
    bool setBrightness(int percent);

Q_SIGNALS:
    void settingsChanged();       // what the device shows (or what its keys do) changed
    void profileChanged();        // the pages themselves changed (saved or edited on disk)
    void currentPageChanged();
    void lastErrorChanged(); // set or cleared
    void errorOccurred(const QString &message);
    void stateChanged(DeckManager::State state);
    void buttonEvent(const D200::ButtonEvent &event);
    void deviceInfoReceived(const QByteArray &text);

private:
    void arm();
    void applyProfile(const DeckProfile &profile);
    void showCurrent();
    void reload();
    void report(const QString &message);
    void setLastError(const QString &message);

    DeckManager m_manager;
    DeckProfile m_profile;
    std::optional<DeckProfile> m_firstRun;
    Navigator m_nav;
    QString m_path;
    QString m_lastError;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    bool m_running = false;
    bool m_fileBroken = false; // the file on disk failed to load and has not been replaced since
};
