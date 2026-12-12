// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <map>
#include <optional>

/// Keys are stored as physical keys (Linux evdev codes) with short names, not as the characters they produce: what a
/// layout does with them is the compositor's business. The names are the ones in the table, lower case.
namespace KeyNames {
int codeFor(const QString &name);   ///< 0 if unknown; case and surrounding spaces do not matter
QString nameFor(int code);          ///< empty if the code is not in the table
QString displayFor(int code);       ///< "Ctrl", "Z", "Page Up"...
QStringList allNames();
} // namespace KeyNames

/// One step of a macro.
struct MacroStep {
    enum Kind { KeyCombo, ClickStep, ScrollStep, Wait };
    Kind kind = KeyCombo;
    QList<int> keys;           ///< KeyCombo: pressed in order, released in reverse
    int mouseButton = 0;       ///< ClickStep
    int scrollDirection = 0;   ///< ScrollStep (an Action::ScrollDirection)
    int notches = 1;           ///< ScrollStep
    int ms = 0;                ///< Wait
    bool operator==(const MacroStep &o) const
    {
        return kind == o.kind && keys == o.keys && mouseButton == o.mouseButton && scrollDirection == o.scrollDirection && notches == o.notches && ms == o.ms;
    }
};

/// One thing a device button can do on the desktop: press a key combination, click or scroll, run a program, or play a
/// short macro. For keys, clicks and scrolls a "tap" happens when the button goes down, and a "hold" keeps the keys or
/// the mouse button down (or keeps scrolling) until the button comes up.
struct Action {
    enum Type { Keys, Click, Scroll, Run, Macro, Notify, Text, Open, Launch, Obs, Audio };
    /// What an Obs action asks of OBS Studio. Most toggle something OBS knows the state of (recording, a mute, which scene is live), so a key
    /// that does one can show that state (see obsShowsState); the others are momentary (save the replay, trigger the Studio Mode transition,
    /// take a screenshot). Some are named: a scene (which becomes the program scene), an input, a transition, the preview scene, a scene
    /// collection, a profile, or a source (which also needs the scene it is in).
    enum ObsOp {
        ObsRecord,
        ObsStream,
        ObsVirtualCam,
        ObsStudioMode,
        ObsScene,
        ObsMute,
        ObsReplayBuffer,
        ObsSaveReplay,
        ObsTransition,
        ObsSceneTransition,
        ObsPreviewScene,
        ObsScreenshot,
        ObsSceneCollection,
        ObsProfile,
        ObsSource
    };
    /// What an Audio action does to the system's sound (PipeWire, through wpctl): mute or unmute the default microphone or the default speakers. A
    /// toggle that works for every program at once, whichever window has the focus, and whose state can be read back, so a key that does one shows it.
    enum AudioOp { AudioMicMute, AudioSpeakerMute };
    enum ScrollDirection { ScrollUp, ScrollDown, ScrollLeft, ScrollRight };
    static int maxKeys() { return 6; }
    static int maxNotches() { return 20; }
    static int maxSteps() { return 32; }
    static int maxWaitMs() { return 5000; }
    static int maxTotalWaitMs() { return 15000; }
    static int maxTextLength() { return 2000; } ///< Text: characters
    static int maxTargetLength() { return 900; } ///< Open: characters
    static int maxObsNameLength() { return 200; } ///< Obs: the name of a scene, an input, a source ..., characters

    Type type = Keys;
    QList<int> keys;       ///< Keys: evdev key codes, pressed in this order and released in reverse. Text: the paste shortcut
    int mouseButton = 0;   ///< Click: BTN_LEFT / BTN_RIGHT / BTN_MIDDLE
    bool hold = false;
    int scrollDirection = ScrollUp; ///< Scroll
    int notches = 1;                ///< Scroll: wheel notches per step (a hold repeats the step)
    QString program;       ///< Run: never passed through a shell
    QStringList args;
    QString title;         ///< Notify: the notification's title (required)
    QString message;       ///< Notify: its body (optional)
    QList<MacroStep> steps; ///< Macro
    QString typed;         ///< Text: what is put into the focused window (by pasting it, so any character works)
    bool pressEnter = false; ///< Text: press Enter after it, to send a chat message for example
    QString target;        ///< Open: a web address or a file; Launch: the desktop id of an application; Obs: the name (of a scene, an input, a source ...)
    ObsOp obsOp = ObsRecord; ///< Obs
    AudioOp audioOp = AudioMicMute; ///< Audio
    QString obsScene;        ///< Obs source: the scene the source is in

