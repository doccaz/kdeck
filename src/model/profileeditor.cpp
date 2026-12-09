// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "profileeditor.h"

#include <QRegularExpression>
#include <QSize>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <linux/input-event-codes.h>

namespace {

enum PageRole { PageIdRole = Qt::UserRole + 1, NameRole, IsStartRole, KeyCountRole, IsSelectedRole, IsFolderRole };
enum RuleRole { RuleAppRole = Qt::UserRole + 1, RuleTitleRole, RulePageRole, RulePageNameRole, RuleAppNameRole, RuleAppIconRole };
enum KeyRole {
    IndexRole = Qt::UserRole + 1, TextRole, IconPathRole, KindRole, ActionTextRole, SummaryRole, HoldRole, AmountRole,
    TargetRole, IsLargeRole, HasContentRole
};

QString kindOf(const DeckKeySpec *k)
{
    if (!k)
        return QStringLiteral("none");
    if (k->nav) {
        switch (k->nav->op) {
        case NavAction::Next: return QStringLiteral("next");
        case NavAction::Prev: return QStringLiteral("prev");
        case NavAction::Back: return QStringLiteral("back");
        case NavAction::Goto: return QStringLiteral("goto");
        case NavAction::Folder: return QStringLiteral("folder");
        }
    }
    if (k->action) {
        switch (k->action->type) {
        case Action::Keys: return QStringLiteral("keys");
        case Action::Click: return QStringLiteral("click");
        case Action::Scroll: return QStringLiteral("scroll");
        case Action::Run: return QStringLiteral("run");
        case Action::Macro: return QStringLiteral("macro");
        case Action::Notify: return QStringLiteral("notify");
        case Action::Text: return QStringLiteral("text");
        case Action::Open: return QStringLiteral("open");
        case Action::Launch: return QStringLiteral("launch");
        }
    }
    return QStringLiteral("none");
}

QString actionTextOf(const DeckKeySpec *k)
{
    if (!k || !k->action)
        return {};
    const Action &a = *k->action;
    switch (a.type) {
    case Action::Keys: return a.keyText();
    case Action::Click:
        return a.mouseButton == BTN_RIGHT ? QStringLiteral("right") : a.mouseButton == BTN_MIDDLE ? QStringLiteral("middle") : QStringLiteral("left");
    case Action::Scroll:
        switch (a.scrollDirection) {
        case Action::ScrollDown: return QStringLiteral("down");
        case Action::ScrollLeft: return QStringLiteral("left");
        case Action::ScrollRight: return QStringLiteral("right");
        default: return QStringLiteral("up");
        }
    case Action::Run: return a.commandText();
    case Action::Macro: return a.macroText();
    case Action::Notify: return a.notifyText();
    case Action::Text: return a.typed;
    case Action::Open: return a.target;
    case Action::Launch: return a.target;
    }
    return {};
}

} // namespace

// --- PagesModel -------------------------------------------------------------------------------
PagesModel::PagesModel(ProfileEditor *editor)
    : QAbstractListModel(editor)
    , m_editor(editor)
{
}
int PagesModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_editor->profile().pages.size()); }
QHash<int, QByteArray> PagesModel::roleNames() const
{
    return {{PageIdRole, "pageId"}, {NameRole, "name"}, {IsStartRole, "isStart"}, {KeyCountRole, "keyCount"}, {IsSelectedRole, "isSelected"}, {IsFolderRole, "isFolder"}};
}
QVariant PagesModel::data(const QModelIndex &index, int role) const
{
    const auto &pages = m_editor->profile().pages;
    if (!index.isValid() || index.row() < 0 || index.row() >= pages.size())
        return {};
    const DeckPage &p = pages[index.row()];
    switch (role) {
    case PageIdRole: return p.id;
    case NameRole: return p.name;
    case IsStartRole: return p.id == m_editor->profile().start;
    case KeyCountRole: return int(p.keys.size());
    case IsSelectedRole: return p.id == m_editor->selectedPage();
    case IsFolderRole: return p.folder;
    }
    return {};
}
void PagesModel::refresh()
{
    const int n = rowCount();
    if (n > 0)
        Q_EMIT dataChanged(index(0), index(n - 1));
}
void PagesModel::reset()
{
    beginResetModel();
    endResetModel();
}

