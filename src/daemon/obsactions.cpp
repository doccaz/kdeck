// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "obsactions.h"

#include "action.h"
#include "deckservice.h"

#include "desktopnotifier.h"

#include <KLocalizedString>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

namespace {
QList<ObsActions::Transition> transitionsIn(const QJsonObject &d); // (defined with the rest of the matching of names, below)
} // namespace

namespace {
constexpr int LongRequestMs = 60000; // a scene collection or profile change, and a screenshot, may take a while: OBS answers when done
constexpr int MaxPictureSide = 16384; // pixels: a screenshot beyond this is refused before it is decoded
}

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
    m_switching = false; // a new connection, or none: whatever was being switched is not our business any more
    if (m_client.connected()) {
        sync();
    } else {
        m_state = State(); // not connected: nothing is on as far as the keys can tell
        m_sourceIds.clear();
        applyLooks();
    }
    Q_EMIT statusChanged();
}

// --- requests -------------------------------------------------------------------------------------------------------------------

void ObsActions::ask(const QString &type, const QJsonObject &data, Reply reply, int timeoutMs)
{
    if (m_switching) {
        const QString why = i18n("OBS is switching scene collection or profile: try again in a moment");
        QTimer::singleShot(0, this, [reply = std::move(reply), why] { reply(false, QJsonObject(), why); });
        return;
    }
    m_client.request(type, data, std::move(reply), timeoutMs);
}

// --- the state ----------------------------------------------------------------------------------------------------------

// The state a key can show is read only for what some key follows: nothing is asked of OBS that no key needs (and a feature that is off in OBS,
// such as the replay buffer, is not touched unless a key uses it).
QSet<Action::ObsOp> ObsActions::usedStateOps() const
{
    QSet<Action::ObsOp> ops;
    forEachObsAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &a, bool normal) {
        if (normal && Action::obsShowsState(a.obsOp))
            ops.insert(a.obsOp);
    });
    return ops;
}

void ObsActions::forgetWhatBelongsToTheCollection()
{
    // After a switch the scenes, the inputs, the transitions and the items are other ones; the outputs and the modes are not.
    m_state.scene.clear();
    m_state.preview.clear();
    m_state.transition.clear();
    m_state.muted.clear();
    m_state.sourceOn.clear();
    m_sourceIds.clear();
    m_transitions.clear();
    m_inputNames.clear();
    m_roles.clear();
}

