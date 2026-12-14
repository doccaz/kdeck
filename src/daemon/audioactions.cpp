// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "audioactions.h"

#include "deckservice.h"

#include <KLocalizedString>
#include <QPointer>
#include <QProcessEnvironment>
#include <QRegularExpression>

// --- the real sound system ---------------------------------------------------------------------------------------------------------------------

namespace {
constexpr int RunTimeoutMs = 4000;
}

WpctlBackend::WpctlBackend(Runner runner, QObject *parent)
    : AudioBackend(parent)
    , m_runner(std::move(runner))
    , m_subProgram(QStringLiteral("pactl"))
    , m_subArgs{QStringLiteral("subscribe")}
{
    m_retry.setSingleShot(true);
    m_retry.setInterval(3000);
    connect(&m_retry, &QTimer::timeout, this, &WpctlBackend::startSubscribe);
    m_poll.setInterval(2500);
    connect(&m_poll, &QTimer::timeout, this, &AudioBackend::changed);
}

QString WpctlBackend::nodeName(Target target)
{
    return target == Microphone ? QStringLiteral("@DEFAULT_AUDIO_SOURCE@") : QStringLiteral("@DEFAULT_AUDIO_SINK@");
}

bool WpctlBackend::parseVolume(const QString &output, bool *muted)
{
    static const QRegularExpression re(QStringLiteral("^Volume:\\s*[0-9.]+(\\s*\\[MUTED\\])?\\s*$"), QRegularExpression::MultilineOption);
    const auto m = re.match(output);
    if (!m.hasMatch())
        return false;
    *muted = m.hasCaptured(1);
    return true;
}

void WpctlBackend::run(const QStringList &args, std::function<void(bool started, int code, const QString &out)> done)
{
    runProgram(QStringLiteral("wpctl"), args, std::move(done));
}

void WpctlBackend::runProgram(const QString &program, const QStringList &args, std::function<void(bool started, int code, const QString &out)> done)
{
    if (m_runner) {
        m_runner(program, args, std::move(done));
        return;
    }
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C")); // pactl says "Mute: sim" in Portuguese; what we read is the English
    p->setProcessEnvironment(env);
    auto timer = new QTimer(p);
    timer->setSingleShot(true);
    auto finished = std::make_shared<bool>(false);
    auto finish = [p, finished, done](bool started, int code) {
        if (*finished)
            return;
        *finished = true;
        const QString out = QString::fromLocal8Bit(p->readAll());
        p->deleteLater();
        done(started, code, out);
    };
    connect(p, &QProcess::errorOccurred, p, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            finish(false, -1);
    });
    connect(p, &QProcess::finished, p, [finish](int code, QProcess::ExitStatus) { finish(true, code); });
    connect(timer, &QTimer::timeout, p, [p] { p->kill(); });
    p->start(program, args);
    timer->start(RunTimeoutMs);
}

QStringList WpctlBackend::parseDeviceNames(const QString &output)
{
    QStringList names;
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QStringList cols = line.split(QLatin1Char('\t'));
        // a monitor is a copy of what a speaker plays, not a microphone
        if (cols.size() >= 2 && !cols[1].isEmpty() && !cols[1].endsWith(QLatin1String(".monitor")))
            names.append(cols[1]);
    }
    return names;
}

bool WpctlBackend::parseMute(const QString &output, bool *muted)
{
    static const QRegularExpression re(QStringLiteral("^Mute:\\s*(yes|no)\\s*$"), QRegularExpression::MultilineOption);
    const auto m = re.match(output);
    if (!m.hasMatch())
        return false;
    *muted = m.captured(1) == QLatin1String("yes");
    return true;
}

