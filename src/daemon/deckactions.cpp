// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckactions.h"

#include "desktopnotifier.h"

DeckActions::DeckActions(DeckService *service, InputSender *sender, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_engine(sender)
{
    // A Text action goes through Klipper's clipboard, a Notify action to the desktop's notification service. (Tests replace
    // these before pressing anything.)
    m_engine.setClipboard(&m_clipboard);
    m_engine.setNotifier([](const QString &title, const QString &body) { return showDesktopNotification(title, body); });
    connect(service, &DeckService::buttonEvent, this, &DeckActions::onKey);
    connect(service, &DeckService::settingsChanged, this, &DeckActions::refreshBindings);
    connect(service, &DeckService::stateChanged, this, [this](DeckManager::State s) {
        if (s == DeckManager::Connected)
            refreshBindings(); // the file was loaded before the device was looked for
        else
            m_engine.releaseAll(); // the device went away: nothing may stay held
    });
    connect(&m_engine, &ActionEngine::errorChanged, this, &DeckActions::errorChanged);
    connect(&m_engine, &ActionEngine::errorReported, this, &DeckActions::errorReported);
    refreshBindings();
}

void DeckActions::onKey(const D200::ButtonEvent &e)
{
    // Only a press moves the deck. The release of a page key needs no care: by then the page may have changed,
    // but the engine ignores a release for a key it never saw pressed.
    if (e.pressed) {
        for (const DeckKeySpec &k : m_service->settings().page) {
            if (k.index == e.index && k.nav) {
                m_service->navigate(*k.nav);
                return;
            }
        }
    }
    m_engine.onKey(e.index, e.pressed);
}

void DeckActions::refreshBindings()
{
    const ActionBindings wanted = DeckStore::bindingsFrom(m_service->settings());
    if (!(wanted == m_engine.bindings())) // a brightness change must not let go of a held key
        m_engine.setBindings(wanted);
}