// --- AppRulesModel ----------------------------------------------------------------------------
AppRulesModel::AppRulesModel(ProfileEditor *editor)
    : QAbstractListModel(editor)
    , m_editor(editor)
{
}
int AppRulesModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_editor->profile().apps.size()); }
QHash<int, QByteArray> AppRulesModel::roleNames() const
{
    return {{RuleAppRole, "app"}, {RuleTitleRole, "title"}, {RulePageRole, "page"},
            {RulePageNameRole, "pageName"}, {RuleAppNameRole, "appName"}, {RuleAppIconRole, "appIcon"}};
}
QVariant AppRulesModel::data(const QModelIndex &index, int role) const
{
    const auto &rules = m_editor->profile().apps;
    if (!index.isValid() || index.row() < 0 || index.row() >= rules.size())
        return {};
    const AppRule &r = rules[index.row()];
    switch (role) {
    case RuleAppRole: return r.app;
    case RuleTitleRole: return r.title;
    case RulePageRole: return r.page;
    case RulePageNameRole: return m_editor->pageName(r.page);
    case RuleAppNameRole: return m_editor->appInfo(r.app).value(QStringLiteral("name"));
    case RuleAppIconRole: return m_editor->appInfo(r.app).value(QStringLiteral("icon"));
    }
    return {};
}
void AppRulesModel::refresh()
{
    const int n = rowCount();
    if (n > 0)
        Q_EMIT dataChanged(index(0), index(n - 1));
}
void AppRulesModel::reset()
{
    beginResetModel();
    endResetModel();
}

// --- KeysModel --------------------------------------------------------------------------------
KeysModel::KeysModel(ProfileEditor *editor)
    : QAbstractListModel(editor)
    , m_editor(editor)
{
}
int KeysModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : DeckStore::MaxKeyIndex + 1; }
QHash<int, QByteArray> KeysModel::roleNames() const
{
    return {{IndexRole, "keyIndex"}, {TextRole, "text"}, {IconPathRole, "iconPath"}, {KindRole, "kind"}, {ActionTextRole, "actionText"},
            {SummaryRole, "summary"}, {HoldRole, "hold"}, {AmountRole, "amount"}, {TargetRole, "target"}, {IsLargeRole, "isLarge"},
            {HasContentRole, "hasContent"}};
}
QVariant KeysModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() > DeckStore::MaxKeyIndex)
        return {};
    const int i = index.row();
    const DeckKeySpec *k = m_editor->keySpec(i);
    switch (role) {
    case IndexRole: return i;
    case TextRole: return k ? k->text : QString();
    case IconPathRole: return k ? k->iconPath : QString();
    case KindRole: return kindOf(k);
    case ActionTextRole: return actionTextOf(k);
    case HoldRole: return k && k->action && k->action->hold;
    case AmountRole: return k && k->action && k->action->type == Action::Scroll ? k->action->notches : 1;
    case TargetRole: return k && k->nav ? k->nav->page : QString();
    case IsLargeRole: return i == DeckStore::MaxKeyIndex;
    case HasContentRole: return k != nullptr;
    case SummaryRole: {
        if (!k)
            return QString();
        if (k->action)
            return k->action->summary();
        if (k->nav) {
            const DeckPage *target = k->nav->page.isEmpty() ? nullptr : m_editor->profile().page(k->nav->page);
            const QString name = target ? (target->name.isEmpty() ? target->id : target->name) : k->nav->page;
            switch (k->nav->op) {
            case NavAction::Next: return QStringLiteral("Next page");
            case NavAction::Prev: return QStringLiteral("Previous page");
            case NavAction::Back: return QStringLiteral("Back");
            case NavAction::Goto: return QStringLiteral("Go to %1").arg(name);
            case NavAction::Folder: return QStringLiteral("Open %1").arg(name);
            }
        }
        return QString();
    }
    }
    return {};
}
void KeysModel::refresh()
{
    beginResetModel();
    endResetModel();
}
void KeysModel::refreshKey(int index)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return;
    const QModelIndex i = createIndex(index, 0);
    Q_EMIT dataChanged(i, i);
}

// --- ProfileEditor ----------------------------------------------------------------------------
ProfileEditor::ProfileEditor(QObject *parent)
    : QObject(parent)
    , m_p(DeckStore::defaultProfile())
    , m_base(m_p)
    , m_selected(m_p.start)
    , m_pages(this)
    , m_keys(this)
    , m_rules(this)
{
}

QString ProfileEditor::toJson() const
{
    return QString::fromUtf8(DeckStore::serializeProfile(m_p));
}

