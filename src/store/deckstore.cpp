// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckstore.h"

#include "pressfeedback.h"

#include "keybadge.h"
#include "largecellpicture.h"
#include "themeicon.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace {

constexpr int FormatVersion = 1;
const QByteArray PngMagic = QByteArray::fromHex("89504e470d0a1a0a");

// Whole JSON number within [lo, hi].
bool asInt(const QJsonValue &v, int lo, int hi, int *out)
{
    if (!v.isDouble())
        return false;
    const double d = v.toDouble();
    if (d != std::floor(d) || d < lo || d > hi)
        return false;
    *out = int(d);
    return true;
}

bool parseStyle(const QJsonObject &o, D200::LabelStyle *s, QString *err)
{
    if (o.contains(QLatin1String("align"))) {
        if (!o[QLatin1String("align")].isString() || o[QLatin1String("align")].toString().isEmpty()) { *err = QStringLiteral("labelStyle.align must be a non-empty string"); return false; }
        s->align = o[QLatin1String("align")].toString();
    }
    if (o.contains(QLatin1String("color")) && !asInt(o[QLatin1String("color")], 0, 0xFFFFFF, &s->color)) { *err = QStringLiteral("labelStyle.color must be an integer 0..16777215"); return false; }
    if (o.contains(QLatin1String("fontName"))) {
        if (!o[QLatin1String("fontName")].isString() || o[QLatin1String("fontName")].toString().isEmpty()) { *err = QStringLiteral("labelStyle.fontName must be a non-empty string"); return false; }
        s->fontName = o[QLatin1String("fontName")].toString();
    }
    if (o.contains(QLatin1String("showTitle"))) {
        if (!o[QLatin1String("showTitle")].isBool()) { *err = QStringLiteral("labelStyle.showTitle must be true or false"); return false; }
        s->showTitle = o[QLatin1String("showTitle")].toBool();
    }
    if (o.contains(QLatin1String("size")) && !asInt(o[QLatin1String("size")], 1, 200, &s->size)) { *err = QStringLiteral("labelStyle.size must be an integer 1..200"); return false; }
    if (o.contains(QLatin1String("weight")) && !asInt(o[QLatin1String("weight")], 1, 1000, &s->weight)) { *err = QStringLiteral("labelStyle.weight must be an integer 1..1000"); return false; }
    return true;
}

bool parseNav(const QJsonObject &o, NavAction *nav, QString *err, int index)
{
    const QJsonValue opv = o[QLatin1String("op")];
    if (!opv.isString()) {
        *err = QStringLiteral("key %1: a page action needs an \"op\"").arg(index);
        return false;
    }
    const QString op = opv.toString();
    const bool needsTarget = op == QLatin1String("goto") || op == QLatin1String("folder");
    if (op == QLatin1String("next"))
        nav->op = NavAction::Next;
    else if (op == QLatin1String("prev"))
        nav->op = NavAction::Prev;
    else if (op == QLatin1String("back"))
        nav->op = NavAction::Back;
    else if (op == QLatin1String("goto"))
        nav->op = NavAction::Goto;
    else if (op == QLatin1String("folder"))
        nav->op = NavAction::Folder;
    else {
        *err = QStringLiteral("key %1: unknown page operation \"%2\"").arg(index).arg(op);
        return false;
    }
    if (needsTarget) {
        if (!o[QLatin1String("page")].isString() || o[QLatin1String("page")].toString().isEmpty()) {
            *err = QStringLiteral("key %1: \"%2\" needs the id of a page").arg(index).arg(op);
            return false;
        }
        nav->page = o[QLatin1String("page")].toString();
    } else if (o.contains(QLatin1String("page"))) {
        *err = QStringLiteral("key %1: \"%2\" takes no page").arg(index).arg(op);
        return false;
    }
    return true;
}

// The keys of one page (the file's "page" in version 1, a page's "keys" in version 2).
// An action or a page navigation, as the file writes both: the same object for the normal press and for the long and double ones.
bool parseBinding(const QJsonValue &v, KeyBinding *out, QString *err, int index, const QString &what)
{
    if (v.isObject() && v.toObject()[QLatin1String("type")].toString() == QLatin1String("page")) {
        NavAction nav;
        if (!parseNav(v.toObject(), &nav, err, index))
            return false;
        out->nav = nav;
        return true;
    }
    const auto action = v.isObject() ? Action::fromJson(v.toObject()) : std::nullopt;
    if (!action) {
        *err = QStringLiteral("key %1: unusable %2").arg(index).arg(what);
        return false;
    }
    out->action = action;
    return true;
}

