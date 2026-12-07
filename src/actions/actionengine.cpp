// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "actionengine.h"

#include <QProcess>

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
    m_launcher = [](const QString &program, const QStringList &args) { return QProcess::startDetached(program, args); };
}

ActionEngine::~ActionEngine()
{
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

void ActionEngine::perform(const Action &action, int key)
{
    if (action.type == Action::Run) { // needs no input device
        if (m_launcher(action.program, action.args))
            setError(QString());
        else
            setError(tr("Could not run %1").arg(action.program));
        return;
    }
    if (action.type == Action::Notify) { // needs no input device either
        if (m_notifier && m_notifier(action.title, action.message))
            setError(QString());
        else
            setError(tr("Could not show the notification"));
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
    case Action::Run:
    case Action::Notify:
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
    if (m_error == message)
        return;
    m_error = message;
    Q_EMIT errorChanged();
}