void ObsActions::sync()
{
    // Answers that arrive after the connection was lost are failures and are ignored: the loss already put the state back to "off".
    auto flag = [this](const char *request, const char *field, bool State::*member) {
        ask(QString::fromLatin1(request), {}, [this, field, member](bool ok, const QJsonObject &d, const QString &) {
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
    ask(QStringLiteral("GetCurrentProgramScene"), {}, [this](bool ok, const QJsonObject &d, const QString &) {
        if (!ok)
            return;
        m_state.scene = d.contains(QStringLiteral("sceneName")) ? d.value(QStringLiteral("sceneName")).toString()
                                                                 : d.value(QStringLiteral("currentProgramSceneName")).toString();
        applyLooks();
    });
    const QSet<Action::ObsOp> used = usedStateOps();
    // (an answer that is an error is no news: the replay buffer is not enabled in OBS, or Studio Mode is off)
    if (used.contains(Action::ObsReplayBuffer))
        flag("GetReplayBufferStatus", "outputActive", &State::replay);
    if (used.contains(Action::ObsPreviewScene))
        ask(QStringLiteral("GetCurrentPreviewScene"), {}, [this](bool ok, const QJsonObject &d, const QString &) {
            m_state.preview = ok ? (d.contains(QStringLiteral("sceneName")) ? d.value(QStringLiteral("sceneName")).toString()
                                                                             : d.value(QStringLiteral("currentPreviewSceneName")).toString())
                                 : QString();
            applyLooks();
        });
    if (used.contains(Action::ObsSceneTransition))
        ask(QStringLiteral("GetSceneTransitionList"), {}, [this](bool ok, const QJsonObject &d, const QString &) {
            if (!ok)
                return;
            m_transitions = transitionsIn(d);
            m_state.transition = d.value(QStringLiteral("currentSceneTransitionName")).toString();
            applyLooks();
        });
    if (used.contains(Action::ObsSceneCollection))
        ask(QStringLiteral("GetSceneCollectionList"), {}, [this](bool ok, const QJsonObject &d, const QString &) {
            if (!ok)
                return;
            m_state.collection = d.value(QStringLiteral("currentSceneCollectionName")).toString();
            applyLooks();
        });
    if (used.contains(Action::ObsProfile))
        ask(QStringLiteral("GetProfileList"), {}, [this](bool ok, const QJsonObject &d, const QString &) {
            if (!ok)
                return;
            m_state.profile = d.value(QStringLiteral("currentProfileName")).toString();
            applyLooks();
        });
    syncMutes();
    syncSources();
}

// A source is named by its scene and its name, and OBS reports it by the scene item id: the id is looked up (the first item of that name: the
// scene may hold the source more than once) and remembered, then the state is read. The ids change when items are added, removed or the scene
// is renamed, and are different in another collection, so they are looked up again then.
void ObsActions::syncSources()
{
    m_sourceIds.clear();
    m_state.sourceOn.clear();
    QSet<QString> seen;
    forEachObsAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &a, bool normal) {
        if (!normal || a.obsOp != Action::ObsSource)
            return;
        const QString key = sourceKey(a.obsScene, a.target);
        if (seen.contains(key))
            return;
        seen.insert(key);
        const QString scene = a.obsScene, source = a.target;
        ask(QStringLiteral("GetSceneItemId"), {{QStringLiteral("sceneName"), scene}, {QStringLiteral("sourceName"), source}},
            [this, key, scene](bool ok, const QJsonObject &d, const QString &) {
                if (!ok || !d.contains(QStringLiteral("sceneItemId")))
                    return;
                const int id = d.value(QStringLiteral("sceneItemId")).toInt();
                m_sourceIds.insert(key, id);
                ask(QStringLiteral("GetSceneItemEnabled"), {{QStringLiteral("sceneName"), scene}, {QStringLiteral("sceneItemId"), id}},
                    [this, key](bool ok2, const QJsonObject &e, const QString &) {
                        if (!ok2)
                            return;
                        m_state.sourceOn.insert(key, e.value(QStringLiteral("sceneItemEnabled")).toBool());
                        applyLooks();
                    });
            });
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
    // A scene collection or a profile is being changed: from now on nothing is sent until OBS says it is done, and what depends on it is read
    // again then.
    if (type == QLatin1String("CurrentSceneCollectionChanging") || type == QLatin1String("CurrentProfileChanging")) {
        m_switching = true;
        return;
    }
    if (type == QLatin1String("CurrentSceneCollectionChanged") || type == QLatin1String("CurrentProfileChanged")) {
        if (type == QLatin1String("CurrentSceneCollectionChanged"))
            m_state.collection = d.value(QStringLiteral("sceneCollectionName")).toString();
        else
            m_state.profile = d.value(QStringLiteral("profileName")).toString();
        m_switching = false;
        forgetWhatBelongsToTheCollection();
        sync();
        applyLooks();
        return;
    }
    if (m_switching && (type == QLatin1String("SceneItemCreated") || type == QLatin1String("SceneItemRemoved") || type == QLatin1String("SceneNameChanged")
                        || type == QLatin1String("InputNameChanged")))
        return; // the change itself, and no request may be sent for it: the end of the change reads everything again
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
    } else if (type == QLatin1String("ReplayBufferStateChanged")) {
        if (const auto on = outputIsOn(d))
            m_state.replay = *on;
        else
            return;
    } else if (type == QLatin1String("StudioModeStateChanged")) {
        m_state.studioMode = d.value(QStringLiteral("studioModeEnabled")).toBool();
        if (!m_state.studioMode) {
            m_state.preview.clear(); // there is no preview scene outside Studio Mode
        } else if (usedStateOps().contains(Action::ObsPreviewScene)) {
            ask(QStringLiteral("GetCurrentPreviewScene"), {}, [this](bool ok, const QJsonObject &e, const QString &) {
                if (!ok)
                    return;
                m_state.preview = e.contains(QStringLiteral("sceneName")) ? e.value(QStringLiteral("sceneName")).toString()
                                                                          : e.value(QStringLiteral("currentPreviewSceneName")).toString();
                applyLooks();
            });
        }
    } else if (type == QLatin1String("CurrentProgramSceneChanged")) {
        m_state.scene = d.value(QStringLiteral("sceneName")).toString();
    } else if (type == QLatin1String("CurrentPreviewSceneChanged")) {
        m_state.preview = d.value(QStringLiteral("sceneName")).toString();
    } else if (type == QLatin1String("CurrentSceneTransitionChanged")) {
        m_state.transition = d.value(QStringLiteral("transitionName")).toString();
    } else if (type == QLatin1String("InputCreated") || type == QLatin1String("InputRemoved") || type == QLatin1String("InputNameChanged")) {
        if (anyInputAlias()) // the global audio devices may be other inputs now: the keys that name them by their English default name look again
            syncMutes();
        return;
    } else if (type == QLatin1String("InputMuteStateChanged")) {
        m_state.muted.insert(d.value(QStringLiteral("inputName")).toString(), d.value(QStringLiteral("inputMuted")).toBool());
    } else if (type == QLatin1String("SceneItemEnableStateChanged")) {
        // reported by scene and id: the key of the source that has that id in that scene
        const QString scene = d.value(QStringLiteral("sceneName")).toString();
        const int id = d.value(QStringLiteral("sceneItemId")).toInt(-1);
        bool found = false;
        for (auto it = m_sourceIds.constBegin(); it != m_sourceIds.constEnd(); ++it)
            if (it.value() == id && it.key().startsWith(scene + QLatin1Char('\x1f'))) {
                m_state.sourceOn.insert(it.key(), d.value(QStringLiteral("sceneItemEnabled")).toBool());
                found = true;
            }
        if (!found)
            return;
    } else if (type == QLatin1String("SceneItemCreated") || type == QLatin1String("SceneItemRemoved") || type == QLatin1String("SceneNameChanged")) {
        syncSources(); // the ids of the items may not be the ones that were
        return;
    } else if (type == QLatin1String("InputNameChanged")) {
        sync();
        return;
    } else {
        return;
    }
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
    case Action::ObsMute: return m_state.muted.value(resolveInput(m_inputNames, m_roles, a.target));
    case Action::ObsReplayBuffer: return m_state.replay;
    case Action::ObsSceneTransition: return !m_state.transition.isEmpty() && m_state.transition == resolveTransition(m_transitions, a.target);
    case Action::ObsPreviewScene: return m_state.studioMode && !m_state.preview.isEmpty() && m_state.preview == a.target;
    case Action::ObsSceneCollection: return !m_state.collection.isEmpty() && m_state.collection == a.target;
    case Action::ObsProfile: return !m_state.profile.isEmpty() && m_state.profile == a.target;
    case Action::ObsSource: return m_state.sourceOn.value(sourceKey(a.obsScene, a.target));
    case Action::ObsSaveReplay:
    case Action::ObsTransition:
    case Action::ObsScreenshot: return false; // momentary: no state
    }
    return false;
}

void ObsActions::applyLooks()
{
    forEachObsAction(m_service->profile(), [&](const DeckPage &page, const DeckKeySpec &key, const Action &a, bool normal) {
        // only the normal press shows state, only a key with a second look has anything to show it with, and a momentary action (save the replay,
        // a screenshot) has no state at all: such a key is left as it is, so a look the person chose is theirs
        if (!normal || key.lookCount() < 2 || !Action::obsShowsState(a.obsOp))
            return;
        const int want = isOn(a) ? 1 : 0;
        if (m_service->keyLook(page.id, key.index) != want)
            m_service->setKeyLook(page.id, key.index, want);
    });
}

// --- names in another language ------------------------------------------------------------------------------------------------

namespace {
// What OBS calls its standard transitions and its global audio devices in English (the names a ready-made profile has), and what they are.
const QHash<QString, QString> &transitionKinds()
{
    static const QHash<QString, QString> kinds{{QStringLiteral("cut"), QStringLiteral("cut_transition")},
                                               {QStringLiteral("fade"), QStringLiteral("fade_transition")},
                                               {QStringLiteral("swipe"), QStringLiteral("swipe_transition")},
                                               {QStringLiteral("slide"), QStringLiteral("slide_transition")},
                                               {QStringLiteral("stinger"), QStringLiteral("obs_stinger_transition")},
                                               {QStringLiteral("fade to color"), QStringLiteral("fade_to_color_transition")},
                                               {QStringLiteral("luma wipe"), QStringLiteral("wipe_transition")}};
    return kinds;
}
const QHash<QString, QString> &inputRoles()
{
    static const QHash<QString, QString> roles{{QStringLiteral("desktop audio"), QStringLiteral("desktop1")}, {QStringLiteral("desktop audio 2"), QStringLiteral("desktop2")},
                                               {QStringLiteral("mic/aux"), QStringLiteral("mic1")},           {QStringLiteral("mic/aux 2"), QStringLiteral("mic2")},
                                               {QStringLiteral("mic/aux 3"), QStringLiteral("mic3")},         {QStringLiteral("mic/aux 4"), QStringLiteral("mic4")}};
    return roles;
}
QList<ObsActions::Transition> transitionsIn(const QJsonObject &d)
{
    QList<ObsActions::Transition> out;
    for (const QJsonValue &v : d.value(QStringLiteral("transitions")).toArray()) {
        const QJsonObject o = v.toObject();
        if (const QString name = o.value(QStringLiteral("transitionName")).toString(); !name.isEmpty())
            out.append({name, o.value(QStringLiteral("transitionKind")).toString()});
    }
    return out;
}
} // namespace

bool ObsActions::isTransitionAlias(const QString &wanted) { return transitionKinds().contains(wanted.trimmed().toLower()); }
bool ObsActions::isInputAlias(const QString &wanted) { return inputRoles().contains(wanted.trimmed().toLower()); }

QString ObsActions::resolveTransition(const QList<Transition> &transitions, const QString &wanted)
{
    for (const Transition &t : transitions)
        if (t.name == wanted)
            return wanted; // an exact name is what was meant, whatever kind it is
    if (const QString kind = transitionKinds().value(wanted.trimmed().toLower()); !kind.isEmpty())
        for (const Transition &t : transitions)
            if (t.kind == kind)
                return t.name;
    return wanted; // nothing matches: OBS is asked for it as it is, and says so
}

QString ObsActions::resolveInput(const QSet<QString> &inputs, const QHash<QString, QString> &roles, const QString &wanted)
{
    if (inputs.contains(wanted))
        return wanted;
    if (const QString role = inputRoles().value(wanted.trimmed().toLower()); !role.isEmpty())
        if (const QString name = roles.value(role); !name.isEmpty())
            return name;
    return wanted;
}

bool ObsActions::anyInputAlias() const
{
    bool any = false;
    forEachObsAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &a, bool) { any = any || (a.obsOp == Action::ObsMute && isInputAlias(a.target)); });
    return any;
}