bool parseKeys(const QJsonArray &array, QList<DeckKeySpec> *out, QString *err)
{
    QSet<int> seen;
    for (const QJsonValue &v : array) {
        if (!v.isObject()) {
            *err = QStringLiteral("page entries must be objects");
            return false;
        }
        const QJsonObject k = v.toObject();
        DeckKeySpec spec;
        if (!asInt(k[QLatin1String("index")], 0, DeckStore::MaxKeyIndex, &spec.index)) {
            *err = QStringLiteral("page entry needs an integer index 0..%1").arg(DeckStore::MaxKeyIndex);
            return false;
        }
        if (seen.contains(spec.index)) {
            *err = QStringLiteral("key %1 appears twice").arg(spec.index);
            return false;
        }
        seen.insert(spec.index);
        if (k.contains(QLatin1String("text"))) {
            if (!k[QLatin1String("text")].isString()) {
                *err = QStringLiteral("key %1: text must be a string").arg(spec.index);
                return false;
            }
            spec.text = k[QLatin1String("text")].toString();
        }
        if (k.contains(QLatin1String("icon"))) {
            if (!k[QLatin1String("icon")].isString()) {
                *err = QStringLiteral("key %1: icon must be a string").arg(spec.index);
                return false;
            }
            spec.iconPath = k[QLatin1String("icon")].toString();
        }
        if (spec.index == DeckStore::MaxKeyIndex && !spec.iconPath.isEmpty()) {
            *err = QStringLiteral("key %1 is the large cell: it cannot show an icon yet").arg(spec.index);
            return false;
        }
        if (k.contains(QLatin1String("action"))) {
            KeyBinding normal;
            if (!parseBinding(k[QLatin1String("action")], &normal, err, spec.index, QStringLiteral("action")))
                return false;
            spec.action = normal.action;
            spec.nav = normal.nav;
        }
        if (k.contains(QLatin1String("long")) && !parseBinding(k[QLatin1String("long")], &spec.longPress, err, spec.index, QStringLiteral("long press action")))
            return false;
        if (k.contains(QLatin1String("double")) && !parseBinding(k[QLatin1String("double")], &spec.doublePress, err, spec.index, QStringLiteral("double press action")))
            return false;
        if (k.contains(QLatin1String("looks"))) {
            const QJsonValue lv = k[QLatin1String("looks")];
            if (!lv.isArray()) {
                *err = QStringLiteral("key %1: looks must be a list of {text, icon}").arg(spec.index);
                return false;
            }
            if (lv.toArray().size() > DeckKeySpec::MaxExtraLooks) {
                *err = QStringLiteral("key %1: at most seven more looks").arg(spec.index);
                return false;
            }
            for (const QJsonValue &fv : lv.toArray()) {
                const QJsonObject fo = fv.toObject();
                KeyFace face;
                const bool textOk = !fo.contains(QLatin1String("text")) || fo[QLatin1String("text")].isString();
                const bool iconOk = !fo.contains(QLatin1String("icon")) || fo[QLatin1String("icon")].isString();
                if (!fv.isObject() || !textOk || !iconOk) {
                    *err = QStringLiteral("key %1: every look must be {text, icon, badge, blink}: the first three are strings and blink is true or false").arg(spec.index);
                    return false;
                }
                face.text = fo[QLatin1String("text")].toString();
                face.iconPath = fo[QLatin1String("icon")].toString();
                if (fo.contains(QLatin1String("badge"))) {
                    if (!fo[QLatin1String("badge")].isString() || !DeckStore::isBadge(fo[QLatin1String("badge")].toString())) {
                        *err = QStringLiteral("key %1: a look's badge must be one of %2").arg(spec.index).arg(DeckStore::badgeNames().join(QLatin1String(", ")));
                        return false;
                    }
                    face.badge = fo[QLatin1String("badge")].toString();
                }
                if (fo.contains(QLatin1String("blink"))) {
                    if (!fo[QLatin1String("blink")].isBool()) {
                        *err = QStringLiteral("key %1: a look's blink must be true or false").arg(spec.index);
                        return false;
                    }
                    face.blink = fo[QLatin1String("blink")].toBool();
                    if (face.blink && face.badge.isEmpty()) {
                        *err = QStringLiteral("key %1: a look can only blink if it has a badge (the badge is what flashes)").arg(spec.index);
                        return false;
                    }
                }
                spec.looks.append(face);
            }
            if (!spec.looks.isEmpty() && spec.index == D200::LargeCellIndex) {
                *err = QStringLiteral("key %1 is the large cell: it takes no looks").arg(spec.index);
                return false;
            }
        }
        if (k.contains(QLatin1String("cycle"))) {
            if (!k[QLatin1String("cycle")].isBool()) {
                *err = QStringLiteral("key %1: cycle must be true or false").arg(spec.index);
                return false;
            }
            spec.cycle = k[QLatin1String("cycle")].toBool();
            if (spec.cycle && spec.looks.isEmpty()) {
                *err = QStringLiteral("key %1: cycle needs at least one more look").arg(spec.index);
                return false;
            }
            if (spec.cycle && spec.action && spec.action->showsState()) {
                *err = spec.action->type == Action::Audio
                    ? QStringLiteral("key %1: a key that mutes the microphone or the speakers shows their state, so it cannot also cycle through its looks").arg(spec.index)
                    : QStringLiteral("key %1: a key that controls OBS shows OBS's state, so it cannot also cycle through its looks").arg(spec.index);
                return false;
            }
        }
        if (!spec.longPress.isEmpty() || !spec.doublePress.isEmpty()) {
            // A key that waits to find out how it was pressed acts when it comes up, so there is nothing left to hold
            if (spec.index == D200::LargeCellIndex) {
                *err = QStringLiteral("key %1 is the large cell: it takes no long or double press").arg(spec.index);
                return false;
            }
            if (spec.action && spec.action->hold) {
                *err = QStringLiteral("key %1: a key with a long or double press cannot hold its action").arg(spec.index);
                return false;
            }
            if ((spec.longPress.action && spec.longPress.action->hold) || (spec.doublePress.action && spec.doublePress.action->hold)) {
                *err = QStringLiteral("key %1: a long or double press action cannot be held").arg(spec.index);
                return false;
            }
        }
        out->append(spec);
    }
    return true;
}