const DeckKeySpec *ProfileEditor::keySpec(int index) const
{
    const DeckPage *page = m_p.page(m_selected);
    if (!page)
        return nullptr;
    for (const DeckKeySpec &k : page->keys)
        if (k.index == index)
            return &k;
    return nullptr;
}

DeckPage *ProfileEditor::selectedPageData()
{
    for (DeckPage &p : m_p.pages)
        if (p.id == m_selected)
            return &p;
    return nullptr;
}

DeckKeySpec *ProfileEditor::keyForEdit(int index)
{
    DeckPage *page = selectedPageData();
    if (!page)
        return nullptr;
    for (DeckKeySpec &k : page->keys)
        if (k.index == index)
            return &k;
    DeckKeySpec spec;
    spec.index = index;
    page->keys.append(spec);
    std::sort(page->keys.begin(), page->keys.end(), [](const DeckKeySpec &a, const DeckKeySpec &b) { return a.index < b.index; });
    for (DeckKeySpec &k : page->keys)
        if (k.index == index)
            return &k;
    return nullptr;
}

void ProfileEditor::tidy()
{
    for (DeckPage &p : m_p.pages)
        p.keys.removeIf([](const DeckKeySpec &k) { return k.text.isEmpty() && k.iconPath.isEmpty() && !k.action && !k.nav; });
}

void ProfileEditor::setExternal(bool on)
{
    if (m_external == on)
        return;
    m_external = on;
    Q_EMIT externalChangeChanged();
}

void ProfileEditor::edited(int keyIndex, bool pagesStructure)
{
    tidy();
    if (!dirty())
        setExternal(false); // our copy now equals the daemon's: nothing is in conflict
    if (keyIndex >= 0)
        m_keys.refreshKey(keyIndex);
    else if (keyIndex == -1)
        m_keys.refresh();
    if (pagesStructure) {
        m_pages.reset();
        m_rules.reset();
    } else {
        if (keyIndex != -2)
            m_pages.refresh();
        m_rules.refresh(); // a page may have been renamed
    }
    Q_EMIT profileChanged();
    const bool now = dirty();
    if (now != m_wasDirty) {
        m_wasDirty = now;
        Q_EMIT dirtyChanged();
    }
}

void ProfileEditor::follow(const DeckProfile &p)
{
    m_p = p;
    if (!m_p.page(m_selected)) {
        m_selected = m_p.start;
        Q_EMIT selectedPageChanged();
    }
    Q_EMIT settingsChanged();
    edited(-1, true);
}

void ProfileEditor::setBase(const DeckProfile &base)
{
    if (base == m_base)
        return; // nothing new (for example the daemon repeating what we sent)
    const bool clean = !dirty();
    m_base = base;
    if (clean) {
        follow(base);
    } else {
        setExternal(true);
        edited(-3); // dirty is measured against the new base; this also clears the flag when we already agree
    }
}

void ProfileEditor::markSaved()
{
    m_base = m_p;
    setExternal(false);
    edited(-2);
}

void ProfileEditor::revert()
{
    setExternal(false);
    follow(m_base);
}

void ProfileEditor::selectPage(const QString &id)
{
    if (id == m_selected || !m_p.page(id))
        return;
    m_selected = id;
    m_keys.refresh();
    m_pages.refresh();
    Q_EMIT selectedPageChanged();
}

QString ProfileEditor::addPage(const QString &name)
{
    QString id;
    do {
        id = QStringLiteral("p") + QUuid::createUuid().toString(QUuid::Id128).left(8);
    } while (m_p.page(id));
    DeckPage page;
    page.id = id;
    page.name = name.trimmed().isEmpty() ? QStringLiteral("Page %1").arg(m_p.pages.size() + 1) : name.trimmed();
    m_p.pages.append(page);
    m_selected = id;
    Q_EMIT selectedPageChanged();
    edited(-1, true);
    return id;
}

bool ProfileEditor::renamePage(const QString &id, const QString &name)
{
    for (DeckPage &p : m_p.pages) {
        if (p.id == id) {
            p.name = name.trimmed();
            edited(-3);
            return true;
        }
    }
    return false;
}

