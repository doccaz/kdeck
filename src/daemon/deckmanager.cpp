// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckmanager.h"

#include <memory>

#include "d200transport.h"
#include "hidrawtransport.h"

namespace {
constexpr int DefaultScanMs = 2000;
}

DeckManager::DeckManager(Hooks hooks, QObject *parent)
    : QObject(parent)
    , m_hooks(std::move(hooks))
{
    m_timer.setInterval(DefaultScanMs);
    connect(&m_timer, &QTimer::timeout, this, &DeckManager::scanNow);
    m_statsTimer.setInterval(2000);
    connect(&m_statsTimer, &QTimer::timeout, this, &DeckManager::sendLargeCell);
    connect(&m_client, &D200Client::buttonEvent, this, &DeckManager::buttonEvent);
    connect(&m_client, &D200Client::deviceInfoReceived, this, &DeckManager::deviceInfoReceived);
    connect(&m_client, &D200Client::connectedChanged, this, &DeckManager::onClientConnected);
}

DeckManager::Hooks DeckManager::systemHooks()
{
    auto stats = std::make_shared<SystemStats>();
    return {[] { return HidrawTransport::findDevices(); },
            [](const QString &path) -> D200Transport * {
                auto *t = new HidrawTransport;
                if (!t->open(path)) {
                    delete t;
                    return nullptr;
                }
                return t;
            },
            [stats] { return stats->sample(); }};
}

void DeckManager::setStatsInterval(int ms)
{
    if (ms > 0)
        m_statsTimer.setInterval(ms);
}

void DeckManager::sendLargeCell()
{
    D200::SmallWindow w;
    w.mode = m_settings.largeCell;
    w.twelveHour = m_settings.largeCellTwelveHour;
    if (w.mode == D200::SmallWindow::Stats && m_hooks.stats) {
        const StatsSample s = m_hooks.stats();
        w.cpu = s.cpu;
        w.mem = s.mem;
        w.gpu = s.gpu;
    }
    m_client.setSmallWindow(w); // sent at once when a session is running, otherwise kept for the session's start
}

// The numbers only need refreshing while the deck is there and shows them.
void DeckManager::updateStatsTimer()
{
    if (m_state == Connected && m_settings.largeCell == D200::SmallWindow::Stats)
        m_statsTimer.start();
    else
        m_statsTimer.stop();
}

void DeckManager::setScanInterval(int ms)
{
    if (ms > 0)
        m_timer.setInterval(ms);
}

void DeckManager::start()
{
    if (!m_running) {
        m_running = true;
        m_timer.start();
    }
    scanNow();
}

void DeckManager::stop()
{
    m_running = false;
    m_timer.stop();
    drop();
    m_client.stop();
}

void DeckManager::scanNow()
{
    if (m_state == Connected)
        return;
    const QStringList paths = m_hooks.scan();
    if (paths.isEmpty()) {
        m_failedPath.clear();
        return;
    }
    connectTo(paths.first());
}

void DeckManager::connectTo(const QString &path)
{
    D200Transport *t = m_hooks.open(path);
    if (!t || !t->isOpen()) {
        delete t;
        if (path != m_failedPath)
            Q_EMIT errorOccurred(QStringLiteral("cannot open %1").arg(path));
        m_failedPath = path;
        return;
    }
    m_failedPath.clear();
    t->setParent(this);
    m_transport = t;
    m_path = path;

    m_client.setLabelStyle(m_settings.labelStyle); // not started yet: stored, sent by start()
    sendLargeCell();                               // likewise
    m_client.setTransport(t);
    if (!m_client.start()) {
        drop();
        Q_EMIT errorOccurred(QStringLiteral("cannot start a session on %1").arg(path));
        return;
    }
    apply();
    setState(Connected);
    updateStatsTimer(); // after the state change: the timer only runs while connected
}

void DeckManager::drop()
{
    const bool wasConnected = m_state == Connected;
    m_shown.clear(); // a new session starts with a full upload
    m_state = NoDevice; // before touching the client, so its connectedChanged(false) is ignored
    m_statsTimer.stop();
    m_path.clear();
    m_client.stop();
    m_client.setTransport(nullptr);
    if (m_transport) {
        m_transport->disconnect(this);
        m_transport->deleteLater();
        m_transport = nullptr;
    }
    if (wasConnected)
        Q_EMIT stateChanged(NoDevice);
}

void DeckManager::apply()
{
    m_client.setBrightness(m_settings.brightness);
    const auto page = DeckStore::toPageKeys(m_settings);
    if (!page.ok()) {
        Q_EMIT errorOccurred(page.error);
        return;
    }
    // With nothing to draw on the keys they are left alone (the factory theme stays), but the large cell always gets its
    // black picture, which is the last entry: otherwise the deck draws its logo behind the clock.
    const QList<D200::PageKey> toSend = DeckStore::hasVisibleContent(m_settings) ? page.keys : QList<D200::PageKey>{page.keys.last()};
    QString err;
    if (!uploadKeys(toSend, true, &err))
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
}

bool DeckManager::uploadKeys(const QList<D200::PageKey> &keys, bool full, QString *err)
{
    QList<D200::PageKey> toSend = keys;
    const bool diff = !full && !m_shown.isEmpty();
    if (diff) {
        toSend.clear();
        for (const auto &k : keys) {
            const auto it = m_shown.constFind(k.index);
            if (it == m_shown.constEnd() || it->text != k.text || it->iconName != k.iconName || it->iconData != k.iconData)
                toSend.append(k);
        }
        if (toSend.isEmpty())
            return true; // the deck already shows all of it
    }
    if (!m_client.uploadPage(toSend, diff, err)) {
        m_shown.clear(); // unknown now: the next upload is a full one
        return false;
    }
    if (!diff)
        m_shown.clear();
    for (const auto &k : toSend)
        m_shown.insert(k.index, k);
    return true;
}

void DeckManager::setSettings(const DeckSettings &settings)
{
    const DeckSettings old = m_settings;
    m_settings = settings;
    const bool styleChanged = old.labelStyle.toJson() != settings.labelStyle.toJson();
    if (styleChanged)
        m_client.setLabelStyle(settings.labelStyle); // sent right away when a session is running
    if (old.largeCell != settings.largeCell || old.largeCellTwelveHour != settings.largeCellTwelveHour) {
        if (m_state == Connected)
            sendLargeCell(); // without a device there is nothing to send to; connecting sends it
        updateStatsTimer();
    }
    if (m_state != Connected)
        return;
    if (old.brightness != settings.brightness)
        m_client.setBrightness(settings.brightness);
    // A later 0x000B changes size and leaves the drawn face as it is. The page is uploaded again so
    // the style, including ViewParam.Font, matches what Studio sends. Firmware 5.3.1 still uses one face and one weight.
    if (styleChanged || !DeckStore::samePageContent(old, settings)) {
        const auto page = DeckStore::toPageKeys(settings);
        QString err;
        if (!page.ok())
            Q_EMIT errorOccurred(page.error);
        else if (!uploadKeys(page.keys, styleChanged, &err))
            Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
    }
}

void DeckManager::applyNow()
{
    if (m_state == Connected)
        apply();
}

void DeckManager::setState(State s)
{
    if (m_state == s)
        return;
    m_state = s;
    Q_EMIT stateChanged(s);
}

void DeckManager::onClientConnected(bool connected)
{
    if (!connected && m_state == Connected)
        drop();
}