// The roles of the global audio devices and the names of the inputs: what a key that says "Mic/Aux" is matched against.
void ObsActions::lookUpInputs(std::function<void()> then)
{
    ask(QStringLiteral("GetSpecialInputs"), {}, [this, then](bool ok, const QJsonObject &d, const QString &) {
        if (ok) {
            m_roles.clear();
            for (auto it = d.constBegin(); it != d.constEnd(); ++it)
                if (it.value().isString() && !it.value().toString().isEmpty())
                    m_roles.insert(it.key(), it.value().toString());
        }
        ask(QStringLiteral("GetInputList"), {}, [this, then](bool listed, const QJsonObject &e, const QString &) {
            if (listed) {
                m_inputNames.clear();
                for (const QJsonValue &v : e.value(QStringLiteral("inputs")).toArray())
                    m_inputNames.insert(v.toObject().value(QStringLiteral("inputName")).toString());
            }
            then(); // (what could not be read is not in the way: the name goes to OBS as it is)
        });
    });
}

void ObsActions::syncMutes()
{
    QSet<QString> wanted;
    forEachObsAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &a, bool) {
        if (a.obsOp == Action::ObsMute)
            wanted.insert(a.target);
    });
    if (wanted.isEmpty())
        return;
    auto readThem = [this, wanted] {
        for (const QString &w : wanted) {
            const QString input = resolveInput(m_inputNames, m_roles, w);
            ask(QStringLiteral("GetInputMute"), {{QStringLiteral("inputName"), input}}, [this, input](bool ok, const QJsonObject &d, const QString &) {
                if (!ok)
                    return;
                m_state.muted.insert(input, d.value(QStringLiteral("inputMuted")).toBool());
                applyLooks();
            });
        }
    };
    if (anyInputAlias())
        lookUpInputs(readThem);
    else
        readThem();
}

