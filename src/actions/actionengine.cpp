// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "actionengine.h"

#include "desktopapps.h"

#include <KLocalizedString>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <linux/input-event-codes.h>

ActionEngine::ActionEngine(InputSender *sender, QObject *parent)
    : QObject(parent)
    , m_sender(sender)
{
    m_scrollTimer.setInterval(100);
    connect(&m_scrollTimer, &QTimer::timeout, this, [this] {
        for (const Action &a : std::as_const(m_scrolling))
            scrollOnce(a);
    });
    m_macroTimer.setSingleShot(true);
    connect(&m_macroTimer, &QTimer::timeout, this, &ActionEngine::continueMacro);
    m_textTimer.setSingleShot(true);
    connect(&m_textTimer, &QTimer::timeout, this, &ActionEngine::textStep);
    m_textCallTimer.setSingleShot(true);
    connect(&m_textCallTimer, &QTimer::timeout, this, [this] { textFail(i18n("The clipboard service did not answer")); });
    m_appLocator = [](const QString &id) { return DesktopApps::fileForId(id); };
    m_launcher = [](const QString &program, const QStringList &args) { return QProcess::startDetached(program, args); };
}

ActionEngine::~ActionEngine()
{
    // Put the clipboard back if a text was in flight and its saved contents are known (fire and forget).
    if (m_text && m_clipboard && m_text->stage >= TextRun::Settling && m_text->stage <= TextRun::Restoring)
        m_clipboard->write(m_text->saved, [](bool) {});
    releaseAll();
}

void ActionEngine::setBindings(const ActionBindings &bindings)
{
    releaseAll(); // whatever was held belongs to the old configuration
    m_bindings = bindings;
}

void ActionEngine::down(int code)
{
    if (++m_downCount[code] == 1)
        m_sender->press(code);
}

void ActionEngine::up(int code)
{
    auto it = m_downCount.find(code);
    if (it == m_downCount.end())
        return;
    if (--it.value() <= 0) {
        m_downCount.erase(it);
        m_sender->release(code);
    }
}

void ActionEngine::releaseAll()
{
    m_scrolling.clear();
    m_scrollTimer.stop();
    abortMacro();
    const auto held = m_held;
    m_held.clear();
    for (auto it = held.cbegin(); it != held.cend(); ++it) {
        const Action &a = it.value();
        if (a.type == Action::Click)
            up(a.mouseButton);
        else
            for (int i = a.keys.size() - 1; i >= 0; --i)
                up(a.keys.at(i));
    }
    // anything still counted (should not be) goes up as well, so nothing can stay stuck
    const auto left = m_downCount;
    m_downCount.clear();
    for (auto it = left.cbegin(); it != left.cend(); ++it)
        m_sender->release(it.key());
}

void ActionEngine::abandon()
{
    releaseAll();
    m_textQueue.clear();
    if (!m_text)
        return;
    m_textTimer.stop();
    switch (m_text->stage) {
    case TextRun::Reading:
        m_textCallTimer.stop();
        m_text.reset();
        return;
    case TextRun::Writing: // our text may or may not be there yet: writing the old contents after it settles it either way
        m_textCallTimer.stop();
        m_clipboard->write(m_text->saved, [](bool) {});
        m_text.reset();
        return;
    case TextRun::Settling:
    case TextRun::Pasted:
    case TextRun::Entered:
        textRestore();
        return;
    default:
        return; // already being put back
    }
}

void ActionEngine::onKey(int index, bool pressed)
{
    if (!pressed) { // a release always goes through
        if (m_scrolling.remove(index) > 0 && m_scrolling.isEmpty())
            m_scrollTimer.stop();
        const auto it = m_held.find(index);
        if (it == m_held.end())
            return;
        const Action a = it.value();
        m_held.erase(it);
        if (a.type == Action::Click)
            up(a.mouseButton);
        else
            for (int i = a.keys.size() - 1; i >= 0; --i)
                up(a.keys.at(i));
        return;
    }
    if (m_held.contains(index))
        return; // a duplicate down event
    if (const auto action = m_bindings.get(index))
        perform(*action, index);
}

void ActionEngine::trigger(const Action &action)
{
    // `key` of perform() is only used to remember what a hold must let go of when its key comes up; there is no such key here
    // (checked against every path of perform: macros, text, the launch kinds and scroll's first notch do not use it).
    Action tap = action;
    tap.hold = false;
    if (!tap.isValid())
        return;
    perform(tap, NoKey);
}

