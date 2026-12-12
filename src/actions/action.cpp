// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "action.h"

#include <KLocalizedString>
#include <QJsonArray>
#include <QObject>
#include <QRegularExpression>
#include <QUrl>
#include <QSet>
#include <algorithm>
#include <linux/input-event-codes.h>

namespace {
struct Key {
    const char *name;
    const char *display;
    int code;
};

const Key kKeys[] = {
    {"ctrl", "Ctrl", KEY_LEFTCTRL}, {"shift", "Shift", KEY_LEFTSHIFT}, {"alt", "Alt", KEY_LEFTALT}, {"meta", "Meta", KEY_LEFTMETA},
    {"a", "A", KEY_A}, {"b", "B", KEY_B}, {"c", "C", KEY_C}, {"d", "D", KEY_D}, {"e", "E", KEY_E}, {"f", "F", KEY_F}, {"g", "G", KEY_G},
    {"h", "H", KEY_H}, {"i", "I", KEY_I}, {"j", "J", KEY_J}, {"k", "K", KEY_K}, {"l", "L", KEY_L}, {"m", "M", KEY_M}, {"n", "N", KEY_N},
    {"o", "O", KEY_O}, {"p", "P", KEY_P}, {"q", "Q", KEY_Q}, {"r", "R", KEY_R}, {"s", "S", KEY_S}, {"t", "T", KEY_T}, {"u", "U", KEY_U},
    {"v", "V", KEY_V}, {"w", "W", KEY_W}, {"x", "X", KEY_X}, {"y", "Y", KEY_Y}, {"z", "Z", KEY_Z},
    {"1", "1", KEY_1}, {"2", "2", KEY_2}, {"3", "3", KEY_3}, {"4", "4", KEY_4}, {"5", "5", KEY_5},
    {"6", "6", KEY_6}, {"7", "7", KEY_7}, {"8", "8", KEY_8}, {"9", "9", KEY_9}, {"0", "0", KEY_0},
    {"f1", "F1", KEY_F1}, {"f2", "F2", KEY_F2}, {"f3", "F3", KEY_F3}, {"f4", "F4", KEY_F4}, {"f5", "F5", KEY_F5}, {"f6", "F6", KEY_F6},
    {"f7", "F7", KEY_F7}, {"f8", "F8", KEY_F8}, {"f9", "F9", KEY_F9}, {"f10", "F10", KEY_F10}, {"f11", "F11", KEY_F11}, {"f12", "F12", KEY_F12},
    {"f13", "F13", KEY_F13}, {"f14", "F14", KEY_F14}, {"f15", "F15", KEY_F15}, {"f16", "F16", KEY_F16}, {"f17", "F17", KEY_F17},
    {"f18", "F18", KEY_F18}, {"f19", "F19", KEY_F19}, {"f20", "F20", KEY_F20}, {"f21", "F21", KEY_F21}, {"f22", "F22", KEY_F22},
    {"f23", "F23", KEY_F23}, {"f24", "F24", KEY_F24},
    {"enter", "Enter", KEY_ENTER}, {"esc", "Esc", KEY_ESC}, {"tab", "Tab", KEY_TAB}, {"space", "Space", KEY_SPACE},
    {"backspace", "Backspace", KEY_BACKSPACE}, {"delete", "Delete", KEY_DELETE}, {"insert", "Insert", KEY_INSERT},
    {"home", "Home", KEY_HOME}, {"end", "End", KEY_END}, {"pageup", "Page Up", KEY_PAGEUP}, {"pagedown", "Page Down", KEY_PAGEDOWN},
    {"up", "Up", KEY_UP}, {"down", "Down", KEY_DOWN}, {"left", "Left", KEY_LEFT}, {"right", "Right", KEY_RIGHT},
    {"minus", "-", KEY_MINUS}, {"equal", "=", KEY_EQUAL}, {"comma", ",", KEY_COMMA}, {"dot", ".", KEY_DOT}, {"slash", "/", KEY_SLASH},
    {"semicolon", ";", KEY_SEMICOLON}, {"apostrophe", "'", KEY_APOSTROPHE}, {"grave", "`", KEY_GRAVE},
    {"leftbrace", "[", KEY_LEFTBRACE}, {"rightbrace", "]", KEY_RIGHTBRACE}, {"backslash", "\\", KEY_BACKSLASH},
    {"print", "Print Screen", KEY_SYSRQ},
    {"playpause", "Play/Pause", KEY_PLAYPAUSE}, {"nextsong", "Next Track", KEY_NEXTSONG}, {"previoussong", "Previous Track", KEY_PREVIOUSSONG},
    {"stopcd", "Stop", KEY_STOPCD}, {"volumeup", "Volume Up", KEY_VOLUMEUP}, {"volumedown", "Volume Down", KEY_VOLUMEDOWN},
    {"mute", "Mute", KEY_MUTE}, {"micmute", "Mic Mute", KEY_MICMUTE},
    {"brightnessup", "Brightness Up", KEY_BRIGHTNESSUP}, {"brightnessdown", "Brightness Down", KEY_BRIGHTNESSDOWN},
};

struct Mouse {
    const char *name;
    const char *display;
    int code;
};
const Mouse kMouse[] = {{"left", "Left", BTN_LEFT}, {"right", "Right", BTN_RIGHT}, {"middle", "Middle", BTN_MIDDLE}};

const Key *findKey(const QString &name)
{
    const QString n = name.trimmed().toLower();
    if (n.isEmpty()) return nullptr;
    for (const Key &k : kKeys)
        if (n == QLatin1String(k.name)) return &k;
    return nullptr;
}
const Key *findKey(int code)
{
    for (const Key &k : kKeys)
        if (k.code == code) return &k;
    return nullptr;
}
const Mouse *findMouse(const QString &name)
{
    const QString n = name.trimmed().toLower();
    for (const Mouse &m : kMouse)
        if (n == QLatin1String(m.name)) return &m;
    return nullptr;
}
const Mouse *findMouse(int code)
{
    for (const Mouse &m : kMouse)
        if (m.code == code) return &m;
    return nullptr;
}
} // namespace

