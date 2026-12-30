// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "d200client.h"
#include "deckstore.h"
#include "systemstats.h"

#include <QElapsedTimer>
#include <QHash>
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
        // The least time between the end of one partial update and the start of the next. The real deck drops an update that comes too soon
        // (measured: 34 ms lost it, 68 ms did not), so quicker edits wait and go out together as one update. 0 = no wait (tests).
        int uploadGapMs = 100;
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
    // Is the deck showing something that a new picture must not cut short: a page that is still coming in column by column, or a key that is
    // held with its highlight on? (A badge that flashes waits for these, see DeckService::tickFlash.)
    bool busyDrawing() const { return !m_wipe.isEmpty() || m_wipeTimer.isActive() || !m_flashed.isEmpty(); }
    QString devicePath() const { return m_path; }
    D200Client *client() { return &m_client; }

    const DeckSettings &settings() const { return m_settings; }
    // Why the settings changed. A Navigation (a page key, a go-to action, a per-application switch) may arrive with a transition;
    // everything else (an edit, a reload, Apply) puts the page on the deck at once.
    enum class Change { Edit, Navigation };
    // Applies only what changed when connected.
    void setSettings(const DeckSettings &settings, Change how = Change::Edit);
    // Sends brightness and the page again, changed or not.
    void applyNow();
    /// The screen was locked or unlocked. While it is locked no key press is passed on, and the deck is dark unless the profile
    /// says otherwise (Feedback::blankOnLock). The configured brightness is not touched.
    void setScreenLocked(bool locked);
    bool isScreenLocked() const { return m_locked; }

Q_SIGNALS:
    void screenLockedChanged(bool locked);
    void stateChanged(DeckManager::State state);
    void errorOccurred(const QString &message);
    void buttonEvent(const D200::ButtonEvent &event);
    void deviceInfoReceived(const QByteArray &text);

private:
    static int lightFor(const DeckSettings &s, bool locked) { return locked && s.feedback.blankOnLock ? 0 : s.brightness; }
    bool m_locked = false;
    void connectTo(const QString &path);
    void drop();
    // The deck's answer to a press (the key is highlighted while it is held) and to a page change (the changed keys arrive column
    // by column). Both are drawn by us with single-key and few-key updates. What is on the deck is `m_shown`, except for the keys in
    // `m_flashed`, which show their highlight: the highlight is never put in `m_shown`, so the real picture is always known.
    void onButton(const D200::ButtonEvent &event);
    void pressKey(int index);
    void releaseKey(int index);
    void restoreKey(int index);
    bool startWipe(const QList<D200::PageKey> &keys); // false = not applicable, nothing was sent
    void nextWipeStep();
    void finishWipe(); // the columns that are still to come, all at once
    void cancelWipe();
    void forgetShown(); // what the deck shows is unknown now: the next upload is a full one
    bool differs(const D200::PageKey &key) const; // from what the deck shows, a highlighted key included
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

    struct Flash {
        QElapsedTimer since; // when the highlight went up
        quint64 id = 0;      // a later press of the same key makes an earlier pending restore void
        bool released = false;
    };
    QHash<int, Flash> m_flashed;
    quint64 m_flashCount = 0;
    QList<QList<D200::PageKey>> m_wipe; // the columns still to come, the next one first
    QTimer m_wipeTimer;
    // The deck drops a partial update that comes too soon after another (see Hooks::uploadGapMs): when the last update ended, and the
    // timer that sends what has been waiting.
    QElapsedTimer m_lastUpload;
    QTimer m_uploadTimer;
    bool sendPage(const QList<D200::PageKey> &keys, bool partial, QString *err); // every upload goes through here
    bool holdBack();                // true when this edit must wait for the gap (and the timer is set to send it then)
    void sendWaitingEdits();        // what the deck is missing, from the latest settings, in one update
};
