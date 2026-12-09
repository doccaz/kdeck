// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "studioimport.h"

#include "zipreader.h"

#include <KLocalizedString>
#include <QBuffer>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>

#include <cstring>
#include <algorithm>

namespace {

const QString ActionPrefix = QStringLiteral("com.ulanzi.ulanzideck.");

// Picture formats that are decoded at all. Anything else (the many formats the image plugins add) is refused.
bool allowedFormat(const QByteArray &format)
{
    static const QSet<QByteArray> ok = {"png", "jpeg", "gif", "webp", "bmp", "svg"};
    return ok.contains(format.toLower());
}

// A path inside one page's folder of the archive: no way out of it, no drive letters, no backslashes.
bool safeRelativePath(const QString &p)
{
    if (p.isEmpty() || p.size() > 200 || p.startsWith(QLatin1Char('/')) || p.contains(QLatin1Char('\\')) || p.contains(QLatin1Char(':')))
        return false;
    for (const QString &part : p.split(QLatin1Char('/')))
        if (part.isEmpty() || part == QLatin1String("..") || part == QLatin1String("."))
            return false;
    for (QChar c : p)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            return false;
    return true;
}

bool safePageId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]{1,100}$"));
    return re.match(id).hasMatch() && !id.contains(QLatin1String(".."));
}

// The note for keys that kept their label and picture but lost their action. `why` is an internal id (see Imported::skipped); each
// reason is a sentence of its own so that it can be translated whole.
QString skippedNote(const QString &why, int count)
{
    if (why == QLatin1String("web"))
        return i18n("Keys that use a web address KDeck will not open (%1) keep their label and picture but have no action.", count);
    if (why == QLatin1String("key"))
        return i18n("Keys that use a key KDeck does not have (%1) keep their label and picture but have no action.", count);
    if (why == QLatin1String("text"))
        return i18n("Keys that type text KDeck cannot type (%1) keep their label and picture but have no action.", count);
    if (why == QLatin1String("program"))
        return i18n("Keys that open a program that is not installed here (%1) keep their label and picture but have no action.", count);
    return i18n("Keys that do something KDeck does not have (%1) keep their label and picture but have no action.", count);
}

QString cleanText(const QString &s, int max)
{
    QString out;
    for (QChar c : s.trimmed())
        out.append(c.unicode() < 0x20 || c.unicode() == 0x7f ? QLatin1Char(' ') : c);
    return out.simplified().left(max);
}

QString keyName(const QString &token)
{
    static const QHash<QString, QString> names = [] {
        QHash<QString, QString> m;
        auto add = [&m](std::initializer_list<const char *> from, const char *to) {
            for (const char *f : from)
                m.insert(QString::fromUtf8(f), QString::fromUtf8(to));
        };
        add({"ctrl", "control", "ctl", "l-ctrl", "r-ctrl", "lctrl", "rctrl", "left ctrl", "right ctrl"}, "ctrl");
        add({"alt", "l-alt", "r-alt", "lalt", "ralt", "left alt", "right alt"}, "alt");
        add({"shift", "l-shift", "r-shift", "lshift", "rshift", "left shift", "right shift"}, "shift");
        add({"win", "windows", "meta", "super", "cmd", "command", "l-win", "r-win", "lwin", "rwin"}, "meta");
        add({"enter", "return", "回车", "numpad enter", "numpad return", "numpad 回车", "num enter"}, "enter");
        add({"esc", "escape"}, "esc");
        add({"tab"}, "tab");
        add({"space", "spacebar", "空格"}, "space");
        add({"backspace", "退格"}, "backspace");
        add({"delete", "del", "删除"}, "delete");
        add({"insert", "ins", "插入"}, "insert");
        add({"home"}, "home");
        add({"end"}, "end");
        add({"pageup", "page up", "pgup"}, "pageup");
        add({"pagedown", "page down", "pgdn"}, "pagedown");
        for (const char *d : {"up", "down", "left", "right"})
            m.insert(QString::fromUtf8(d), QString::fromUtf8(d));
        add({"print", "prtsc", "printscreen", "print screen"}, "print");
        add({"-"}, "minus");
        add({"="}, "equal");
        add({","}, "comma");
        add({"."}, "dot");
        add({"/"}, "slash");
        add({";"}, "semicolon");
        add({"'"}, "apostrophe");
        add({"`"}, "grave");
        add({"["}, "leftbrace");
        add({"]"}, "rightbrace");
        add({"\\"}, "backslash");
        return m;
    }();
    const QString t = token.trimmed().toLower();
    if (const auto it = names.constFind(t); it != names.constEnd())
        return *it;
    static const QRegularExpression single(QStringLiteral("^[a-z0-9]$"));
    static const QRegularExpression fkey(QStringLiteral("^f([1-9]|1[0-9]|2[0-4])$"));
    if (single.match(t).hasMatch() || fkey.match(t).hasMatch())
        return t;
    return {};
}

