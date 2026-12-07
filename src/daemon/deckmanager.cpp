// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckmanager.h"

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
    connect(&m_client, &D200Client::buttonEvent, this, &DeckManager::buttonEvent);
    connect(&m_client, &D200Client::deviceInfoReceived, this, &DeckManager::deviceInfoReceived);
    connect(&m_client, &D200Client::connectedChanged, this, &DeckManager::onClientConnected);
}

DeckManager::Hooks DeckManager::systemHooks()
{
    return {[] { return HidrawTransport::findDevices(); },
            [](const QString &path) -> D200Transport * {
                auto *t = new HidrawTransport;
                if (!t->open(path)) {
                    delete t;
                    return nullptr;
                }
                return t;
            }};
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
    m_client.setTransport(t);
    if (!m_client.start()) {
        drop();
        Q_EMIT errorOccurred(QStringLiteral("cannot start a session on %1").arg(path));
        return;
    }
    apply();
    setState(Connected);
}

void DeckManager::drop()
{
    const bool wasConnected = m_state == Connected;
    m_state = NoDevice; // before touching the client, so its connectedChanged(false) is ignored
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
    if (!DeckStore::hasVisibleContent(m_settings))
        return; // nothing to draw: leave whatever the device shows alone
    QString err;
    if (!m_client.uploadPage(page.keys, false, &err))
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
}

void DeckManager::setSettings(const DeckSettings &settings)
{
    const DeckSettings old = m_settings;
    m_settings = settings;
    if (old.labelStyle.toJson() != settings.labelStyle.toJson())
        m_client.setLabelStyle(settings.labelStyle); // sent right away when a session is running
    if (m_state != Connected)
        return;
    if (old.brightness != settings.brightness)
        m_client.setBrightness(settings.brightness);
    if (!DeckStore::samePageContent(old, settings)) {
        const auto page = DeckStore::toPageKeys(settings);
        QString err;
        if (!page.ok())
            Q_EMIT errorOccurred(page.error);
        else if (!m_client.uploadPage(page.keys, false, &err))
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