int ProfileEditor::removePage(const QString &id)
{
    int at = -1;
    for (int i = 0; i < m_p.pages.size(); ++i)
        if (m_p.pages[i].id == id)
            at = i;
    if (at < 0 || m_p.pages.size() <= 1)
        return -1;
    m_p.pages.removeAt(at);
    int cleared = 0;
    for (DeckPage &p : m_p.pages)
        for (DeckKeySpec &k : p.keys)
            if (k.nav && k.nav->page == id) {
                k.nav.reset();
                ++cleared;
            }
    // A rule for a page that no longer exists would make the whole file invalid.
    m_p.apps.removeIf([&id](const AppRule &rule) { return rule.page == id; });
    if (m_p.start == id)
        m_p.start = m_p.pages.first().id;
    if (m_selected == id) {
        m_selected = m_p.pages[std::min(at, int(m_p.pages.size()) - 1)].id;
        Q_EMIT selectedPageChanged();
    }
    Q_EMIT settingsChanged();
    edited(-1, true);
    return cleared;
}

void ProfileEditor::movePage(int from, int to)
{
    const int n = int(m_p.pages.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return;
    m_p.pages.move(from, to);
    edited(-3, true);
}

bool ProfileEditor::setStartPage(const QString &id)
{
    if (!m_p.page(id))
        return false;
    if (m_p.start != id) {
        m_p.start = id;
        Q_EMIT settingsChanged();
        edited(-3);
    }
    return true;
}

namespace {
// The checks every rule edit shares. Returns the reason, or an empty string; fills in the trimmed rule.
QString checkedRule(const DeckProfile &p, const QString &app, const QString &title, const QString &page, AppRule *out)
{
    out->app = app.trimmed();
    out->title = title.trimmed();
    out->page = page;
    if (out->app.isEmpty() && out->title.isEmpty())
        return QStringLiteral("Choose an application or give part of the window's title.");
    if (out->app.size() > DeckStore::MaxAppRuleText || out->title.size() > DeckStore::MaxAppRuleText)
        return QStringLiteral("The application and the title can have at most %1 characters each.").arg(DeckStore::MaxAppRuleText);
    if (!p.page(out->page))
        return QStringLiteral("There is no such page.");
    return {};
}
} // namespace

QString ProfileEditor::addRule(const QString &app, const QString &title, const QString &page)
{
    if (m_p.apps.size() >= DeckStore::MaxAppRules)
        return QStringLiteral("There can be at most %1 rules.").arg(DeckStore::MaxAppRules);
    AppRule rule;
    const QString why = checkedRule(m_p, app, title, page.isEmpty() ? m_selected : page, &rule);
    if (!why.isEmpty())
        return why;
    m_p.apps.append(rule);
    Q_EMIT settingsChanged();
    m_rules.reset(); // before edited(), which refreshes the rows it finds
    edited(-2, false);
    return {};
}

QString ProfileEditor::setRule(int row, const QString &app, const QString &title, const QString &page)
{
    if (row < 0 || row >= m_p.apps.size())
        return QStringLiteral("There is no such rule.");
    AppRule rule;
    const QString why = checkedRule(m_p, app, title, page.isEmpty() ? m_p.apps[row].page : page, &rule);
    if (!why.isEmpty())
        return why;
    if (m_p.apps[row] == rule)
        return {};
    m_p.apps[row] = rule;
    Q_EMIT settingsChanged();
    edited(-2, false);
    return {};
}

QString ProfileEditor::setRuleApp(int row, const QString &app)
{
    if (row < 0 || row >= m_p.apps.size())
        return QStringLiteral("There is no such rule.");
    return setRule(row, app, m_p.apps[row].title, m_p.apps[row].page);
}

void ProfileEditor::removeRule(int row)
{
    if (row < 0 || row >= m_p.apps.size())
        return;
    m_p.apps.removeAt(row);
    Q_EMIT settingsChanged();
    m_rules.reset(); // before edited(), which refreshes the rows it finds
    edited(-2, false);
}

void ProfileEditor::moveRule(int from, int to)
{
    const int n = int(m_p.apps.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return;
    m_p.apps.move(from, to);
    Q_EMIT settingsChanged();
    m_rules.reset(); // before edited(), which refreshes the rows it finds
    edited(-2, false);
}

QVariantList ProfileEditor::installedApps() const
{
    return m_catalog.list();
}

QVariantMap ProfileEditor::appInfo(const QString &id) const
{
    if (!m_appInfo) {
        QHash<QString, QVariantMap> all;
        for (const QVariant &v : m_catalog.list()) {
            const QVariantMap m = v.toMap();
            all.insert(m.value(QStringLiteral("id")).toString().toLower(), m);
        }
        m_appInfo = all;
    }
    return m_appInfo->value(id.trimmed().toLower());
}

QString ProfileEditor::setKeyText(int index, const QString &text)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return QStringLiteral("There is no key %1").arg(index);
    if (DeckKeySpec *k = keyForEdit(index))
        k->text = text;
    edited(index);
    return {};
}

QString ProfileEditor::setKeyIcon(int index, const QString &path)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return QStringLiteral("There is no key %1").arg(index);
    if (index == DeckStore::MaxKeyIndex)
        return QStringLiteral("The large cell's picture is set on the cell itself");
    if (DeckKeySpec *k = keyForEdit(index))
        k->iconPath = path;
    edited(index);
    return {};
}