// What one page needs to know while it is read, and what the whole import keeps.
struct Importer {
    ZipReader &z;
    const IconStore &icons;
    StudioImportResult &r;
    QTemporaryDir tmp;
    QHash<QString, QString> pictureCache; // archive entry -> stored picture ("" = unusable)
    QMap<QString, int> skipped;           // why a key was left without an action (an id: web, key, text, program, other) -> how many
    int texts = 0, textsEnterLeftOff = 0, textsWithBreaks = 0;
    QStringList appsStarted, programsWithoutApp; // desktop ids used; names of the programs that have no installed match
    int programsStarted = 0; // keys that now start an installed application
    std::optional<QVariantList> installed;      // AppCatalog::list(), read the first time it is needed
    int hotkeys = 0, websites = 0, missingPictures = 0, badPictures = 0, outOfGrid = 0, danglingFolders = 0, beyondLimit = 0;
    int picturesCounter = 0;
    QStringList unknownKeys;

    Importer(ZipReader &zip, const IconStore &store, StudioImportResult &result)
        : z(zip)
        , icons(store)
        , r(result)
    {
    }

    // The stored 196x196 PNG for a picture in the archive, or an empty string.
    QString picture(const QString &entry)
    {
        if (const auto it = pictureCache.constFind(entry); it != pictureCache.constEnd())
            return *it;
        QString stored;
        if (!z.contains(entry)) {
            ++missingPictures;
        } else if (z.size(entry) > StudioImport::MaxPictureSize) {
            ++badPictures;
        } else {
            QByteArray data = z.read(entry);
            QBuffer buf(&data);
            buf.open(QIODevice::ReadOnly);
            const QByteArray format = QImageReader::imageFormat(&buf);
            QImage img;
            if (!data.isEmpty() && allowedFormat(format)) {
                buf.seek(0);
                QImageReader reader(&buf, format);
                reader.setAllocationLimit(64); // MB
                const QSize size = reader.size();
                if (size.isValid() && size.width() <= StudioImport::MaxPicturePixels && size.height() <= StudioImport::MaxPicturePixels)
                    img = reader.read();
            }
            if (img.isNull() || !tmp.isValid()) {
                ++badPictures;
            } else {
                // Re-encoded as PNG into a file whose name is ours, so that nothing but PNG ever reaches the icon store.
                const QString path = tmp.filePath(QStringLiteral("p%1.png").arg(picturesCounter++));
                if (img.save(path, "PNG"))
                    stored = icons.import(path);
                if (stored.isEmpty())
                    ++badPictures;
            }
        }
        pictureCache.insert(entry, stored);
        return stored;
    }
};

} // namespace

StudioImport::StudioImport(const IconStore &icons, const AppCatalog &apps)
    : m_icons(icons)
    , m_apps(apps)
{
}

// --- translations -------------------------------------------------------------------------------
QString StudioImport::hotkeyToKeyText(const QString &hotkey)
{
    const QString h = hotkey.trimmed();
    if (h.isEmpty() || h.size() > 100)
        return {};
    QStringList out;
    for (const QString &part : h.split(QLatin1Char('+'))) {
        const QString name = keyName(part);
        if (name.isEmpty())
            return {};
        if (!out.contains(name))
            out << name;
    }
    const QString text = out.join(QLatin1Char('+'));
    return Action::keyTextProblem(text).isEmpty() ? text : QString();
}