// --- what OBS has, for the choosers -----------------------------------------------------------------------------------------

namespace {
// The names in an answer: a list of strings, or of objects that hold the name under `key`; in the order given, or by `indexKey` when the
// items have one (OBS lists scenes newest first). A name that could never be used (too long, a control character, blank) and a repeat
// are left out.
QStringList namesIn(const QJsonArray &items, const QString &key, const QString &indexKey = QString())
{
    QList<std::pair<int, QString>> found;
    int position = 0;
    for (const QJsonValue &v : items) {
        const QString name = v.isString() ? v.toString() : v.toObject().value(key).toString();
        const int index = !indexKey.isEmpty() && v.isObject() && v.toObject().contains(indexKey) ? v.toObject().value(indexKey).toInt() : position;
        ++position;
        if (name.trimmed().isEmpty() || name.size() > Action::maxObsNameLength())
            continue;
        bool control = false;
        for (QChar c : name)
            control = control || c.unicode() < 0x20 || c.unicode() == 0x7f;
        if (!control)
            found.append({index, name});
    }
    if (!indexKey.isEmpty())
        std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QStringList out;
    QSet<QString> seen;
    for (const auto &f : std::as_const(found))
        if (!seen.contains(f.second) && out.size() < ObsActions::MaxListed) {
            seen.insert(f.second);
            out << f.second;
        }
    return out;
}
} // namespace