QString ProfileEditor::setKeyIconFromFile(int index, const QUrl &source)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return QStringLiteral("There is no key %1").arg(index);
    if (index == DeckStore::MaxKeyIndex)
        return QStringLiteral("The large cell's picture is set on the cell itself");
    if (!source.isLocalFile() && !source.scheme().isEmpty())
        return QStringLiteral("Only files on this computer can be used");
    QString err;
    const QString path = m_icons.import(source.isLocalFile() ? source.toLocalFile() : source.toString(), &err);
    if (path.isEmpty())
        return err;
    return setKeyIcon(index, path);
}

void ProfileEditor::setLargeCellPicture(const QString &path)
{
    if (path == m_p.largeCellPicture)
        return;
    m_p.largeCellPicture = path;
    Q_EMIT settingsChanged();
    edited(-2);
}

QString ProfileEditor::setLargeCellPictureFromFile(const QUrl &source)
{
    if (!source.isLocalFile() && !source.scheme().isEmpty())
        return QStringLiteral("Only files on this computer can be used");
    QString err;
    const QString path = m_icons.import(source.isLocalFile() ? source.toLocalFile() : source.toString(), &err,
                                         QSize(D200::LargeCellWidth, D200::LargeCellHeight));
    if (path.isEmpty())
        return err;
    setLargeCellPicture(path);
    return {};
}

namespace {
// A name in the icon theme. Capitals are real (org.gnome.Calculator, KeePassXC, the 1CD8_rundll32.0 that Wine leaves behind), so the
// chooser offers them; what is kept out is anything that could be taken for a path, a list or another kind of picture.
bool isIconName(const QString &name)
{
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]*$"));
    return valid.match(name).hasMatch();
}
} // namespace

QString ProfileEditor::setLargeCellThemeIcon(const QString &spec)
{
    QStringList names;
    for (const QString &n : spec.split(QLatin1Char('|')))
        if (!n.trimmed().isEmpty())
            names << n.trimmed();
    if (names.isEmpty())
        return QStringLiteral("Choose an icon");
    for (const QString &n : std::as_const(names))
        if (!isIconName(n))
            return QStringLiteral("\"%1\" is not an icon name").arg(n);
    setLargeCellPicture(QStringLiteral("theme:") + names.join(QLatin1Char('|')));
    return {};
}

QVariantList ProfileEditor::presets() const
{
    QVariantList out;
    for (const PresetInfo &i : m_presets.list())
        out.append(QVariantMap{{QStringLiteral("id"), i.id}, {QStringLiteral("name"), i.name}, {QStringLiteral("description"), i.description}});
    return out;
}

DeckProfile ProfileEditor::keepingUsersLook(DeckProfile next) const
{
    next.brightness = m_p.brightness;       // the user's own settings stay
    next.labelStyle = m_p.labelStyle;
    next.largeCell = m_p.largeCell;
    next.largeCellPicture = m_p.largeCellPicture;
    next.largeCellText = m_p.largeCellText;
    next.largeCellTwelveHour = m_p.largeCellTwelveHour;
    next.largeCellLabelSize = m_p.largeCellLabelSize;
    next.labelInset = m_p.labelInset;
    next.feedback = m_p.feedback;           // and how the deck answers a press and a page change
    next.name.clear();                      // and a name or description from outside is not copied into their file
    next.description.clear();
    next.apps.clear();                      // rules name pages of the old set, which are gone
    return next;
}

void ProfileEditor::adopt(const DeckProfile &next)
{
    m_p = next;
    m_selected = m_p.start;
    Q_EMIT selectedPageChanged();
    Q_EMIT settingsChanged();
    edited(-1, true);
}

QString ProfileEditor::loadPreset(const QString &id)
{
    QString err;
    const auto preset = m_presets.load(id, &err);
    if (!preset)
        return err;
    adopt(keepingUsersLook(*preset));
    return {};
}