// brightness and labelStyle, the same in every version.
bool parseLargeCell(const QJsonObject &o, D200::SmallWindow::Mode *mode, QString *err)
{
    if (!o.contains(QLatin1String("largeCell")))
        return true;
    const QJsonValue v = o[QLatin1String("largeCell")];
    const QString s = v.isString() ? v.toString() : QString();
    if (s == QLatin1String("background"))
        *mode = D200::SmallWindow::Background;
    else if (s == QLatin1String("clock"))
        *mode = D200::SmallWindow::Clock;
    else if (s == QLatin1String("stats"))
        *mode = D200::SmallWindow::Stats;
    else if (s == QLatin1String("digital"))
        *mode = D200::SmallWindow::DigitalTime;
    else if (s == QLatin1String("digital-weekday"))
        *mode = D200::SmallWindow::DigitalTimeWeekday;
    else if (s == QLatin1String("digital-date"))
        *mode = D200::SmallWindow::DigitalTimeDate;
    else if (s == QLatin1String("digital-datetime"))
        *mode = D200::SmallWindow::DigitalDateTimeWeekday;
    else {
        *err = QStringLiteral("largeCell must be \"background\", \"clock\", \"digital\", \"digital-weekday\", \"digital-date\", \"digital-datetime\" or \"stats\"");
        return false;
    }
    return true;
}

// The large cell's optional picture and caption (strings, with sane limits).
bool parseLargeCellExtras(const QJsonObject &o, QString *picture, QString *text, QString *err)
{
    for (const auto &field : {std::make_pair("largeCellPicture", 1000), std::make_pair("largeCellText", 80)}) {
        const QLatin1String key(field.first);
        if (!o.contains(key))
            continue;
        if (!o[key].isString()) {
            *err = QStringLiteral("%1 must be a string").arg(key);
            return false;
        }
        const QString v = o[key].toString();
        if (v.size() > field.second) {
            *err = QStringLiteral("%1 is too long (at most %2 characters)").arg(key).arg(field.second);
            return false;
        }
        (key == QLatin1String("largeCellPicture") ? *picture : *text) = v;
    }
    return true;
}

bool parseLargeCellHour(const QJsonObject &o, bool *twelveHour, QString *err)
{
    if (!o.contains(QLatin1String("largeCellTwelveHour")))
        return true;
    if (!o[QLatin1String("largeCellTwelveHour")].isBool()) {
        *err = QStringLiteral("largeCellTwelveHour must be true or false");
        return false;
    }
    *twelveHour = o[QLatin1String("largeCellTwelveHour")].toBool();
    return true;
}

bool parseLargeCellLabelSize(const QJsonObject &o, int *size, QString *err)
{
    if (!o.contains(QLatin1String("largeCellLabelSize")))
        return true;
    if (!asInt(o[QLatin1String("largeCellLabelSize")], 1, 200, size)) {
        *err = QStringLiteral("largeCellLabelSize must be an integer 1..200");
        return false;
    }
    return true;
}

// Missing means 16, the gap already used under the large-cell label. 0 is flush with the edge.
bool parseLabelInset(const QJsonObject &o, int *inset, QString *err)
{
    if (!o.contains(QLatin1String("labelInset")))
        return true;
    if (!asInt(o[QLatin1String("labelInset")], 0, 80, inset)) {
        *err = QStringLiteral("labelInset must be an integer 0..80");
        return false;
    }
    return true;
}

// pressFeedback "none" or "highlight", pageTransition "none" or "wipe", transitionMs 30..400. Missing means the default (on).
bool parseFeedback(const QJsonObject &o, Feedback *fb, QString *err)
{
    if (o.contains(QLatin1String("pressFeedback"))) {
        const QString v = o[QLatin1String("pressFeedback")].toString();
        if (!o[QLatin1String("pressFeedback")].isString() || (v != QLatin1String("none") && v != QLatin1String("highlight"))) {
            *err = QStringLiteral("pressFeedback must be \"none\" or \"highlight\"");
            return false;
        }
        fb->press = v == QLatin1String("none") ? Feedback::PressNone : Feedback::PressHighlight;
    }
    if (o.contains(QLatin1String("pageTransition"))) {
        const QString v = o[QLatin1String("pageTransition")].toString();
        if (!o[QLatin1String("pageTransition")].isString() || (v != QLatin1String("none") && v != QLatin1String("wipe"))) {
            *err = QStringLiteral("pageTransition must be \"none\" or \"wipe\"");
            return false;
        }
        fb->transition = v == QLatin1String("none") ? Feedback::TransitionNone : Feedback::TransitionWipe;
    }
    if (o.contains(QLatin1String("blankOnLock"))) {
        if (!o[QLatin1String("blankOnLock")].isBool()) {
            *err = QStringLiteral("blankOnLock must be true or false");
            return false;
        }
        fb->blankOnLock = o[QLatin1String("blankOnLock")].toBool();
    }
    if (o.contains(QLatin1String("transitionMs")) && !asInt(o[QLatin1String("transitionMs")], Feedback::MinTransitionMs, Feedback::MaxTransitionMs, &fb->transitionMs)) {
        *err = QStringLiteral("transitionMs must be an integer %1..%2").arg(Feedback::MinTransitionMs).arg(Feedback::MaxTransitionMs);
        return false;
    }
    return true;
}

// Only what differs from the default is written, so a file that never touched these stays as it was.
void insertFeedback(QJsonObject &root, const Feedback &fb)
{
    if (fb.press == Feedback::PressNone)
        root.insert(QStringLiteral("pressFeedback"), QStringLiteral("none"));
    if (fb.transition == Feedback::TransitionNone)
        root.insert(QStringLiteral("pageTransition"), QStringLiteral("none"));
    if (!fb.blankOnLock)
        root.insert(QStringLiteral("blankOnLock"), false);
    if (fb.transitionMs != Feedback::DefaultTransitionMs)
        root.insert(QStringLiteral("transitionMs"), fb.transitionMs);
}

