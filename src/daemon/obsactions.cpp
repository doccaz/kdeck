// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "obsactions.h"

#include "action.h"
#include "deckservice.h"

#include <KLocalizedString>
#include <QJsonObject>
#include <QSet>

namespace {
// Every OBS action of a key: its normal press first (the one that shows state), then the long and the double press.
template<typename Fn>
void forEachObsAction(const DeckProfile &profile, Fn fn)
{
    for (const DeckPage &page : profile.pages)
        for (const DeckKeySpec &key : page.keys)
            for (const KeyBinding *b : {static_cast<const KeyBinding *>(nullptr), &key.longPress, &key.doublePress}) {
                const std::optional<Action> &a = b ? b->action : key.action;
                if (a && a->type == Action::Obs)
                    fn(page, key, *a, b == nullptr);
            }
}
} // namespace

ObsActions::ObsActions(DeckService *service, const QString &settingsPath, const ObsConnection &fallback, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_path(settingsPath)
{
    const ObsConnection saved = ObsSettings::load(m_path, &m_fileExists, &m_settingsError);
    m_conn = m_fileExists && m_settingsError.isEmpty() ? saved : fallback;
    connect(&m_client, &ObsClient::stateChanged, this, &ObsActions::onClientState);
    connect(&m_client, &ObsClient::event, this, &ObsActions::onEvent);
    connect(service, &DeckService::profileChanged, this, [this] {
        update();
        if (m_client.connected())
            sync(); // a key may follow an input it did not before
        applyLooks();
    });
    update();
}

bool ObsActions::usesObs() const
{
    bool uses = false;
    forEachObsAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &, bool) { uses = true; });
    return uses;
}

// The connection is kept while something wants it: a key that controls OBS, or a connection the user has set up (so that the panel can
// test it before any key uses it). Otherwise OBS is left alone, not even looked for.
void ObsActions::update()
{
    if (usesObs() || m_fileExists) {
        m_client.setConnection(m_conn.host, m_conn.port, m_conn.password);
        m_client.start();
    } else {
        m_client.stop();
    }
}

QString ObsActions::setConnection(const ObsConnection &c)
{
    QString err;
    if (!ObsSettings::save(m_path, c, &err))
        return err;
    m_conn = c;
    m_fileExists = true;
    m_settingsError.clear();
    update();
    // Saving is "connect now": the person has just enabled OBS's server (or fixed its password) and is waiting to see the status change,
    // so a retry that is waiting out its delay is not waited for. A connection that is up is left alone.
    m_client.retryNow();
    Q_EMIT statusChanged();
    return {};
}

QString ObsActions::status() const
{
    switch (m_client.state()) {
    case ObsClient::Stopped: return QStringLiteral("stopped");
    case ObsClient::Connecting: return QStringLiteral("connecting");
    case ObsClient::Connected: return QStringLiteral("connected");
    case ObsClient::AuthFailed: return QStringLiteral("authfailed");
    case ObsClient::Waiting: return QStringLiteral("waiting");
    }
    return QStringLiteral("stopped");
}

void ObsActions::onClientState()
{
    if (m_client.connected()) {
        sync();
    } else {
        m_state = State(); // not connected: nothing is on as far as the keys can tell
        applyLooks();
    }
    Q_EMIT statusChanged();
}

// --- the state ----------------------------------------------------------------------------------------------------------

void ObsActions::sync()
{
    // Answers that arrive after the connection was lost are failures and are ignored: the loss already put the state back to "off".
    auto flag = [this](const char *request, const char *field, bool State::*member) {
        m_client.request(QString::fromLatin1(request), {}, [this, field, member](bool ok, const QJsonObject &d, const QString &) {
            if (!ok)
                return;
            m_state.*member = d.value(QString::fromLatin1(field)).toBool();
            applyLooks();
        });
    };
    flag("GetRecordStatus", "outputActive", &State::record);
    flag("GetStreamStatus", "outputActive", &State::stream);
    flag("GetVirtualCamStatus", "outputActive", &State::virtualCam);
    flag("GetStudioModeEnabled", "studioModeEnabled", &State::studioMode);
    m_client.request(QStringLiteral("GetCurrentProgramScene"), {}, [this](bool ok, const QJsonObject &d, const QString &) {
        if (!ok)
            return;
        m_state.scene = d.contains(QStringLiteral("sceneName")) ? d.value(QStringLiteral("sceneName")).toString()
                                                                 : d.value(QStringLiteral("currentProgramSceneName")).toString();
        applyLooks();
    });
    QSet<QString> inputs;
    forEachObsAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &a, bool) {
        if (a.obsOp == Action::ObsMute)
            inputs.insert(a.target);
    });
    for (const QString &input : std::as_const(inputs))
        m_client.request(QStringLiteral("GetInputMute"), {{QStringLiteral("inputName"), input}}, [this, input](bool ok, const QJsonObject &d, const QString &) {
            if (!ok)
                return;
            m_state.muted.insert(input, d.value(QStringLiteral("inputMuted")).toBool());
            applyLooks();
        });
}

namespace {
// What an output event says about whether the output is on. An output goes through STARTING, STARTED, STOPPING and STOPPED (a stream also
// RECONNECTING and RECONNECTED, a recording PAUSED and RESUMED), and `outputActive` is not the same thing at every step. Only a settled
// state decides; the ones between (and any this program does not know) leave the key as it is, so it does not blink. An event with no
// state at all is taken at its word.
std::optional<bool> outputIsOn(const QJsonObject &d)
{
    if (!d.contains(QStringLiteral("outputState")))
        return d.value(QStringLiteral("outputActive")).toBool();
    const QString s = d.value(QStringLiteral("outputState")).toString();
    for (const char *on : {"STARTED", "RESUMED", "PAUSED"})
        if (s.endsWith(QLatin1String(on)))
            return true;
    if (s.endsWith(QLatin1String("STOPPED")))
        return false;
    return std::nullopt;
}
} // namespace

