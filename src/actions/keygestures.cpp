// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "keygestures.h"

KeyGestures::KeyGestures(QObject *parent)
    : QObject(parent)
{
}

KeyGestures::~KeyGestures() = default;

// A state can go while its own timer is delivering its timeout (a gesture that moves the deck replaces the configuration), so the
// timer is not deleted on the spot.
KeyGestures::State::~State()
{
    timer->stop();
    timer->disconnect();
    timer->deleteLater();
}

void KeyGestures::setTimings(const Timings &t)
{
    const Timings defaults;
    m_timings.longMs = t.longMs > 0 ? t.longMs : defaults.longMs;
    m_timings.doubleMs = t.doubleMs > 0 ? t.doubleMs : defaults.doubleMs;
}

void KeyGestures::setKeys(const QMap<int, KeyConfig> &keys)
{
    m_keys.clear(); // the timers go with their states, and with them anything in progress
    for (auto it = keys.cbegin(); it != keys.cend(); ++it) {
        auto state = std::make_shared<State>();
        state->config = it.value();
        state->timer = new QTimer;
        state->timer->setSingleShot(true);
        const int key = it.key();
        connect(state->timer, &QTimer::timeout, this, [this, key] { timerFired(key); });
        m_keys.insert(key, state);
    }
}

void KeyGestures::reset()
{
    for (const auto &state : std::as_const(m_keys)) {
        state->timer->stop();
        state->phase = Phase::Idle;
    }
}

void KeyGestures::onKey(int key, bool pressed)
{
    const auto found = m_keys.constFind(key);
    if (found == m_keys.constEnd())
        return;
    const std::shared_ptr<State> keep = *found; // a handler of the signal may replace the configuration under our feet
    State &s = *keep;
    if (pressed) {
        switch (s.phase) {
        case Phase::Idle:
            s.phase = Phase::Down;
            if (s.config.longPress)
                s.timer->start(m_timings.longMs);
            return;
        case Phase::WaitingForSecond:
            s.timer->stop();
            s.phase = Phase::SecondDown;
            Q_EMIT gesture(key, Double);
            return;
        case Phase::Down:
        case Phase::LongFired:
        case Phase::SecondDown:
            return; // a duplicate down event
        }
        return;
    }
    switch (s.phase) {
    case Phase::Down:
        s.timer->stop();
        if (s.config.doublePress) {
            s.phase = Phase::WaitingForSecond;
            s.timer->start(m_timings.doubleMs);
        } else {
            s.phase = Phase::Idle;
            Q_EMIT gesture(key, Tap);
        }
        return;
    case Phase::LongFired:
    case Phase::SecondDown:
        s.phase = Phase::Idle;
        return;
    case Phase::Idle:
    case Phase::WaitingForSecond:
        return; // a release with no press: nothing to finish
    }
}

void KeyGestures::timerFired(int key)
{
    const auto found = m_keys.constFind(key);
    if (found == m_keys.constEnd())
        return;
    const std::shared_ptr<State> keep = *found;
    State &s = *keep;
    if (s.phase == Phase::Down) { // held long enough
        s.phase = Phase::LongFired;
        Q_EMIT gesture(key, Long);
    } else if (s.phase == Phase::WaitingForSecond) { // nobody pressed again
        s.phase = Phase::Idle;
        Q_EMIT gesture(key, Tap);
    }
}