QString largeCellName(D200::SmallWindow::Mode mode)
{
    switch (mode) {
    case D200::SmallWindow::Clock: return QStringLiteral("clock");
    case D200::SmallWindow::Stats: return QStringLiteral("stats");
    case D200::SmallWindow::DigitalTime: return QStringLiteral("digital");
    case D200::SmallWindow::DigitalTimeWeekday: return QStringLiteral("digital-weekday");
    case D200::SmallWindow::DigitalTimeDate: return QStringLiteral("digital-date");
    case D200::SmallWindow::DigitalDateTimeWeekday: return QStringLiteral("digital-datetime");
    case D200::SmallWindow::Background: break;
    }
    return QStringLiteral("background");
}

bool parseShared(const QJsonObject &o, int *brightness, D200::LabelStyle *style, D200::SmallWindow::Mode *largeCell, QString *err)
{
    if (!parseLargeCell(o, largeCell, err))
        return false;
    if (o.contains(QLatin1String("brightness")) && !asInt(o[QLatin1String("brightness")], 0, 100, brightness)) {
        *err = QStringLiteral("brightness must be an integer 0..100");
        return false;
    }
    if (o.contains(QLatin1String("labelStyle"))) {
        if (!o[QLatin1String("labelStyle")].isObject()) {
            *err = QStringLiteral("labelStyle must be an object");
            return false;
        }
        if (!parseStyle(o[QLatin1String("labelStyle")].toObject(), style, err))
            return false;
    }
    return true;
}

QJsonObject styleToJson(const D200::LabelStyle &s)
{
    // The file uses lower camel case; LabelStyle::toJson() has the device's own key names.
    QJsonObject st;
    st.insert(QStringLiteral("align"), s.align);
    st.insert(QStringLiteral("color"), s.color);
    st.insert(QStringLiteral("fontName"), s.fontName);
    st.insert(QStringLiteral("showTitle"), s.showTitle);
    st.insert(QStringLiteral("size"), s.size);
    st.insert(QStringLiteral("weight"), s.weight);
    return st;
}

QJsonObject bindingToJson(const KeyBinding &b)
{
    if (b.action)
        return b.action->toJson();
    static const char *const names[] = {"next", "prev", "back", "goto", "folder"};
    QJsonObject n;
    n.insert(QStringLiteral("type"), QStringLiteral("page"));
    n.insert(QStringLiteral("op"), QLatin1String(names[b.nav->op]));
    if (!b.nav->page.isEmpty())
        n.insert(QStringLiteral("page"), b.nav->page);
    return n;
}

QJsonArray keysToJson(const QList<DeckKeySpec> &keys)
{
    QJsonArray page;
    for (const DeckKeySpec &k : keys) {
        QJsonObject o;
        o.insert(QStringLiteral("index"), k.index);
        if (!k.text.isEmpty())
            o.insert(QStringLiteral("text"), k.text);
        if (!k.iconPath.isEmpty())
            o.insert(QStringLiteral("icon"), k.iconPath);
        KeyBinding normal;
        normal.action = k.action;
        normal.nav = k.nav;
        if (!normal.isEmpty())
            o.insert(QStringLiteral("action"), bindingToJson(normal));
        if (!k.looks.isEmpty()) {
            QJsonArray faces;
            for (const KeyFace &f : k.looks) {
                QJsonObject fo;
                if (!f.text.isEmpty())
                    fo.insert(QStringLiteral("text"), f.text);
                if (!f.iconPath.isEmpty())
                    fo.insert(QStringLiteral("icon"), f.iconPath);
                if (!f.badge.isEmpty())
                    fo.insert(QStringLiteral("badge"), f.badge);
                if (f.blink)
                    fo.insert(QStringLiteral("blink"), true);
                faces.append(fo);
            }
            o.insert(QStringLiteral("looks"), faces);
        }
        if (k.cycle)
            o.insert(QStringLiteral("cycle"), true);
        if (!k.longPress.isEmpty())
            o.insert(QStringLiteral("long"), bindingToJson(k.longPress));
        if (!k.doublePress.isEmpty())
            o.insert(QStringLiteral("double"), bindingToJson(k.doublePress));
        page.append(o);
    }
    return page;
}

} // namespace

QString DeckStore::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/kdeck/deck.json");
}

DeckStore::LoadResult DeckStore::load(const QString &path)
{
    if (!QFileInfo::exists(path))
        return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {{}, QStringLiteral("%1: %2").arg(path, f.errorString())};
    LoadResult r = parse(f.readAll());
    if (!r.ok())
        r.error = QStringLiteral("%1: %2").arg(path, r.error);
    return r;
}

DeckStore::LoadResult DeckStore::parse(const QByteArray &json)
{
    LoadResult r;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    auto fail = [&](const QString &why) {
        r.settings = {};
        r.error = why;
        return r;
    };
    if (pe.error != QJsonParseError::NoError)
        return fail(pe.errorString());
    if (!doc.isObject())
        return fail(QStringLiteral("expected a JSON object"));
    const QJsonObject o = doc.object();

    int version = 0;
    if (!asInt(o[QLatin1String("version")], 0, 1000000, &version))
        return fail(QStringLiteral("missing or invalid \"version\""));
    if (version != FormatVersion)
        return fail(QStringLiteral("unsupported version %1").arg(version));

    QString err;
    if (!parseShared(o, &r.settings.brightness, &r.settings.labelStyle, &r.settings.largeCell, &err)
        || !parseLargeCellExtras(o, &r.settings.largeCellPicture, &r.settings.largeCellText, &err)
        || !parseLargeCellHour(o, &r.settings.largeCellTwelveHour, &err)
        || !parseLargeCellLabelSize(o, &r.settings.largeCellLabelSize, &err)
        || !parseLabelInset(o, &r.settings.labelInset, &err)
        || !parseFeedback(o, &r.settings.feedback, &err))
        return fail(err);

    if (o.contains(QLatin1String("page"))) {
        if (!o[QLatin1String("page")].isArray())
            return fail(QStringLiteral("page must be an array"));
        if (!parseKeys(o[QLatin1String("page")].toArray(), &r.settings.page, &err))
            return fail(err);
    }
    return r;
}

