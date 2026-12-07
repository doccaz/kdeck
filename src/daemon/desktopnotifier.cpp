// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "desktopnotifier.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QVariantMap>

bool showDesktopNotification(const QString &title, const QString &body, const QDBusConnection &bus)
{
    const QString service = QStringLiteral("org.freedesktop.Notifications");
    if (!bus.isConnected() || !bus.interface() || !bus.interface()->isServiceRegistered(service))
        return false;
    QDBusMessage m = QDBusMessage::createMethodCall(service, QStringLiteral("/org/freedesktop/Notifications"), service, QStringLiteral("Notify"));
    m << QStringLiteral("Kulanzi")       // app name
      << uint(0)                          // replaces nothing: every press is its own notification
      << QStringLiteral("input-keyboard") // icon: a stock one, so it shows even before our own icon is installed
      << title << body
      << QStringList()                    // no action buttons
      << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.kde.kulanzi")}}
      << int(-1);                         // the service's default timeout
    return !bus.asyncCall(m).isError();
}