QVariantMap ProfileEditor::importStudioProfile(const QUrl &file)
{
    QVariantMap out;
    out[QStringLiteral("ok")] = false;
    if (!file.isLocalFile()) {
        out[QStringLiteral("error")] = QStringLiteral("Choose a file on this computer.");
        return out;
    }
    const StudioImportResult r = StudioImport(m_icons, m_catalog).fromFile(file.toLocalFile());
    if (!r.ok()) {
        out[QStringLiteral("error")] = r.error;
        return out;
    }
    adopt(keepingUsersLook(r.profile));
    out[QStringLiteral("ok")] = true;
    out[QStringLiteral("notes")] = r.notes;
    out[QStringLiteral("pages")] = r.pages;
    out[QStringLiteral("keys")] = r.keys;
    out[QStringLiteral("name")] = r.profileName;
    return out;
}

QString ProfileEditor::setKeyThemeIcon(int index, const QString &spec)
{
    QStringList names;
    for (const QString &n : spec.split(QLatin1Char('|')))
        if (!n.trimmed().isEmpty())
            names << n.trimmed();
    if (names.isEmpty())
        return QStringLiteral("Choose an icon");
    for (const QString &n : std::as_const(names))
        if (!isIconName(n))
            return QStringLiteral("\"%1\" is not an icon name").arg(n);
    return setKeyIcon(index, QStringLiteral("theme:") + names.join(QLatin1Char('|')));
}

int ProfileEditor::pageReferences(const QString &id) const
{
    int n = 0;
    for (const DeckPage &p : m_p.pages)
        for (const DeckKeySpec &k : p.keys)
            if (k.nav && !k.nav->page.isEmpty() && k.nav->page == id)
                ++n;
    return n;
}

QString ProfileEditor::pageName(const QString &id) const
{
    const DeckPage *p = m_p.page(id);
    return p ? p->name : QString();
}

bool ProfileEditor::pageIsFolder(const QString &id) const
{
    const DeckPage *p = m_p.page(id);
    return p && p->folder;
}

bool ProfileEditor::setPageFolder(const QString &id, bool folder)
{
    DeckPage *p = nullptr;
    for (DeckPage &page : m_p.pages)
        if (page.id == id)
            p = &page;
    if (!p)
        return false;
    if (p->folder != folder) {
        p->folder = folder;
        Q_EMIT settingsChanged();
        edited(-3);
    }
    return true;
}

int ProfileEditor::pageKeyCount(const QString &id) const
{
    const DeckPage *p = m_p.page(id);
    return p ? int(p->keys.size()) : 0;
}

int ProfileEditor::selectedPageRow() const
{
    for (int i = 0; i < m_p.pages.size(); ++i)
        if (m_p.pages[i].id == m_selected)
            return i;
    return -1;
}

void ProfileEditor::clearKey(int index)
{
    DeckPage *page = selectedPageData();
    if (!page)
        return;
    page->keys.removeIf([index](const DeckKeySpec &k) { return k.index == index; });
    edited(index);
}

void ProfileEditor::moveKey(int from, int to)
{
    // Index 13 is the large cell. It has no icon, so it stays out of the drag.
    if (from == to || from < 0 || to < 0 || from >= DeckStore::MaxKeyIndex || to >= DeckStore::MaxKeyIndex)
        return;
    DeckPage *page = selectedPageData();
    if (!page)
        return;
    auto take = [page](int index) {
        for (const DeckKeySpec &k : page->keys)
            if (k.index == index)
                return k;
        DeckKeySpec empty;
        empty.index = index;
        return empty;
    };
    DeckKeySpec src = take(from);
    DeckKeySpec dst = take(to);
    const auto blank = [](const DeckKeySpec &k) { return k.text.isEmpty() && k.iconPath.isEmpty() && !k.action && !k.nav; };
    if (blank(src) && blank(dst))
        return;
    src.index = to;
    dst.index = from;
    page->keys.removeIf([from, to](const DeckKeySpec &k) { return k.index == from || k.index == to; });
    if (!blank(src))
        page->keys.append(src);
    if (!blank(dst))
        page->keys.append(dst);
    std::sort(page->keys.begin(), page->keys.end(), [](const DeckKeySpec &a, const DeckKeySpec &b) { return a.index < b.index; });
    edited(-1);
}

