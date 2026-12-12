// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// What the daemon does with the system's sound (PipeWire), for the keys that mute the microphone or the speakers:
//  - carries out the keys (the engine hands them here, see ActionEngine::setAudioRunner): the DEFAULT microphone or the DEFAULT speakers are
//    muted or unmuted for every program at once, whichever window has the focus;
//  - shows whether they are muted on the keys that follow them: a key whose (normal) action is one of these, and that has two or more looks, shows
//    look 1 while it is muted and look 0 otherwise. The state is read when a key first needs it, kept up by what the sound system announces (a
//    keyboard's mute key, the volume applet) and by the answers to our own requests. It is applied to every page, not only the one showing, and
//    again whenever the profile changes (DeckService forgets a look when its key's face is edited);
//  - looks at the sound system only while some key of the profile uses it.
// The sound system is behind AudioBackend, so that the rest can be tested without one. WpctlBackend is the real one: it runs wpctl (WirePlumber's
// tool, which has to be installed with PipeWire) to read and set the state, and `pactl subscribe` to be told when something changes.
#pragma once

#include "action.h"

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>

class DeckService;

class AudioBackend : public QObject
{
    Q_OBJECT
public:
    enum Target { Microphone, Speakers }; // the default input and the default output
    // ok: it could be asked; muted: the answer; error: why not (in words for the person)
    using Reply = std::function<void(bool ok, bool muted, const QString &error)>;
    using QObject::QObject;

    virtual void read(Target target, Reply reply) = 0;   // is it muted?
    virtual void toggle(Target target, Reply reply) = 0; // mute it if it is not, unmute it if it is; replies with the state it has NOW
    virtual void watch(bool on) = 0;                      // announce changes (changed()) while on

Q_SIGNALS:
    void changed(); // something about the sound may have changed: ask again
};

class WpctlBackend : public AudioBackend
{
    Q_OBJECT
public:
    // How a program is run: it is told whether it could be started, its exit code and what it printed (standard output and error together).
    using Runner = std::function<void(const QString &program, const QStringList &args, std::function<void(bool started, int exitCode, const QString &output)> done)>;
    explicit WpctlBackend(Runner runner = Runner(), QObject *parent = nullptr);

    void read(Target target, Reply reply) override;
    void toggle(Target target, Reply reply) override;
    void watch(bool on) override;

    // The command that tells us about changes (default: `pactl subscribe`). For tests.
    void setSubscribeCommand(const QString &program, const QStringList &args);
    // "Volume: 0.40 [MUTED]" -> muted; "Volume: 0.40" -> not. False for anything else.
    static bool parseVolume(const QString &output, bool *muted);
    static QString nodeName(Target target); // @DEFAULT_AUDIO_SOURCE@ or @DEFAULT_AUDIO_SINK@

private:
    void run(const QStringList &args, std::function<void(bool started, int code, const QString &out)> done);
    void startSubscribe();
    void onSubscribeOutput();

    Runner m_runner;
    QString m_subProgram;
    QStringList m_subArgs;
    QProcess *m_sub = nullptr;
    QByteArray m_subBuffer;
    QTimer m_retry;
    QTimer m_poll; // when `pactl` is not there: ask again now and then
    bool m_watching = false;
};

class AudioActions : public QObject
{
    Q_OBJECT
public:
    // `backend` is not owned.
    explicit AudioActions(DeckService *service, AudioBackend *backend, QObject *parent = nullptr);

    // For ActionEngine::setAudioRunner: carries out the action and calls `done` once, with "" when it worked and otherwise why not.
    void run(const Action &action, std::function<void(const QString &error)> done);

    bool usesAudio() const; // does any key of the profile do an audio action (on any press)?

private:
    void update();    // watch the sound system, or let it go, as the profile asks
    void refresh();   // read what some key follows
    void applyLooks();
    static AudioBackend::Target targetOf(const Action &action);

    DeckService *m_service;
    AudioBackend *m_backend;
    QTimer m_debounce;
    bool m_reading = false, m_again = false;
    bool m_known[2] = {false, false};
    bool m_muted[2] = {false, false};
};
