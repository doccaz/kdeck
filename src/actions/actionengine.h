// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "action.h"
#include "inputsender.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <functional>
#include <optional>

/// Turns key presses of the deck into desktop input. A key with an action runs it when it goes down: a tap presses and
/// releases at once, a hold keeps the keys or the mouse button down until the key comes up, a scroll repeats while held,
/// a macro plays its steps (one at a time) and a Run action starts a program with no shell.
/// Whatever is held is released when the key comes up, the bindings change, releaseAll() is called (the device went
/// away, the daemon stops) or the engine is destroyed, so no modifier is ever left stuck. A key code used by several
/// held actions stays down until the last of them lets go. Qt Core only; the keys are plain indexes.
class ActionEngine : public QObject
{
    Q_OBJECT
public:
    explicit ActionEngine(InputSender *sender, QObject *parent = nullptr);
    ~ActionEngine() override;

    /// Replaces the bindings. Whatever was held belonged to the old ones and is released first.
    void setBindings(const ActionBindings &bindings);
    const ActionBindings &bindings() const { return m_bindings; }

    /// How programs are started (a Run action). The default starts them detached, with no shell; tests replace it.
    using Launcher = std::function<bool(const QString &program, const QStringList &args)>;
    void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }
    /// How a Notify action is shown. The default fails (the daemon installs the desktop's notification service);
    /// tests replace it. Returns whether the notification could be shown.
    using Notifier = std::function<bool(const QString &title, const QString &body)>;
    void setNotifier(Notifier notifier) { m_notifier = std::move(notifier); }
    /// How often a held scroll action repeats, in milliseconds.
    void setScrollRepeatInterval(int ms) { m_scrollTimer.setInterval(ms); }

    /// Why the last action could not run (empty when it could, or when nothing has been tried yet).
    QString error() const { return m_error; }

    void releaseAll();

public Q_SLOTS:
    /// A key of the deck went down or up (0..12, 13 = the large cell).
    void onKey(int index, bool pressed);

Q_SIGNALS:
    void errorChanged();

private:
    void perform(const Action &action, int key);
    void scrollOnce(const Action &action);
    void startMacro(const Action &action);
    void continueMacro();
    void abortMacro();
    void down(int code);
    void up(int code);
    void setError(const QString &message);

    InputSender *m_sender;
    ActionBindings m_bindings;
    QHash<int, Action> m_held;      ///< key -> the hold action it is keeping down
    QHash<int, int> m_downCount;    ///< evdev code -> how many held actions need it down
    QHash<int, Action> m_scrolling; ///< key -> the scroll it repeats while held
    QTimer m_scrollTimer;
    Launcher m_launcher;
    Notifier m_notifier;
    struct MacroRun {
        Action action;
        int next = 0;
    };
    std::optional<MacroRun> m_macro;
    QTimer m_macroTimer;
    QString m_error;
};