QString StudioImport::multimediaToKeyText(const QString &name)
{
    static const QHash<QString, QString> table = {
        {QStringLiteral("volumn_down"), QStringLiteral("volumedown")}, {QStringLiteral("volume_down"), QStringLiteral("volumedown")},
        {QStringLiteral("volumn_up"), QStringLiteral("volumeup")},     {QStringLiteral("volume_up"), QStringLiteral("volumeup")},
        {QStringLiteral("volumn_mute"), QStringLiteral("mute")},       {QStringLiteral("volume_mute"), QStringLiteral("mute")},
        {QStringLiteral("mute"), QStringLiteral("mute")},
        {QStringLiteral("play_pause"), QStringLiteral("playpause")},   {QStringLiteral("playpause"), QStringLiteral("playpause")},
        {QStringLiteral("next_track"), QStringLiteral("nextsong")},    {QStringLiteral("next"), QStringLiteral("nextsong")},
        {QStringLiteral("prev_track"), QStringLiteral("previoussong")}, {QStringLiteral("previous_track"), QStringLiteral("previoussong")},
        {QStringLiteral("prev"), QStringLiteral("previoussong")},      {QStringLiteral("previous"), QStringLiteral("previoussong")},
        {QStringLiteral("stop"), QStringLiteral("stopcd")},
    };
    QString n = name.trimmed().toLower();
    n.replace(QLatin1Char(' '), QLatin1Char('_')).replace(QLatin1Char('-'), QLatin1Char('_'));
    return table.value(n);
}

std::optional<Action> StudioImport::websiteAction(const QString &address)
{
    if (!Action::isWebAddress(address))
        return std::nullopt;
    return Action::fromOpenTarget(address);
}

QString StudioImport::windowsProgramName(const QString &path)
{
    QString s = path.trimmed();
    s = s.mid(std::max(s.lastIndexOf(QLatin1Char('\\')), s.lastIndexOf(QLatin1Char('/'))) + 1);
    for (const char *ext : {".exe", ".lnk", ".bat", ".cmd", ".msc"})
        if (s.endsWith(QLatin1String(ext), Qt::CaseInsensitive)) {
            s.chop(int(strlen(ext)));
            break;
        }
    return s.trimmed().toLower();
}

