// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QMap>
#include <QObject>
#include <QTimer>

#include <memory>

/// Works out HOW a key was pressed, from its down and up events alone: a tap, held for a while (long), or pressed twice in a row
/// (double). It knows nothing of what any of them should do.
///
/// Only keys that were configured are looked after, and only keys that have a long and/or a double press need it: a key without
/// either acts on the press itself and never comes here. For a key that is looked after:
///  - with a long press: held for longMs while down fires Long at that moment (the release then does nothing); released sooner it
///    is a Tap, at the release;
///  - with a double press: after a Tap the key waits doubleMs for a second press; a second press fires Double at once (and the
///    release that follows does nothing), otherwise the Tap fires when the wait is over;
///  - with both: a long press never also counts as a tap, and the second press of a double press held on is not also a long one.
/// Events that make no sense (a release with no press, a press while already down) are ignored. Whatever is in progress is dropped,
/// not delivered, when the configuration is replaced or reset: a press made under another configuration (another page) must not be
/// acted on under this one.
class KeyGestures : public QObject
{
    Q_OBJECT
public:
    enum Gesture { Tap, Long, Double };
    Q_ENUM(Gesture)

    struct KeyConfig {
        bool longPress = false;
        bool doublePress = false;
    };
    struct Timings {
        int longMs = 600;   // the time Studio uses for a long press
        int doubleMs = 300; // the wait for a second press
    };

    explicit KeyGestures(QObject *parent = nullptr);
    ~KeyGestures() override;

    /// Which keys are looked after, and for what. Drops whatever was in progress.
    void setKeys(const QMap<int, KeyConfig> &keys);
    bool handles(int key) const { return m_keys.contains(key); }
    /// Zero or negative times are replaced by the defaults.
    void setTimings(const Timings &t);
    Timings timings() const { return m_timings; }
    /// Drops whatever is in progress (the device went away, the page changed).
    void reset();

    /// A key went down or up. Keys that are not looked after are ignored.
    void onKey(int key, bool pressed);

Q_SIGNALS:
    void gesture(int key, KeyGestures::Gesture what);

private:
    enum class Phase { Idle, Down, LongFired, WaitingForSecond, SecondDown };
    struct State {
        KeyConfig config;
        Phase phase = Phase::Idle;
        QTimer *timer = nullptr; // the long press while Down, the wait for a second press while WaitingForSecond
        ~State();
    };
    void timerFired(int key);

    QMap<int, std::shared_ptr<State>> m_keys;
    Timings m_timings;
};
