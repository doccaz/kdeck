// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckdbus.h"

#include "deckactions.h"

#include <QDBusError>
#include <QDBusMessage>

namespace {
const QString ObjectPath = QStringLiteral("/Kulanzi");
const QString Iface = QStringLiteral("org.kde.kulanzi.Daemon");
}

DeckDBus::DeckDBus(DeckService *service, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_bus(QStringLiteral("unconnected"))
{
    connect(service, &DeckService::stateChanged, this, [this] {
        notify({{QStringLiteral("Connected"), connected()}, {QStringLiteral("DevicePath"), devicePath()}});
    });
    connect(service, &DeckService::settingsChanged, this, [this] {
        notify({{QStringLiteral("Brightness"), brightness()}, {QStringLiteral("Settings"), settingsJson()}});
    });
    connect(service, &DeckService::lastErrorChanged, this, [this] { notify({{QStringLiteral("LastError"), lastError()}}); });
    connect(service, &DeckService::buttonEvent, this, [this](const D200::ButtonEvent &e) { Q_EMIT KeyEvent(e.index, e.pressed); });
}

bool DeckDBus::exportObject(const QDBusConnection &bus)
{
    m_bus = bus;
    return m_bus.registerObject(ObjectPath, this,
                                QDBusConnection::ExportScriptableProperties | QDBusConnection::ExportScriptableSlots
                                    | QDBusConnection::ExportScriptableSignals);
}

bool DeckDBus::registerOn(const QDBusConnection &bus, const QString &service)
{
    QDBusConnection b = bus;
    if (!b.registerService(service))
        return false;
    if (!exportObject(bus)) {
        b.unregisterService(service);
        return false;
    }
    return true;
}

QString DeckDBus::settingsJson() const
{
    return QString::fromUtf8(DeckStore::serialize(m_service->settings()));
}

QString DeckDBus::actionsError() const
{
    return m_actions ? m_actions->error() : QString();
}

void DeckDBus::setActions(DeckActions *actions)
{
    if (m_actions)
        disconnect(m_actions, nullptr, this, nullptr);
    m_actions = actions;
    if (m_actions)
        connect(m_actions, &DeckActions::errorChanged, this, [this] { notify({{QStringLiteral("ActionsError"), actionsError()}}); });
}

bool DeckDBus::SetBrightness(int percent)
{
    if (percent < 0 || percent > 100) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("brightness must be 0..100"));
        return false;
    }
    DeckSettings s = m_service->settings();
    s.brightness = percent;
    QString err;
    if (!m_service->updateSettings(s, &err)) {
        sendErrorReply(QDBusError::Failed, err);
        return false;
    }
    return true;
}

bool DeckDBus::SetSettings(const QString &json)
{
    const auto parsed = DeckStore::parse(json.toUtf8());
    if (!parsed.ok()) {
        sendErrorReply(QDBusError::InvalidArgs, parsed.error);
        return false;
    }
    QString err;
    if (!m_service->updateSettings(parsed.settings, &err)) {
        sendErrorReply(QDBusError::Failed, err);
        return false;
    }
    return true;
}

void DeckDBus::ApplyNow()
{
    m_service->manager()->applyNow();
}

void DeckDBus::notify(const QVariantMap &changed)
{
    if (!m_bus.isConnected())
        return;
    QDBusMessage sig = QDBusMessage::createSignal(ObjectPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
    sig << Iface << changed << QStringList();
    m_bus.send(sig);
}
