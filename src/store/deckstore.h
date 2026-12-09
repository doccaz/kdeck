// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "action.h"
#include "d200client.h"

#include <QList>
#include <QString>
#include <QMap>
#include <optional>

// What the daemon puts on the device: brightness, label style and the current page.
// Stored as JSON v1 (default ~/.config/kdeck/deck.json). Icons are referenced by
// file path and read when the page is uploaded.
// A key that moves around the pages instead of acting on the desktop. The daemon handles these itself.
struct NavAction {
    enum Op { Next, Prev, Back, Goto, Folder };
    Op op = Next;
    QString page; // Goto and Folder only: the id of the target page
    bool operator==(const NavAction &o) const { return op == o.op && page == o.page; }
};

// What one way of pressing a key does: run an action or move the deck, never both. Empty = nothing.
struct KeyBinding {
    std::optional<Action> action;
    std::optional<NavAction> nav;
    bool isEmpty() const { return !action && !nav; }
    bool operator==(const KeyBinding &o) const { return action == o.action && nav == o.nav; }
};

// What a key looks like: its words and its picture. A key has one of its own and may have more (see DeckKeySpec::looks).
struct KeyFace {
    QString text;
    QString iconPath;
    bool operator==(const KeyFace &o) const { return text == o.text && iconPath == o.iconPath; }
};

struct DeckKeySpec {
    int index = 0;      // 0..12 = the keys, 13 = the large cell (its text is drawn into the picture; it still takes no icon)
    QString text;
    QString iconPath;   // PNG file, empty = no icon
    std::optional<Action> action; // what pressing the key does on the desktop
    std::optional<NavAction> nav; // or: where it takes the deck (never both; both are the "action" in the file)
    // The other ways to press it: held for a while, or twice in a row. Same kinds of thing as the normal press, but never a hold.
    // A key that has either acts on a normal press when it comes UP (and, with a double press, after a short wait), see KeyGestures.
    KeyBinding longPress;
    KeyBinding doublePress;
    // More looks than its own (text + iconPath is look 1): up to seven. Which one shows is runtime state, never written to the file
    // (DeckService keeps it). With `cycle`, pressing the key moves on to the next look, round to the first again.
    static constexpr int MaxExtraLooks = 7;
    QList<KeyFace> looks;
    bool cycle = false;
    int lookCount() const { return 1 + int(looks.size()); }
    // The key as the deck should show it for look `look` (0 = its own): that look's text and picture, everything else as it is. A look
    // that does not exist is the first. The result is a plain key (no looks of its own), which is all the display and the manager know.
    DeckKeySpec shownAs(int look) const
    {
        DeckKeySpec k = *this;
        if (look > 0 && look <= int(looks.size())) {
            k.text = looks[look - 1].text;
            k.iconPath = looks[look - 1].iconPath;
        }
        k.looks.clear();
        k.cycle = false;
        return k;
    }
    bool operator==(const DeckKeySpec &o) const
    {
        return index == o.index && text == o.text && iconPath == o.iconPath && action == o.action && nav == o.nav
            && longPress == o.longPress && doublePress == o.doublePress && looks == o.looks && cycle == o.cycle;
    }
};

// How the deck answers a press and a page change. Both are on by default; each is drawn by the host (the deck's own keycap
// movement is physical), using single-key updates the deck takes about 28 of a second without loss.
struct Feedback {
    enum PressStyle { PressNone, PressHighlight };
    enum TransitionStyle { TransitionNone, TransitionWipe };
    static constexpr int MinTransitionMs = 30;
    static constexpr int MaxTransitionMs = 400;
    static constexpr int DefaultTransitionMs = 100; // 120 ms was measured clean on the deck; the person asked for a little faster
    PressStyle press = PressHighlight;          // the key is highlighted while it is held
    TransitionStyle transition = TransitionWipe; // a new page arrives column by column
    int transitionMs = DefaultTransitionMs;      // between the columns of a wipe
    bool operator==(const Feedback &o) const { return press == o.press && transition == o.transition && transitionMs == o.transitionMs; }
};