// Every real device of that kind, by name. When they cannot be listed (no pactl, an answer that makes no sense, none at all) it is the default
// one, through wpctl, which is how the keys worked before they looked at every device.
void WpctlBackend::devices(Target target, std::function<void(const QStringList &nodes)> done)
{
    const QString kind = target == Microphone ? QStringLiteral("sources") : QStringLiteral("sinks");
    const QStringList fallback{nodeName(target)};
    QPointer<WpctlBackend> self(this);
    runProgram(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("short"), kind},
               [done = std::move(done), fallback](bool started, int code, const QString &out) {
                   const QStringList names = (started && code == 0) ? parseDeviceNames(out) : QStringList();
                   done(names.isEmpty() ? fallback : names);
               });
}

// A node that starts with @ is wpctl's default one; anything else is a device name for pactl.
void WpctlBackend::readNode(Target target, const QString &node, std::function<void(bool started, bool understood, bool muted, const QString &why)> done)
{
    if (node.startsWith(QLatin1Char('@'))) {
        run({QStringLiteral("get-volume"), node}, [done = std::move(done)](bool started, int code, const QString &out) {
            bool muted = false;
            const bool ok = code == 0 && parseVolume(out, &muted);
            done(started, ok, muted, ok ? QString() : out.trimmed().section(QLatin1Char('\n'), 0, 0));
        });
        return;
    }
    const QString verb = target == Microphone ? QStringLiteral("get-source-mute") : QStringLiteral("get-sink-mute");
    runProgram(QStringLiteral("pactl"), {verb, node}, [done = std::move(done)](bool started, int code, const QString &out) {
        bool muted = false;
        const bool ok = code == 0 && parseMute(out, &muted);
        done(started, ok, muted, ok ? QString() : out.trimmed().section(QLatin1Char('\n'), 0, 0));
    });
}

void WpctlBackend::writeNode(Target target, const QString &node, bool mute, std::function<void(bool started, int code, const QString &out)> done)
{
    if (node.startsWith(QLatin1Char('@'))) {
        run({QStringLiteral("set-mute"), node, mute ? QStringLiteral("1") : QStringLiteral("0")}, std::move(done));
        return;
    }
    const QString verb = target == Microphone ? QStringLiteral("set-source-mute") : QStringLiteral("set-sink-mute");
    runProgram(QStringLiteral("pactl"), {verb, node, mute ? QStringLiteral("1") : QStringLiteral("0")}, std::move(done));
}

// Asks each node; ok only when all could be read, muted only when all are muted.
void WpctlBackend::readNodes(Target target, const QStringList &nodes, Reply reply)
{
    struct State {
        int left;
        bool failed = false, allMuted = true;
        QString why;
        Reply reply;
    };
    auto st = std::make_shared<State>();
    st->left = int(nodes.size());
    st->reply = std::move(reply);
    for (const QString &node : nodes) {
        readNode(target, node, [st, node](bool started, bool understood, bool muted, const QString &why) {
            if (!started) {
                st->failed = true;
                if (st->why.isEmpty())
                    st->why = node.startsWith(QLatin1Char('@')) ? i18n("Could not run wpctl: is WirePlumber's wpctl installed?") : i18n("Could not run pactl: is it installed?");
            } else if (!understood) {
                st->failed = true;
                if (st->why.isEmpty())
                    st->why = why.isEmpty() ? i18n("The sound system gave an answer that could not be understood") : why;
            } else {
                st->allMuted = st->allMuted && muted;
            }
            if (--st->left == 0)
                st->reply(!st->failed, !st->failed && st->allMuted, st->failed ? st->why : QString());
        });
    }
}

void WpctlBackend::read(Target target, Reply reply)
{
    QPointer<WpctlBackend> self(this);
    devices(target, [self, target, reply = std::move(reply)](const QStringList &nodes) mutable {
        if (self)
            self->readNodes(target, nodes, std::move(reply));
        else
            reply(false, false, QString());
    });
}