void ObsActions::onEvent(const QString &type, const QJsonObject &d)
{
    if (type == QLatin1String("RecordStateChanged")) {
        if (const auto on = outputIsOn(d))
            m_state.record = *on;
        else
            return;
    } else if (type == QLatin1String("StreamStateChanged")) {
        if (const auto on = outputIsOn(d))
            m_state.stream = *on;
        else
            return;
    } else if (type == QLatin1String("VirtualcamStateChanged")) {
        if (const auto on = outputIsOn(d))
            m_state.virtualCam = *on;
        else
            return;
    } else if (type == QLatin1String("StudioModeStateChanged"))
        m_state.studioMode = d.value(QStringLiteral("studioModeEnabled")).toBool();
    else if (type == QLatin1String("CurrentProgramSceneChanged"))
        m_state.scene = d.value(QStringLiteral("sceneName")).toString();
    else if (type == QLatin1String("InputMuteStateChanged"))
        m_state.muted.insert(d.value(QStringLiteral("inputName")).toString(), d.value(QStringLiteral("inputMuted")).toBool());
    else
        return;
    applyLooks();
}

bool ObsActions::isOn(const Action &a) const
{
    switch (a.obsOp) {
    case Action::ObsRecord: return m_state.record;
    case Action::ObsStream: return m_state.stream;
    case Action::ObsVirtualCam: return m_state.virtualCam;
    case Action::ObsStudioMode: return m_state.studioMode;
    case Action::ObsScene: return !m_state.scene.isEmpty() && m_state.scene == a.target;
    case Action::ObsMute: return m_state.muted.value(a.target);
    }
    return false;
}

void ObsActions::applyLooks()
{
    forEachObsAction(m_service->profile(), [&](const DeckPage &page, const DeckKeySpec &key, const Action &a, bool normal) {
        if (!normal || key.lookCount() < 2)
            return; // only the normal press shows state, and only a key with a second look has anything to show it with
        const int want = isOn(a) ? 1 : 0;
        if (m_service->keyLook(page.id, key.index) != want)
            m_service->setKeyLook(page.id, key.index, want);
    });
}

// --- carrying out the actions ---------------------------------------------------------------------------------------------

QString ObsActions::notConnectedReason() const
{
    const QString why = m_client.lastError();
    return why.isEmpty() ? i18n("OBS is not connected") : why;
}

void ObsActions::run(const Action &action, std::function<void(const QString &)> done)
{
    if (!m_client.connected()) {
        done(notConnectedReason());
        return;
    }
    // One request that ends the action, and what it tells us about the state on the way.
    auto finish = [this, action, done](bool ok, const QJsonObject &answer, const QString &error) {
        if (!ok) {
            done(error);
            return;
        }
        toggled(action, answer);
        done(QString());
    };
    switch (action.obsOp) {
    case Action::ObsRecord: m_client.request(QStringLiteral("ToggleRecord"), {}, finish); break;
    case Action::ObsStream: m_client.request(QStringLiteral("ToggleStream"), {}, finish); break;
    case Action::ObsVirtualCam: m_client.request(QStringLiteral("ToggleVirtualCam"), {}, finish); break;
    case Action::ObsScene:
        m_client.request(QStringLiteral("SetCurrentProgramScene"), {{QStringLiteral("sceneName"), action.target}}, finish);
        break;
    case Action::ObsMute:
        m_client.request(QStringLiteral("ToggleInputMute"), {{QStringLiteral("inputName"), action.target}}, finish);
        break;
    case Action::ObsStudioMode:
        // OBS has no toggle for it: read it, then set the opposite.
        m_client.request(QStringLiteral("GetStudioModeEnabled"), {}, [this, finish, done](bool ok, const QJsonObject &d, const QString &error) {
            if (!ok) {
                done(error);
                return;
            }
            const bool enable = !d.value(QStringLiteral("studioModeEnabled")).toBool();
            m_client.request(QStringLiteral("SetStudioModeEnabled"), {{QStringLiteral("studioModeEnabled"), enable}},
                             [this, finish, enable](bool ok2, const QJsonObject &, const QString &error2) {
                                 finish(ok2, QJsonObject{{QStringLiteral("studioModeEnabled"), enable}}, error2);
                             });
        });
        break;
    }
}

// The answer to a toggle says what it is now: a key need not wait for the event to show it (and shows it even if the event is lost).
void ObsActions::toggled(const Action &a, const QJsonObject &answer)
{
    switch (a.obsOp) {
    case Action::ObsRecord:
        if (answer.contains(QStringLiteral("outputActive"))) m_state.record = answer.value(QStringLiteral("outputActive")).toBool();
        break;
    case Action::ObsStream:
        if (answer.contains(QStringLiteral("outputActive"))) m_state.stream = answer.value(QStringLiteral("outputActive")).toBool();
        break;
    case Action::ObsVirtualCam:
        if (answer.contains(QStringLiteral("outputActive"))) m_state.virtualCam = answer.value(QStringLiteral("outputActive")).toBool();
        break;
    case Action::ObsStudioMode:
        if (answer.contains(QStringLiteral("studioModeEnabled"))) m_state.studioMode = answer.value(QStringLiteral("studioModeEnabled")).toBool();
        break;
    case Action::ObsMute:
        if (answer.contains(QStringLiteral("inputMuted"))) m_state.muted.insert(a.target, answer.value(QStringLiteral("inputMuted")).toBool());
        break;
    case Action::ObsScene:
        m_state.scene = a.target; // a scene that was set is the live one (the event confirms it)
        break;
    }
    applyLooks();
}