int KeyNames::codeFor(const QString &name)
{
    const Key *k = findKey(name);
    return k ? k->code : 0;
}
QString KeyNames::nameFor(int code)
{
    const Key *k = findKey(code);
    return k ? QString::fromLatin1(k->name) : QString();
}
QString KeyNames::displayFor(int code)
{
    const Key *k = findKey(code);
    return k ? QString::fromLatin1(k->display) : QString();
}
QStringList KeyNames::allNames()
{
    QStringList out;
    for (const Key &k : kKeys) out << QString::fromLatin1(k.name);
    return out;
}

namespace {
const char *const kScrollNames[] = {"up", "down", "left", "right"};

int scrollDirectionFor(const QString &name)
{
    const QString n = name.trimmed().toLower();
    for (int i = 0; i < 4; ++i)
        if (n == QLatin1String(kScrollNames[i])) return i;
    return -1;
}

bool validKeyList(const QList<int> &keys)
{
    if (keys.isEmpty() || keys.size() > Action::maxKeys()) return false;
    QSet<int> seen;
    for (int k : keys) {
        if (!findKey(k) || seen.contains(k)) return false;
        seen.insert(k);
    }
    return true;
}

bool validStep(const MacroStep &s)
{
    switch (s.kind) {
    case MacroStep::KeyCombo: return validKeyList(s.keys);
    case MacroStep::ClickStep: return findMouse(s.mouseButton) != nullptr;
    case MacroStep::ScrollStep: return s.scrollDirection >= 0 && s.scrollDirection < 4 && s.notches >= 1 && s.notches <= Action::maxNotches();
    case MacroStep::Wait: return s.ms >= 1 && s.ms <= Action::maxWaitMs();
    }
    return false;
}

QJsonArray keyNames(const QList<int> &keys)
{
    QJsonArray names;
    for (int k : keys) names.append(KeyNames::nameFor(k));
    return names;
}

/// Splits a command line: spaces separate words, double quotes group, a backslash escapes the next character.
/// Returns false for an unclosed quote.
bool tokenize(const QString &text, QStringList *words)
{
    QString cur;
    bool inWord = false, quoted = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\\') && i + 1 < text.size()) {
            cur.append(text.at(++i));
            inWord = true;
        } else if (ch == QLatin1Char('"')) {
            quoted = !quoted;
            inWord = true;
        } else if (ch.isSpace() && !quoted) {
            if (inWord) { words->append(cur); cur.clear(); inWord = false; }
        } else {
            cur.append(ch);
            inWord = true;
        }
    }
    if (quoted) return false;
    if (inWord) words->append(cur);
    return true;
}

QString quoteWord(const QString &w)
{
    if (!w.isEmpty() && !w.contains(QRegularExpression(QStringLiteral("[\\s\"\\\\]")))) return w;
    QString out = w;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + out + QLatin1Char('"');
}
} // namespace

bool Action::operator==(const Action &o) const
{
    return type == o.type && keys == o.keys && mouseButton == o.mouseButton && hold == o.hold && scrollDirection == o.scrollDirection
        && notches == o.notches && program == o.program && args == o.args && steps == o.steps && title == o.title && message == o.message
        && typed == o.typed && pressEnter == o.pressEnter && target == o.target && obsOp == o.obsOp && obsScene == o.obsScene && audioOp == o.audioOp;
}

bool Action::isValid() const
{
    switch (type) {
    case Click: return findMouse(mouseButton) != nullptr;
    case Scroll: return scrollDirection >= 0 && scrollDirection < 4 && notches >= 1 && notches <= maxNotches();
    case Run: {
        if (program.isEmpty() || program.size() > 500 || program.contains(QChar(0)) || args.size() > 32) return false;
        for (const QString &a : args)
            if (a.size() > 1000 || a.contains(QChar(0))) return false;
        return true;
    }
    case Macro: {
        if (hold || steps.isEmpty() || steps.size() > maxSteps()) return false;
        int waited = 0;
        for (const MacroStep &s : steps) {
            if (!validStep(s)) return false;
            if (s.kind == MacroStep::Wait) waited += s.ms;
        }
        return waited <= maxTotalWaitMs();
    }
    case Notify: return !hold && !title.isEmpty() && title.size() <= 100 && message.size() <= 500 && !title.contains(QChar(0)) && !message.contains(QChar(0));
    case Keys: return validKeyList(keys);
    case Text: return !hold && typedTextProblem(typed).isEmpty() && validKeyList(keys);
    case Open: return !hold && openTargetProblem(target).isEmpty();
    case Launch: return !hold && launchIdProblem(target).isEmpty();
    case Audio: return !hold && audioOp >= AudioMicMute && audioOp <= AudioSpeakerMute;
    case Obs:
        return !hold && obsProblem(obsOp, target, obsScene).isEmpty() && (obsNeedsName(obsOp) || target.isEmpty()) && (obsNeedsScene(obsOp) || obsScene.isEmpty());
    }
    return false;
}