void ActionEngine::perform(const Action &action, int key)
{
    if (action.type == Action::Run) { // needs no input device
        if (m_launcher(action.program, action.args))
            setError(QString());
        else
            setError(i18n("Could not run %1", action.program));
        return;
    }
    if (action.type == Action::Open) { // a web address or a file: the desktop's own handler, one argument, no shell
        QString target = action.target;
        if (target == QLatin1String("~") || target.startsWith(QLatin1String("~/")))
            target = QDir::homePath() + target.mid(1);
        if (m_launcher(QStringLiteral("xdg-open"), {target}))
            setError(QString());
        else
            setError(i18n("Could not open %1", action.target));
        return;
    }
    if (action.type == Action::Launch) { // an installed application by its desktop id
        const QString file = m_appLocator ? m_appLocator(action.target) : QString();
        if (file.isEmpty()) {
            setError(i18n("%1 is not installed", action.target));
            return;
        }
        // gio knows how to start any desktop file (arguments, terminals); gtk-launch is the fallback by id. Only that the tool
        // started can be known here.
        if (m_launcher(QStringLiteral("gio"), {QStringLiteral("launch"), file}) || m_launcher(QStringLiteral("gtk-launch"), {action.target}))
            setError(QString());
        else
            setError(i18n("Could not start %1", action.target));
        return;
    }
    if (action.type == Action::Obs) { // OBS answers later; no input device either
        if (!m_obsRunner) {
            setError(i18n("OBS control is not set up"));
            return;
        }
        QPointer<ActionEngine> self(this);
        m_obsRunner(action, [self](const QString &error) {
            if (self)
                self->setError(error); // an empty one clears the last failure
        });
        return;
    }
    if (action.type == Action::Audio) { // the system's sound answers later; no input device either
        if (!m_audioRunner) {
            setError(i18n("Audio control is not set up"));
            return;
        }
        QPointer<ActionEngine> self(this);
        m_audioRunner(action, [self](const QString &error) {
            if (self)
                self->setError(error);
        });
        return;
    }
    if (action.type == Action::Notify) { // needs no input device either
        if (m_notifier && m_notifier(action.title, action.message))
            setError(QString());
        else
            setError(i18n("Could not show the notification"));
        return;
    }
    if (!m_sender->available()) {
        setError(m_sender->error());
        return;
    }
    setError(QString());

    switch (action.type) {
    case Action::Macro:
        startMacro(action);
        return;
    case Action::Scroll:
        scrollOnce(action);
        if (action.hold) {
            m_scrolling.insert(key, action);
            m_scrollTimer.start();
        }
        return;
    case Action::Click:
        down(action.mouseButton);
        break;
    case Action::Keys:
        for (int k : action.keys)
            down(k);
        break;
    case Action::Text:
        startText(action);
        return;
    case Action::Run:
    case Action::Notify:
    case Action::Open:
    case Action::Launch:
    case Action::Obs:
    case Action::Audio:
        return;
    }
    if (action.hold) {
        m_held.insert(key, action);
    } else {
        if (action.type == Action::Click)
            up(action.mouseButton);
        else
            for (int i = action.keys.size() - 1; i >= 0; --i)
                up(action.keys.at(i));
    }
}

void ActionEngine::startText(const Action &action)
{
    if (!m_clipboard) {
        setError(i18n("Sending text needs the clipboard service (Klipper in KDE), which is not available"));
        return;
    }
    if (m_text) { // one at a time: a second press would save the first one's text as the user's clipboard
        if (m_textQueue.size() < MaxQueuedTexts)
            m_textQueue.append(action);
        else
            setError(i18n("Too many texts are waiting to be sent"));
        return;
    }
    m_text = TextRun{action, QString(), TextRun::Reading, ++m_textIds};
    const quint64 id = m_text->id;
    const QPointer<ActionEngine> self(this); // an answer can arrive after the engine is gone, or after it gave up
    m_textCallTimer.start(m_timings.callTimeout);
    m_clipboard->read([self, id](bool ok, const QString &text) {
        if (self)
            self->onTextRead(id, ok, text);
    });
}

// The answers of the clipboard, each for one step of one text: an answer for any other step or text is ignored.
bool ActionEngine::textIs(quint64 id, int stage) const
{
    return m_text && m_text->id == id && int(m_text->stage) == stage;
}

void ActionEngine::onTextRead(quint64 id, bool ok, const QString &text)
{
    if (!textIs(id, TextRun::Reading))
        return;
    m_textCallTimer.stop();
    if (!ok) {
        textFail(i18n("Could not read the clipboard"));
        return;
    }
    m_text->saved = text;
    m_text->stage = TextRun::Writing;
    const QPointer<ActionEngine> self(this);
    m_textCallTimer.start(m_timings.callTimeout);
    m_clipboard->write(m_text->action.typed, [self, id](bool wrote) {
        if (self)
            self->onTextWritten(id, wrote);
    });
}

void ActionEngine::onTextWritten(quint64 id, bool ok)
{
    if (!textIs(id, TextRun::Writing))
        return;
    m_textCallTimer.stop();
    if (!ok) {
        textFail(i18n("Could not put the text on the clipboard"));
        return;
    }
    m_text->stage = TextRun::Settling;
    m_textTimer.start(m_timings.settle);
}