struct DeckSettings {
    int brightness = 86; // the Windows app's default
    D200::LabelStyle labelStyle;
    // What the large cell shows over its picture: an analog clock, a digital clock, the load, or nothing.
    D200::SmallWindow::Mode largeCell = D200::SmallWindow::Clock;
    // The 458x196 picture behind every mode (a file or "theme:name"). Empty is plain black, so a clock stays readable.
    // largeCellText is a caption drawn into that picture only when the cell shows nothing else.
    QString largeCellPicture;
    QString largeCellText;
    // Digital clock layouts only. The packet still carries a 24-hour time; this picks the 12H or 24H marker.
    bool largeCellTwelveHour = false;
    // Pixel size of the label drawn into the large cell. The key size (labelStyle.size) is the deck's own scale,
    // and 10 of those is only a few pixels once we paint this cell ourselves.
    int largeCellLabelSize = 32;
    // Clear pixels under every label. The deck draws key text on the bottom edge and has no spacing of its own,
    // so the labels are painted into the pictures. 16 is the gap the large cell already used.
    int labelInset = 16;
    Feedback feedback; // not part of what a page shows: changing it uploads nothing
    QList<DeckKeySpec> page;
    // Page order matters (it is the upload order), label style compares by what is sent to the device.
    bool operator==(const DeckSettings &o) const
    {
        return brightness == o.brightness && labelStyle.toJson() == o.labelStyle.toJson() && largeCell == o.largeCell
            && largeCellPicture == o.largeCellPicture && largeCellText == o.largeCellText && largeCellTwelveHour == o.largeCellTwelveHour
            && largeCellLabelSize == o.largeCellLabelSize && labelInset == o.labelInset && feedback == o.feedback && page == o.page;
    }
};

// The file's model: shared settings plus several pages. DeckSettings (above) is what the device shows at one moment.
struct DeckPage {
    QString id;   // unique, non-empty; what navigation refers to
    QString name; // for the user
    QList<DeckKeySpec> keys;
    // Reached from a key (a folder key, a go-to) rather than by paging: the page-forward and page-back keys step over it.
    bool folder = false;
    bool operator==(const DeckPage &o) const { return id == o.id && name == o.name && keys == o.keys && folder == o.folder; }
};

// "When this window is focused, show this page." Matched in order, the first rule that fits wins.
// app: the window's desktop file name or its window class (case-insensitive, either); title: a part of the window's title
// (case-insensitive), for web apps that are all one browser. Both set means both must fit. At least one must be set.
struct AppRule {
    QString app;
    QString title;
    QString page; // a page id of the profile
    bool operator==(const AppRule &o) const { return app == o.app && title == o.title && page == o.page; }
};

struct DeckProfile {
    int brightness = 86;
    D200::LabelStyle labelStyle;
    QList<DeckPage> pages; // never empty once parsed
    D200::SmallWindow::Mode largeCell = D200::SmallWindow::Clock;
    QString largeCellPicture; // see DeckSettings
    QString largeCellText;
    bool largeCellTwelveHour = false; // see DeckSettings
    int largeCellLabelSize = 32; // see DeckSettings
    int labelInset = 16;          // see DeckSettings
    Feedback feedback;            // see DeckSettings
    QString start;         // the id of the page shown first
    QString name;          // optional: what a preset is called
    QString description;   // optional: what a preset is for
    bool wrap = false;     // do next/prev go round the ends? (otherwise they stop there)
    QList<AppRule> apps;   // per-application pages, see AppRule; written only when there are any
    bool operator==(const DeckProfile &o) const
    {
        return brightness == o.brightness && labelStyle.toJson() == o.labelStyle.toJson() && largeCell == o.largeCell && largeCellPicture == o.largeCellPicture
            && largeCellText == o.largeCellText && largeCellTwelveHour == o.largeCellTwelveHour && largeCellLabelSize == o.largeCellLabelSize
            && labelInset == o.labelInset && feedback == o.feedback && pages == o.pages && start == o.start
            && wrap == o.wrap && apps == o.apps && name == o.name && description == o.description;
    }
    const DeckPage *page(const QString &id) const;
    // The shared values plus one page's keys: what the manager and the action engine work with. An unknown id gives no keys.
    DeckSettings settingsFor(const QString &pageId) const;
};

