// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "d200client.h"

#include "d200transport.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace D200 {

QByteArray LabelStyle::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("Align"), align);
    o.insert(QStringLiteral("Color"), color);
    o.insert(QStringLiteral("FontName"), fontName);
    o.insert(QStringLiteral("ShowTitle"), showTitle);
    o.insert(QStringLiteral("Size"), size);
    o.insert(QStringLiteral("Weight"), weight);
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

} // namespace D200

D200Client::D200Client(D200Transport *transport, QObject *parent)
    : QObject(parent)
    , m_clock([] { return QTime::currentTime(); })
{
    m_timer.setInterval(DefaultKeepAliveMs);
    connect(&m_timer, &QTimer::timeout, this, &D200Client::sendKeepAlive);
    if (transport)
        setTransport(transport);
}

void D200Client::setTransport(D200Transport *transport)
{
    if (m_transport)
        disconnect(m_transport, nullptr, this, nullptr);
    m_timer.stop();
    m_transport = transport;
    if (m_transport) {
        connect(m_transport, &D200Transport::reportReceived, this, &D200Client::onReport);
        connect(m_transport, &D200Transport::closed, this, &D200Client::onTransportClosed);
    }
    if (m_started && m_transport && m_transport->isOpen())
        beginSession();
    else
        setConnected(false);
}

bool D200Client::start()
{
    if (!m_transport || !m_transport->isOpen())
        return false;
    if (m_started)
        return true;
    m_started = true;
    beginSession();
    return true;
}

void D200Client::stop()
{
    if (!m_started)
        return;
    m_started = false;
    m_timer.stop();
    setConnected(false);
}

bool D200Client::isConnected() const
{
    return m_started && m_transport && m_transport->isOpen();
}

void D200Client::setKeepAliveInterval(int ms)
{
    if (ms > 0)
        m_timer.setInterval(ms);
}

void D200Client::setLabelStyle(const D200::LabelStyle &style)
{
    m_style = style;
    if (isConnected())
        sendLabelStyle();
}

void D200Client::setSmallWindow(const D200::SmallWindow &window)
{
    m_window = window;
    if (isConnected())
        sendKeepAlive();
}

bool D200Client::setBrightness(int percent)
{
    if (percent < 0 || percent > 100)
        return false;
    return send(D200::SetBrightness, QByteArray::number(percent));
}

bool D200Client::uploadPage(const QList<D200::PageKey> &keys, bool partial, QString *error)
{
    const D200::PageZip zip = D200::buildPageZip(keys);
    if (!zip.error.isEmpty()) {
        if (error)
            *error = zip.error;
        return false;
    }
    if (!send(partial ? D200::PartialUpdateButtons : D200::SetButtons, zip.data)) {
        if (error)
            *error = QStringLiteral("could not write to the device");
        return false;
    }
    return true;
}

bool D200Client::send(quint16 command, const QByteArray &payload)
{
    if (!m_transport || !m_transport->isOpen())
        return false;
    for (const QByteArray &packet : D200::encode(command, payload)) {
        if (!m_transport->writeReport(packet))
            return false;
    }
    return true;
}

void D200Client::sendKeepAlive()
{
    const QString text = QStringLiteral("%1|%2|%3|%4|%5")
                             .arg(int(m_window.mode))
                             .arg(m_window.cpu)
                             .arg(m_window.mem)
                             .arg(m_clock().toString(QStringLiteral("HH:mm:ss")))
                             .arg(m_window.gpu);
    send(D200::SmallWindowData, text.toLatin1());
}

void D200Client::sendLabelStyle()
{
    send(D200::SetLabelStyle, m_style.toJson());
}

void D200Client::beginSession()
{
    sendLabelStyle();
    sendKeepAlive();
    m_timer.start();
    setConnected(true);
}

void D200Client::setConnected(bool connected)
{
    if (m_connected == connected)
        return;
    m_connected = connected;
    Q_EMIT connectedChanged(connected);
}

void D200Client::onReport(const QByteArray &report)
{
    const auto frame = D200::decode(report);
    if (!frame)
        return;
    if (frame->command == D200::ButtonEventCommand) {
        if (const auto event = D200::parseButtonEvent(*frame))
            Q_EMIT buttonEvent(*event);
    } else if (frame->command == D200::DeviceInfo) {
        const int nul = frame->payload.indexOf('\0');
        Q_EMIT deviceInfoReceived(nul < 0 ? frame->payload : frame->payload.left(nul));
    }
}

void D200Client::onTransportClosed()
{
    m_timer.stop();
    setConnected(false);
}
