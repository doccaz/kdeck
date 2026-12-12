// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "actionengine.h"
#include "deckservice.h"
#include "keygestures.h"
#include "klipperclipboard.h"

// Makes the keys of the deck do things: key events from the service go to the ActionEngine, the engine's
// bindings follow the settings, and whatever is held is let go when the device goes away or the daemon stops.
// Page keys (next, prev, folder...) are handled here too: they move the deck and never reach the engine.
class AudioActions;
class ObsActions;

class DeckActions : public QObject
{
    Q_OBJECT
public:
    DeckActions(DeckService *service, InputSender *sender, QObject *parent = nullptr);
    // Where the keys' OBS actions go. Not owned; without it an OBS key reports that OBS control is not set up.
    void setObsActions(ObsActions *obs);
    // Where the keys' audio actions (mute the microphone or the speakers) go. Not owned; without it such a key reports that audio control is not set up.
    void setAudioActions(AudioActions *audio);

    ActionEngine *engine() { return &m_engine; }
    KeyGestures *gestures() { return &m_gestures; } // its times can be changed (tests)
    QString error() const { return m_engine.error(); }

Q_SIGNALS:
    void errorChanged();
    void errorReported(const QString &message); // see ActionEngine::errorReported

private:
    void refreshBindings();
    void onKey(const D200::ButtonEvent &event);
    void onGesture(int key, KeyGestures::Gesture what);
    bool cycles(int key) const; // does the key of the current page move to its next look when it is pressed?

    DeckService *m_service;
    KlipperClipboard m_clipboard; // for Text actions
    ActionEngine m_engine;
    // Keys with a long or a double press are looked after by m_gestures instead of acting on the press. m_layout is what it was
    // configured with, compared as a value: it is replaced (and what was in progress dropped) only when a binding a gesture depends
    // on changes, so a brightness change never resets a press in progress and a press made on one page is never acted on as
    // another page's.
    KeyGestures m_gestures;
    DeckStore::GestureLayout m_layout;
    // A plain key that cycles advances its look when it comes UP (so the highlight of the press is not wiped away as the finger lands);
    // this remembers, from the press, the page it was on (a page key has moved the deck by then).
    QHash<int, QString> m_cycling;
};