// The key mutes everything that could be heard (or hear): all the devices when any is live, all of them unmuted when every one is muted. Meet or
// Teams may be using any device, not only the default one, and a call is never half muted this way.
void WpctlBackend::toggle(Target target, Reply reply)
{
    QPointer<WpctlBackend> self(this);
    devices(target, [self, target, reply = std::move(reply)](const QStringList &nodes) mutable {
        if (!self) {
            reply(false, false, QString());
            return;
        }
        self->readNodes(target, nodes, [self, target, nodes, reply](bool ok, bool allMuted, const QString &why) {
            if (!self) {
                reply(false, false, QString());
                return;
            }
            if (!ok) {
                reply(false, false, why);
                return;
            }
            struct State {
                int left;
                bool failed = false;
                QString why;
            };
            auto st = std::make_shared<State>();
            st->left = int(nodes.size());
            for (const QString &node : nodes) {
                self->writeNode(target, node, !allMuted, [self, target, reply, st, node](bool started, int code, const QString &out) {
                    if (!started || code != 0) {
                        st->failed = true;
                        if (st->why.isEmpty()) {
                            const QString w = out.trimmed().section(QLatin1Char('\n'), 0, 0);
                            const QString prog = node.startsWith(QLatin1Char('@')) ? QStringLiteral("wpctl") : QStringLiteral("pactl");
                            st->why = !started ? i18n("Could not run %1: is it installed?", prog) : (w.isEmpty() ? i18n("The mute could not be changed") : w);
                        }
                    }
                    if (--st->left > 0)
                        return;
                    if (st->failed)
                        reply(false, false, st->why);
                    else if (self)
                        self->read(target, reply); // the state it has now, as the sound system says it
                    else
                        reply(false, false, QString());
                });
            }
        });
    });
}

void WpctlBackend::setSubscribeCommand(const QString &program, const QStringList &args)
{
    m_subProgram = program;
    m_subArgs = args;
}

void WpctlBackend::watch(bool on)
{
    if (on == m_watching)
        return;
    m_watching = on;
    if (on) {
        startSubscribe();
        return;
    }
    m_retry.stop();
    m_poll.stop();
    if (m_sub) {
        QProcess *p = m_sub;
        m_sub = nullptr;
        p->disconnect(this);
        p->kill();
        p->deleteLater();
    }
    m_subBuffer.clear();
}

void WpctlBackend::startSubscribe()
{
    if (!m_watching || m_sub)
        return;
    m_sub = new QProcess(this);
    m_sub->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_sub, &QProcess::readyReadStandardOutput, this, &WpctlBackend::onSubscribeOutput);
    connect(m_sub, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_watching) {
            // no pactl: ask again every now and then instead
            m_sub->deleteLater();
            m_sub = nullptr;
            m_poll.start();
        }
    });
    connect(m_sub, &QProcess::finished, this, [this] {
        if (!m_sub)
            return;
        m_sub->deleteLater();
        m_sub = nullptr;
        if (m_watching)
            m_retry.start(); // it went away (the sound server restarted): try again, and ask once now
        Q_EMIT changed();
    });
    m_sub->start(m_subProgram, m_subArgs);
}

void WpctlBackend::onSubscribeOutput()
{
    if (!m_sub)
        return;
    m_subBuffer += m_sub->readAll();
    int nl;
    bool news = false;
    static const QRegularExpression re(QStringLiteral("^Event '\\w+' on (source|sink|server)\\b"));
    while ((nl = m_subBuffer.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_subBuffer.left(nl));
        m_subBuffer.remove(0, nl + 1);
        news = news || re.match(line).hasMatch();
    }
    if (m_subBuffer.size() > 4096)
        m_subBuffer.clear();
    if (news)
        Q_EMIT changed();
}

// --- the keys ----------------------------------------------------------------------------------------------------------------------------------

