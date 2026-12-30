// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "appcatalog.h"
#include "deckstore.h"
#include "iconstore.h"
#include "presetstore.h"
#include "studioimport.h"

#include <QAbstractListModel>
#include <QObject>
#include <optional>

class ProfileEditor;

// The pages of the profile, for a list: pageId, name, isStart, keyCount, isSelected, isFolder.
class PagesModel : public QAbstractListModel
{
    Q_OBJECT
public:
    explicit PagesModel(ProfileEditor *editor);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void refresh(); // what the rows say changed (name, selection, key count): the rows themselves stay
    void reset();   // pages were added, removed or moved

private:
    ProfileEditor *m_editor;
};

// The per-application rules, in the order they are tried: app, title, page (the id), pageName, appName and appIcon
// (what the catalog knows the application as; empty for an id it does not know).
class AppRulesModel : public QAbstractListModel
{
    Q_OBJECT
public:
    explicit AppRulesModel(ProfileEditor *editor);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void refresh(); // what the rows say changed (a page's name, a rule's text): the rows stay
    void reset();   // rules were added, removed or moved

private:
    ProfileEditor *m_editor;
};

// The 14 cells of the selected page (0..12 = keys, 13 = the large cell), always all of them, in index order:
// keyIndex, text, iconPath, kind, actionText, summary, hold, amount, target, isLarge, hasContent.
class KeysModel : public QAbstractListModel
{
    Q_OBJECT
public:
    explicit KeysModel(ProfileEditor *editor);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void refresh();            // another page, or a new profile
    void refreshKey(int index); // one cell changed

private:
    QString bindingSummary(const KeyBinding &binding) const; // "Next page", "Go to Games", what an action does ...
    ProfileEditor *m_editor;
};

// The working copy of the profile that the control panel edits. Nothing here touches the daemon or the disk:
// the panel feeds it the daemon's profile (setBase), edits it, and sends toJson() back when the user applies.
// Page ids belong to the program (generated, never typed); users only ever see and change names.
class ProfileEditor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *pages READ pages CONSTANT)
    Q_PROPERTY(QAbstractItemModel *keys READ keys CONSTANT)
    Q_PROPERTY(QAbstractItemModel *rules READ rules CONSTANT)
    Q_PROPERTY(QString selectedPage READ selectedPage WRITE selectPage NOTIFY selectedPageChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    // The daemon's profile changed (an edit of the file, another program) while we have unsaved edits.
    Q_PROPERTY(bool externalChange READ externalChange NOTIFY externalChangeChanged)
    Q_PROPERTY(QString startPage READ startPage NOTIFY settingsChanged)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY settingsChanged)
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY settingsChanged)
    // What the large cell shows: "background", "clock" (analog), "digital", "digital-weekday",
    // "digital-date", "digital-datetime" or "stats".
    Q_PROPERTY(QString largeCell READ largeCell WRITE setLargeCell NOTIFY settingsChanged)
    Q_PROPERTY(QString largeCellPicture READ largeCellPicture WRITE setLargeCellPicture NOTIFY settingsChanged)
    // A few words drawn into the picture, shown only when the large cell shows nothing else (mode "background").
    Q_PROPERTY(QString largeCellText READ largeCellText WRITE setLargeCellText NOTIFY settingsChanged)
    Q_PROPERTY(bool largeCellTwelveHour READ largeCellTwelveHour WRITE setLargeCellTwelveHour NOTIFY settingsChanged)
    Q_PROPERTY(QString fontName READ fontName WRITE setFontName NOTIFY settingsChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY settingsChanged)
    Q_PROPERTY(int largeCellLabelSize READ largeCellLabelSize WRITE setLargeCellLabelSize NOTIFY settingsChanged)
    Q_PROPERTY(int labelInset READ labelInset WRITE setLabelInset NOTIFY settingsChanged)
    // How the deck answers a press (the key is highlighted while held) and a page change (the new page arrives column by column).
    Q_PROPERTY(bool pressHighlight READ pressHighlight WRITE setPressHighlight NOTIFY settingsChanged)
    Q_PROPERTY(bool pageWipe READ pageWipe WRITE setPageWipe NOTIFY settingsChanged)
    Q_PROPERTY(int transitionMs READ transitionMs WRITE setTransitionMs NOTIFY settingsChanged)
    Q_PROPERTY(bool blankOnLock READ blankOnLock WRITE setBlankOnLock NOTIFY settingsChanged)
    Q_PROPERTY(int fontWeight READ fontWeight WRITE setFontWeight NOTIFY settingsChanged)
    Q_PROPERTY(int fontColor READ fontColor WRITE setFontColor NOTIFY settingsChanged)
    Q_PROPERTY(QString align READ align WRITE setAlign NOTIFY settingsChanged)
    Q_PROPERTY(bool showTitle READ showTitle WRITE setShowTitle NOTIFY settingsChanged)