QJsonObject Action::toJson() const
{
    QJsonObject o;
    switch (type) {
    case Click: {
        o.insert(QStringLiteral("type"), QStringLiteral("click"));
        const Mouse *m = findMouse(mouseButton);
        o.insert(QStringLiteral("button"), m ? QString::fromLatin1(m->name) : QString());
        break;
    }
    case Scroll:
        o.insert(QStringLiteral("type"), QStringLiteral("scroll"));
        o.insert(QStringLiteral("direction"), QString::fromLatin1(kScrollNames[std::clamp(scrollDirection, 0, 3)]));
        if (notches != 1) o.insert(QStringLiteral("notches"), notches);
        break;
    case Run: {
        o.insert(QStringLiteral("type"), QStringLiteral("run"));
        o.insert(QStringLiteral("program"), program);
        if (!args.isEmpty()) o.insert(QStringLiteral("args"), QJsonArray::fromStringList(args));
        break;
    }
    case Macro: {
        o.insert(QStringLiteral("type"), QStringLiteral("macro"));
        QJsonArray list;
        for (const MacroStep &s : steps) {
            switch (s.kind) {
            case MacroStep::KeyCombo: list.append(QJsonObject{{QStringLiteral("keys"), keyNames(s.keys)}}); break;
            case MacroStep::ClickStep: list.append(QJsonObject{{QStringLiteral("click"), QString::fromLatin1(findMouse(s.mouseButton) ? findMouse(s.mouseButton)->name : "")}}); break;
            case MacroStep::ScrollStep: {
                QJsonObject st{{QStringLiteral("scroll"), QString::fromLatin1(kScrollNames[std::clamp(s.scrollDirection, 0, 3)])}};
                if (s.notches != 1) st.insert(QStringLiteral("notches"), s.notches);
                list.append(st);
                break;
            }
            case MacroStep::Wait: list.append(QJsonObject{{QStringLiteral("wait"), s.ms}}); break;
            }
        }
        o.insert(QStringLiteral("steps"), list);
        break;
    }
    case Notify:
        o.insert(QStringLiteral("type"), QStringLiteral("notify"));
        o.insert(QStringLiteral("title"), title);
        if (!message.isEmpty()) o.insert(QStringLiteral("text"), message);
        break;
    case Keys:
        o.insert(QStringLiteral("type"), QStringLiteral("keys"));
        o.insert(QStringLiteral("keys"), keyNames(keys));
        break;
    case Open:
        o.insert(QStringLiteral("type"), QStringLiteral("open"));
        o.insert(QStringLiteral("target"), target);
        break;
    case Launch:
        o.insert(QStringLiteral("type"), QStringLiteral("launch"));
        o.insert(QStringLiteral("app"), target);
        break;
    case Audio:
        o.insert(QStringLiteral("type"), QStringLiteral("audio"));
        o.insert(QStringLiteral("op"), audioOpName(audioOp));
        break;
    case Obs:
        o.insert(QStringLiteral("type"), QStringLiteral("obs"));
        o.insert(QStringLiteral("op"), obsOpName(obsOp));
        if (obsNeedsName(obsOp)) o.insert(QStringLiteral("name"), target);
        if (obsNeedsScene(obsOp)) o.insert(QStringLiteral("scene"), obsScene);
        break;
    case Text:
        o.insert(QStringLiteral("type"), QStringLiteral("text"));
        o.insert(QStringLiteral("text"), typed);
        if (pressEnter) o.insert(QStringLiteral("enter"), true);
        if (keys != defaultPasteKeys()) o.insert(QStringLiteral("paste"), keyNames(keys));
        break;
    }
    if (hold) o.insert(QStringLiteral("hold"), true);
    return o;
}

