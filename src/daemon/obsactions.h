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
//  - while OBS changes scene collection or profile it sends nothing (OBS's own documentation: a request then is undefined behaviour and
//    can crash it) and fails a key press at once; when OBS says it is done, everything (scenes, inputs, scene item ids) is read again;
//  - a screenshot is asked for as data and saved HERE under a name of our own (never a file written by OBS on its machine).
#pragma once

#include "action.h"
#include "obsclient.h"
#include "obssettings.h"

#include <QHash>
#include <QObject>
#include <QSet>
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

    // What OBS has, for the panel's choosers: kind is "scenes", "inputs", "transitions", "collections", "profiles" or "sources" (of `scene`).
    // `done` is called once, with the names in OBS's own order (without any that could never be used as a name, at most MaxListed) or why not.
    static constexpr int MaxListed = 1000;
    using ListReply = std::function<void(bool ok, const QStringList &items, const QString &error)>;
    void list(const QString &kind, const QString &scene, ListReply done);

    // OBS translates the names of what it makes: an OBS in Portuguese has the transitions Cortar and Esmaecer, and its own names for the global audio
    // devices. A key that says "Cut" or "Mic/Aux" (the English names, as the ready-made profiles have them) is matched by what the thing IS: a
    // transition by its kind (cut_transition, fade_transition ...), a global audio device by its role (mic1, desktop1 ...), which OBS reports in every
    // language. An exact name always wins (a transition the person named "Cut" is that one), and when nothing matches the name goes to OBS as it is
    // and OBS's own words come back. Scenes, scene collections, profiles and sources have no such id: they are the person's own names.
    struct Transition {
        QString name, kind;
    };
    static bool isTransitionAlias(const QString &wanted); // is it one of the English names of OBS's standard transitions?
    static bool isInputAlias(const QString &wanted);      // is it one of the English names of the global audio devices?
    static QString resolveTransition(const QList<Transition> &transitions, const QString &wanted);
    static QString resolveInput(const QSet<QString> &inputs, const QHash<QString, QString> &roles, const QString &wanted); // roles: "mic1" -> its name

    // Where screenshots go (the Pictures folder, in KDeck, by default) and how the person is told one was saved (a desktop notification by
    // default). For tests.
    void setScreenshotFolder(const QString &folder) { m_screenshotFolder = folder; }
    using Notifier = std::function<void(const QString &title, const QString &body)>;
    void setNotifier(Notifier notifier) { m_notifier = std::move(notifier); }

    // "stopped", "connecting", "connected", "authfailed" (OBS wants a password it was not given, or did not accept it) or "waiting"
    // (OBS is not there, or the connection was lost: trying again).
    QString status() const;
    QString statusError() const { return m_client.lastError(); }

Q_SIGNALS:
    void statusChanged();

private:
    struct State {
        bool record = false, stream = false, virtualCam = false, studioMode = false, replay = false;
        QString scene, preview, transition, collection, profile;
        QHash<QString, bool> muted;
        QHash<QString, bool> sourceOn; // sourceKey(scene, source) -> shown
    };

    void update();            // start or stop the connection as the profile and the settings ask
    void sync();              // after connecting: ask OBS what it is doing
    void applyLooks();        // put the state on the keys
    void onEvent(const QString &type, const QJsonObject &data);
    void onClientState();
    bool isOn(const Action &action) const; // is what this key follows on in OBS?
    QString notConnectedReason() const;
    void toggled(const Action &action, const QJsonObject &answer); // an answer to our own request is news too
    // Every request goes through here: while OBS changes scene collection or profile none is sent (the answer says why, at once).
    using Reply = ObsClient::Reply;
    void ask(const QString &type, const QJsonObject &data, Reply reply, int timeoutMs = 0);
    QSet<Action::ObsOp> usedStateOps() const; // the OBS ops of a normal press that show state: only what some key follows is read
    void syncMutes();                          // the mute state of every input a key follows (found by name, or by role for the English default names)
    void lookUpInputs(std::function<void()> then); // read the roles of the global audio devices and the names of the inputs, then go on
    bool anyInputAlias() const;                // does a key name a global audio device by its English default name?
    void syncSources();                      // the scene item id and the state of every source a key follows
    void forgetWhatBelongsToTheCollection(); // after a switch: the scenes, inputs and items are not the ones that were
    QList<Transition> m_transitions;           // what OBS has (read when a key follows the transition, and when one is chosen)
    QSet<QString> m_inputNames;
    QHash<QString, QString> m_roles;           // "mic1" -> the name OBS gives that input here
    static QString sourceKey(const QString &scene, const QString &source) { return scene + QLatin1Char('\x1f') + source; }
    void runSource(const Action &action, std::function<void(bool ok, const QJsonObject &, const QString &)> finish);
    void runScreenshot(std::function<void(const QString &error)> done);
    QString saveScreenshot(const QString &imageData, QString *savedAs) const;

    DeckService *m_service;
    QString m_path;
    ObsConnection m_conn;
    bool m_fileExists = false;
    QString m_settingsError;
    ObsClient m_client;
    State m_state;
    bool m_switching = false;            // OBS is between "changing" and "changed" for a scene collection or a profile
    QHash<QString, int> m_sourceIds;     // sourceKey -> scene item id (an id only means something in its scene, and only until the items change)
    QString m_screenshotFolder;
    Notifier m_notifier;
};