QString StudioImport::installedAppFor(const QString &programName, const QVariantList &installed)
{
    static const QHash<QString, QStringList> table = [] {
        QHash<QString, QStringList> t;
        auto add = [&t](std::initializer_list<const char *> names, std::initializer_list<const char *> ids) {
            QStringList list;
            for (const char *i : ids)
                list << QString::fromLatin1(i);
            for (const char *n : names)
                t.insert(QString::fromLatin1(n), list);
        };
        add({"firefox"}, {"firefox", "org.mozilla.firefox", "firefox-esr"});
        add({"chrome", "googlechrome"}, {"google-chrome", "google-chrome-stable", "com.google.Chrome", "chromium", "org.chromium.Chromium"});
        add({"edge", "msedge", "microsoftedge"}, {"microsoft-edge", "microsoft-edge-stable", "microsoft-edge-beta", "microsoft-edge-dev"});
        add({"brave"}, {"brave-browser", "com.brave.Browser"});
        add({"notepad", "notepad++"}, {"org.kde.kate", "org.kde.kwrite", "org.gnome.TextEditor", "org.gnome.gedit", "gedit", "mousepad"});
        add({"calc", "calculator"}, {"org.kde.kcalc", "org.gnome.Calculator", "gnome-calculator"});
        add({"taskmgr"}, {"org.kde.plasma-systemmonitor", "org.kde.ksysguard", "org.gnome.SystemMonitor", "gnome-system-monitor"});
        add({"explorer"}, {"org.kde.dolphin", "org.gnome.Nautilus", "nemo", "thunar"});
        add({"cmd", "powershell", "pwsh", "wt", "windowsterminal"}, {"org.kde.konsole", "org.gnome.Terminal", "xfce4-terminal", "kitty", "Alacritty"});
        add({"mspaint", "paint"}, {"org.kde.kolourpaint", "org.kde.krita", "org.gimp.GIMP"});
        add({"winword"}, {"libreoffice-writer", "org.libreoffice.LibreOffice.writer"});
        add({"excel"}, {"libreoffice-calc", "org.libreoffice.LibreOffice.calc"});
        add({"powerpnt"}, {"libreoffice-impress", "org.libreoffice.LibreOffice.impress"});
        add({"code"}, {"com.visualstudio.code", "code", "com.microsoft.VSCode", "code-oss", "com.visualstudio.code.oss"});
        add({"vlc"}, {"vlc", "org.videolan.VLC"});
        add({"spotify"}, {"spotify", "com.spotify.Client"});
        add({"slack"}, {"slack", "com.slack.Slack"});
        add({"discord"}, {"discord", "com.discordapp.Discord"});
        add({"steam"}, {"steam", "com.valvesoftware.Steam"});
        add({"obs", "obs64", "obs32"}, {"com.obsproject.Studio", "obs"});
        add({"telegram"}, {"org.telegram.desktop", "telegramdesktop"});
        add({"zoom"}, {"us.zoom.Zoom", "Zoom"});
        return t;
    }();
    const QString name = programName.trimmed().toLower();
    if (name.isEmpty())
        return {};
    QHash<QString, QString> byLowerId; // lower case id -> id as installed
    for (const QVariant &v : installed)
        byLowerId.insert(v.toMap().value(QStringLiteral("id")).toString().toLower(), v.toMap().value(QStringLiteral("id")).toString());
    for (const QString &candidate : table.value(name))
        if (const auto it = byLowerId.constFind(candidate.toLower()); it != byLowerId.constEnd())
            return *it;
    // Otherwise only an exact, unambiguous match: the generic names of web apps ("chrome-...-Default") must not be guessed at.
    QSet<QString> matches;
    for (const QVariant &v : installed) {
        const QVariantMap m = v.toMap();
        const QString id = m.value(QStringLiteral("id")).toString();
        const QString lowerId = id.toLower();
        const QString last = lowerId.mid(lowerId.lastIndexOf(QLatin1Char('.')) + 1);
        if (lowerId == name || last == name || m.value(QStringLiteral("name")).toString().toLower() == name)
            matches.insert(id);
    }
    return matches.size() == 1 ? *matches.cbegin() : QString();
}

// --- the import ---------------------------------------------------------------------------------
StudioImportResult StudioImport::fromFile(const QString &path) const
{
    StudioImportResult r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        r.error = i18n("Could not open the file: %1", f.errorString());
        return r;
    }
    if (f.size() > MaxFileSize) {
        r.error = i18n("The file is too large to be a profile.");
        return r;
    }
    return fromBytes(f.readAll());
}