namespace DeckStore {

constexpr int MaxKeyIndex = 13; // the large cell
constexpr int MaxAppRules = 64;
constexpr int MaxAppRuleText = 200; // app and title

struct LoadResult {
    DeckSettings settings;
    QString error; // empty on success; a missing file is not an error (defaults are returned)
    bool ok() const { return error.isEmpty(); }
};

struct ProfileResult {
    DeckProfile profile;
    QString error; // empty on success
    bool ok() const { return error.isEmpty(); }
};

// Version 2 (pages) and version 1 (a single "page" array, read as one page with the id "main").
// Always written as version 2.
ProfileResult parseProfile(const QByteArray &json);
QByteArray serializeProfile(const DeckProfile &profile);
// One empty page with the id "main".
DeckProfile defaultProfile();
// The first rule that fits a focused window, or nullptr. `desktopFile` and `windowClass` are what KWin reports (either may be
// empty); both are compared case-insensitively against the rule's app, with a trailing ".desktop" ignored. The title only has
// to contain the rule's title (case-insensitive). A window that reports nothing at all matches nothing.
const AppRule *matchAppRule(const QList<AppRule> &rules, const QString &desktopFile, const QString &windowClass, const QString &caption);
// A missing file is not an error (the default profile is returned); an error names the file.
ProfileResult loadProfile(const QString &path);
// Atomic, creates the directory.
bool saveProfile(const QString &path, const DeckProfile &profile, QString *error = nullptr);

QString defaultPath();
// The same JSON as the file, for D-Bus and tests. `error` is empty on success.
LoadResult parse(const QByteArray &json);
QByteArray serialize(const DeckSettings &settings);
LoadResult load(const QString &path);
// Atomic (write to a temporary file, then rename).
bool save(const QString &path, const DeckSettings &settings, QString *error = nullptr);

struct PageResult {
    QList<D200::PageKey> keys;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

// The action of every key that has one.
ActionBindings bindingsFrom(const DeckSettings &settings);

// The keys that react to a long or a double press, each with all three of its bindings. A value, so that whoever holds it can tell
// by comparing that nothing it needs has changed (a brightness change, an edit of an ordinary key) and must not reset anything.
struct GestureSlots {
    KeyBinding normal, longPress, doublePress;
    bool operator==(const GestureSlots &o) const { return normal == o.normal && longPress == o.longPress && doublePress == o.doublePress; }
};
using GestureLayout = QMap<int, GestureSlots>;
GestureLayout gestureLayoutFrom(const DeckSettings &settings);
// Do the two settings put the same thing on the keys' displays? Actions do not count, and neither do keys that
// show nothing. A page upload is only needed when this is false.
bool samePageContent(const DeckSettings &a, const DeckSettings &b);

// The picture a key shows while it is held, made from the picture it shows now. An empty iconData means the key does not light up:
// it is the large cell, an empty key (plain black, no text) or a picture that cannot be read.
D200::PageKey pressedLook(const D200::PageKey &key);

// Does any of the 13 keys show something (text or icon)? Actions and the large cell do not count.
bool hasVisibleContent(const DeckSettings &settings);

// Reads the icon files. Icons must be PNG; each is stored in the zip under a name made from
// its content hash, so identical files share one entry and different files never collide.
// An upload MERGES into what the device already shows, so all 13 keys are always returned, in index order:
// a key that shows nothing becomes a blank (a black 196x196 PNG, no text) that replaces its old picture.
// The last entry is always the large cell (index 13): a plain black picture. Without one the deck draws its stored logo behind
// the clock and the stats, which makes them hard to read. Nothing configured on the large cell changes it.
PageResult toPageKeys(const DeckSettings &settings);

} // namespace DeckStore
