// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The connection to OBS Studio's own WebSocket server (obs-websocket v5, built into OBS 28 and later; Tools > WebSocket Server
// Settings). One connection, kept up by itself: it says hello, proves the password when OBS asks for one, sends requests and
// matches their answers by id, hands on the events, and when OBS goes away (or is not running yet) it tries again, slowly and
// quietly, until it is stopped. A wrong password is a state of its own and is not retried: that would only hammer OBS with it.
//
// Nothing here knows what a key is. The daemon builds the actions and the key feedback on top (see ObsActions).
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <functional>

class QWebSocket;

class ObsClient : public QObject
{
    Q_OBJECT
public:
    enum State {
        Stopped,    // not trying (start() has not been called, or stop() has)
        Connecting, // opening the socket or waiting for OBS's hello and answer
        Connected,  // identified: requests and events work
        AuthFailed, // OBS wants a password it was not given, or did not accept it; not retried until the connection changes
        Waiting,    // OBS is not there (not running, the server is off) or the connection was lost: a retry is on its way
    };
    Q_ENUM(State)

    explicit ObsClient(QObject *parent = nullptr);
    ~ObsClient() override;

    // Where OBS listens. Changing it while running reconnects (also out of AuthFailed); setting the same again does nothing.
    void setConnection(const QString &host, quint16 port, const QString &password);
    void start();
    void stop();
    // "Try now": when a retry is being waited for (OBS was not there, or refused the password), connects at once and starts the waits
    // over. Does nothing while connecting, connected or stopped.
    void retryNow();

    State state() const { return m_state; }
    bool connected() const { return m_state == Connected; }
    // Why the connection is not up, in words for the person using it; empty while connected.
    QString lastError() const { return m_error; }

    // Called once with the outcome: ok, OBS's responseData, and (when not ok) why. The callback never runs inside this call, and
    // never after the client is gone.
    using Reply = std::function<void(bool ok, const QJsonObject &data, const QString &error)>;
    // `timeoutMs` is how long this one may take (the usual one when 0): OBS blocks on a scene collection change, and a screenshot is big.
    void request(const QString &type, const QJsonObject &data, Reply reply, int timeoutMs = 0);

    // retryInitialMs doubles after every failed try up to retryMaxMs; handshakeMs is how long OBS has to say hello and accept the
    // identification; requestMs how long an answer may take. For tests.
    void setTimings(int retryInitialMs, int retryMaxMs, int handshakeMs, int requestMs);

    // The proof of the password, as obs-websocket v5 defines it: base64(sha256(base64(sha256(password + salt)) + challenge)).
    static QString authenticationString(const QString &password, const QString &salt, const QString &challenge);

Q_SIGNALS:
    void stateChanged(ObsClient::State state);
    // An event from OBS: its eventType (CurrentProgramSceneChanged, RecordStateChanged, ...) and its eventData.
    void event(const QString &type, const QJsonObject &data);

private:
    struct Pending {
        Reply reply;
        QTimer *timer = nullptr;
    };

    void connectNow();
    void onText(const QString &text);
    void onHello(const QJsonObject &d);
    void lost(const QString &why, bool retry = true);
    void closeSocket();
    void failPending(const QString &why);
    void setState(State s);
    void scheduleRetry();

    QString m_host = QStringLiteral("127.0.0.1");
    quint16 m_port = 4455;
    QString m_password;
    bool m_enabled = false;
    State m_state = Stopped;
    QString m_error;
    QPointer<QWebSocket> m_socket;
    bool m_askedForPassword = false; // the hello of this connection carried a challenge
    bool m_gotHello = false;         // OBS said hello on this connection: it was reached
    QTimer m_retryTimer, m_handshakeTimer;
    int m_retryInitial = 1000, m_retryMax = 30000, m_retryNow = 1000, m_handshakeMs = 5000, m_requestMs = 5000;
    quint64 m_nextId = 0;
    QHash<QString, Pending> m_pending;
};
