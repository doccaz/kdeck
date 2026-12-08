// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QObject>

#include <functional>

class DeckActions;
class DeckService;

// Tells the person when something goes wrong, as a notification from the desktop's own notification service, which needs nothing
// installed beside the daemon: a key that cannot do what it should (an application that is not installed, no clipboard service, no
// input device) and the problems of the device and the settings file. KDE's configurable notification events (KNotification) drop
// the events of a program that has no notification file installed, which hid exactly these messages in a build run from the source
// tree. The device being plugged and unplugged still goes through KNotification.
class ErrorNotifier : public QObject
{
    Q_OBJECT
public:
    // True when the notification could be sent. The default is showDesktopNotification.
    using Notify = std::function<bool(const QString &title, const QString &body)>;

    // `title` is what the notification is called ("Ulanzi D200"); either source may be null.
    ErrorNotifier(DeckService *service, DeckActions *actions, const QString &title, Notify notify = {}, QObject *parent = nullptr);

private:
    void report(const QString &message);

    QString m_title;
    Notify m_notify;
};
