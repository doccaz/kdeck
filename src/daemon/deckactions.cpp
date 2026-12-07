// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckactions.h"

DeckActions::DeckActions(DeckService *service, InputSender *sender, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_engine(sender)
{
    connect(service, &DeckService::buttonEvent, this, [this](const D200::ButtonEvent &e) { m_engine.onKey(e.index, e.pressed); });
    connect(service, &DeckService::settingsChanged, this, &DeckActions::refreshBindings);
    connect(service, &DeckService::stateChanged, this, [this](DeckManager::State s) {
        if (s == DeckManager::Connected)
            refreshBindings(); // the file was loaded before the device was looked for
        else
            m_engine.releaseAll(); // the device went away: nothing may stay held
    });
    connect(&m_engine, &ActionEngine::errorChanged, this, &DeckActions::errorChanged);
    refreshBindings();
}

void DeckActions::refreshBindings()
{
    const ActionBindings wanted = DeckStore::bindingsFrom(m_service->settings());
    if (!(wanted == m_engine.bindings())) // a brightness change must not let go of a held key
        m_engine.setBindings(wanted);
}
