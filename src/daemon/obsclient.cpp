// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "obsclient.h"

#include <KLocalizedString>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QUrl>
#include <QWebSocket>
#include <QWebSocketHandshakeOptions>

namespace {
// obs-websocket v5 opcodes
enum Op { Hello = 0, Identify = 1, Identified = 2, Event = 5, RequestOp = 6, RequestResponse = 7 };
// The events KDeck listens to: General, Config (the current scene collection and profile), Scenes, Inputs, Transitions, Outputs, SceneItems
// (a source shown or hidden) and Ui. Never the high-volume ones (volume meters, a scene item's transform: many times a second), and none of
// the rest (filters, media), which no key shows.
constexpr int Subscriptions = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 10);
constexpr int RpcVersion = 1;
constexpr quint64 MaxMessageBytes = 64ull * 1024 * 1024;
constexpr int AuthenticationFailed = 4009; // the WebSocket close code of a failed Identify
constexpr int Success = 100;               // RequestStatus::Success
constexpr int NotReady = 207;              // RequestStatus::NotReady: OBS is changing scene collection or exiting

QString frame(int op, const QJsonObject &d)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("op"), op}, {QStringLiteral("d"), d}}).toJson(QJsonDocument::Compact));
}
} // namespace

ObsClient::ObsClient(QObject *parent)
    : QObject(parent)
{
    m_retryTimer.setSingleShot(true);
    m_handshakeTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, &ObsClient::connectNow);
    connect(&m_handshakeTimer, &QTimer::timeout, this, [this] {
        lost(i18n("OBS did not answer. Is the WebSocket server in OBS (Tools > WebSocket Server Settings) the one at this address?"));
    });
}

ObsClient::~ObsClient()
{
    m_enabled = false;
    closeSocket();
    for (Pending &p : m_pending)
        delete p.timer; // the callbacks are not called from here: their owners may be going away too
    m_pending.clear();
}

QString ObsClient::authenticationString(const QString &password, const QString &salt, const QString &challenge)
{
    const QByteArray secret = QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Sha256).toBase64();
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray(secret + challenge.toUtf8()), QCryptographicHash::Sha256).toBase64());
}

void ObsClient::setTimings(int retryInitialMs, int retryMaxMs, int handshakeMs, int requestMs)
{
    m_retryInitial = m_retryNow = retryInitialMs;
    m_retryMax = retryMaxMs;
    m_handshakeMs = handshakeMs;
    m_requestMs = requestMs;
}

void ObsClient::setConnection(const QString &host, quint16 port, const QString &password)
{
    if (host == m_host && port == m_port && password == m_password)
        return;
    m_host = host;
    m_port = port;
    m_password = password;
    if (m_enabled) { // a new place or a new password is a new try, also after a refusal
        closeSocket();
        failPending(i18n("The connection to OBS was changed"));
        m_retryNow = m_retryInitial;
        m_retryTimer.stop();
        connectNow();
    }
}

void ObsClient::start()
{
    if (m_enabled)
        return;
    m_enabled = true;
    m_retryNow = m_retryInitial;
    connectNow();
}

void ObsClient::retryNow()
{
    if (!m_enabled || (m_state != Waiting && m_state != AuthFailed))
        return;
    m_retryNow = m_retryInitial;
    m_retryTimer.stop();
    connectNow();
}

void ObsClient::stop()
{
    m_enabled = false;
    m_retryTimer.stop();
    m_handshakeTimer.stop();
    closeSocket();
    failPending(i18n("OBS is not connected"));
    m_error.clear();
    setState(Stopped);
}

void ObsClient::setState(State s)
{
    if (s == m_state)
        return;
    m_state = s;
    Q_EMIT stateChanged(s);
}

void ObsClient::closeSocket()
{
    if (!m_socket)
        return;
    QWebSocket *s = m_socket;
    m_socket = nullptr;
    s->disconnect(this); // nothing it says from here on is ours to handle
    s->abort();
    s->deleteLater();
}

void ObsClient::connectNow()
{
    if (!m_enabled)
        return;
    closeSocket();
    m_askedForPassword = false;
    m_gotHello = false;
    setState(Connecting);
    auto *s = new QWebSocket(QStringLiteral("KDeck"), QWebSocketProtocol::VersionLatest, this);
    s->setMaxAllowedIncomingMessageSize(MaxMessageBytes); // a screenshot of a large canvas is one message
    m_socket = s;
    connect(s, &QWebSocket::textMessageReceived, this, &ObsClient::onText);
    connect(s, &QWebSocket::errorOccurred, this, [this, s] {
        if (s != m_socket)
            return;
        lost(i18n("Could not reach OBS at %1:%2: %3", m_host, QString::number(m_port), s->errorString()));
    });
    connect(s, &QWebSocket::disconnected, this, [this, s] {
        if (s != m_socket)
            return;
        if (int(s->closeCode()) == AuthenticationFailed) {
            lost(m_askedForPassword && m_password.isEmpty() ? i18n("OBS needs a password: enter the one set in its WebSocket Server Settings")
                                                            : i18n("OBS did not accept the password"),
                 false);
            return;
        }
        // Never said hello: it was not reached (Qt may announce the closing before the error, so the reason is taken from the socket)
        lost(m_gotHello ? i18n("The connection to OBS was closed")
                        : i18n("Could not reach OBS at %1:%2: %3", m_host, QString::number(m_port), s->errorString()));
    });
    QWebSocketHandshakeOptions options;
    options.setSubprotocols({QStringLiteral("obswebsocket.json")});
    QUrl url;
    url.setScheme(QStringLiteral("ws"));
    url.setHost(m_host);
    url.setPort(m_port);
    m_handshakeTimer.start(m_handshakeMs);
    s->open(QNetworkRequest(url), options);
}