QByteArray DeckStore::serialize(const DeckSettings &s)
{
    QJsonObject root;
    root.insert(QStringLiteral("version"), FormatVersion);
    root.insert(QStringLiteral("brightness"), s.brightness);
    root.insert(QStringLiteral("labelStyle"), styleToJson(s.labelStyle));
    root.insert(QStringLiteral("largeCell"), largeCellName(s.largeCell));
    if (!s.largeCellPicture.isEmpty())
        root.insert(QStringLiteral("largeCellPicture"), s.largeCellPicture);
    if (!s.largeCellText.isEmpty())
        root.insert(QStringLiteral("largeCellText"), s.largeCellText);
    if (s.largeCellTwelveHour)
        root.insert(QStringLiteral("largeCellTwelveHour"), true);
    root.insert(QStringLiteral("largeCellLabelSize"), s.largeCellLabelSize);
    root.insert(QStringLiteral("labelInset"), s.labelInset);
    insertFeedback(root, s.feedback);
    root.insert(QStringLiteral("page"), keysToJson(s.page));
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool DeckStore::save(const QString &path, const DeckSettings &s, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(QStringLiteral("cannot create the directory for %1").arg(path));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    f.write(serialize(s));
    if (!f.commit())
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    return true;
}

ActionBindings DeckStore::bindingsFrom(const DeckSettings &s)
{
    ActionBindings b;
    for (const DeckKeySpec &k : s.page)
        if (k.action)
            b.set(k.index, *k.action);
    return b;
}

DeckStore::GestureLayout DeckStore::gestureLayoutFrom(const DeckSettings &s)
{
    GestureLayout layout;
    for (const DeckKeySpec &k : s.page) {
        if (k.longPress.isEmpty() && k.doublePress.isEmpty())
            continue;
        GestureSlots slots;
        slots.normal.action = k.action;
        slots.normal.nav = k.nav;
        slots.longPress = k.longPress;
        slots.doublePress = k.doublePress;
        layout.insert(k.index, slots);
    }
    return layout;
}

namespace {
// What the display of a key shows, in page order; keys that show nothing do not appear.
QList<QStringList> visual(const DeckSettings &s)
{
    QList<QStringList> v;
    for (const DeckKeySpec &k : s.page)
        if (k.index < D200::ButtonCount && (!k.text.isEmpty() || !k.iconPath.isEmpty()))
            v.append({QString::number(k.index), k.text, k.iconPath, k.badgeLit ? k.badge : QString()}); // (whether it flashes is not drawn)
    // the large cell's picture, plus the label drawn into its bottom-right corner in every mode
    QString corner;
    for (const DeckKeySpec &k : s.page)
        if (k.index == D200::LargeCellIndex)
            corner = k.text;
    // The picture sits behind every mode. The caption is drawn only when the cell shows nothing else.
    const bool caption = s.largeCell == D200::SmallWindow::Background;
    v.append({QStringLiteral("large"), s.largeCellPicture, caption ? s.largeCellText : QString(), corner,
              corner.isEmpty() ? QString() : QString::number(s.largeCellLabelSize), QString::number(s.labelInset)});
    return v;
}
} // namespace

bool DeckStore::samePageContent(const DeckSettings &a, const DeckSettings &b)
{
    return visual(a) == visual(b);
}

const QStringList &DeckStore::badgeNames()
{
    static const QStringList names{QStringLiteral("rec"), QStringLiteral("live"), QStringLiteral("preview"), QStringLiteral("on"), QStringLiteral("inuse"), QStringLiteral("muted"), QStringLiteral("buffer")};
    return names;
}
bool DeckStore::isBadge(const QString &name) { return badgeNames().contains(name); }

namespace {
bool showsSomething(const DeckKeySpec &k)
{
    return k.index < D200::ButtonCount && (!k.text.isEmpty() || !k.iconPath.isEmpty());
}

// The file a key's picture is sent in: made from the picture AND the key's number, so no two keys ever share a file. On the real deck
// a partial update in which one key started using a file that another key stopped using left the first key black (seen 2026-12-08:
// the same Prev picture moving from key 10 to key 0), as if the deck took a key's old file away when it replaced that key's picture.
// A file nobody else uses cannot be taken from under anyone.
QString contentName(const QByteArray &png, int index)
{
    return QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(16)) + QLatin1Char('_')
        + QString::number(index) + QStringLiteral(".png");
}

// Solid black, the size of a key; built once.
const QByteArray &blankIcon()
{
    static const QByteArray png = [] {
        QImage img(196, 196, QImage::Format_RGB32);
        img.fill(Qt::black);
        QByteArray data;
        QBuffer buf(&data);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        return data;
    }();
    return png;
}

// Plain black, exactly the cell's size: what goes behind the large cell's clock or stats instead of the deck's stored logo.
const QByteArray &blackLargeCellPicture()
{
    static const QByteArray png = [] {
        QImage img(D200::LargeCellWidth, D200::LargeCellHeight, QImage::Format_RGB32);
        img.fill(Qt::black);
        QByteArray data;
        QBuffer buf(&data);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        return data;
    }();
    return png;
}
} // namespace

