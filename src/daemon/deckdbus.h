// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckservice.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>

// Exposes DeckService on the session bus as org.kde.kdeck.Daemon at /KDeck.
// Read-only properties plus methods that answer invalid input with a real D-Bus error.
class DeckActions;

class DeckDBus : public QObject, public QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kdeck.Daemon")
    Q_PROPERTY(bool Connected READ connected)
    Q_PROPERTY(QString DevicePath READ devicePath)
    Q_PROPERTY(QString LastError READ lastError)
    Q_PROPERTY(int Brightness READ brightness)
    Q_PROPERTY(QString Settings READ settingsJson) // what the deck shows now: shared values + the current page's keys (version 1 JSON)
    Q_PROPERTY(QString Profile READ profileJson)   // the whole of deck.json (version 2: all the pages)
    Q_PROPERTY(QString CurrentPage READ currentPage) // the id of the page the deck is showing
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
    QString profileJson() const;
    QString currentPage() const { return m_service->currentPage(); }
    QString actionsError() const;
    // The engine behind the keys' actions, for ActionsError. Not owned; pass nullptr to detach.
    void setActions(DeckActions *actions);

public Q_SLOTS:
    Q_SCRIPTABLE bool SetBrightness(int percent);
    Q_SCRIPTABLE bool SetSettings(const QString &json); // edits the shared values and the CURRENT page
    Q_SCRIPTABLE bool SetProfile(const QString &json);  // replaces the whole file
    Q_SCRIPTABLE bool GoToPage(const QString &id);
    // op: next, prev, back, goto, folder (the last two need a page id). True when the page changed.
    Q_SCRIPTABLE bool Navigate(const QString &op, const QString &page);
    Q_SCRIPTABLE void ApplyNow();
    // Which look of a key shows (0 = its own; the file's "looks" are 1, 2, ...). Runtime only, nothing is saved. A key whose look
    // follows something outside (OBS, a script) is told here. InvalidArgs for a page, key or look that does not exist and for a key
    // without looks. KeyLook is 0 for anything that is not there.
    Q_SCRIPTABLE bool SetKeyLook(const QString &page, int index, int look);
    Q_SCRIPTABLE int KeyLook(const QString &page, int index);
    // Called by the KWin script (data/kdeck-tracker.js) whenever the focused window or its title changes.
    Q_SCRIPTABLE void ActiveWindowChanged(const QString &desktopFile, const QString &windowClass, const QString &caption);

Q_SIGNALS:
    // A key of the device: 0..12 = row * 5 + column, 13 = the large cell.
    Q_SCRIPTABLE void KeyEvent(int index, bool pressed);
    // A key's look changed (also on a page that is not showing): page id, key 0..12, look.
    Q_SCRIPTABLE void KeyLookChanged(const QString &page, int index, int look);

private:
    void notify(const QVariantMap &changed);

    DeckService *m_service;
    DeckActions *m_actions = nullptr;
    QDBusConnection m_bus;
};