QString ProfileEditor::setKeyAction(int index, const QString &kind, const QString &text, bool hold, int amount)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return QStringLiteral("There is no key %1").arg(index);

    std::optional<Action> action;
    std::optional<NavAction> nav;
    if (kind == QLatin1String("none")) {
        // both stay empty
    } else if (kind == QLatin1String("keys")) {
        action = Action::fromKeyText(text, hold);
        if (!action)
            return Action::keyTextProblem(text);
    } else if (kind == QLatin1String("click")) {
        Action a;
        a.type = Action::Click;
        a.hold = hold;
        if (text == QLatin1String("left"))
            a.mouseButton = BTN_LEFT;
        else if (text == QLatin1String("right"))
            a.mouseButton = BTN_RIGHT;
        else if (text == QLatin1String("middle"))
            a.mouseButton = BTN_MIDDLE;
        else
            return QStringLiteral("Choose left, middle or right");
        action = a;
    } else if (kind == QLatin1String("scroll")) {
        Action a;
        a.type = Action::Scroll;
        a.hold = hold;
        if (text == QLatin1String("up"))
            a.scrollDirection = Action::ScrollUp;
        else if (text == QLatin1String("down"))
            a.scrollDirection = Action::ScrollDown;
        else if (text == QLatin1String("left"))
            a.scrollDirection = Action::ScrollLeft;
        else if (text == QLatin1String("right"))
            a.scrollDirection = Action::ScrollRight;
        else
            return QStringLiteral("Choose up, down, left or right");
        if (amount < 1 || amount > Action::maxNotches())
            return QStringLiteral("Scroll between 1 and %1 notches").arg(Action::maxNotches());
        a.notches = amount;
        action = a;
    } else if (kind == QLatin1String("run")) {
        action = Action::fromCommandText(text);
        if (!action)
            return Action::commandTextProblem(text);
    } else if (kind == QLatin1String("open")) {
        action = Action::fromOpenTarget(text);
        if (!action)
            return Action::openTargetProblem(text);
    } else if (kind == QLatin1String("launch")) {
        action = Action::fromLaunchId(text);
        if (!action)
            return Action::launchIdProblem(text);
    } else if (kind == QLatin1String("notify")) {
        action = Action::fromNotifyText(text);
        if (!action)
            return Action::notifyTextProblem(text);
    } else if (kind == QLatin1String("macro")) {
        action = Action::fromMacroText(text);
        if (!action)
            return Action::macroTextProblem(text);
    } else if (kind == QLatin1String("next") || kind == QLatin1String("prev") || kind == QLatin1String("back")) {
        NavAction n;
        n.op = kind == QLatin1String("next") ? NavAction::Next : kind == QLatin1String("prev") ? NavAction::Prev : NavAction::Back;
        nav = n;
    } else if (kind == QLatin1String("goto") || kind == QLatin1String("folder")) {
        if (text.isEmpty() || !m_p.page(text))
            return QStringLiteral("Choose a page");
        NavAction n;
        n.op = kind == QLatin1String("goto") ? NavAction::Goto : NavAction::Folder;
        n.page = text;
        nav = n;
    } else {
        return QStringLiteral("Unknown kind of action \"%1\"").arg(kind);
    }

    DeckKeySpec *k = keyForEdit(index);
    if (!k)
        return QStringLiteral("There is no page to edit");
    k->action = action;
    k->nav = nav;
    edited(index);
    return {};
}

QString ProfileEditor::setKeyTypeAction(int index, const QString &text, bool enter, const QString &paste)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return QStringLiteral("There is no key %1").arg(index);
    const auto action = Action::fromTypedText(text, enter, paste);
    if (!action) {
        if (!paste.trimmed().isEmpty() && !Action::keyTextProblem(paste).isEmpty())
            return Action::keyTextProblem(paste);
        return Action::typedTextProblem(QString(text).replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n')));
    }
    DeckKeySpec *k = keyForEdit(index);
    if (!k)
        return QStringLiteral("There is no page to edit");
    k->action = action;
    k->nav.reset();
    edited(index);
    return {};
}

bool ProfileEditor::keyTypeEnter(int index) const
{
    const DeckKeySpec *k = keySpec(index);
    return k && k->action && k->action->type == Action::Text && k->action->pressEnter;
}

QString ProfileEditor::keyTypePaste(int index) const
{
    const DeckKeySpec *k = keySpec(index);
    if (k && k->action && k->action->type == Action::Text)
        return k->action->pasteKeyText();
    return Action::fromTypedText(QStringLiteral("x"), false)->pasteKeyText(); // the default
}