bool DeckStore::hasVisibleContent(const DeckSettings &s)
{
    return std::any_of(s.page.cbegin(), s.page.cend(), showsSomething);
}

D200::PageKey DeckStore::pressedLook(const D200::PageKey &key)
{
    D200::PageKey out;
    if (key.index < 0 || key.index >= D200::ButtonCount)
        return out;
    // A key that only has words (and no picture under them) is lit over plain black.
    const bool bare = key.iconData.isEmpty();
    if (key.text.isEmpty() && (bare || key.iconData == blankIcon()))
        return out; // an empty key does not light up
    const QByteArray png = PressFeedback::highlighted(bare ? blankIcon() : key.iconData);
    if (png.isEmpty())
        return out;
    out.index = key.index;
    out.text = key.text; // the deck draws it over the picture, as it does for the key itself
    out.iconData = png;
    out.iconName = contentName(png, key.index);
    return out;
}

DeckStore::PageResult DeckStore::toPageKeys(const DeckSettings &s)
{
    PageResult r;
    QList<const DeckKeySpec *> byIndex(D200::ButtonCount, nullptr);
    for (const DeckKeySpec &k : s.page)
        if (showsSomething(k))
            byIndex[k.index] = &k;
    for (int i = 0; i < D200::ButtonCount; ++i) {
        D200::PageKey key;
        key.index = i;
        const DeckKeySpec *k = byIndex[i];
        if (!k) {
            key.iconData = blankIcon();
            key.iconName = contentName(key.iconData, i);
        } else {
            key.text = k->text;
            if (isThemeIcon(k->iconPath)) {
                // from the desktop's icon theme; if it is not there the key just shows its label
                const QByteArray png = renderThemeIcon(k->iconPath, !k->text.isEmpty());
                if (!png.isEmpty()) {
                    key.iconData = png;
                    key.iconName = contentName(png, i);
                }
            } else if (!k->iconPath.isEmpty()) {
                QFile f(k->iconPath);
                if (!f.open(QIODevice::ReadOnly))
                    return {{}, QStringLiteral("cannot read icon %1: %2").arg(k->iconPath, f.errorString())};
                const QByteArray data = f.readAll();
                if (!data.startsWith(PngMagic))
                    return {{}, QStringLiteral("icon %1 is not a PNG file").arg(k->iconPath)};
                key.iconData = data;
                key.iconName = contentName(data, i);
            }
            // The deck draws Text on the bottom edge and has no spacing field. Draw the words into the picture
            // instead, and leave Text empty so it does not draw a second line on the edge. Size 10 of the deck's
            // own scale is about 32 pixels on these screens. Without a graphical application the picture is
            // unchanged and the text stays, so the deck still draws it.
            if (s.labelStyle.showTitle && !key.text.isEmpty()) {
                const int pixels = std::max(1, s.labelStyle.size * 32 / 10);
                const QByteArray painted = paintKeyLabel(key.iconData, key.text, pixels, s.labelStyle.color, s.labelInset);
                if (!painted.isEmpty() && painted != key.iconData) {
                    key.iconData = painted;
                    key.iconName = contentName(painted, i);
                    key.text.clear();
                }
            }
            // The badge goes over the picture last, while it is lit (the dark half of a flash is the key as it is). A badge on a key with no
            // picture starts from black. Without a graphical application nothing can be drawn and the key is as it was.
            if (!k->badge.isEmpty() && k->badgeLit) {
                const QByteArray marked = paintKeyBadge(key.iconData, k->badge);
                if (!marked.isEmpty() && marked != key.iconData) {
                    key.iconData = marked;
                    key.iconName = contentName(marked, i);
                }
            }
        }
        r.keys.append(key);
    }
    D200::PageKey big;
    big.index = D200::LargeCellIndex;
    const QString caption = s.largeCell == D200::SmallWindow::Background ? s.largeCellText : QString();
    if (!s.largeCellPicture.trimmed().isEmpty() || !caption.trimmed().isEmpty())
        big.iconData = renderLargeCellPicture(s.largeCellPicture, caption); // empty when nothing can draw it here
    if (big.iconData.isEmpty())
        big.iconData = blackLargeCellPicture();
    QString corner;
    for (const DeckKeySpec &k : s.page)
        if (k.index == D200::LargeCellIndex)
            corner = k.text;
    big.iconData = paintLargeCellLabel(big.iconData, corner, s.largeCellLabelSize, s.labelStyle.color, s.labelInset);
    big.iconName = contentName(big.iconData, D200::LargeCellIndex);
    r.keys.append(big);
    return r;
}

const DeckPage *DeckProfile::page(const QString &id) const
{
    for (const DeckPage &p : pages)
        if (p.id == id)
            return &p;
    return nullptr;
}

DeckSettings DeckProfile::settingsFor(const QString &pageId) const
{
    DeckSettings s;
    s.brightness = brightness;
    s.labelStyle = labelStyle;
    s.largeCell = largeCell;
    s.largeCellPicture = largeCellPicture;
    s.largeCellText = largeCellText;
    s.largeCellTwelveHour = largeCellTwelveHour;
    s.largeCellLabelSize = largeCellLabelSize;
    s.labelInset = labelInset;
    s.feedback = feedback;
    if (const DeckPage *p = page(pageId))
        s.page = p->keys;
    return s;
}

namespace {
// Every Goto and Folder must point at a page that exists.
QString checkTargets(const DeckProfile &p)
{
    for (const DeckPage &page : p.pages)
        for (const DeckKeySpec &k : page.keys)
            for (const std::optional<NavAction> &nav : {k.nav, k.longPress.nav, k.doublePress.nav})
                if (nav && !nav->page.isEmpty() && !p.page(nav->page))
                    return QStringLiteral("page \"%1\", key %2: there is no page \"%3\"").arg(page.id).arg(k.index).arg(nav->page);
    return {};
}
} // namespace

