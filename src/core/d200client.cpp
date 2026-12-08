// SPDX-FileCopyrightText: 2026 KDeck contributors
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
    , m_clock([] { return QDateTime::currentDateTime(); })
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
    const QJsonObject font = QJsonDocument::fromJson(m_style.toJson()).object();
    const D200::PageZip zip = D200::buildPageZip(keys, font);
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

namespace {
bool isDigital(D200::SmallWindow::Mode mode)
{
    return mode == D200::SmallWindow::DigitalDateTimeWeekday || mode == D200::SmallWindow::DigitalTimeWeekday
        || mode == D200::SmallWindow::DigitalTimeDate || mode == D200::SmallWindow::DigitalTime;
}

// Studio's captures use these English abbreviations, not the desktop's language.
QString weekdayToken(const QDate &date)
{
    static const char *days[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    const int dow = date.dayOfWeek(); // Monday = 1 … Sunday = 7
    return QString::fromLatin1(days[qBound(1, dow, 7) - 1]);
}

QByteArray smallWindowPayload(const D200::SmallWindow &window, const QDateTime &now)
{
    const QString time = now.time().toString(QStringLiteral("HH:mm:ss"));
    QString text = QStringLiteral("%1|%2|%3|%4|%5").arg(int(window.mode)).arg(window.cpu).arg(window.mem).arg(time).arg(window.gpu);
    if (!isDigital(window.mode))
        return text.toLatin1();
    const QString date = now.date().toString(QStringLiteral("yyyy/MM/dd"));
    const QString day = weekdayToken(now.date());
    QString suffix;
    switch (window.mode) {
    case D200::SmallWindow::DigitalDateTimeWeekday:
        suffix = date + QLatin1Char(' ') + day;
        break;
    case D200::SmallWindow::DigitalTimeWeekday:
        suffix = day;
        break;
    case D200::SmallWindow::DigitalTimeDate:
        suffix = date;
        break;
    default:
        break;
    }
    text += QLatin1Char('|') + QString(window.twelveHour ? QLatin1String("12H") : QLatin1String("24H")) + QLatin1Char('|') + suffix;
    return text.toLatin1();
}
} // namespace

void D200Client::sendKeepAlive()
{
    send(D200::SmallWindowData, smallWindowPayload(m_window, m_clock()));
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
