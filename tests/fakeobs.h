// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// A stand-in for OBS Studio's WebSocket server (obs-websocket v5), for tests: it says Hello, checks the Identify (with the
// password's authentication string when it has one), answers requests from a script and sends events when told to. It listens on
// a free port of this machine only. The authentication string it expects is NOT computed with the client's formula: the test gives
// it the value, worked out separately (see the test), so a wrong formula in the client cannot pass by agreeing with itself.
#pragma once

#include "obssettings.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QHash>
#include <QTcpServer>
#include <QTimer>
#include <QWebSocket>
#include <QWebSocketServer>
#include <functional>

// A connection to a port where nothing listens. EVERY test that builds the daemon's OBS part passes this as the connection to fall back
// to when there is no settings file: the default is OBS Studio's own port, and a test must never find the real OBS of the person who is
// running it (a press that reached it would toggle their recording).
inline ObsConnection nowhere()
{
    QTcpServer s;
    s.listen(QHostAddress::LocalHost, 0);
    ObsConnection c;
    c.port = s.serverPort(); // it is closed again when `s` goes: nothing listens there
    return c;
}

class FakeObs : public QObject
{
    Q_OBJECT
public:
    // What a request gets back: the status code (100 = success) and the response data.
    struct Answer {
        int code = 100;
        QString comment;
        QJsonObject data;
    };
    using Script = std::function<Answer(const QString &type, const QJsonObject &data)>;

    explicit FakeObs(QObject *parent = nullptr)
        : QObject(parent)
        , m_server(QStringLiteral("fake-obs"), QWebSocketServer::NonSecureMode)
    {
        m_server.setSupportedSubprotocols({QStringLiteral("obswebsocket.json")});
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QWebSocketServer::newConnection, this, [this] {
            QWebSocket *s = m_server.nextPendingConnection();
            ++m_connections;
            m_subprotocol = s->subprotocol();
            m_sockets << s;
            connect(s, &QWebSocket::textMessageReceived, this, [this, s](const QString &text) { onMessage(s, text); });
            connect(s, &QWebSocket::disconnected, this, [this, s] {
                m_sockets.removeAll(s);
                m_identified.remove(s);
                s->deleteLater();
            });
            if (m_dropNext > 0) {
                --m_dropNext;
                s->close(QWebSocketProtocol::CloseCodeGoingAway);
                return;
            }
            if (!m_silent)
                sendHello(s);
        });
    }

    quint16 port() const { return m_server.serverPort(); }

    // With a password the Hello carries a challenge, and an Identify must carry exactly `expectedAuth`.
    void requirePassword(const QString &salt, const QString &challenge, const QString &expectedAuth)
    {
        m_salt = salt;
        m_challenge = challenge;
        m_expectedAuth = expectedAuth;
        m_needsAuth = true;
    }
    void setScript(Script s) { m_script = std::move(s); }
    // Never says Hello (a server that accepts and then says nothing).
    void setSilent(bool silent) { m_silent = silent; }
    // Closes the next `n` connections as soon as they are made (OBS starting up, a server that is not ready).
    void dropNext(int n) { m_dropNext = n; }
    // Sends no answer to a request of this type.
    void ignore(const QString &type) { m_ignored << type; }
    // Answers a request of this type only after `ms` (OBS blocks on a scene collection change until it is done).
    void delay(const QString &type, int ms) { m_delays.insert(type, ms); }

    void sendEvent(const QString &type, const QJsonObject &data, int intent = 0)
    {
        QJsonObject d{{"eventType", type}, {"eventIntent", intent}, {"eventData", data}};
        for (QWebSocket *s : std::as_const(m_sockets))
            if (m_identified.contains(s))
                s->sendTextMessage(frame(5, d));
    }
    void closeAll(QWebSocketProtocol::CloseCode code, const QString &reason = {})
    {
        for (QWebSocket *s : std::as_const(m_sockets))
            s->close(code, reason);
    }
    // A client is back within milliseconds of being closed. A test that looks at what being disconnected does stops the
    // listening first, and resumes it when it wants the client back.
    void stopListening()
    {
        m_port = m_server.serverPort();
        m_server.close();
    }
    void resumeListening() { m_server.listen(QHostAddress::LocalHost, m_port); }

    int connections() const { return m_connections; }
    int clients() const { return int(m_identified.size()); }
    QString subprotocol() const { return m_subprotocol; }
    QList<QJsonObject> identifies;                        // the data of every Identify received
    QList<QPair<QString, QJsonObject>> requests;          // every request received: type, data
    QList<int> opcodesReceived;

private:
    static QString frame(int op, const QJsonObject &d)
    {
        return QString::fromUtf8(QJsonDocument(QJsonObject{{"op", op}, {"d", d}}).toJson(QJsonDocument::Compact));
    }
    void sendHello(QWebSocket *s)
    {
        QJsonObject d{{"obsStudioVersion", "33.0.3"}, {"obsWebSocketVersion", "5.5.2"}, {"rpcVersion", 1}};
        if (m_needsAuth)
            d["authentication"] = QJsonObject{{"challenge", m_challenge}, {"salt", m_salt}};
        s->sendTextMessage(frame(0, d));
    }
    void onMessage(QWebSocket *s, const QString &text)
    {
        const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
        const int op = o.value("op").toInt(-1);
        const QJsonObject d = o.value("d").toObject();
        opcodesReceived << op;
        if (op == 1) { // Identify
            identifies << d;
            if (m_needsAuth && d.value("authentication").toString() != m_expectedAuth) {
                s->close(QWebSocketProtocol::CloseCode(4009), QStringLiteral("Authentication failed."));
                return;
            }
            m_identified << s;
            s->sendTextMessage(frame(2, QJsonObject{{"negotiatedRpcVersion", 1}}));
        } else if (op == 6) { // Request
            const QString type = d.value("requestType").toString();
            const QJsonObject data = d.value("requestData").toObject();
            requests.append({type, data});
            if (!m_identified.contains(s) || m_ignored.contains(type))
                return;
            const Answer a = m_script ? m_script(type, data) : Answer();
            QJsonObject status{{"result", a.code == 100}, {"code", a.code}};
            if (!a.comment.isEmpty())
                status["comment"] = a.comment;
            QJsonObject r{{"requestType", type}, {"requestId", d.value("requestId")}, {"requestStatus", status}};
            if (!a.data.isEmpty())
                r["responseData"] = a.data;
            const QString answer = frame(7, r);
            if (const int ms = m_delays.value(type, 0); ms > 0)
                QTimer::singleShot(ms, s, [s, answer] { s->sendTextMessage(answer); }); // (s is the context: gone with the socket)
            else
                s->sendTextMessage(answer);
        }
    }

    QList<QWebSocket *> m_sockets;
    QSet<QWebSocket *> m_identified;
    Script m_script;
    QStringList m_ignored;
    QHash<QString, int> m_delays;
    QString m_salt, m_challenge, m_expectedAuth, m_subprotocol;
    bool m_needsAuth = false, m_silent = false;
    int m_connections = 0, m_dropNext = 0;
    quint16 m_port = 0;
    // Declared last, so it is destroyed first: its sockets say "disconnected" while it goes, and the lambdas above use the members.
    QWebSocketServer m_server;
};