void ObsClient::lost(const QString &why, bool retry)
{
    closeSocket();
    m_handshakeTimer.stop();
    failPending(i18n("The connection to OBS was lost"));
    m_error = why;
    if (!m_enabled) {
        setState(Stopped);
        return;
    }
    if (retry) {
        setState(Waiting);
        scheduleRetry();
    } else {
        setState(AuthFailed); // no timer: only a new connection setting tries again
    }
}

void ObsClient::scheduleRetry()
{
    m_retryTimer.start(m_retryNow);
    m_retryNow = qMin(m_retryNow * 2, m_retryMax);
}

void ObsClient::onText(const QString &text)
{
    const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
    const QJsonObject d = o.value(QStringLiteral("d")).toObject();
    switch (o.value(QStringLiteral("op")).toInt(-1)) {
    case Hello:
        onHello(d);
        break;
    case Identified:
        m_handshakeTimer.stop();
        m_error.clear();
        m_retryNow = m_retryInitial; // a good connection: the next loss starts from the short wait again
        setState(Connected);
        break;
    case RequestResponse: {
        const auto it = m_pending.find(d.value(QStringLiteral("requestId")).toString());
        if (it == m_pending.end())
            break; // one that timed out, or none of ours
        Pending p = it.value();
        m_pending.erase(it);
        delete p.timer;
        const QJsonObject status = d.value(QStringLiteral("requestStatus")).toObject();
        const int code = status.value(QStringLiteral("code")).toInt();
        if (status.value(QStringLiteral("result")).toBool() && code == Success) {
            p.reply(true, d.value(QStringLiteral("responseData")).toObject(), QString());
        } else {
            const QString comment = status.value(QStringLiteral("comment")).toString();
            if (code == NotReady)
                p.reply(false, QJsonObject(), i18n("OBS is busy (it may be changing scene collection): try again in a moment"));
            else
                p.reply(false, QJsonObject(), comment.isEmpty() ? i18n("OBS refused the request (code %1)", code) : comment);
        }
        break;
    }
    case Event:
        Q_EMIT event(d.value(QStringLiteral("eventType")).toString(), d.value(QStringLiteral("eventData")).toObject());
        break;
    default:
        break;
    }
}

void ObsClient::onHello(const QJsonObject &d)
{
    QJsonObject id{{QStringLiteral("rpcVersion"), RpcVersion}, {QStringLiteral("eventSubscriptions"), Subscriptions}};
    const QJsonObject auth = d.value(QStringLiteral("authentication")).toObject();
    m_gotHello = true;
    m_askedForPassword = !auth.isEmpty();
    if (m_askedForPassword && !m_password.isEmpty())
        id[QStringLiteral("authentication")] =
            authenticationString(m_password, auth.value(QStringLiteral("salt")).toString(), auth.value(QStringLiteral("challenge")).toString());
    if (m_socket)
        m_socket->sendTextMessage(frame(Identify, id));
}

void ObsClient::failPending(const QString &why)
{
    // The callbacks may start new requests: take them all out first.
    const QHash<QString, Pending> all = std::exchange(m_pending, {});
    for (auto it = all.begin(); it != all.end(); ++it) {
        delete it.value().timer;
        it.value().reply(false, QJsonObject(), why);
    }
}

void ObsClient::request(const QString &type, const QJsonObject &data, Reply reply, int timeoutMs)
{
    if (m_state != Connected || !m_socket) {
        const QString why = i18n("OBS is not connected");
        QTimer::singleShot(0, this, [reply = std::move(reply), why] { reply(false, QJsonObject(), why); });
        return;
    }
    const QString id = QStringLiteral("kdeck-%1").arg(++m_nextId);
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, id] {
        const auto it = m_pending.find(id);
        if (it == m_pending.end())
            return;
        Pending p = it.value();
        m_pending.erase(it);
        p.timer->deleteLater();
        p.reply(false, QJsonObject(), i18n("OBS did not answer"));
    });
    timer->start(timeoutMs > 0 ? timeoutMs : m_requestMs);
    m_pending.insert(id, {std::move(reply), timer});
    QJsonObject d{{QStringLiteral("requestType"), type}, {QStringLiteral("requestId"), id}};
    if (!data.isEmpty())
        d[QStringLiteral("requestData")] = data;
    m_socket->sendTextMessage(frame(RequestOp, d));
}