void ObsActions::list(const QString &kind, const QString &scene, ListReply done)
{
    auto fail = [done](const QString &why) { done(false, {}, why); };
    if (!m_client.connected()) {
        fail(notConnectedReason());
        return;
    }
    QString request, field, key, indexKey;
    QJsonObject data;
    if (kind == QLatin1String("scenes")) {
        request = QStringLiteral("GetSceneList");
        field = QStringLiteral("scenes");
        key = QStringLiteral("sceneName");
        indexKey = QStringLiteral("sceneIndex");
    } else if (kind == QLatin1String("inputs")) {
        request = QStringLiteral("GetInputList");
        field = QStringLiteral("inputs");
        key = QStringLiteral("inputName");
    } else if (kind == QLatin1String("transitions")) {
        request = QStringLiteral("GetSceneTransitionList");
        field = QStringLiteral("transitions");
        key = QStringLiteral("transitionName");
    } else if (kind == QLatin1String("collections")) {
        request = QStringLiteral("GetSceneCollectionList");
        field = QStringLiteral("sceneCollections");
    } else if (kind == QLatin1String("profiles")) {
        request = QStringLiteral("GetProfileList");
        field = QStringLiteral("profiles");
    } else if (kind == QLatin1String("sources")) {
        if (scene.trimmed().isEmpty()) {
            fail(i18n("Type the name of the scene first"));
            return;
        }
        request = QStringLiteral("GetSceneItemList");
        field = QStringLiteral("sceneItems");
        key = QStringLiteral("sourceName");
        data = {{QStringLiteral("sceneName"), scene}};
    } else {
        fail(i18n("There is no list of \"%1\"", kind));
        return;
    }
    ask(request, data, [done, field, key, indexKey](bool ok, const QJsonObject &d, const QString &error) {
        if (!ok) {
            done(false, {}, error);
            return;
        }
        done(true, namesIn(d.value(field).toArray(), key, indexKey), QString());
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
    if (m_switching) {
        done(i18n("OBS is switching scene collection or profile: try again in a moment"));
        return;
    }
    // One request that ends the action, and what it tells us about the state on the way.
    auto finishFor = [this, done](const Action &which) {
        return [this, which, done](bool ok, const QJsonObject &answer, const QString &error) {
            if (!ok) {
                done(error);
                return;
            }
            toggled(which, answer);
            done(QString());
        };
    };
    auto finish = finishFor(action);
    switch (action.obsOp) {
    case Action::ObsRecord: ask(QStringLiteral("ToggleRecord"), {}, finish); break;
    case Action::ObsStream: ask(QStringLiteral("ToggleStream"), {}, finish); break;
    case Action::ObsVirtualCam: ask(QStringLiteral("ToggleVirtualCam"), {}, finish); break;
    case Action::ObsReplayBuffer: ask(QStringLiteral("ToggleReplayBuffer"), {}, finish); break;
    case Action::ObsSaveReplay: ask(QStringLiteral("SaveReplayBuffer"), {}, finish); break;
    case Action::ObsTransition: ask(QStringLiteral("TriggerStudioModeTransition"), {}, finish); break;
    case Action::ObsScene: ask(QStringLiteral("SetCurrentProgramScene"), {{QStringLiteral("sceneName"), action.target}}, finish); break;
    case Action::ObsPreviewScene: ask(QStringLiteral("SetCurrentPreviewScene"), {{QStringLiteral("sceneName"), action.target}}, finish); break;
    case Action::ObsSceneTransition:
        if (!isTransitionAlias(action.target)) { // a name the person typed or chose from OBS's own list: no lookup
            ask(QStringLiteral("SetCurrentSceneTransition"), {{QStringLiteral("transitionName"), action.target}}, finish);
            break;
        }
        ask(QStringLiteral("GetSceneTransitionList"), {}, [this, action, finishFor](bool ok, const QJsonObject &d, const QString &) {
            Action which = action;
            if (ok) {
                m_transitions = transitionsIn(d);
                which.target = resolveTransition(m_transitions, action.target);
            }
            ask(QStringLiteral("SetCurrentSceneTransition"), {{QStringLiteral("transitionName"), which.target}}, finishFor(which));
        });
        break;
    case Action::ObsMute:
        if (!isInputAlias(action.target)) {
            ask(QStringLiteral("ToggleInputMute"), {{QStringLiteral("inputName"), action.target}}, finish);
            break;
        }
        lookUpInputs([this, action, finishFor] {
            Action which = action;
            which.target = resolveInput(m_inputNames, m_roles, action.target);
            ask(QStringLiteral("ToggleInputMute"), {{QStringLiteral("inputName"), which.target}}, finishFor(which));
        });
        break;
    case Action::ObsSceneCollection:
        ask(QStringLiteral("SetCurrentSceneCollection"), {{QStringLiteral("sceneCollectionName"), action.target}}, finish, LongRequestMs);
        break;
    case Action::ObsProfile: ask(QStringLiteral("SetCurrentProfile"), {{QStringLiteral("profileName"), action.target}}, finish, LongRequestMs); break;
    case Action::ObsSource: runSource(action, finish); break;
    case Action::ObsScreenshot: runScreenshot(done); break;
    case Action::ObsStudioMode:
        // OBS has no toggle for it: read it, then set the opposite.
        ask(QStringLiteral("GetStudioModeEnabled"), {}, [this, finish, done](bool ok, const QJsonObject &d, const QString &error) {
            if (!ok) {
                done(error);
                return;
            }
            const bool enable = !d.value(QStringLiteral("studioModeEnabled")).toBool();
            ask(QStringLiteral("SetStudioModeEnabled"), {{QStringLiteral("studioModeEnabled"), enable}},
                [finish, enable](bool ok2, const QJsonObject &, const QString &error2) {
                    finish(ok2, QJsonObject{{QStringLiteral("studioModeEnabled"), enable}}, error2);
                });
        });
        break;
    }
}

// Show or hide a source: its scene item id (looked up once and kept), its state, and the opposite set.
void ObsActions::runSource(const Action &action, std::function<void(bool, const QJsonObject &, const QString &)> finish)
{
    const QString key = sourceKey(action.obsScene, action.target);
    const QString scene = action.obsScene;
    auto toggleItem = [this, scene, finish](int id) {
        ask(QStringLiteral("GetSceneItemEnabled"), {{QStringLiteral("sceneName"), scene}, {QStringLiteral("sceneItemId"), id}},
            [this, scene, id, finish](bool ok, const QJsonObject &d, const QString &error) {
                if (!ok) {
                    finish(false, {}, error);
                    return;
                }
                const bool enable = !d.value(QStringLiteral("sceneItemEnabled")).toBool();
                ask(QStringLiteral("SetSceneItemEnabled"),
                    {{QStringLiteral("sceneName"), scene}, {QStringLiteral("sceneItemId"), id}, {QStringLiteral("sceneItemEnabled"), enable}},
                    [finish, enable](bool ok2, const QJsonObject &, const QString &error2) {
                        finish(ok2, QJsonObject{{QStringLiteral("sceneItemEnabled"), enable}}, error2);
                    });
            });
    };
    if (m_sourceIds.contains(key)) {
        toggleItem(m_sourceIds.value(key));
        return;
    }
    ask(QStringLiteral("GetSceneItemId"), {{QStringLiteral("sceneName"), scene}, {QStringLiteral("sourceName"), action.target}},
        [this, key, finish, toggleItem](bool ok, const QJsonObject &d, const QString &error) {
            if (!ok || !d.contains(QStringLiteral("sceneItemId"))) {
                finish(false, {}, ok ? i18n("OBS did not say which item that is") : error);
                return;
            }
            const int id = d.value(QStringLiteral("sceneItemId")).toInt();
            m_sourceIds.insert(key, id);
            toggleItem(id);
        });
}

// The screenshot is asked for as data (not written by OBS: that would be a file at a path of ours on ITS machine) and saved here.
void ObsActions::runScreenshot(std::function<void(const QString &)> done)
{
    // Of the scene that is live NOW (asked, not remembered: it may have changed and the event may not have come yet).
    ask(QStringLiteral("GetCurrentProgramScene"), {}, [this, done](bool ok, const QJsonObject &d, const QString &error) {
        if (!ok) {
            done(error);
            return;
        }
        const QString scene = d.contains(QStringLiteral("sceneName")) ? d.value(QStringLiteral("sceneName")).toString()
                                                                        : d.value(QStringLiteral("currentProgramSceneName")).toString();
        ask(QStringLiteral("GetSourceScreenshot"), {{QStringLiteral("sourceName"), scene}, {QStringLiteral("imageFormat"), QStringLiteral("png")}},
            [this, done](bool ok2, const QJsonObject &shot, const QString &error2) {
                if (!ok2) {
                    done(error2);
                    return;
                }
                QString savedAs;
                const QString problem = saveScreenshot(shot.value(QStringLiteral("imageData")).toString(), &savedAs);
                if (!problem.isEmpty()) {
                    done(problem);
                    return;
                }
                if (m_notifier)
                    m_notifier(i18n("OBS screenshot saved"), savedAs);
                else
                    showDesktopNotification(i18n("OBS screenshot saved"), savedAs);
                done(QString());
            },
            LongRequestMs);
    });
}

// What OBS sent is checked before anything is kept: it must be a PNG of a sensible size, it is decoded and written again by us, and the
// name is ours (never anything OBS said). Returns why not, or nothing and the path.
QString ObsActions::saveScreenshot(const QString &imageData, QString *savedAs) const
{
    QString data = imageData;
    if (data.startsWith(QLatin1String("data:"))) // the document does not say whether there is a prefix
        data = data.mid(data.indexOf(QLatin1Char(',')) + 1);
    QByteArray bytes = QByteArray::fromBase64(data.toLatin1());
    QBuffer buffer(&bytes);
    QImageReader reader(&buffer);
    if (!reader.canRead() || reader.format() != "png")
        return i18n("OBS sent something that is not a picture");
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > MaxPictureSide || size.height() > MaxPictureSide)
        return i18n("The picture from OBS is too large to keep (%1 x %2 pixels)", size.width(), size.height());
    const QImage image = reader.read();
    if (image.isNull())
        return i18n("OBS sent something that is not a picture");
    const QString folder = m_screenshotFolder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/KDeck")
                                                        : m_screenshotFolder;
    if (!QDir().mkpath(folder))
        return i18n("Could not create the folder %1", folder);
    const QString stem = QStringLiteral("KDeck-OBS-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString path = folder + QLatin1Char('/') + stem + QStringLiteral(".png");
    for (int n = 2; QFile::exists(path) && n < 1000; ++n)
        path = folder + QLatin1Char('/') + stem + QLatin1Char('-') + QString::number(n) + QStringLiteral(".png");
    if (!image.save(path, "PNG"))
        return i18n("Could not save %1", path);
    *savedAs = path;
    return {};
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
    case Action::ObsReplayBuffer:
        if (answer.contains(QStringLiteral("outputActive"))) m_state.replay = answer.value(QStringLiteral("outputActive")).toBool();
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
    case Action::ObsPreviewScene:
        m_state.preview = a.target;
        break;
    case Action::ObsSceneTransition:
        m_state.transition = a.target;
        break;
    case Action::ObsSceneCollection:
        m_state.collection = a.target;
        break;
    case Action::ObsProfile:
        m_state.profile = a.target;
        break;
    case Action::ObsSource:
        if (answer.contains(QStringLiteral("sceneItemEnabled")))
            m_state.sourceOn.insert(sourceKey(a.obsScene, a.target), answer.value(QStringLiteral("sceneItemEnabled")).toBool());
        break;
    case Action::ObsSaveReplay:
    case Action::ObsTransition:
    case Action::ObsScreenshot:
        return; // momentary: nothing changed that a key shows
    }
    applyLooks();
}