namespace {
// Every audio action of a key: its normal press first (the one that shows state), then the long and the double press.
template<typename Fn>
void forEachAudioAction(const DeckProfile &profile, Fn fn)
{
    for (const DeckPage &page : profile.pages)
        for (const DeckKeySpec &key : page.keys)
            for (const KeyBinding *b : {static_cast<const KeyBinding *>(nullptr), &key.longPress, &key.doublePress}) {
                const std::optional<Action> &a = b ? b->action : key.action;
                if (a && a->type == Action::Audio)
                    fn(page, key, *a, b == nullptr);
            }
}
} // namespace

AudioActions::AudioActions(DeckService *service, AudioBackend *backend, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_backend(backend)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(60); // a change of the sound comes as several announcements
    connect(&m_debounce, &QTimer::timeout, this, &AudioActions::refresh);
    connect(backend, &AudioBackend::changed, this, [this] { m_debounce.start(); });
    connect(service, &DeckService::profileChanged, this, [this] {
        update();
        applyLooks();
    });
    update();
}

AudioBackend::Target AudioActions::targetOf(const Action &action)
{
    return action.audioOp == Action::AudioSpeakerMute ? AudioBackend::Speakers : AudioBackend::Microphone;
}

bool AudioActions::usesAudio() const
{
    bool uses = false;
    forEachAudioAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &, bool) { uses = true; });
    return uses;
}

void AudioActions::update()
{
    if (usesAudio()) {
        m_backend->watch(true);
        refresh();
    } else {
        m_backend->watch(false);
        m_known[0] = m_known[1] = false;
    }
}

// Only what some key follows is asked (the microphone is not read for a profile that only has a speakers key).
void AudioActions::refresh()
{
    if (m_reading) { // an answer is on its way: ask once more after it, in case it was about to be out of date
        m_again = true;
        return;
    }
    bool want[2] = {false, false};
    forEachAudioAction(m_service->profile(), [&](const DeckPage &, const DeckKeySpec &, const Action &a, bool normal) {
        if (normal)
            want[targetOf(a)] = true;
    });
    int pending = (want[0] ? 1 : 0) + (want[1] ? 1 : 0);
    if (pending == 0)
        return;
    m_reading = true;
    auto left = std::make_shared<int>(pending);
    QPointer<AudioActions> self(this);
    for (int t = 0; t < 2; ++t) {
        if (!want[t])
            continue;
        m_backend->read(AudioBackend::Target(t), [self, t, left](bool ok, bool muted, const QString &) {
            if (!self)
                return;
            if (ok) {
                self->m_known[t] = true;
                self->m_muted[t] = muted;
            } // a look that cannot be read leaves what is shown as it was
            if (--*left == 0) {
                self->m_reading = false;
                self->applyLooks();
                if (self->m_again) {
                    self->m_again = false;
                    self->refresh();
                }
            }
        });
    }
}

void AudioActions::applyLooks()
{
    forEachAudioAction(m_service->profile(), [&](const DeckPage &page, const DeckKeySpec &key, const Action &a, bool normal) {
        const AudioBackend::Target t = targetOf(a);
        // only the normal press shows state, only a key with a second look has anything to show it with, and a state that is not known is not guessed
        if (!normal || key.lookCount() < 2 || !m_known[t])
            return;
        const int want = m_muted[t] ? 1 : 0;
        if (m_service->keyLook(page.id, key.index) != want)
            m_service->setKeyLook(page.id, key.index, want);
    });
}

void AudioActions::run(const Action &action, std::function<void(const QString &error)> done)
{
    if (action.type != Action::Audio) {
        done(i18n("That is not an audio action"));
        return;
    }
    const AudioBackend::Target t = targetOf(action);
    QPointer<AudioActions> self(this);
    m_backend->toggle(t, [self, t, done = std::move(done)](bool ok, bool muted, const QString &error) {
        if (ok && self) {
            self->m_known[t] = true;
            self->m_muted[t] = muted;
            self->applyLooks(); // the key shows it at once, from the answer
        }
        done(ok ? QString() : (error.isEmpty() ? i18n("The sound could not be changed") : error));
    });
}