std::optional<Action> Action::fromJson(const QJsonObject &json)
{
    if (!json.value(QStringLiteral("type")).isString()) return std::nullopt;
    Action a;
    if (json.contains(QStringLiteral("hold"))) {
        if (!json.value(QStringLiteral("hold")).isBool()) return std::nullopt;
        a.hold = json.value(QStringLiteral("hold")).toBool();
    }
    const QString type = json.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("keys")) {
        a.type = Keys;
        if (!json.value(QStringLiteral("keys")).isArray()) return std::nullopt;
        for (const QJsonValue &v : json.value(QStringLiteral("keys")).toArray()) {
            if (!v.isString()) return std::nullopt;
            const int code = KeyNames::codeFor(v.toString());
            if (code == 0) return std::nullopt;
            a.keys.append(code);
        }
    } else if (type == QLatin1String("click")) {
        a.type = Click;
        if (!json.value(QStringLiteral("button")).isString()) return std::nullopt;
        const Mouse *m = findMouse(json.value(QStringLiteral("button")).toString());
        if (!m) return std::nullopt;
        a.mouseButton = m->code;
    } else if (type == QLatin1String("scroll")) {
        a.type = Scroll;
        if (!json.value(QStringLiteral("direction")).isString()) return std::nullopt;
        a.scrollDirection = scrollDirectionFor(json.value(QStringLiteral("direction")).toString());
        if (a.scrollDirection < 0) return std::nullopt;
        if (json.contains(QStringLiteral("notches"))) {
            if (!json.value(QStringLiteral("notches")).isDouble()) return std::nullopt;
            a.notches = json.value(QStringLiteral("notches")).toInt(0);
        }
    } else if (type == QLatin1String("run")) {
        a.type = Run;
        if (!json.value(QStringLiteral("program")).isString()) return std::nullopt;
        a.program = json.value(QStringLiteral("program")).toString();
        if (json.contains(QStringLiteral("args"))) {
            if (!json.value(QStringLiteral("args")).isArray()) return std::nullopt;
            for (const QJsonValue &v : json.value(QStringLiteral("args")).toArray()) {
                if (!v.isString()) return std::nullopt;
                a.args.append(v.toString());
            }
        }
    } else if (type == QLatin1String("notify")) {
        a.type = Notify;
        if (!json.value(QStringLiteral("title")).isString()) return std::nullopt;
        a.title = json.value(QStringLiteral("title")).toString();
        if (json.contains(QStringLiteral("text"))) {
            if (!json.value(QStringLiteral("text")).isString()) return std::nullopt;
            a.message = json.value(QStringLiteral("text")).toString();
        }
    } else if (type == QLatin1String("open")) {
        a.type = Open;
        if (!json.value(QStringLiteral("target")).isString()) return std::nullopt;
        a.target = json.value(QStringLiteral("target")).toString();
    } else if (type == QLatin1String("obs")) {
        a.type = Obs;
        if (!json.value(QStringLiteral("op")).isString()) return std::nullopt;
        const auto op = obsOpFromName(json.value(QStringLiteral("op")).toString());
        if (!op) return std::nullopt;
        a.obsOp = *op;
        if (obsNeedsName(*op)) {
            if (!json.value(QStringLiteral("name")).isString()) return std::nullopt;
            a.target = json.value(QStringLiteral("name")).toString();
        } // a name an op does not take, in a hand-edited file, is dropped
        if (obsNeedsScene(*op)) {
            if (!json.value(QStringLiteral("scene")).isString()) return std::nullopt;
            a.obsScene = json.value(QStringLiteral("scene")).toString();
        }
    } else if (type == QLatin1String("audio")) {
        a.type = Audio;
        if (!json.value(QStringLiteral("op")).isString()) return std::nullopt;
        const auto op = audioOpFromName(json.value(QStringLiteral("op")).toString());
        if (!op) return std::nullopt;
        a.audioOp = *op;
    } else if (type == QLatin1String("launch")) {
        a.type = Launch;
        if (!json.value(QStringLiteral("app")).isString()) return std::nullopt;
        a.target = json.value(QStringLiteral("app")).toString();
    } else if (type == QLatin1String("text")) {
        a.type = Text;
        if (!json.value(QStringLiteral("text")).isString()) return std::nullopt;
        a.typed = json.value(QStringLiteral("text")).toString();
        if (json.contains(QStringLiteral("enter"))) {
            if (!json.value(QStringLiteral("enter")).isBool()) return std::nullopt;
            a.pressEnter = json.value(QStringLiteral("enter")).toBool();
        }
        a.keys = defaultPasteKeys();
        if (json.contains(QStringLiteral("paste"))) {
            if (!json.value(QStringLiteral("paste")).isArray()) return std::nullopt;
            a.keys.clear();
            for (const QJsonValue &v : json.value(QStringLiteral("paste")).toArray()) {
                if (!v.isString()) return std::nullopt;
                const int code = KeyNames::codeFor(v.toString());
                if (code == 0) return std::nullopt;
                a.keys.append(code);
            }
        }
    } else if (type == QLatin1String("macro")) {
        a.type = Macro;
        if (!json.value(QStringLiteral("steps")).isArray()) return std::nullopt;
        for (const QJsonValue &v : json.value(QStringLiteral("steps")).toArray()) {
            if (!v.isObject()) return std::nullopt;
            const QJsonObject st = v.toObject();
            MacroStep step;
            if (st.contains(QStringLiteral("keys"))) {
                step.kind = MacroStep::KeyCombo;
                if (!st.value(QStringLiteral("keys")).isArray()) return std::nullopt;
                for (const QJsonValue &k : st.value(QStringLiteral("keys")).toArray()) {
                    if (!k.isString()) return std::nullopt;
                    const int code = KeyNames::codeFor(k.toString());
                    if (code == 0) return std::nullopt;
                    step.keys.append(code);
                }
            } else if (st.contains(QStringLiteral("click"))) {
                step.kind = MacroStep::ClickStep;
                const Mouse *m = st.value(QStringLiteral("click")).isString() ? findMouse(st.value(QStringLiteral("click")).toString()) : nullptr;
                if (!m) return std::nullopt;
                step.mouseButton = m->code;
            } else if (st.contains(QStringLiteral("scroll"))) {
                step.kind = MacroStep::ScrollStep;
                if (!st.value(QStringLiteral("scroll")).isString()) return std::nullopt;
                step.scrollDirection = scrollDirectionFor(st.value(QStringLiteral("scroll")).toString());
                if (step.scrollDirection < 0) return std::nullopt;
                if (st.contains(QStringLiteral("notches"))) {
                    if (!st.value(QStringLiteral("notches")).isDouble()) return std::nullopt;
                    step.notches = st.value(QStringLiteral("notches")).toInt(0);
                }
            } else if (st.contains(QStringLiteral("wait"))) {
                step.kind = MacroStep::Wait;
                if (!st.value(QStringLiteral("wait")).isDouble()) return std::nullopt;
                step.ms = st.value(QStringLiteral("wait")).toInt(0);
            } else {
                return std::nullopt;
            }
            a.steps.append(step);
            if (a.steps.size() > maxSteps() + 1) return std::nullopt;
        }
    } else {
        return std::nullopt;
    }
    if (!a.isValid()) return std::nullopt;
    return a;
}