DeckStore::ProfileResult DeckStore::parseProfile(const QByteArray &json)
{
    ProfileResult r;
    auto fail = [&](const QString &why) {
        r.profile = {};
        r.error = why;
        return r;
    };
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError)
        return fail(pe.errorString());
    if (!doc.isObject())
        return fail(QStringLiteral("expected a JSON object"));
    const QJsonObject o = doc.object();
    int version = 0;
    if (!asInt(o[QLatin1String("version")], 0, 1000000, &version))
        return fail(QStringLiteral("missing or invalid \"version\""));

    if (version == 1) {
        const LoadResult v1 = parse(json);
        if (!v1.ok())
            return fail(v1.error);
        r.profile.brightness = v1.settings.brightness;
        r.profile.labelStyle = v1.settings.labelStyle;
        r.profile.largeCell = v1.settings.largeCell;
        r.profile.largeCellPicture = v1.settings.largeCellPicture;
        r.profile.largeCellText = v1.settings.largeCellText;
        r.profile.largeCellTwelveHour = v1.settings.largeCellTwelveHour;
        r.profile.largeCellLabelSize = v1.settings.largeCellLabelSize;
        r.profile.labelInset = v1.settings.labelInset;
        r.profile.feedback = v1.settings.feedback;
        DeckPage main;
        main.id = QStringLiteral("main");
        main.keys = v1.settings.page;
        r.profile.pages = {main};
        r.profile.start = main.id;
    } else if (version == 2) {
        QString err;
        if (!parseShared(o, &r.profile.brightness, &r.profile.labelStyle, &r.profile.largeCell, &err)
            || !parseLargeCellExtras(o, &r.profile.largeCellPicture, &r.profile.largeCellText, &err)
            || !parseLargeCellHour(o, &r.profile.largeCellTwelveHour, &err)
            || !parseLargeCellLabelSize(o, &r.profile.largeCellLabelSize, &err)
            || !parseLabelInset(o, &r.profile.labelInset, &err)
            || !parseFeedback(o, &r.profile.feedback, &err))
            return fail(err);
        for (const char *key : {"name", "description", "icon"}) {
            if (!o.contains(QLatin1String(key)))
                continue;
            if (!o[QLatin1String(key)].isString())
                return fail(QStringLiteral("%1 must be a string").arg(QLatin1String(key)));
            const QString value = o[QLatin1String(key)].toString();
            if (QLatin1String(key) == QLatin1String("name"))
                r.profile.name = value;
            else if (QLatin1String(key) == QLatin1String("description"))
                r.profile.description = value;
            else
                r.profile.icon = value;
        }
        if (o.contains(QLatin1String("wrap"))) {
            if (!o[QLatin1String("wrap")].isBool())
                return fail(QStringLiteral("wrap must be true or false"));
            r.profile.wrap = o[QLatin1String("wrap")].toBool();
        }
        if (!o[QLatin1String("pages")].isArray() || o[QLatin1String("pages")].toArray().isEmpty())
            return fail(QStringLiteral("pages must be a non-empty array"));
        QSet<QString> ids;
        for (const QJsonValue &v : o[QLatin1String("pages")].toArray()) {
            if (!v.isObject())
                return fail(QStringLiteral("pages entries must be objects"));
            const QJsonObject po = v.toObject();
            DeckPage page;
            if (!po[QLatin1String("id")].isString() || po[QLatin1String("id")].toString().isEmpty())
                return fail(QStringLiteral("every page needs a non-empty string id"));
            page.id = po[QLatin1String("id")].toString();
            if (ids.contains(page.id))
                return fail(QStringLiteral("page id \"%1\" appears twice").arg(page.id));
            ids.insert(page.id);
            if (po.contains(QLatin1String("name"))) {
                if (!po[QLatin1String("name")].isString())
                    return fail(QStringLiteral("page \"%1\": name must be a string").arg(page.id));
                page.name = po[QLatin1String("name")].toString();
            }
            if (po.contains(QLatin1String("folder"))) {
                if (!po[QLatin1String("folder")].isBool())
                    return fail(QStringLiteral("page \"%1\": folder must be true or false").arg(page.id));
                page.folder = po[QLatin1String("folder")].toBool();
            }
            if (po.contains(QLatin1String("keys"))) {
                if (!po[QLatin1String("keys")].isArray())
                    return fail(QStringLiteral("page \"%1\": keys must be an array").arg(page.id));
                if (!parseKeys(po[QLatin1String("keys")].toArray(), &page.keys, &err))
                    return fail(QStringLiteral("page \"%1\": %2").arg(page.id, err));
            }
            r.profile.pages.append(page);
        }
        if (o.contains(QLatin1String("apps"))) {
            if (!o[QLatin1String("apps")].isArray())
                return fail(QStringLiteral("apps must be an array"));
            const QJsonArray rules = o[QLatin1String("apps")].toArray();
            if (rules.size() > DeckStore::MaxAppRules)
                return fail(QStringLiteral("apps has more than %1 rules").arg(DeckStore::MaxAppRules));
            int n = 0;
            for (const QJsonValue &v : rules) {
                ++n;
                if (!v.isObject())
                    return fail(QStringLiteral("apps rule %1 must be an object").arg(n));
                const QJsonObject ro = v.toObject();
                AppRule rule;
                for (const char *key : {"app", "title", "page"}) {
                    const QString k = QLatin1String(key);
                    if (!ro.contains(k))
                        continue;
                    if (!ro[k].isString())
                        return fail(QStringLiteral("apps rule %1: %2 must be a string").arg(n).arg(k));
                    const QString text = ro[k].toString();
                    if (text.size() > DeckStore::MaxAppRuleText)
                        return fail(QStringLiteral("apps rule %1: %2 is longer than %3 characters").arg(n).arg(k).arg(DeckStore::MaxAppRuleText));
                    (k == QLatin1String("app") ? rule.app : k == QLatin1String("title") ? rule.title : rule.page) = text;
                }
                if (rule.app.trimmed().isEmpty() && rule.title.trimmed().isEmpty())
                    return fail(QStringLiteral("apps rule %1 needs an app or a title").arg(n));
                if (!ids.contains(rule.page))
                    return fail(QStringLiteral("apps rule %1: page must be the id of a page (%2)").arg(n).arg(rule.page));
                r.profile.apps.append(rule);
            }
        }
        if (o.contains(QLatin1String("start"))) {
            if (!o[QLatin1String("start")].isString() || !ids.contains(o[QLatin1String("start")].toString()))
                return fail(QStringLiteral("start must be the id of a page (%1)").arg(o[QLatin1String("start")].toVariant().toString()));
            r.profile.start = o[QLatin1String("start")].toString();
        } else {
            r.profile.start = r.profile.pages.first().id;
        }
    } else {
        return fail(QStringLiteral("unsupported version %1").arg(version));
    }
    const QString bad = checkTargets(r.profile);
    if (!bad.isEmpty())
        return fail(bad);
    return r;
}