void ProfileEditor::setBrightness(int percent)
{
    percent = std::clamp(percent, 0, 100);
    if (percent == m_p.brightness)
        return;
    m_p.brightness = percent;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setWrap(bool wrap)
{
    if (wrap == m_p.wrap)
        return;
    m_p.wrap = wrap;
    Q_EMIT settingsChanged();
    edited(-2);
}
QString ProfileEditor::largeCell() const
{
    switch (m_p.largeCell) {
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
void ProfileEditor::setLargeCell(const QString &mode)
{
    D200::SmallWindow::Mode m;
    if (mode == QLatin1String("background"))
        m = D200::SmallWindow::Background;
    else if (mode == QLatin1String("clock"))
        m = D200::SmallWindow::Clock;
    else if (mode == QLatin1String("stats"))
        m = D200::SmallWindow::Stats;
    else if (mode == QLatin1String("digital"))
        m = D200::SmallWindow::DigitalTime;
    else if (mode == QLatin1String("digital-weekday"))
        m = D200::SmallWindow::DigitalTimeWeekday;
    else if (mode == QLatin1String("digital-date"))
        m = D200::SmallWindow::DigitalTimeDate;
    else if (mode == QLatin1String("digital-datetime"))
        m = D200::SmallWindow::DigitalDateTimeWeekday;
    else
        return;
    if (m == m_p.largeCell)
        return;
    m_p.largeCell = m;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setLargeCellText(const QString &text)
{
    // One short line, as the file allows (80 characters): control characters and line breaks become spaces, runs of spaces one.
    QString clean = text;
    for (QChar &c : clean)
        if (c.category() == QChar::Other_Control)
            c = QLatin1Char(' ');
    clean = clean.simplified().left(80);
    if (!clean.isEmpty() && clean.at(clean.size() - 1).isHighSurrogate())
        clean.chop(1); // never half of a letter that takes two units
    clean = clean.trimmed();
    if (clean == m_p.largeCellText)
        return;
    m_p.largeCellText = clean;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setLargeCellTwelveHour(bool twelveHour)
{
    if (twelveHour == m_p.largeCellTwelveHour)
        return;
    m_p.largeCellTwelveHour = twelveHour;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setFontName(const QString &name)
{
    if (name.isEmpty() || name == m_p.labelStyle.fontName)
        return;
    m_p.labelStyle.fontName = name;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setFontSize(int size)
{
    size = std::clamp(size, 1, 200);
    if (size == m_p.labelStyle.size)
        return;
    m_p.labelStyle.size = size;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setLargeCellLabelSize(int size)
{
    size = std::clamp(size, 1, 200);
    if (size == m_p.largeCellLabelSize)
        return;
    m_p.largeCellLabelSize = size;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setLabelInset(int pixels)
{
    pixels = std::clamp(pixels, 0, 80);
    if (pixels == m_p.labelInset)
        return;
    m_p.labelInset = pixels;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setPressHighlight(bool on)
{
    const Feedback::PressStyle style = on ? Feedback::PressHighlight : Feedback::PressNone;
    if (style == m_p.feedback.press)
        return;
    m_p.feedback.press = style;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setPageWipe(bool on)
{
    const Feedback::TransitionStyle style = on ? Feedback::TransitionWipe : Feedback::TransitionNone;
    if (style == m_p.feedback.transition)
        return;
    m_p.feedback.transition = style;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setTransitionMs(int ms)
{
    ms = std::clamp(ms, int(Feedback::MinTransitionMs), int(Feedback::MaxTransitionMs));
    if (ms == m_p.feedback.transitionMs)
        return;
    m_p.feedback.transitionMs = ms;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setFontWeight(int weight)
{
    weight = std::clamp(weight, 1, 1000);
    if (weight == m_p.labelStyle.weight)
        return;
    m_p.labelStyle.weight = weight;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setFontColor(int rgb)
{
    rgb = std::clamp(rgb, 0, 0xFFFFFF);
    if (rgb == m_p.labelStyle.color)
        return;
    m_p.labelStyle.color = rgb;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setAlign(const QString &align)
{
    if (align.isEmpty() || align == m_p.labelStyle.align)
        return;
    m_p.labelStyle.align = align;
    Q_EMIT settingsChanged();
    edited(-2);
}
void ProfileEditor::setShowTitle(bool show)
{
    if (show == m_p.labelStyle.showTitle)
        return;
    m_p.labelStyle.showTitle = show;
    Q_EMIT settingsChanged();
    edited(-2);
}
