// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckdbus.h"

#include "deckactions.h"
#include "obsactions.h"

#include <QDBusError>
#include <QDBusMessage>

namespace {
const QString ObjectPath = QStringLiteral("/KDeck");
const QString Iface = QStringLiteral("org.kde.kdeck.Daemon");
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
    connect(service, &DeckService::profileChanged, this, [this] { notify({{QStringLiteral("Profile"), profileJson()}}); });
    connect(service, &DeckService::currentPageChanged, this, [this] { notify({{QStringLiteral("CurrentPage"), currentPage()}}); });
    connect(service, &DeckService::lastErrorChanged, this, [this] { notify({{QStringLiteral("LastError"), lastError()}}); });
    connect(service, &DeckService::buttonEvent, this, [this](const D200::ButtonEvent &e) { Q_EMIT KeyEvent(e.index, e.pressed); });
    connect(service, &DeckService::keyLookChanged, this, &DeckDBus::KeyLookChanged);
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

QString DeckDBus::profileJson() const
{
    return QString::fromUtf8(DeckStore::serializeProfile(m_service->profile()));
}

QString DeckDBus::actionsError() const
{
    return m_actions ? m_actions->error() : QString();
}

QString DeckDBus::obsStatus() const
{
    return m_obs ? m_obs->status() : QStringLiteral("stopped");
}
QString DeckDBus::obsError() const
{
    return m_obs ? m_obs->statusError() : QString();
}
QString DeckDBus::obsHost() const
{
    return m_obs ? m_obs->host() : ObsConnection().host;
}
int DeckDBus::obsPort() const
{
    return m_obs ? int(m_obs->port()) : int(ObsConnection().port);
}
bool DeckDBus::obsHasPassword() const
{
    return m_obs && m_obs->hasPassword();
}

void DeckDBus::setObs(ObsActions *obs)
{
    if (m_obs)
        disconnect(m_obs, nullptr, this, nullptr);
    m_obs = obs;
    if (m_obs)
        connect(m_obs, &ObsActions::statusChanged, this, [this] {
            notify({{QStringLiteral("ObsStatus"), obsStatus()},
                    {QStringLiteral("ObsError"), obsError()},
                    {QStringLiteral("ObsHost"), obsHost()},
                    {QStringLiteral("ObsPort"), obsPort()},
                    {QStringLiteral("ObsHasPassword"), obsHasPassword()}});
        });
}

QStringList DeckDBus::ObsList(const QString &kind, const QString &scene)
{
    if (!m_obs) {
        sendErrorReply(QDBusError::NotSupported, QStringLiteral("OBS control is not available in this daemon"));
        return {};
    }
    static const QStringList kinds{QStringLiteral("scenes"), QStringLiteral("inputs"), QStringLiteral("transitions"), QStringLiteral("collections"),
                                   QStringLiteral("profiles"), QStringLiteral("sources")};
    if (!kinds.contains(kind)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("there is no list of \"%1\" (use scenes, inputs, transitions, collections, profiles or sources)").arg(kind));
        return {};
    }
    if (kind == QLatin1String("sources") && scene.trimmed().isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("the sources of a scene need the name of the scene"));
        return {};
    }
    // The answer comes later, from OBS: this call is not answered by returning, and the bus goes on meanwhile.
    setDelayedReply(true);
    const QDBusMessage request = message();
    const QDBusConnection bus = connection();
    m_obs->list(kind, scene, [request, bus](bool ok, const QStringList &items, const QString &error) {
        bus.send(ok ? request.createReply(QVariant(items)) : request.createErrorReply(QDBusError::Failed, error));
    });
    return {};
}

bool DeckDBus::SetObsConnection(const QString &host, int port, const QString &password, bool keepPassword)
{
    if (!m_obs) {
        sendErrorReply(QDBusError::NotSupported, QStringLiteral("OBS control is not available in this daemon"));
        return false;
    }
    if (port < 1 || port > 65535) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("the port must be between 1 and 65535"));
        return false;
    }
    ObsConnection c;
    c.host = host;
    c.port = quint16(port);
    c.password = keepPassword ? m_obs->password() : password;
    const QString why = m_obs->setConnection(c);
    if (!why.isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, why);
        return false;
    }
    return true;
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

bool DeckDBus::SetProfile(const QString &json)
{
    const auto parsed = DeckStore::parseProfile(json.toUtf8());
    if (!parsed.ok()) {
        sendErrorReply(QDBusError::InvalidArgs, parsed.error);
        return false;
    }
    QString err;
    if (!m_service->updateProfile(parsed.profile, &err)) {
        sendErrorReply(QDBusError::Failed, err);
        return false;
    }
    return true;
}

void DeckDBus::ActiveWindowChanged(const QString &desktopFile, const QString &windowClass, const QString &caption)
{
    m_service->windowChanged(desktopFile, windowClass, caption);
}

bool DeckDBus::SetKeyLook(const QString &page, int index, int look)
{
    const DeckPage *p = m_service->profile().page(page);
    if (!p) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("there is no page \"%1\"").arg(page));
        return false;
    }
    const DeckKeySpec *key = nullptr;
    for (const DeckKeySpec &k : p->keys)
        if (k.index == index)
            key = &k;
    if (!key) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("page \"%1\" has no key %2").arg(page).arg(index));
        return false;
    }
    if (key->lookCount() < 2) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("key %1 of page \"%2\" has no looks").arg(index).arg(page));
        return false;
    }
    if (look < 0 || look >= key->lookCount()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("key %1 has looks 0..%2, not %3 (that look does not exist)").arg(index).arg(key->lookCount() - 1).arg(look));
        return false;
    }
    return m_service->setKeyLook(page, index, look);
}

int DeckDBus::KeyLook(const QString &page, int index)
{
    return m_service->keyLook(page, index);
}

bool DeckDBus::GoToPage(const QString &id)
{
    if (!m_service->profile().page(id)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("there is no page \"%1\"").arg(id));
        return false;
    }
    NavAction action;
    action.op = NavAction::Goto;
    action.page = id;
    m_service->navigate(action); // being on that page already is not a failure
    return true;
}

bool DeckDBus::Navigate(const QString &op, const QString &page)
{
    NavAction action;
    const bool needsPage = op == QLatin1String("goto") || op == QLatin1String("folder");
    if (op == QLatin1String("next"))
        action.op = NavAction::Next;
    else if (op == QLatin1String("prev"))
        action.op = NavAction::Prev;
    else if (op == QLatin1String("back"))
        action.op = NavAction::Back;
    else if (op == QLatin1String("goto"))
        action.op = NavAction::Goto;
    else if (op == QLatin1String("folder"))
        action.op = NavAction::Folder;
    else {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("unknown operation \"%1\" (next, prev, back, goto, folder)").arg(op));
        return false;
    }
    if (needsPage) {
        if (!m_service->profile().page(page)) {
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("there is no page \"%1\"").arg(page));
            return false;
        }
        action.page = page;
    } else if (!page.isEmpty()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("\"%1\" takes no page").arg(op));
        return false;
    }
    return m_service->navigate(action);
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