public:
    explicit ProfileEditor(QObject *parent = nullptr);

    PagesModel *pages() { return &m_pages; }
    KeysModel *keys() { return &m_keys; }
    AppRulesModel *rules() { return &m_rules; }
    const DeckProfile &profile() const { return m_p; }
    QString toJson() const;

    QString selectedPage() const { return m_selected; }
    bool dirty() const { return !(m_p == m_base); }
    bool externalChange() const { return m_external; }
    QString startPage() const { return m_p.start; }
    int brightness() const { return m_p.brightness; }
    bool wrap() const { return m_p.wrap; }
    QString largeCell() const;
    QString largeCellPicture() const { return m_p.largeCellPicture; }
    QString largeCellText() const { return m_p.largeCellText; }
    bool largeCellTwelveHour() const { return m_p.largeCellTwelveHour; }
    QString fontName() const { return m_p.labelStyle.fontName; }
    int fontSize() const { return m_p.labelStyle.size; }
    int largeCellLabelSize() const { return m_p.largeCellLabelSize; }
    int labelInset() const { return m_p.labelInset; }
    bool pressHighlight() const { return m_p.feedback.press == Feedback::PressHighlight; }
    bool pageWipe() const { return m_p.feedback.transition == Feedback::TransitionWipe; }
    int transitionMs() const { return m_p.feedback.transitionMs; }
    bool blankOnLock() const { return m_p.feedback.blankOnLock; }
    void setBlankOnLock(bool on);
    int fontWeight() const { return m_p.labelStyle.weight; }
    int fontColor() const { return m_p.labelStyle.color; }
    QString align() const { return m_p.labelStyle.align; }
    bool showTitle() const { return m_p.labelStyle.showTitle; }

    // What the daemon has. Followed when we have no edits of our own, otherwise kept aside (externalChange).
    void setBase(const DeckProfile &base);
    // The current copy has been sent to the daemon: it is now the saved one.
    void markSaved();
    // Drop our edits and take the saved one.
    Q_INVOKABLE void revert();

    Q_INVOKABLE void selectPage(const QString &id);
    // Returns the new page's id, and selects it.
    Q_INVOKABLE QString addPage(const QString &name);
    Q_INVOKABLE bool renamePage(const QString &id, const QString &name);
    // Keys that opened the removed page lose that action. Returns how many did, or -1 if refused (the last page).
    Q_INVOKABLE int removePage(const QString &id);
    Q_INVOKABLE void movePage(int from, int to);
    Q_INVOKABLE bool setStartPage(const QString &id);
    // How many keys (on any page) jump to or open this page: what removing it would break.
    Q_INVOKABLE int pageReferences(const QString &id) const;
    Q_INVOKABLE int selectedPageRow() const;
    Q_INVOKABLE QString pageName(const QString &id) const;
    // A folder is reached from a key and skipped by the page-forward and page-back keys.
    Q_INVOKABLE bool pageIsFolder(const QString &id) const;
    Q_INVOKABLE bool setPageFolder(const QString &id, bool folder);
    Q_INVOKABLE int pageKeyCount(const QString &id) const; // keys that show or do something

    // The setters for keys return an explanation when they refuse, and an empty string when they worked.
    // Per-application pages: when a window that fits a rule is focused, the deck shows the rule's page. The first rule that
    // fits wins. app: the application's id (its desktop file name without ".desktop", or its window class), title: a part
    // of the window's title; either may be empty but not both. page: a page id; empty means the page being edited.
    // These return an explanation when they refuse (and change nothing), and an empty string when they worked.
    Q_INVOKABLE QString addRule(const QString &app, const QString &title, const QString &page);
    Q_INVOKABLE QString setRule(int row, const QString &app, const QString &title, const QString &page);
    // Changes only the application of a rule (what choosing from the installed applications does).
    Q_INVOKABLE QString setRuleApp(int row, const QString &app);
    Q_INVOKABLE void removeRule(int row);
    Q_INVOKABLE void moveRule(int from, int to);
    // The applications installed here, for choosing one: a list of {id, name, icon}.
    Q_INVOKABLE QVariantList installedApps() const;
    void setAppCatalog(const AppCatalog &catalog) { m_catalog = catalog; m_appInfo.reset(); }
    // What the catalog knows an id as ({name, icon}); empty for an unknown one. Read once, on first use.
    QVariantMap appInfo(const QString &id) const;

    // `look` is which look of the key the setter edits: 0 its own (the default), 1.. the ones added with addKeyLook. A key shows one look
    // at a time on the deck (see DeckKeySpec::looks); at most eight, none on the large cell.
    Q_INVOKABLE QString setKeyText(int index, const QString &text, int look = 0);
    Q_INVOKABLE QString setKeyIcon(int index, const QString &path, int look = 0);
    // Imports a picture the user chose (any format Qt reads) as a 196x196 PNG in the icon store and uses it.
    Q_INVOKABLE QString setKeyIconFromFile(int index, const QUrl &source, int look = 0);
    // The large cell's background, shared by every page: a stored 458x196 PNG, a theme icon ("theme:name"), or empty.
    Q_INVOKABLE void setLargeCellPicture(const QString &path);
    Q_INVOKABLE QString setLargeCellPictureFromFile(const QUrl &source);
    Q_INVOKABLE QString setLargeCellThemeIcon(const QString &spec);
    // An icon from the desktop's theme (written theme:name); fallbacks are separated by |, as in theme:chromium|internet-web-browser.
    Q_INVOKABLE QString setKeyThemeIcon(int index, const QString &spec, int look = 0);
    // Puts a badge (one of DeckStore::badgeNames, or "" for none) on a look, flashing or not. Only the extra looks (1..) have one: the key's own look
    // is the key as it is. A look with a badge and no words and no picture shows the key's own, with the badge on it. Clearing the badge stops the
    // flashing. The reason when it cannot be done.
    Q_INVOKABLE QString setKeyBadge(int index, int look, const QString &badge, bool blink = false);
    // Adds an empty look to the key and returns its number (1..7), or -1 when there is no room or the key cannot have looks.
    Q_INVOKABLE int addKeyLook(int index);
    // Removes a look; the ones after it close up, and removing the key's own look (0) lets the next one take its place. Taking the last
    // extra look away also turns the cycling off. The reason when it cannot be done.
    Q_INVOKABLE QString removeKeyLook(int index, int look);
    // Pressing the key moves on to its next look. Needs another look to move to.
    Q_INVOKABLE QString setKeyCycle(int index, bool cycle);
    void setIconStore(const IconStore &store) { m_icons = store; }

    // Ready-made profiles: a list of {id, name, description}, and loading one. Loading replaces the pages, the start
    // page and the wrap setting, and keeps the user's brightness, label style, large-cell mode, picture and hour
    // format; it is an unsaved edit like any other
    // (Reset takes it back, Apply sends it). Returns an explanation when it cannot.
    void setPresetStore(const PresetStore &store) { m_presets = store; }
    Q_INVOKABLE QVariantList presets() const;
    Q_INVOKABLE QString loadPreset(const QString &id);
    // Adds the pages of a ready-made profile after the ones that are there. Nothing else of the profile changes: not the settings, not the page
    // shown first, not the rules, and the profile's own name and settings are not copied. A page whose id is taken gets another one ("a-2"), and
    // the links between the new pages follow it. The first new page is selected. An unsaved edit, like the others. Returns why not.
    // With `keyOnFirstPage` a key that opens the profile (its first page) as a folder is put on the page shown first, on its first free key, and
    // that page is made a folder with a way back: keys that go back on the first free small key (the bottom left one if it is free) and on
    // the large cell, unless the page has a way back of its own. If there is no room for the keys nothing changes and the reason is returned.
    Q_INVOKABLE QString addPreset(const QString &id, bool keyOnFirstPage = false);
    // Brings a layout exported from Ulanzi Studio across (see StudioImport). Like a preset it replaces the pages and the start
    // page, keeps the user's look, drops the per-application rules (they name pages that are gone), and is an unsaved edit.
    // Returns {ok, error, notes (what could not be carried over), pages, keys, name}; on failure nothing changes.
    Q_INVOKABLE QVariantMap importStudioProfile(const QUrl &file);
    // kind: none, keys, click, scroll, run, macro, notify, open, launch, next, prev, back, goto, folder, and the OBS Studio ones
    // obs-record, obs-stream, obs-virtualcam, obs-studiomode (no text), obs-scene and obs-mute (text: the scene or input name, as in OBS).
    // (Typed text has setKeyTypeAction.)
    //   text for open: a web address or a path; for launch: an application's desktop id.
    //   text: the combination (keys), left/middle/right (click), up/down/left/right (scroll), the command (run),
    //   the steps (macro), "Title | body" (notify) or the page id (goto, folder). hold: keep it down while the key is held. amount: scroll notches.
    // `slot` is the way of pressing the key: 0 the normal press (the default), 1 held for a while, 2 pressed twice. The second and
    // third take the same kinds of action as the first but never a hold, and a key that has either acts when it comes UP, so it
    // cannot hold its own action either (the reason is the returned text). The large cell takes none.
    Q_INVOKABLE QString setKeyAction(int index, const QString &kind, const QString &text, bool hold, int amount, int slot = 0);
    // The OBS Studio kinds (obs-record, obs-scene, obs-source ...): `name` is the scene, input, transition, collection, profile or source
    // (the kinds that take one), and `scene` the scene a source is in (only obs-source takes it). `slot` as for setKeyAction. Returns the
    // reason when it refuses. keyObsScene reads the scene back.
    Q_INVOKABLE QString setKeyObsAction(int index, const QString &kind, const QString &name, const QString &scene, int slot = 0);
    Q_INVOKABLE QString keyObsScene(int index, int slot = 0) const;
    // Typed text, which has more to it than the other kinds: the text (any characters; it is pasted through the clipboard), whether to
    // press Enter afterwards, and the shortcut that pastes in the target program ("ctrl+v", or empty for that; "ctrl+shift+v" in
    // terminals). Returns an explanation when it refuses, and an empty string when it worked.
    Q_INVOKABLE QString setKeyTypeAction(int index, const QString &text, bool enter, const QString &paste, int slot = 0);
    Q_INVOKABLE bool keyTypeEnter(int index, int slot = 0) const;
    Q_INVOKABLE QString keyTypePaste(int index, int slot = 0) const; // "ctrl+v" for a key that is not a text key
    Q_INVOKABLE void clearKey(int index);
    // Swaps everything on two keys of the page being edited. The large cell is not a key, so an index
    // of 13 does nothing. Two empty slots do nothing either.
    Q_INVOKABLE void moveKey(int from, int to);

    void setBrightness(int percent);
    void setWrap(bool wrap);
    void setLargeCell(const QString &mode);
    void setLargeCellTwelveHour(bool twelveHour);
    void setFontName(const QString &name);
    void setFontSize(int size);
    void setLargeCellLabelSize(int size);
    void setLabelInset(int pixels);
    void setLargeCellText(const QString &text); // one line of at most 80 characters: the rest is cut
    void setPressHighlight(bool on);
    void setPageWipe(bool on);
    void setTransitionMs(int ms);
    void setFontWeight(int weight);
    void setFontColor(int rgb);
    void setAlign(const QString &align);
    void setShowTitle(bool show);

    // For the models.
    const DeckKeySpec *keySpec(int index) const; // on the selected page; null when there is nothing on it

