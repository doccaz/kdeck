// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "d200frame.h"
#include "pagezip.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>

class D200Transport;

namespace D200 {

// Text style of the key labels. Without it the device draws no labels.
struct LabelStyle {
    QString align = QStringLiteral("bottom");
    int color = 0xFFFFFF;
    QString fontName = QStringLiteral("Source Han Sans SC");
    bool showTitle = true;
    int size = 10;
    int weight = 80;

    QByteArray toJson() const; // compact, keys sorted: the form verified on hardware
};

// Content of the large cell, sent with every keep-alive.
// Clock is the analog dial. The digital layouts (200..203) and the 12H/24H marker are what Ulanzi Studio
// sends; modes 0, 1 and 2 stay the five-field payload that was checked on this deck.
struct SmallWindow {
    enum Mode {
        Stats = 0,
        Clock = 1,
        Background = 2,
        DigitalDateTimeWeekday = 200,
        DigitalTimeWeekday = 201,
        DigitalTimeDate = 202,
        DigitalTime = 203
    };
    Mode mode = Clock;
    int cpu = 0;
    int mem = 0;
    int gpu = 0;
    bool twelveHour = false; // digital layouts only: the device still receives a 24-hour HH:MM:SS
};

} // namespace D200

Q_DECLARE_METATYPE(D200::ButtonEvent)

// One host session with a D200 over a D200Transport. The device drops back to its
// factory theme when it stops hearing from the host, so while started the client
// sends the small-window packet every keepAliveInterval. Key events come out as
// signals. The transport is not owned.
class D200Client : public QObject
{
    Q_OBJECT
public:
    // 10 s was verified to hold the session, 40 s was not; 5 s keeps a safe margin until measured.
    static constexpr int DefaultKeepAliveMs = 5000;

    explicit D200Client(D200Transport *transport = nullptr, QObject *parent = nullptr);

    // Swap the transport (for example after a replug). A started client restarts its session on it.
    void setTransport(D200Transport *transport);

    // Begin the session: label style, then the keep-alive. False when there is no open transport.
    bool start();
    void stop();
    bool isStarted() const { return m_started; }
    // Started and the transport still open.
    bool isConnected() const;

    void setKeepAliveInterval(int ms);
    int keepAliveInterval() const { return m_timer.interval(); }
    void setClock(std::function<QDateTime()> clock) { m_clock = std::move(clock); }

    void setLabelStyle(const D200::LabelStyle &style);
    void setSmallWindow(const D200::SmallWindow &window);
    bool setBrightness(int percent); // 0..100
    // Upload a page (partial = update only the given keys, command 0x000D, reported but not yet verified).
    bool uploadPage(const QList<D200::PageKey> &keys, bool partial = false, QString *error = nullptr);

Q_SIGNALS:
    void buttonEvent(const D200::ButtonEvent &event);
    void deviceInfoReceived(const QByteArray &text);
    void connectedChanged(bool connected);

private:
    bool send(quint16 command, const QByteArray &payload);
    void sendKeepAlive();
    void sendLabelStyle();
    void beginSession();
    void onReport(const QByteArray &report);
    void onTransportClosed();

    QPointer<D200Transport> m_transport;
    QTimer m_timer;
    std::function<QDateTime()> m_clock;
    D200::LabelStyle m_style;
    D200::SmallWindow m_window;
    void setConnected(bool connected);

    bool m_started = false;
    bool m_connected = false;
};
