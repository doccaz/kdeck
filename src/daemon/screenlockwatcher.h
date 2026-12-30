// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>

/// Says whether the screen is locked, as org.freedesktop.ScreenSaver (KDE's screen locker) reports it.
class ScreenLockWatcher : public QObject
{
    Q_OBJECT
public:
    explicit ScreenLockWatcher(const QDBusConnection &bus, const QString &service = QStringLiteral("org.freedesktop.ScreenSaver"),
                               QObject *parent = nullptr);
    bool isLocked() const { return m_locked; }

Q_SIGNALS:
    void lockedChanged(bool locked);

private Q_SLOTS:
    void onActiveChanged(bool active);

private:
    void ask();
    void set(bool locked);

    QDBusConnection m_bus;
    QString m_service;
    QDBusServiceWatcher m_watcher;
    quint64 m_news = 0; // counts what has been learned, so that an answer that arrives late is told from a current one
    bool m_locked = false;
};
