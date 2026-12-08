// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "actionengine.h"
#include "deckservice.h"
#include "klipperclipboard.h"

// Makes the keys of the deck do things: key events from the service go to the ActionEngine, the engine's
// bindings follow the settings, and whatever is held is let go when the device goes away or the daemon stops.
// Page keys (next, prev, folder...) are handled here too: they move the deck and never reach the engine.
class DeckActions : public QObject
{
    Q_OBJECT
public:
    DeckActions(DeckService *service, InputSender *sender, QObject *parent = nullptr);

    ActionEngine *engine() { return &m_engine; }
    QString error() const { return m_engine.error(); }

Q_SIGNALS:
    void errorChanged();
    void errorReported(const QString &message); // see ActionEngine::errorReported

private:
    void refreshBindings();
    void onKey(const D200::ButtonEvent &event);

    DeckService *m_service;
    KlipperClipboard m_clipboard; // for Text actions
    ActionEngine m_engine;
};