void ActionEngine::tapPaste()
{
    const QList<int> &keys = m_text->action.keys;
    for (int k : keys)
        down(k);
    for (int i = keys.size() - 1; i >= 0; --i)
        up(keys.at(i));
}

// The waits between the steps of a text: paste, then (optionally) Enter, then put the clipboard back.
void ActionEngine::textStep()
{
    if (!m_text)
        return;
    switch (m_text->stage) {
    case TextRun::Settling:
        if (!m_sender->available()) { // the text is on the clipboard already: put the old contents back, then report
            setError(m_sender->error());
            textRestore();
            return;
        }
        tapPaste();
        m_text->stage = TextRun::Pasted;
        m_textTimer.start(m_timings.afterPaste);
        return;
    case TextRun::Pasted:
        if (m_text->action.pressEnter && m_sender->available()) {
            down(KEY_ENTER);
            up(KEY_ENTER);
            m_text->stage = TextRun::Entered;
            m_textTimer.start(m_timings.afterEnter);
            return;
        }
        [[fallthrough]];
    case TextRun::Entered:
        textRestore();
        return;
    default:
        return;
    }
}

void ActionEngine::textRestore()
{
    const quint64 id = m_text->id;
    const QPointer<ActionEngine> self(this);
    m_text->stage = TextRun::Restoring;
    m_textCallTimer.start(m_timings.callTimeout);
    m_clipboard->read([self, id](bool ok, const QString &now) {
        if (self)
            self->onTextRestoreRead(id, ok, now);
    });
}

void ActionEngine::onTextRestoreRead(quint64 id, bool ok, const QString &now)
{
    if (!textIs(id, TextRun::Restoring))
        return;
    m_textCallTimer.stop();
    // Only put the old contents back if the clipboard still holds our text: if it holds something else the user copied
    // something in the meantime, and that must not be overwritten.
    if (!ok || now != m_text->action.typed) {
        textFinish();
        return;
    }
    m_text->stage = TextRun::Restored;
    const QPointer<ActionEngine> self(this);
    m_textCallTimer.start(m_timings.callTimeout);
    m_clipboard->write(m_text->saved, [self, id](bool wrote) {
        if (self)
            self->onTextRestored(id, wrote);
    });
}

void ActionEngine::onTextRestored(quint64 id, bool ok)
{
    if (!textIs(id, TextRun::Restored))
        return;
    m_textCallTimer.stop();
    if (!ok)
        setError(i18n("Could not put your clipboard back"));
    textFinish();
}

void ActionEngine::textFail(const QString &why)
{
    setError(why);
    textFinish();
}

void ActionEngine::textFinish()
{
    m_textTimer.stop();
    m_textCallTimer.stop();
    m_text.reset();
    if (!m_textQueue.isEmpty()) {
        const Action next = m_textQueue.takeFirst();
        startText(next);
    }
}

void ActionEngine::scrollOnce(const Action &a)
{
    int h = 0, v = 0;
    switch (a.scrollDirection) {
    case Action::ScrollUp: v = a.notches; break;
    case Action::ScrollDown: v = -a.notches; break;
    case Action::ScrollLeft: h = -a.notches; break;
    case Action::ScrollRight: h = a.notches; break;
    }
    m_sender->scroll(h, v);
}

void ActionEngine::startMacro(const Action &action)
{
    if (m_macro)
        return; // one at a time: a press while it plays is ignored
    m_macro = MacroRun{action, 0};
    continueMacro();
}

void ActionEngine::continueMacro()
{
    // Runs steps until a wait, which hands over to the timer.
    while (m_macro && m_macro->next < m_macro->action.steps.size()) {
        const MacroStep step = m_macro->action.steps.at(m_macro->next++);
        switch (step.kind) {
        case MacroStep::KeyCombo:
            for (int k : step.keys)
                down(k);
            for (int i = step.keys.size() - 1; i >= 0; --i)
                up(step.keys.at(i));
            break;
        case MacroStep::ClickStep:
            down(step.mouseButton);
            up(step.mouseButton);
            break;
        case MacroStep::ScrollStep: {
            Action s;
            s.type = Action::Scroll;
            s.scrollDirection = step.scrollDirection;
            s.notches = step.notches;
            scrollOnce(s);
            break;
        }
        case MacroStep::Wait:
            m_macroTimer.start(step.ms);
            return;
        }
    }
    m_macro.reset();
}

void ActionEngine::abortMacro()
{
    m_macroTimer.stop();
    m_macro.reset();
}

void ActionEngine::setError(const QString &message)
{
    if (!message.isEmpty())
        Q_EMIT errorReported(message); // every time: a key pressed again deserves another answer
    if (m_error == message)
        return;
    m_error = message;
    Q_EMIT errorChanged();
}