QString Action::commandTextProblem(const QString &text)
{
    if (text.trimmed().isEmpty()) return i18n("Type a command, for example firefox --new-window");
    if (text.size() > 1000) return i18n("That command is too long");
    QStringList words;
    if (!tokenize(text, &words)) return i18n("A quote is not closed");
    if (words.isEmpty()) return i18n("Type a command, for example firefox --new-window");
    if (words.size() > 33) return i18n("At most 32 arguments");
    return QString();
}

std::optional<Action> Action::fromCommandText(const QString &text)
{
    if (!commandTextProblem(text).isEmpty()) return std::nullopt;
    QStringList words;
    tokenize(text, &words);
    Action a;
    a.type = Run;
    a.program = words.takeFirst();
    a.args = words;
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::commandText() const
{
    if (type != Run) return QString();
    QStringList parts{quoteWord(program)};
    for (const QString &a : args) parts << quoteWord(a);
    return parts.join(QLatin1Char(' '));
}

QString Action::notifyTextProblem(const QString &text)
{
    if (text.trimmed().isEmpty()) return i18n("Type a title, for example Build done | All tests passed");
    if (text.contains(QChar(0))) return i18n("The text contains an invalid character");
    const int bar = text.indexOf(QLatin1Char('|'));
    const QString title = (bar < 0 ? text : text.left(bar)).trimmed();
    const QString body = bar < 0 ? QString() : text.mid(bar + 1).trimmed();
    if (title.isEmpty()) return i18n("A notification needs a title before the |");
    if (title.size() > 100) return i18n("The title is too long (at most 100 characters)");
    if (body.size() > 500) return i18n("The text is too long (at most 500 characters)");
    return QString();
}

std::optional<Action> Action::fromNotifyText(const QString &text)
{
    if (!notifyTextProblem(text).isEmpty()) return std::nullopt;
    const int bar = text.indexOf(QLatin1Char('|'));
    Action a;
    a.type = Notify;
    a.title = (bar < 0 ? text : text.left(bar)).trimmed();
    if (bar >= 0) a.message = text.mid(bar + 1).trimmed();
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::notifyText() const
{
    if (type != Notify) return QString();
    return message.isEmpty() ? title : title + QStringLiteral(" | ") + message;
}

bool Action::isWebAddress(const QString &text)
{
    const QString a = text.trimmed();
    static const QRegularExpression re(QStringLiteral("^(?:https?://|mailto:)[^\\s\"\\\\\\x{0}-\\x{1f}\\x{7f}\\x{2028}\\x{2029}]+$"), QRegularExpression::CaseInsensitiveOption);
    if (a.isEmpty() || a.size() > maxTargetLength() || !re.match(a).hasMatch()) return false;
    // The address is one argument to a fixed program, so only its shape is checked: a web link needs a host.
    const QUrl url(a, QUrl::TolerantMode);
    return url.isValid() && (url.scheme() == QLatin1String("mailto") || !url.host().isEmpty());
}

QString Action::openTargetProblem(const QString &target)
{
    const QString t = target.trimmed();
    if (t.isEmpty()) return i18n("Type a web address or the path of a file");
    if (t.size() > maxTargetLength()) return i18n("That is too long (at most %1 characters)", maxTargetLength());
    if (isWebAddress(t)) return QString();
    if (t.contains(QRegularExpression(QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:")))) // looks like some other kind of link
        return i18n("Only http, https and mailto addresses can be opened");
    if (!(t.startsWith(QLatin1Char('/')) || t == QLatin1String("~") || t.startsWith(QLatin1String("~/"))))
        return i18n("Type a web address (%1) or a full path that starts with / or ~/", QStringLiteral("https://..."));
    for (QChar c : t)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) return i18n("The path contains an invalid character");
    return QString();
}

std::optional<Action> Action::fromOpenTarget(const QString &target)
{
    if (!openTargetProblem(target).isEmpty()) return std::nullopt;
    Action a;
    a.type = Open;
    a.target = target.trimmed();
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

namespace {
struct ObsOpInfo {
    Action::ObsOp op;
    const char *name; // in the file
    bool needsName, needsScene, showsState;
};
// One row per op: the file's name, whether it takes a name, whether it also takes a scene, and whether a key that does it can show OBS's state.
constexpr ObsOpInfo kObsOps[] = {
    {Action::ObsRecord, "record", false, false, true},
    {Action::ObsStream, "stream", false, false, true},
    {Action::ObsVirtualCam, "virtualcam", false, false, true},
    {Action::ObsStudioMode, "studiomode", false, false, true},
    {Action::ObsScene, "scene", true, false, true},
    {Action::ObsMute, "mute", true, false, true},
    {Action::ObsReplayBuffer, "replaybuffer", false, false, true},
    {Action::ObsSaveReplay, "savereplay", false, false, false},
    {Action::ObsTransition, "transition", false, false, false},
    {Action::ObsSceneTransition, "scenetransition", true, false, true},
    {Action::ObsPreviewScene, "previewscene", true, false, true},
    {Action::ObsScreenshot, "screenshot", false, false, false},
    {Action::ObsSceneCollection, "scenecollection", true, false, true},
    {Action::ObsProfile, "profile", true, false, true},
    {Action::ObsSource, "source", true, true, true},
};
const ObsOpInfo &obsInfo(Action::ObsOp op)
{
    for (const ObsOpInfo &i : kObsOps)
        if (i.op == op) return i;
    return kObsOps[0];
}
QString obsNameProblem(const QString &name, const QString &whatIsMissing)
{
    if (name.trimmed().isEmpty()) return whatIsMissing;
    if (name.size() > Action::maxObsNameLength()) return i18n("That name is too long (at most %1 characters)", Action::maxObsNameLength());
    for (QChar c : name)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) return i18n("The name contains an invalid character");
    return QString();
}
} // namespace

QString Action::obsOpName(ObsOp op) { return QString::fromLatin1(obsInfo(op).name); }

std::optional<Action::ObsOp> Action::obsOpFromName(const QString &name)
{
    for (const ObsOpInfo &i : kObsOps)
        if (name == QLatin1String(i.name)) return i.op;
    return std::nullopt;
}

bool Action::obsNeedsName(ObsOp op) { return obsInfo(op).needsName; }
bool Action::obsNeedsScene(ObsOp op) { return obsInfo(op).needsScene; }
bool Action::obsShowsState(ObsOp op) { return obsInfo(op).showsState; }

QString Action::obsProblem(ObsOp op, const QString &name, const QString &scene)
{
    if (obsNeedsName(op)) {
        QString missing;
        switch (op) {
        case ObsScene:
        case ObsPreviewScene: missing = i18n("Type the name of the scene"); break;
        case ObsMute: missing = i18n("Type the name of the audio input"); break;
        case ObsSceneTransition: missing = i18n("Type the name of the transition"); break;
        case ObsSceneCollection: missing = i18n("Type the name of the scene collection"); break;
        case ObsProfile: missing = i18n("Type the name of the profile"); break;
        default: missing = i18n("Type the name of the source"); break;
        }
        if (const QString why = obsNameProblem(name, missing); !why.isEmpty()) return why;
    }
    if (obsNeedsScene(op))
        return obsNameProblem(scene, i18n("Type the name of the scene the source is in"));
    return QString();
}

std::optional<Action> Action::fromObs(ObsOp op, const QString &name, const QString &scene)
{
    Action a;
    a.type = Obs;
    a.obsOp = op;
    if (obsNeedsName(op)) a.target = name.trimmed();
    if (obsNeedsScene(op)) a.obsScene = scene.trimmed();
    if (!obsProblem(op, a.target, a.obsScene).isEmpty()) return std::nullopt;
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::audioOpName(AudioOp op) { return QLatin1String(op == AudioSpeakerMute ? "speakermute" : "micmute"); }

std::optional<Action::AudioOp> Action::audioOpFromName(const QString &name)
{
    if (name == QLatin1String("micmute")) return AudioMicMute;
    if (name == QLatin1String("speakermute")) return AudioSpeakerMute;
    return std::nullopt;
}

std::optional<Action> Action::fromAudio(AudioOp op)
{
    Action a;
    a.type = Audio;
    a.audioOp = op;
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

bool Action::showsState() const
{
    return type == Audio || (type == Obs && obsShowsState(obsOp));
}

QString Action::launchIdProblem(const QString &id)
{
    QString s = id.trimmed();
    if (s.endsWith(QLatin1String(".desktop"))) s.chop(8);
    if (s.isEmpty()) return i18n("Choose an application");
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,199}$"));
    return re.match(s).hasMatch() ? QString() : i18n("That is not an application id");
}

std::optional<Action> Action::fromLaunchId(const QString &id)
{
    if (!launchIdProblem(id).isEmpty()) return std::nullopt;
    QString s = id.trimmed();
    if (s.endsWith(QLatin1String(".desktop"))) s.chop(8);
    Action a;
    a.type = Launch;
    a.target = s;
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QList<int> Action::defaultPasteKeys()
{
    return {KeyNames::codeFor(QStringLiteral("ctrl")), KeyNames::codeFor(QStringLiteral("v"))};
}

QString Action::typedTextProblem(const QString &text)
{
    if (text.isEmpty()) return i18n("Type the text to send");
    if (text.size() > maxTextLength()) return i18n("The text is too long (at most %1 characters)", maxTextLength());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        const ushort u = ch.unicode();
        if (u == 0 || (u < 0x20 && u != '\n' && u != '\t') || u == 0x7f || (u >= 0x80 && u < 0xa0))
            return i18n("The text contains a control character that cannot be typed");
        if (u >= 0x202a && u <= 0x202e) return i18n("The text contains an invisible direction override");
        if (u >= 0x2066 && u <= 0x2069) return i18n("The text contains an invisible direction override");
        if (ch.isHighSurrogate()) {
            if (i + 1 >= text.size() || !text.at(i + 1).isLowSurrogate()) return i18n("The text contains a broken character");
            ++i;
        } else if (ch.isLowSurrogate()) {
            return i18n("The text contains a broken character");
        }
    }
    return QString();
}

std::optional<Action> Action::fromTypedText(const QString &text, bool pressEnter, const QString &pasteKeyText)
{
    QString t = text;
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n')); // one kind of line break
    if (!typedTextProblem(t).isEmpty()) return std::nullopt;
    Action a;
    a.type = Text;
    a.typed = t;
    a.pressEnter = pressEnter;
    if (pasteKeyText.trimmed().isEmpty()) {
        a.keys = defaultPasteKeys();
    } else {
        if (!keyTextProblem(pasteKeyText).isEmpty()) return std::nullopt;
        for (const QString &name : pasteKeyText.split(QLatin1Char('+'))) a.keys.append(KeyNames::codeFor(name));
    }
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::pasteKeyText() const
{
    if (type != Text) return QString();
    QStringList names;
    for (int k : keys) names << KeyNames::nameFor(k);
    return names.join(QLatin1Char('+'));
}

namespace {
/// Parses one macro step typed as text; returns a problem text, or an empty string and fills \a out.
QString parseMacroStep(const QString &raw, MacroStep *out)
{
    const QStringList words = raw.trimmed().toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (words.isEmpty()) return i18n("A step is empty");
    const QString head = words.first();
    if (head == QLatin1String("wait")) {
        bool ok = false;
        const int ms = words.size() == 2 ? words.at(1).toInt(&ok) : 0;
        if (!ok) return i18n("wait needs a number of milliseconds, for example wait 200");
        if (ms < 1 || ms > Action::maxWaitMs()) return i18n("A wait is between 1 and %1 ms", Action::maxWaitMs());
        out->kind = MacroStep::Wait;
        out->ms = ms;
        return QString();
    }
    if (head == QLatin1String("click")) {
        const Mouse *m = words.size() == 2 ? findMouse(words.at(1)) : nullptr;
        if (!m) return i18n("Unknown mouse button: %1 (use left, middle or right)", words.size() > 1 ? words.at(1) : QString());
        out->kind = MacroStep::ClickStep;
        out->mouseButton = m->code;
        return QString();
    }
    if (head == QLatin1String("scroll")) {
        if (words.size() < 2 || words.size() > 3) return i18n("scroll needs a direction, for example scroll down 2");
        const int dir = scrollDirectionFor(words.at(1));
        if (dir < 0) return i18n("Unknown scroll direction: %1 (use up, down, left or right)", words.at(1));
        int notches = 1;
        if (words.size() == 3) {
            bool ok = false;
            notches = words.at(2).toInt(&ok);
            if (!ok || notches < 1 || notches > Action::maxNotches()) return i18n("Scroll by 1 to %1 notches, not %2", Action::maxNotches(), words.at(2));
        }
        out->kind = MacroStep::ScrollStep;
        out->scrollDirection = dir;
        out->notches = notches;
        return QString();
    }
    const QString problem = Action::keyTextProblem(raw);
    if (!problem.isEmpty()) return problem;
    out->kind = MacroStep::KeyCombo;
    for (const QString &name : raw.split(QLatin1Char('+'))) out->keys.append(KeyNames::codeFor(name));
    return QString();
}
} // namespace

QString Action::macroTextProblem(const QString &text)
{
    if (text.trimmed().isEmpty()) return i18n("Type a macro: steps separated by ;, for example ctrl+a; wait 100; ctrl+c");
    const QStringList parts = text.split(QLatin1Char(';'));
    if (parts.size() > maxSteps()) return i18n("At most %1 steps", maxSteps());
    int waited = 0;
    for (const QString &part : parts) {
        MacroStep step;
        const QString problem = parseMacroStep(part, &step);
        if (!problem.isEmpty()) return problem;
        if (step.kind == MacroStep::Wait) waited += step.ms;
    }
    if (waited > maxTotalWaitMs()) return i18n("The waits add up to too long (at most %1 ms in total)", maxTotalWaitMs());
    return QString();
}

std::optional<Action> Action::fromMacroText(const QString &text)
{
    if (!macroTextProblem(text).isEmpty()) return std::nullopt;
    Action a;
    a.type = Macro;
    for (const QString &part : text.split(QLatin1Char(';'))) {
        MacroStep step;
        parseMacroStep(part, &step);
        a.steps.append(step);
    }
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::macroText() const
{
    if (type != Macro) return QString();
    QStringList parts;
    for (const MacroStep &s : steps) {
        switch (s.kind) {
        case MacroStep::KeyCombo: {
            QStringList names;
            for (int k : s.keys) names << KeyNames::nameFor(k);
            parts << names.join(QLatin1Char('+'));
            break;
        }
        case MacroStep::ClickStep: parts << QStringLiteral("click ") + QString::fromLatin1(findMouse(s.mouseButton) ? findMouse(s.mouseButton)->name : "?"); break;
        case MacroStep::ScrollStep:
            parts << QStringLiteral("scroll ") + QString::fromLatin1(kScrollNames[std::clamp(s.scrollDirection, 0, 3)]) + (s.notches != 1 ? QStringLiteral(" ") + QString::number(s.notches) : QString());
            break;
        case MacroStep::Wait: parts << QStringLiteral("wait ") + QString::number(s.ms); break;
        }
    }
    return parts.join(QStringLiteral("; "));
}

QString Action::keyTextProblem(const QString &text)
{
    if (text.trimmed().isEmpty()) return i18n("Type a key combination, for example ctrl+z");
    QSet<int> seen;
    const QStringList parts = text.split(QLatin1Char('+'));
    for (const QString &raw : parts) {
        const QString name = raw.trimmed();
        if (name.isEmpty()) return i18n("Keys are joined with +, for example ctrl+shift+z");
        const int code = KeyNames::codeFor(name);
        if (code == 0) return i18n("Unknown key: %1", name);
        if (seen.contains(code)) return i18n("The key %1 is there twice", name);
        seen.insert(code);
    }
    if (parts.size() > maxKeys()) return i18n("At most %1 keys at once", maxKeys());
    return QString();
}

std::optional<Action> Action::fromKeyText(const QString &text, bool hold)
{
    if (!keyTextProblem(text).isEmpty()) return std::nullopt;
    Action a;
    a.type = Keys;
    a.hold = hold;
    for (const QString &name : text.split(QLatin1Char('+'))) a.keys.append(KeyNames::codeFor(name));
    return a.isValid() ? std::optional<Action>(a) : std::nullopt;
}

QString Action::keyText() const
{
    if (type != Keys) return QString();
    QStringList names;
    for (int k : keys) names << KeyNames::nameFor(k);
    return names.join(QLatin1Char('+'));
}

QString Action::summary() const
{
    QString text;
    switch (type) {
    case Click: {
        const Mouse *m = findMouse(mouseButton);
        text = i18n("%1 click", m ? QString::fromLatin1(m->display) : QStringLiteral("?"));
        break;
    }
    case Scroll:
        text = notches != 1 ? i18n("Scroll %1 x%2", QString::fromLatin1(kScrollNames[std::clamp(scrollDirection, 0, 3)]), notches)
                            : i18n("Scroll %1", QString::fromLatin1(kScrollNames[std::clamp(scrollDirection, 0, 3)]));
        break;
    case Run: text = i18n("Run %1", program); break;
    case Obs:
        switch (obsOp) {
        case ObsRecord: return i18n("OBS: record");
        case ObsStream: return i18n("OBS: stream");
        case ObsVirtualCam: return i18n("OBS: virtual camera");
        case ObsStudioMode: return i18n("OBS: Studio Mode");
        case ObsScene: return i18n("OBS: scene %1", target);
        case ObsMute: return i18n("OBS: toggle mute of %1", target);
        case ObsReplayBuffer: return i18n("OBS: replay buffer");
        case ObsSaveReplay: return i18n("OBS: save the replay");
        case ObsTransition: return i18n("OBS: transition (Studio Mode)");
        case ObsSceneTransition: return i18n("OBS: use the %1 transition", target);
        case ObsPreviewScene: return i18n("OBS: preview scene %1", target);
        case ObsScreenshot: return i18n("OBS: screenshot");
        case ObsSceneCollection: return i18n("OBS: scene collection %1", target);
        case ObsProfile: return i18n("OBS: profile %1", target);
        case ObsSource: return i18n("OBS: show or hide %1 in %2", target, obsScene);
        }
        return QString();
    case Macro: return i18n("Macro: %1", macroText());
    case Notify: return i18n("Notify: %1", title);
    case Open: return i18n("Open %1", target);
    case Launch: return i18n("Start %1", target);
    case Audio: return audioOp == AudioSpeakerMute ? i18n("Speakers: mute or unmute") : i18n("Microphone: mute or unmute");
    case Text: {
        QString one = typed.simplified();
        if (one.size() > 30) one = one.left(29) + QChar(0x2026);
        return pressEnter ? i18n("Type: %1 + Enter", one) : i18n("Type: %1", one);
    }
    case Keys: {
        QStringList parts;
        for (int k : keys) parts << KeyNames::displayFor(k);
        text = parts.join(QLatin1Char('+'));
        break;
    }
    }
    return hold ? i18n("Hold %1", text) : text;
}

bool ActionBindings::set(int button, const Action &action)
{
    if (button < 0 || button >= maxButtons() || !action.isValid()) return false;
    const auto it = m_map.find(button);
    if (it != m_map.end() && it->second == action) return false;
    m_map[button] = action;
    return true;
}

bool ActionBindings::clear(int button)
{
    return m_map.erase(button) > 0;
}

std::optional<Action> ActionBindings::get(int button) const
{
    const auto it = m_map.find(button);
    if (it == m_map.end()) return std::nullopt;
    return it->second;
}

QJsonObject ActionBindings::toJson() const
{
    QJsonObject o;
    for (const auto &b : m_map) o.insert(QString::number(b.first), b.second.toJson());
    return o;
}

ActionBindings ActionBindings::fromJson(const QJsonObject &json)
{
    ActionBindings out;
    for (auto it = json.begin(); it != json.end(); ++it) {
        bool isNumber = false;
        const int button = it.key().toInt(&isNumber);
        if (!isNumber || !it.value().isObject()) continue;
        if (const auto a = Action::fromJson(it.value().toObject())) out.set(button, *a);
    }
    return out;
}
