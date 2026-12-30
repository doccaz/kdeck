// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "action.h"
#include "inputsender.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <optional>

/// The desktop's clipboard, asynchronously. Both calls return at once and the callback runs later (it may never run when the
/// service behind it is gone: the engine gives up after a while). The daemon installs Klipper's; tests install a fake.
class Clipboard
{
public:
    virtual ~Clipboard() = default;
    using ReadDone = std::function<void(bool ok, const QString &text)>;
    using WriteDone = std::function<void(bool ok)>;
    virtual void read(ReadDone done) = 0;
    virtual void write(const QString &text, WriteDone done) = 0;
};

/// Turns key presses of the deck into desktop input. A key with an action runs it when it goes down: a tap presses and
/// releases at once, a hold keeps the keys or the mouse button down until the key comes up, a scroll repeats while held,
/// a macro plays its steps (one at a time), a Run action starts a program with no shell and a Text action pastes its text
/// through the clipboard (save, set, paste, optionally Enter, restore), one text at a time.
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
    /// Where an application's desktop file is, for a Launch action (the id in, the path out, empty when it is not installed). The
    /// default asks DesktopApps; tests replace it.
    using AppLocator = std::function<QString(const QString &id)>;
    void setAppLocator(AppLocator locator) { m_appLocator = std::move(locator); }
    /// How a Notify action is shown. The default fails (the daemon installs the desktop's notification service);
    /// tests replace it. Returns whether the notification could be shown.
    using Notifier = std::function<bool(const QString &title, const QString &body)>;
    void setNotifier(Notifier notifier) { m_notifier = std::move(notifier); }
    /// How an Obs action is carried out: the daemon installs something that talks to OBS Studio. It is handed the action and a
    /// function to call, once, with how it went (empty = done; otherwise why not): OBS answers later, so the engine does not wait
    /// and reports a failure when it comes. The function may be called after the engine is gone; it then does nothing. Without a
    /// runner an Obs action reports that OBS control is not set up. Needs no input device.
    using ObsRunner = std::function<void(const Action &action, std::function<void(const QString &error)> done)>;
    void setObsRunner(ObsRunner runner) { m_obsRunner = std::move(runner); }
    /// How an Audio action (mute the microphone or the speakers) is carried out: like the Obs runner, it is handed the action and a function
    /// to call once with how it went, later. Without a runner the action reports that audio control is not set up. Needs no input device.
    using AudioRunner = ObsRunner;
    void setAudioRunner(AudioRunner runner) { m_audioRunner = std::move(runner); }
    /// The clipboard a Text action goes through. Not owned. Without one, Text actions report an error and do nothing.
    void setClipboard(Clipboard *clipboard) { m_clipboard = clipboard; }
    /// The waits of a Text action, in milliseconds: after the text is on the clipboard (before the paste shortcut), after the
    /// paste (before Enter, or before the clipboard is put back), after Enter, and how long to wait for the clipboard service.
    struct TextTimings {
        int settle = 60;
        int afterPaste = 300;
        int afterEnter = 300;
        int callTimeout = 2000;
    };
    void setTextTimings(const TextTimings &t) { m_timings = t; }
    /// Texts waiting behind the one being pasted; a press beyond this is dropped with an error.
    static constexpr int MaxQueuedTexts = 3;
    /// How often a held scroll action repeats, in milliseconds.
    void setScrollRepeatInterval(int ms) { m_scrollTimer.setInterval(ms); }

    /// Why the last action could not run (empty when it could, or when nothing has been tried yet).
    QString error() const { return m_error; }

    void releaseAll();

    /// Stops everything that is still going on: releaseAll(), and the text being sent (the clipboard is given back) with those waiting.
    void abandon();

    /// Runs an action once, as a tap, for a long or a double press (see KeyGestures): it is not tied to any key, so nothing can be
    /// held by it. A hold is run as a tap; a scroll does not repeat. An action that is not valid is ignored.
    void trigger(const Action &action);

public Q_SLOTS:
    /// A key of the deck went down or up (0..12, 13 = the large cell).
    void onKey(int index, bool pressed);

Q_SIGNALS:
    void errorChanged();
    /// Something went wrong just now, with the reason. Unlike errorChanged this comes every time, also when the reason is the
    /// same as the last one (a key pressed again that fails again), and never for the error being cleared.
    void errorReported(const QString &message);

private:
    static constexpr int NoKey = -1; // for an action that no key will let go of: it must never be a hold
    void perform(const Action &action, int key);
    void scrollOnce(const Action &action);
    void startText(const Action &action);
    void textStep();
    bool textIs(quint64 id, int stage) const;
    void onTextRead(quint64 id, bool ok, const QString &text);
    void onTextWritten(quint64 id, bool ok);
    void onTextRestoreRead(quint64 id, bool ok, const QString &now);
    void onTextRestored(quint64 id, bool ok);
    void textRestore();
    void textFail(const QString &why);
    void textFinish();
    void tapPaste();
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
    AppLocator m_appLocator;
    Notifier m_notifier;
    ObsRunner m_obsRunner;
    AudioRunner m_audioRunner;
    struct MacroRun {
        Action action;
        int next = 0;
    };
    struct TextRun {
        Action action;
        QString saved;
        enum Stage { Reading, Writing, Settling, Pasted, Entered, Restoring, Restored } stage = Reading;
        quint64 id = 0;
    };
    Clipboard *m_clipboard = nullptr;
    TextTimings m_timings;
    std::optional<TextRun> m_text;
    QList<Action> m_textQueue;
    QTimer m_textTimer;     ///< the waits between the steps
    QTimer m_textCallTimer; ///< gives up on a clipboard call that never answers
    quint64 m_textIds = 0;
    std::optional<MacroRun> m_macro;
    QTimer m_macroTimer;
    QString m_error;
};