QByteArray DeckStore::serializeProfile(const DeckProfile &p)
{
    QJsonArray pages;
    for (const DeckPage &page : p.pages) {
        QJsonObject po;
        po.insert(QStringLiteral("id"), page.id);
        if (!page.name.isEmpty())
            po.insert(QStringLiteral("name"), page.name);
        if (page.folder)
            po.insert(QStringLiteral("folder"), true); // only when set: a file that never used it stays as it was
        po.insert(QStringLiteral("keys"), keysToJson(page.keys));
        pages.append(po);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    if (!p.name.isEmpty())
        root.insert(QStringLiteral("name"), p.name);
    if (!p.description.isEmpty())
        root.insert(QStringLiteral("description"), p.description);
    if (!p.icon.isEmpty())
        root.insert(QStringLiteral("icon"), p.icon);
    root.insert(QStringLiteral("brightness"), p.brightness);
    root.insert(QStringLiteral("labelStyle"), styleToJson(p.labelStyle));
    root.insert(QStringLiteral("largeCell"), largeCellName(p.largeCell));
    if (!p.largeCellPicture.isEmpty())
        root.insert(QStringLiteral("largeCellPicture"), p.largeCellPicture);
    if (!p.largeCellText.isEmpty())
        root.insert(QStringLiteral("largeCellText"), p.largeCellText);
    if (p.largeCellTwelveHour)
        root.insert(QStringLiteral("largeCellTwelveHour"), true);
    root.insert(QStringLiteral("largeCellLabelSize"), p.largeCellLabelSize);
    root.insert(QStringLiteral("labelInset"), p.labelInset);
    insertFeedback(root, p.feedback);
    root.insert(QStringLiteral("start"), p.start);
    root.insert(QStringLiteral("wrap"), p.wrap);
    if (!p.apps.isEmpty()) {
        QJsonArray rules;
        for (const AppRule &rule : p.apps) {
            QJsonObject ro;
            if (!rule.app.isEmpty())
                ro.insert(QStringLiteral("app"), rule.app);
            if (!rule.title.isEmpty())
                ro.insert(QStringLiteral("title"), rule.title);
            ro.insert(QStringLiteral("page"), rule.page);
            rules.append(ro);
        }
        root.insert(QStringLiteral("apps"), rules);
    }
    root.insert(QStringLiteral("pages"), pages);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

const AppRule *DeckStore::matchAppRule(const QList<AppRule> &rules, const QString &desktopFile, const QString &windowClass, const QString &caption)
{
    if (desktopFile.isEmpty() && windowClass.isEmpty() && caption.isEmpty())
        return nullptr;
    auto bare = [](QString s) {
        s = s.trimmed();
        if (s.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
            s.chop(8);
        return s;
    };
    const QString df = bare(desktopFile);
    const QString wc = bare(windowClass);
    for (const AppRule &rule : rules) {
        const QString app = bare(rule.app);
        const QString title = rule.title.trimmed();
        if (app.isEmpty() && title.isEmpty())
            continue;
        if (!app.isEmpty() && app.compare(df, Qt::CaseInsensitive) != 0 && app.compare(wc, Qt::CaseInsensitive) != 0)
            continue;
        if (!title.isEmpty() && !caption.contains(title, Qt::CaseInsensitive))
            continue;
        return &rule;
    }
    return nullptr;
}

DeckProfile DeckStore::defaultProfile()
{
    DeckProfile p;
    DeckPage main;
    main.id = QStringLiteral("main");
    p.pages = {main};
    p.start = main.id;
    return p;
}

DeckStore::ProfileResult DeckStore::loadProfile(const QString &path)
{
    if (!QFileInfo::exists(path))
        return {defaultProfile(), {}};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {{}, QStringLiteral("%1: %2").arg(path, f.errorString())};
    ProfileResult r = parseProfile(f.readAll());
    if (!r.ok())
        r.error = QStringLiteral("%1: %2").arg(path, r.error);
    return r;
}

bool DeckStore::saveProfile(const QString &path, const DeckProfile &profile, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(QStringLiteral("cannot create the directory for %1").arg(path));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    f.write(serializeProfile(profile));
    if (!f.commit())
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    return true;
}
