// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QDBusConnection>
#include <QString>

// Shows a notification through the desktop's own notification service (org.freedesktop.Notifications, which
// Plasma provides), so a Notify action needs no kdialog or notify-send. True when the request was sent: the service
// is on the bus. The notification is fire-and-forget; the service owns what happens to it.
bool showDesktopNotification(const QString &title, const QString &body, const QDBusConnection &bus = QDBusConnection::sessionBus());
