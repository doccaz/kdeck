// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// What the daemon does with OBS Studio, on top of ObsClient:
//  - keeps the connection up while the profile has a key that controls OBS (or the user has set a connection up in the panel),
//    and leaves OBS alone otherwise;
//  - carries out the keys' OBS actions (the engine hands them here, see ActionEngine::setObsRunner);
//  - shows what OBS is doing on the keys that follow it: a key whose (normal) action is record, stream, virtual camera, Studio Mode,
//    a scene or an input's mute, and that has two or more looks, shows look 1 while that is on and look 0 otherwise. The state is
//    read after every (re)connect, kept up by OBS's events and by the answers to our own requests, and it is all "off" while OBS is
//    not connected. It is applied to every page, not only the one showing, and again whenever the profile changes (DeckService
//    forgets a look when its key's face is edited).
#pragma once

#include "obsclient.h"
#include "obssettings.h"

#include <QHash>
#include <QObject>
#include <functional>

struct Action;
class DeckService;

class ObsActions : public QObject
{
    Q_OBJECT
public:
    // `fallback` is the connection used while there is no (usable) settings file: OBS Studio's default one for the daemon, and for a test
    // a place where nothing listens (see tests/fakeobs.h).
    explicit ObsActions(DeckService *service, const QString &settingsPath = ObsSettings::defaultPath(), const ObsConnection &fallback = ObsConnection(),
                        QObject *parent = nullptr);

    ObsClient *client() { return &m_client; }

    // For ActionEngine::setObsRunner: carries out the action and calls `done` once, with "" when it worked and otherwise why not.
    void run(const Action &action, std::function<void(const QString &error)> done);

    bool usesObs() const; // does any key of the profile control OBS (on any press)?

    QString host() const { return m_conn.host; }
    quint16 port() const { return m_conn.port; }
    bool hasPassword() const { return !m_conn.password.isEmpty(); }
    // For the daemon's own use (to keep it when the address changes). Never put it on the bus or in a message.
    QString password() const { return m_conn.password; }
    // Saves the connection (host, port, password) and uses it at once. Returns why not when it cannot be used (nothing changes then).
    QString setConnection(const ObsConnection &connection);
    // Why the settings file could not be used when it was read (empty when it could, or when there is none).
    QString settingsError() const { return m_settingsError; }

    // "stopped", "connecting", "connected", "authfailed" (OBS wants a password it was not given, or did not accept it) or "waiting"
    // (OBS is not there, or the connection was lost: trying again).
    QString status() const;
    QString statusError() const { return m_client.lastError(); }

Q_SIGNALS:
    void statusChanged();

private:
    struct State {
        bool record = false, stream = false, virtualCam = false, studioMode = false;
        QString scene;
        QHash<QString, bool> muted;
    };

    void update();            // start or stop the connection as the profile and the settings ask
    void sync();              // after connecting: ask OBS what it is doing
    void applyLooks();        // put the state on the keys
    void onEvent(const QString &type, const QJsonObject &data);
    void onClientState();
    bool isOn(const Action &action) const; // is what this key follows on in OBS?
    QString notConnectedReason() const;
    void toggled(const Action &action, const QJsonObject &answer); // an answer to our own request is news too

    DeckService *m_service;
    QString m_path;
    ObsConnection m_conn;
    bool m_fileExists = false;
    QString m_settingsError;
    ObsClient m_client;
    State m_state;
};