Q_SIGNALS:
    void selectedPageChanged();
    void dirtyChanged();
    void externalChangeChanged();
    void settingsChanged();
    void profileChanged(); // any edit at all

private:
    DeckPage *selectedPageData();
    DeckKeySpec *keyForEdit(int index); // creates an empty entry when there is none
    QString lookProblem(int index, int look) const;
    QString storeBinding(int index, int slot, const KeyBinding &binding); // checks the rules of the ways of pressing, then stores
    void tidy();
    // After a change: models and signals. keyIndex: >= 0 one cell changed; -1 the cells of the selected page changed;
    // -2 only shared settings changed; -3 only page rows changed (a name, the start page).
    // pagesStructure: pages were added, removed or moved.
    void edited(int keyIndex = -1, bool pagesStructure = false);
    // The pages of `next` with everything that is the user's own (brightness, labels, large cell) taken from the current copy.
    DeckProfile keepingUsersLook(DeckProfile next) const;
    void adopt(const DeckProfile &next); // replaces the pages: selection, models and signals
    void follow(const DeckProfile &p);  // m_p = p, fix the selection, refresh everything
    void setExternal(bool on);

    DeckProfile m_p;
    DeckProfile m_base;
    QString m_selected;
    bool m_external = false;
    bool m_wasDirty = false;
    IconStore m_icons;
    PresetStore m_presets;
    AppCatalog m_catalog;
    mutable std::optional<QHash<QString, QVariantMap>> m_appInfo;
    PagesModel m_pages;
    KeysModel m_keys;
    AppRulesModel m_rules;
};