    bool isValid() const;
    QJsonObject toJson() const;
    /// nullopt for anything that is not a valid action.
    static std::optional<Action> fromJson(const QJsonObject &json);
    /// A combination typed as text: "ctrl+shift+z". nullopt for anything that is not valid; keyTextProblem says why.
    static std::optional<Action> fromKeyText(const QString &text, bool hold);
    static QString keyTextProblem(const QString &text); ///< empty when the text is a valid combination
    QString keyText() const;                            ///< "ctrl+shift+z"; empty unless this is a key action
    /// A command typed as text: firefox --new-window "a b". Words are split on spaces, double quotes group, a backslash
    /// escapes the next character. It is run directly, with no shell.
    static std::optional<Action> fromCommandText(const QString &text);
    static QString commandTextProblem(const QString &text);
    QString commandText() const; ///< empty unless this is a Run action
    /// A macro typed as steps separated by ";": ctrl+a; wait 100; click left; scroll down 2.
    static std::optional<Action> fromMacroText(const QString &text);
    static QString macroTextProblem(const QString &text);
    QString macroText() const; ///< empty unless this is a Macro
    /// A notification typed as "Title | body" (only the first | splits; the body is optional).
    static std::optional<Action> fromNotifyText(const QString &text);
    static QString notifyTextProblem(const QString &text); ///< empty when the text is a valid notification
    QString notifyText() const;                            ///< empty unless this is a Notify action
    /// Typed text: pasted through the clipboard, so emoji and every layout work. Line breaks and tabs are allowed; other control
    /// characters, broken surrogate pairs and the invisible bidirectional overrides (which can make text look like something
    /// else) are not. \a pasteKeyText is the shortcut that pastes in the target program (default ctrl+v; terminals use
    /// ctrl+shift+v). nullopt for anything invalid; typedTextProblem says why.
    static std::optional<Action> fromTypedText(const QString &text, bool pressEnter, const QString &pasteKeyText = QString());
    static QString typedTextProblem(const QString &text); ///< empty when the text can be typed
    static QList<int> defaultPasteKeys();                 ///< ctrl+v
    QString pasteKeyText() const;                         ///< "ctrl+v"; empty unless this is a Text action
    /// Open: a web address (http, https or mailto: no spaces, quotes, backslashes or control characters) or a file or folder (an
    /// absolute path, or one starting with ~/), opened with the desktop's own handler (xdg-open, no shell). A bare word is neither,
    /// so a target can never be taken for an option. nullopt for anything else; openTargetProblem says why.
    static std::optional<Action> fromOpenTarget(const QString &target);
    static QString openTargetProblem(const QString &target);
    static bool isWebAddress(const QString &text); ///< the web address rule on its own
    /// Launch: an installed application by its desktop id ("firefox", "org.kde.kcalc"; a trailing ".desktop" is accepted and
    /// dropped). Letters, digits, dot, dash and underscore only, and not starting with a dash.
    static std::optional<Action> fromLaunchId(const QString &id);
    static QString launchIdProblem(const QString &id);
    /// Obs: control OBS Studio through its own WebSocket server. Everything is matched by NAME (renaming a scene or an input in OBS breaks
    /// the key). Typed names are trimmed; a name has 1 to maxObsNameLength() characters and no control characters. An op that takes no
    /// name takes none (one handed over is dropped, so the editor can switch kinds), and only a source takes a scene. nullopt for anything
    /// invalid; obsProblem says why.
    static std::optional<Action> fromObs(ObsOp op, const QString &name, const QString &scene = QString());
    static QString obsProblem(ObsOp op, const QString &name, const QString &scene = QString()); ///< empty when the op and its names are fine
    static QString obsOpName(ObsOp op);                       ///< "record", "stream", ..., "source": the name in the file
    static std::optional<ObsOp> obsOpFromName(const QString &name);
    static bool obsNeedsName(ObsOp op);   ///< a scene, an input, a transition, a collection, a profile, a source
    static bool obsNeedsScene(ObsOp op);  ///< a source: the scene it is in
    /// Does a key that does this show OBS's state (look 2 while it is on)? False for the momentary ones: they have no state, so such a key
    /// is left alone by the OBS feedback and may cycle through its looks like any other key.
    static bool obsShowsState(ObsOp op);
    /// Audio: mute or unmute the default microphone or speakers. Takes no name and is never held; nullopt never happens for a valid op.
    static std::optional<Action> fromAudio(AudioOp op);
    static QString audioOpName(AudioOp op); ///< "micmute", "speakermute": the name in the file
    static std::optional<AudioOp> audioOpFromName(const QString &name);
    /// Does a key that does this show the state of what it controls (look 2 while it is on)? Obs ops that toggle something, and both Audio ops.
    /// Such a key cannot also cycle through its looks when pressed.
    bool showsState() const;
    /// "Ctrl+Shift+Z", "Hold Space", "Middle click", "Scroll down x3", "Run firefox", "Macro: ctrl+a; wait 100"
    QString summary() const;
    bool operator==(const Action &o) const;
};

/// The action of each device button (a global default; profiles may override later).
class ActionBindings
{
public:
    static int maxButtons() { return 14; } ///< the D200: keys 0..12 and the large cell (13)

    bool set(int button, const Action &action); ///< false if invalid or unchanged
    bool clear(int button);
    std::optional<Action> get(int button) const;
    bool isEmpty() const { return m_map.empty(); }
    bool operator==(const ActionBindings &o) const { return m_map == o.m_map; }
    QJsonObject toJson() const;
    static ActionBindings fromJson(const QJsonObject &json); ///< keeps what is valid

private:
    std::map<int, Action> m_map;
};
