// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "errornotifier.h"

#include "deckactions.h"
#include "deckservice.h"
#include "desktopnotifier.h"

ErrorNotifier::ErrorNotifier(DeckService *service, DeckActions *actions, const QString &title, Notify notify, QObject *parent)
    : QObject(parent)
    , m_title(title)
    , m_notify(notify ? std::move(notify) : Notify([](const QString &t, const QString &b) { return showDesktopNotification(t, b); }))
{
    if (service)
        connect(service, &DeckService::errorOccurred, this, &ErrorNotifier::report);
    if (actions)
        connect(actions, &DeckActions::errorReported, this, &ErrorNotifier::report); // every time, also for the same reason again
}

void ErrorNotifier::report(const QString &message)
{
    if (message.isEmpty())
        return;
    qWarning("kdeck: %s", qPrintable(message));
    m_notify(m_title, message);
}
