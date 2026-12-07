// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckservice.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>

// Exposes DeckService on the session bus as org.kde.kulanzi.Daemon at /Kulanzi.
// Read-only properties plus methods that answer invalid input with a real D-Bus error.
class DeckActions;

class DeckDBus : public QObject, public QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kulanzi.Daemon")
    Q_PROPERTY(bool Connected READ connected)
    Q_PROPERTY(QString DevicePath READ devicePath)
    Q_PROPERTY(QString LastError READ lastError)
    Q_PROPERTY(int Brightness READ brightness)
    Q_PROPERTY(QString Settings READ settingsJson) // the same JSON as deck.json
    Q_PROPERTY(QString ActionsError READ actionsError) // why key actions cannot run (empty when they can)
public:
    explicit DeckDBus(DeckService *service, QObject *parent = nullptr);
    // Claims `service` and exports the object; false if the name is already owned.
    bool registerOn(const QDBusConnection &bus, const QString &service);
    // Exports the object only; use when the name is already owned (for example by KDBusService).
    bool exportObject(const QDBusConnection &bus);

    bool connected() const { return m_service->manager()->state() == DeckManager::Connected; }
    QString devicePath() const { return m_service->manager()->devicePath(); }
    QString lastError() const { return m_service->lastError(); }
    int brightness() const { return m_service->settings().brightness; }
    QString settingsJson() const;
    QString actionsError() const;
    // The engine behind the keys' actions, for ActionsError. Not owned; pass nullptr to detach.
    void setActions(DeckActions *actions);

public Q_SLOTS:
    Q_SCRIPTABLE bool SetBrightness(int percent);
    Q_SCRIPTABLE bool SetSettings(const QString &json);
    Q_SCRIPTABLE void ApplyNow();

Q_SIGNALS:
    // A key of the device: 0..12 = row * 5 + column, 13 = the large cell.
    Q_SCRIPTABLE void KeyEvent(int index, bool pressed);

private:
    void notify(const QVariantMap &changed);

    DeckService *m_service;
    DeckActions *m_actions = nullptr;
    QDBusConnection m_bus;
};