StudioImportResult StudioImport::fromBytes(const QByteArray &bytes) const
{
    StudioImportResult r;
    auto fail = [&r](const QString &why) {
        r.error = why;
        r.profile = DeckProfile();
        return r;
    };
    ZipReader z(bytes);
    if (!z.ok())
        return fail(i18n("This is not a Studio profile: %1.", z.error()));

    // The manifest is at the top of the archive or inside the single folder that holds everything.
    QString prefix;
    int roots = 0;
    for (const QString &name : z.names()) {
        if (name == QLatin1String("manifest.json")) {
            prefix.clear();
            ++roots;
        } else if (name.endsWith(QLatin1String("/manifest.json")) && name.count(QLatin1Char('/')) == 1) {
            prefix = name.left(name.size() - int(sizeof("manifest.json") - 1));
            ++roots;
        }
    }
    if (roots != 1)
        return fail(i18n("This is not a Studio profile: the archive does not have a single manifest."));

    QString err;
    auto readJson = [&](const QString &entry) -> QJsonObject {
        if (z.size(entry) > 4 * 1024 * 1024)
            return {};
        const QByteArray data = z.read(entry, &err);
        const QJsonDocument doc = QJsonDocument::fromJson(data);
        return doc.isObject() ? doc.object() : QJsonObject();
    };
    const QJsonObject top = readJson(prefix + QStringLiteral("manifest.json"));
    if (top.isEmpty())
        return fail(i18n("This is not a Studio profile: its manifest cannot be read."));

    const QJsonValue device = top.value(QStringLiteral("Device"));
    if (device.isObject()) {
        const QString model = device.toObject().value(QStringLiteral("Model")).toString();
        if (!model.isEmpty() && !model.startsWith(QLatin1String("D200"), Qt::CaseInsensitive)) {
            QString shown;
            for (QChar c : model.left(30))
                shown.append(c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ? c : QLatin1Char('?'));
            return fail(i18n("This profile was made for the %1, whose keys are laid out differently. Only D200 profiles can be imported.", shown));
        }
    }
    r.profileName = cleanText(top.value(QStringLiteral("Name")).toString(), 80);

    const QJsonValue pagesValue = top.value(QStringLiteral("Pages"));
    if (!pagesValue.isObject() || !pagesValue.toObject().value(QStringLiteral("Pages")).isArray())
        return fail(i18n("This is not a Studio profile: it lists no pages."));

    Importer im(z, m_icons, r);
    struct Queued {
        QString uuid;
        QString label; // for a folder: the label of the key that opens it
        bool folder = false;
    };
    QList<Queued> queue;
    QSet<QString> seen;
    QHash<QString, QString> ourId; // the file's page id -> ours
    QSet<QString> taken;
    auto newId = [&taken]() {
        QString id;
        do {
            id = QStringLiteral("i") + QUuid::createUuid().toString(QUuid::Id128).left(8);
        } while (taken.contains(id));
        taken.insert(id);
        return id;
    };
    auto pagePrefix = [&](const QString &uuid) { return prefix + QStringLiteral("Profiles/") + uuid + QLatin1Char('/'); };
    auto pageExists = [&](const QString &uuid) { return safePageId(uuid) && z.contains(pagePrefix(uuid) + QStringLiteral("manifest.json")); };

    int skippedListed = 0;
    for (const QJsonValue &v : pagesValue.toObject().value(QStringLiteral("Pages")).toArray()) {
        const QString uuid = v.toString();
        if (!pageExists(uuid) || seen.contains(uuid)) {
            ++skippedListed;
            continue;
        }
        if (queue.size() >= StudioImport::MaxPages) {
            ++im.beyondLimit;
            continue;
        }
        seen.insert(uuid);
        ourId.insert(uuid, newId());
        queue.append({uuid, {}, false});
    }
    if (queue.isEmpty())
        return fail(i18n("This is not a Studio profile: none of its pages can be found."));
    if (skippedListed)
        r.notes << i18n("Pages the file lists but does not contain: %1.", skippedListed);

    static const QRegularExpression slot(QStringLiteral("^(\\d{1,2})_(\\d{1,2})$"));
    int topLevel = 0, folders = 0;
    for (int qi = 0; qi < queue.size(); ++qi) {
        const Queued item = queue[qi];
        const QString base = pagePrefix(item.uuid);
        const QJsonObject manifest = readJson(base + QStringLiteral("manifest.json"));
        DeckPage page;
        page.id = ourId.value(item.uuid);
        page.folder = item.folder; // reached by a folder key: the page keys step over it
        const QString given = cleanText(manifest.value(QStringLiteral("Name")).toString(), 40);
        if (!given.isEmpty())
            page.name = given;
        else if (item.folder)
            page.name = item.label.isEmpty() ? i18n("Folder %1", ++folders) : item.label;
        else
            page.name = i18n("Page %1", ++topLevel);

        QJsonObject actions;
        for (const QJsonValue &c : manifest.value(QStringLiteral("Controllers")).toArray()) {
            const QJsonObject co = c.toObject();
            if (co.value(QStringLiteral("Type")).toString().compare(QLatin1String("Keypad"), Qt::CaseInsensitive) == 0) {
                actions = co.value(QStringLiteral("Actions")).toObject();
                break;
            }
        }
        struct Slot {
            int index;
            QJsonObject action;
        };
        QList<Slot> slots;
        for (auto it = actions.constBegin(); it != actions.constEnd(); ++it) {
            const auto m = slot.match(it.key());
            if (!m.hasMatch() || !it.value().isObject() || it.value().toObject().isEmpty())
                continue;
            const int col = m.captured(1).toInt(), row = m.captured(2).toInt();
            if (col > 4 || row > 2 || (col == 4 && row == 2)) {
                ++im.outOfGrid;
                continue;
            }
            slots.append({row * 5 + col, it.value().toObject()});
        }
        std::sort(slots.begin(), slots.end(), [](const Slot &a, const Slot &b) { return a.index < b.index; });

        for (const Slot &s : slots) {
            DeckKeySpec key;
            key.index = s.index;
            const QJsonArray views = s.action.value(QStringLiteral("ViewParam")).toArray();
            const QJsonObject view = views.isEmpty() ? QJsonObject() : views.first().toObject();
            key.text = cleanText(view.value(QStringLiteral("Text")).toString(), StudioImport::MaxLabel);
            if (key.index != 13) { // the wide cell takes no picture
                for (const char *field : {"Icon", "IconDef"}) {
                    const QString p = view.value(QLatin1String(field)).toString();
                    if (p.isEmpty())
                        continue;
                    if (!safeRelativePath(p))
                        continue;
                    key.iconPath = im.picture(base + p);
                    if (!key.iconPath.isEmpty())
                        break;
                }
            }

            QString type = s.action.value(QStringLiteral("Action")).toString();
            if (type.startsWith(ActionPrefix))
                type = type.mid(ActionPrefix.size());
            const QJsonObject param = s.action.value(QStringLiteral("ActionParam")).toObject();
            if (type == QLatin1String("page.next") || type == QLatin1String("page.prev") || type == QLatin1String("page.back")) {
                NavAction n;
                n.op = type == QLatin1String("page.next") ? NavAction::Next : type == QLatin1String("page.prev") ? NavAction::Prev : NavAction::Back;
                key.nav = n;
            } else if (type == QLatin1String("page.folder")) {
                const QString target = param.value(QStringLiteral("ProfileUUID")).toString();
                if (!ourId.contains(target) && pageExists(target)) {
                    if (queue.size() < StudioImport::MaxPages) {
                        seen.insert(target);
                        ourId.insert(target, newId());
                        queue.append({target, key.text, true});
                    } else {
                        ++im.beyondLimit;
                    }
                }
                if (ourId.contains(target)) {
                    NavAction n;
                    n.op = NavAction::Folder;
                    n.page = ourId.value(target);
                    key.nav = n;
                } else {
                    ++im.danglingFolders;
                }
            } else if (type == QLatin1String("system.website")) {
                if (const auto a = StudioImport::websiteAction(param.value(QStringLiteral("Url")).toString())) {
                    key.action = *a;
                    ++im.websites;
                } else {
                    im.skipped[QStringLiteral("web")]++;
                }
            } else if (type == QLatin1String("system.hotkey") || type == QLatin1String("system.multimedia")) {
                const QString raw = param.value(QStringLiteral("Hotkey")).toString();
                const QString text = type == QLatin1String("system.hotkey") ? StudioImport::hotkeyToKeyText(raw) : StudioImport::multimediaToKeyText(raw);
                if (const auto a = text.isEmpty() ? std::nullopt : Action::fromKeyText(text, false)) {
                    key.action = *a;
                    ++im.hotkeys;
                } else if (!raw.isEmpty()) {
                    im.skipped[QStringLiteral("key")]++;
                }
            } else if (type == QLatin1String("system.text")) {
                // The text exactly as it is (spaces and all). The file's "press Enter afterwards" is never imported, and a text with
                // a line break is not imported at all: pasted into a terminal, either would run something the file chose.
                const QJsonValue text = param.value(QStringLiteral("Text"));
                const QString raw = text.toString();
                if (!text.isString()) {
                    im.skipped[QStringLiteral("text")]++;
                } else if (raw.contains(QLatin1Char('\n')) || raw.contains(QLatin1Char('\r'))) {
                    ++im.textsWithBreaks;
                } else if (const auto a = Action::fromTypedText(raw, false)) {
                    key.action = *a;
                    ++im.texts;
                    const QJsonValue enter = param.value(QStringLiteral("Enter"));
                    if ((enter.isBool() && enter.toBool()) || (enter.isDouble() && enter.toDouble() != 0)
                        || (enter.isString() && (enter.toString() == QLatin1String("1") || enter.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)))
                        ++im.textsEnterLeftOff;
                } else {
                    im.skipped[QStringLiteral("text")]++;
                }
            } else if (type == QLatin1String("system.open")) {
                // The file names a Windows program (an executable's name): it becomes the matching installed application, started
                // with no arguments, or nothing. A web address is opened as one. A path to a file is never opened.
                const QString path = param.value(QStringLiteral("Path")).toString();
                if (const auto web = StudioImport::websiteAction(path)) {
                    key.action = *web;
                    ++im.websites;
                } else {
                    if (!im.installed)
                        im.installed = m_apps.list();
                    const QString name = StudioImport::windowsProgramName(path);
                    const QString app = StudioImport::installedAppFor(name, *im.installed);
                    if (const auto launch = app.isEmpty() ? std::nullopt : Action::fromLaunchId(app)) {
                        key.action = *launch;
                        ++im.programsStarted;
                        if (!im.appsStarted.contains(app))
                            im.appsStarted << app;
                    } else {
                        const QString program = StudioImport::windowsProgramName(path);
                        const QString shown = cleanText(program.isEmpty() ? path : program, 40);
                        if (!im.programsWithoutApp.contains(shown))
                            im.programsWithoutApp << shown;
                        im.skipped[QStringLiteral("program")]++;
                    }
                }
            } else if (!type.isEmpty()) {
                im.skipped[QStringLiteral("other")]++;
            }

            if (key.text.isEmpty() && key.iconPath.isEmpty() && !key.action && !key.nav)
                continue;
            page.keys.append(key);
            ++r.keys;
        }
        r.profile.pages.append(page);
    }

    r.pages = int(r.profile.pages.size());
    r.profile.start = r.profile.pages.first().id;
    r.profile.name.clear();

    // Notes: what the person importing should know.
    if (im.websites)
        r.notes << i18n("Website keys (%1) open their address with xdg-open.", im.websites);
    if (im.programsStarted)
        r.notes << i18n("Program keys (%1) now start the installed application that stands for the program: %2.", im.programsStarted, im.appsStarted.mid(0, 8).join(QStringLiteral(", ")) + (im.appsStarted.size() > 8 ? QStringLiteral(", …") : QString()));
    if (!im.programsWithoutApp.isEmpty())
        r.notes << i18n("Programs with no installed application to stand for them: %1.", im.programsWithoutApp.mid(0, 6).join(QStringLiteral(", ")) + (im.programsWithoutApp.size() > 6 ? QStringLiteral(", …") : QString()));
    if (im.texts)
        r.notes << i18n("Text keys (%1) type their text by pasting it through the clipboard (Klipper), so emoji and every layout work. Your clipboard is put back afterwards.", im.texts);
    if (im.textsEnterLeftOff)
        r.notes << i18n("Text keys that asked to press Enter afterwards (%1) do not: that is never imported, for safety. Turn it on for a key in its editor.", im.textsEnterLeftOff);
    if (im.textsWithBreaks)
        r.notes << i18n("Text keys with line breaks (%1) keep their label and picture but have no action: pasting a line break into a terminal would run it.", im.textsWithBreaks);
    if (im.hotkeys)
        r.notes << i18n("Keyboard shortcuts (%1) were copied as they are. Check that they mean the same on this desktop.", im.hotkeys);
    for (auto it = im.skipped.constBegin(); it != im.skipped.constEnd(); ++it)
        r.notes << skippedNote(it.key(), it.value());
    if (im.danglingFolders)
        r.notes << i18n("Folder keys (%1) point to pages that are not in the file, or beyond the limit of %2 pages, and do nothing.", im.danglingFolders, StudioImport::MaxPages);
    if (im.beyondLimit)
        r.notes << i18n("Only the first %1 pages were imported.", StudioImport::MaxPages);
    if (im.missingPictures)
        r.notes << i18n("Pictures the file names but does not contain: %1.", im.missingPictures);
    if (im.badPictures)
        r.notes << i18n("Pictures that could not be used (an unsupported kind, or too large): %1.", im.badPictures);
    if (im.outOfGrid)
        r.notes << i18n("Keys outside the D200's layout, left out: %1.", im.outOfGrid);

    // The result has to load like any saved profile, or nothing is imported.
    const auto check = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
    if (!check.ok())
        return fail(i18n("The profile could not be converted: %1", check.error));
    return r;
}
