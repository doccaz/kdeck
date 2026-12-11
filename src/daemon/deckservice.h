// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckmanager.h"
#include "navigator.h"

#include <QFileSystemWatcher>
#include <QHash>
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
    // The shared values plus the keys of the current page, as they are in the profile: a key's own look, its list of looks. What the device
    // shows is this with each key's current look put in (done only when handing it to the manager), so that whatever reads this and
    // writes it back (D-Bus SetSettings) never saves a look as the key's own.
    const DeckSettings &settings() const { return m_settings; }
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

    // Which look a key shows (0 = its own). Runtime state: never written to the file, forgotten when the daemon restarts, and kept only
    // while the key's own look and its list of looks stay as they were (an edit of those, or another key at that place, starts at 0).
    // setKeyLook is false for a page or key that does not exist, a key without looks and a look that is not there; a look on a page
    // that is not showing is kept and shown when the page comes. A change is an edit of the current page: one key is redrawn, no wipe.
    int keyLook(const QString &page, int index) const;
    bool setKeyLook(const QString &page, int index, int look);
    bool advanceKeyLook(const QString &page, int index); // the next look, round to 0 again; false when the key has no other look

    // The focused window changed (reported by the KWin script). When a rule of the profile's `apps` fits it, the deck goes to that
    // rule's page; when none fits and a rule was in force, the deck goes back to the page the person had chosen. Only a change of
    // the matching rule acts, so title changes inside one application do not undo a page picked by hand. A window that reports
    // nothing, and the desktop's own surfaces (see ignoresWindow), change nothing. Debounced, so Alt-Tab does not flick pages.
    void windowChanged(const QString &desktopFile, const QString &windowClass, const QString &caption);
    void setWindowDelay(int ms); // default 150 ms

    // A look's badge may flash (see KeyFace::blink). The flash is a RUNTIME phase kept here and put into what the manager is given (resolved()),
    // never in the settings, the profile or a signal: no one but the deck is told about a tick. It runs only while a deck is there and the page that
    // is shown has a key on a flashing look; it starts lit, and a page that comes in starts lit again. A tick waits while the deck is drawing
    // something it must not cut short (a page coming in, a held key's highlight).
    void setFlashInterval(int ms) { m_flashTimer.setInterval(ms); } // default 500 ms: a flash a second, half of it dark
    bool flashing() const { return m_flashTimer.isActive(); }
    bool badgeLit() const { return m_badgeLit; }
    void tickFlash(); // what the timer does each time (public so that a test can drive it)
    // Windows that never change the page: the shell, the launcher and our own control panel.
    static bool ignoresWindow(const QString &desktopFile, const QString &windowClass);
    bool appRuleActive() const { return m_activeRule.has_value(); }
    QString homePage() const { return m_home; }

Q_SIGNALS:
    void settingsChanged();       // what the device shows (or what its keys do) changed
    void profileChanged();        // the pages themselves changed (saved or edited on disk)
    void currentPageChanged();
    void keyLookChanged(const QString &page, int index, int look);
    void lastErrorChanged(); // set or cleared
    void errorOccurred(const QString &message);
    void stateChanged(DeckManager::State state);
    void buttonEvent(const D200::ButtonEvent &event);
    void deviceInfoReceived(const QByteArray &text);

private:
    void evaluateWindow();
    void arm();
    void applyProfile(const DeckProfile &profile);
    void showCurrent(DeckManager::Change how = DeckManager::Change::Edit);
    void syncFlashing(const DeckSettings &shown, bool restart = false); // start or stop the flash timer for what is shown
    void returnHome(); // the page the person had chosen before a rule took over, with its folders
    void reload();
    void report(const QString &message);
    void setLastError(const QString &message);

    DeckSettings resolved(const QString &page, const DeckSettings &settings); // each key as its current look shows it
    void pruneLooks();
    static QString faceSignature(const DeckKeySpec &key); // its own look and its list of looks, as one string

    DeckManager m_manager;
    DeckProfile m_profile;
    DeckSettings m_settings; // see settings()
    struct LookState {
        int look = 0;
        QString signature; // of the key when the look was chosen
    };
    QHash<QString, QHash<int, LookState>> m_looks; // page id -> key index -> look
    std::optional<DeckProfile> m_firstRun;
    Navigator m_nav;
    QString m_path;
    QString m_lastError;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    QTimer m_windowTimer;
    QTimer m_flashTimer;
    bool m_badgeLit = true; // the phase of the flash: the badges that flash are drawn while it is true
    struct Window {
        QString desktopFile, windowClass, caption;
    };
    std::optional<Window> m_window;        // the last window that counted (not empty, not ignored)
    std::optional<Window> m_pendingWindow; // reported, not yet looked at
    std::optional<AppRule> m_activeRule;   // the rule whose page is showing because of a window
    QString m_home;                        // the page to return to when no rule fits (valid while a rule is active)
    QStringList m_homeFolders;             // the folders it was opened from, so Back still works there afterwards
    bool m_running = false;
    bool m_fileBroken = false; // the file on disk failed to load and has not been replaced since
};
