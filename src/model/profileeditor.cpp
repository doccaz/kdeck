// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "profileeditor.h"

#include <KLocalizedString>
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
    TargetRole, IsLargeRole, HasContentRole,
    // the long press and the double press, each described like the normal one
    LongKindRole, LongTextRole, LongAmountRole, LongTargetRole, DoubleKindRole, DoubleTextRole, DoubleAmountRole, DoubleTargetRole,
    HasGesturesRole, GestureSummaryRole,
    // the key's looks: how many in all, the extra ones as a list of {text, iconPath}, and whether pressing the key cycles through them
    LookCountRole, LooksRole, CycleRole
};
// The ways of pressing a key, as the editor numbers them.
constexpr int NormalPress = 0, LongPress = 1, DoublePress = 2;

KeyBinding normalBinding(const DeckKeySpec *k)
{
    KeyBinding b;
    if (k) {
        b.action = k->action;
        b.nav = k->nav;
    }
    return b;
}
KeyBinding bindingOfSlot(const DeckKeySpec *k, int slot)
{
    if (!k)
        return {};
    return slot == LongPress ? k->longPress : slot == DoublePress ? k->doublePress : normalBinding(k);
}

QString kindOfBinding(const KeyBinding &b)
{
    if (b.nav) {
        switch (b.nav->op) {
        case NavAction::Next: return QStringLiteral("next");
        case NavAction::Prev: return QStringLiteral("prev");
        case NavAction::Back: return QStringLiteral("back");
        case NavAction::Goto: return QStringLiteral("goto");
        case NavAction::Folder: return QStringLiteral("folder");
        }
    }
    if (b.action) {
        switch (b.action->type) {
        case Action::Keys: return QStringLiteral("keys");
        case Action::Click: return QStringLiteral("click");
        case Action::Scroll: return QStringLiteral("scroll");
        case Action::Run: return QStringLiteral("run");
        case Action::Macro: return QStringLiteral("macro");
        case Action::Notify: return QStringLiteral("notify");
        case Action::Text: return QStringLiteral("text");
        case Action::Open: return QStringLiteral("open");
        case Action::Launch: return QStringLiteral("launch");
        case Action::Obs: return QStringLiteral("obs-") + Action::obsOpName(b.action->obsOp);
        case Action::Audio: return QStringLiteral("audio-") + Action::audioOpName(b.action->audioOp);
        }
    }
    return QStringLiteral("none");
}
QString kindOf(const DeckKeySpec *k) { return kindOfBinding(normalBinding(k)); }

QString actionTextOfBinding(const KeyBinding &b)
{
    if (!b.action)
        return {};
    const Action &a = *b.action;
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
    case Action::Obs: return a.target; // the scene or input; empty for the toggles
    case Action::Audio: return {};     // nothing to type
    }
    return {};
}
QString actionTextOf(const DeckKeySpec *k) { return actionTextOfBinding(normalBinding(k)); }

int amountOf(const KeyBinding &b) { return b.action && b.action->type == Action::Scroll ? b.action->notches : 1; }
QString targetOf(const KeyBinding &b) { return b.nav ? b.nav->page : QString(); }

// A key shows or does something: words, a picture, an action or a page move for any way of pressing it.
bool isBlankKey(const DeckKeySpec &k)
{
    return k.text.isEmpty() && k.iconPath.isEmpty() && !k.action && !k.nav && k.longPress.isEmpty() && k.doublePress.isEmpty() && k.looks.isEmpty();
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
            {HasContentRole, "hasContent"}, {LongKindRole, "longKind"}, {LongTextRole, "longText"}, {LongAmountRole, "longAmount"},
            {LongTargetRole, "longTarget"}, {DoubleKindRole, "doubleKind"}, {DoubleTextRole, "doubleText"},
            {DoubleAmountRole, "doubleAmount"}, {DoubleTargetRole, "doubleTarget"}, {HasGesturesRole, "hasGestures"},
            {GestureSummaryRole, "gestureSummary"}, {LookCountRole, "lookCount"}, {LooksRole, "looks"}, {CycleRole, "cycle"}};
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
    case AmountRole: return amountOf(normalBinding(k));
    case TargetRole: return targetOf(normalBinding(k));
    case IsLargeRole: return i == DeckStore::MaxKeyIndex;
    case HasContentRole: return k != nullptr;
    case SummaryRole: return k ? bindingSummary(normalBinding(k)) : QString();
    case LongKindRole: return kindOfBinding(bindingOfSlot(k, LongPress));
    case LongTextRole: return actionTextOfBinding(bindingOfSlot(k, LongPress));
    case LongAmountRole: return amountOf(bindingOfSlot(k, LongPress));
    case LongTargetRole: return targetOf(bindingOfSlot(k, LongPress));
    case DoubleKindRole: return kindOfBinding(bindingOfSlot(k, DoublePress));
    case DoubleTextRole: return actionTextOfBinding(bindingOfSlot(k, DoublePress));
    case DoubleAmountRole: return amountOf(bindingOfSlot(k, DoublePress));
    case DoubleTargetRole: return targetOf(bindingOfSlot(k, DoublePress));
    case LookCountRole: return k ? k->lookCount() : 1;
    case LooksRole: {
        QVariantList faces;
        if (k)
            for (const KeyFace &f : k->looks)
                faces.append(QVariantMap{{QStringLiteral("text"), f.text},
                                         {QStringLiteral("iconPath"), f.iconPath},
                                         {QStringLiteral("badge"), f.badge},
                                         {QStringLiteral("blink"), f.blink}});
        return faces;
    }
    case CycleRole: return k && k->cycle;
    case HasGesturesRole: return k && (!k->longPress.isEmpty() || !k->doublePress.isEmpty());
    case GestureSummaryRole: {
        QStringList parts;
        if (k && !k->longPress.isEmpty())
            parts << i18n("Held: %1", bindingSummary(k->longPress));
        if (k && !k->doublePress.isEmpty())
            parts << i18n("Twice: %1", bindingSummary(k->doublePress));
        return parts.join(QStringLiteral(" · "));
    }
    }
    return {};
}
QString KeysModel::bindingSummary(const KeyBinding &b) const
{
    if (b.action)
        return b.action->summary();
    if (b.nav) {
        const DeckPage *target = b.nav->page.isEmpty() ? nullptr : m_editor->profile().page(b.nav->page);
        const QString name = target ? (target->name.isEmpty() ? target->id : target->name) : b.nav->page;
        switch (b.nav->op) {
        case NavAction::Next: return i18n("Next page");
        case NavAction::Prev: return i18n("Previous page");
        case NavAction::Back: return QStringLiteral("Back");
        case NavAction::Goto: return i18n("Go to %1", name);
        case NavAction::Folder: return i18n("Open %1", name);
        }
    }
    return QString();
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
        p.keys.removeIf([](const DeckKeySpec &k) { return isBlankKey(k); });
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
    page.name = name.trimmed().isEmpty() ? i18n("Page %1", m_p.pages.size() + 1) : name.trimmed();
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
            for (std::optional<NavAction> *nav : {&k.nav, &k.longPress.nav, &k.doublePress.nav})
                if (*nav && (*nav)->page == id) { // a normal press, a long press or a double press that went there
                    nav->reset();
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
        return i18n("Choose an application or give part of the window's title.");
    if (out->app.size() > DeckStore::MaxAppRuleText || out->title.size() > DeckStore::MaxAppRuleText)
        return i18n("The application and the title can have at most %1 characters each.", DeckStore::MaxAppRuleText);
    if (!p.page(out->page))
        return i18n("There is no such page.");
    return {};
}
} // namespace

QString ProfileEditor::addRule(const QString &app, const QString &title, const QString &page)
{
    if (m_p.apps.size() >= DeckStore::MaxAppRules)
        return i18n("There can be at most %1 rules.", DeckStore::MaxAppRules);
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
        return i18n("There is no such rule.");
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
        return i18n("There is no such rule.");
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

// The reason a look of this key cannot be edited, or nothing. Look 0 is always there; the others only once added, and never on the large cell.
QString ProfileEditor::lookProblem(int index, int look) const
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);
    if (look == 0)
        return {};
    if (index == DeckStore::MaxKeyIndex)
        return i18n("The large cell takes no looks");
    const DeckKeySpec *k = keySpec(index);
    if (look < 0 || !k || look > k->looks.size())
        return i18n("This key has no look %1", look + 1);
    return {};
}

QString ProfileEditor::setKeyText(int index, const QString &text, int look)
{
    if (const QString why = lookProblem(index, look); !why.isEmpty())
        return why;
    if (DeckKeySpec *k = keyForEdit(index))
        (look == 0 ? k->text : k->looks[look - 1].text) = text;
    edited(index);
    return {};
}

int ProfileEditor::addKeyLook(int index)
{
    if (index < 0 || index >= DeckStore::MaxKeyIndex) // the large cell has none
        return -1;
    const DeckKeySpec *now = keySpec(index);
    if (now && now->looks.size() >= DeckKeySpec::MaxExtraLooks)
        return -1;
    DeckKeySpec *k = keyForEdit(index);
    if (!k)
        return -1;
    k->looks.append(KeyFace());
    const int look = int(k->looks.size());
    edited(index);
    return look;
}

QString ProfileEditor::removeKeyLook(int index, int look)
{
    const DeckKeySpec *now = keySpec(index);
    if (index < 0 || index > DeckStore::MaxKeyIndex || !now || now->looks.isEmpty())
        return i18n("This key has only one look");
    if (look < 0 || look > now->looks.size())
        return i18n("This key has no look %1", look + 1);
    DeckKeySpec *k = keyForEdit(index);
    if (look == 0) {
        const KeyFace &next = k->looks.first();
        if (!next.text.isEmpty() || !next.iconPath.isEmpty() || next.badge.isEmpty()) { // the next look takes its place
            k->text = next.text; // (a look that is only a badge IS the key's own words and picture, so they stay)
            k->iconPath = next.iconPath;
        }
        k->looks.removeFirst();
    } else {
        k->looks.removeAt(look - 1);
    }
    if (k->looks.isEmpty())
        k->cycle = false; // nothing to move on to
    edited(index);
    return {};
}

QString ProfileEditor::setKeyBadge(int index, int look, const QString &badge, bool blink)
{
    if (look == 0)
        return i18n("The key's first look has no badge: add another look for it");
    if (const QString why = lookProblem(index, look); !why.isEmpty())
        return why;
    if (!badge.isEmpty() && !DeckStore::isBadge(badge))
        return i18n("There is no badge called %1", badge);
    if (DeckKeySpec *k = keyForEdit(index)) {
        k->looks[look - 1].badge = badge;
        k->looks[look - 1].blink = blink && !badge.isEmpty();
    }
    edited(index);
    return {};
}

QString ProfileEditor::setKeyCycle(int index, bool cycle)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);
    const DeckKeySpec *now = keySpec(index);
    if (cycle && (!now || now->looks.isEmpty()))
        return i18n("Add another look first: there is nothing to move on to");
    if (cycle && now->action && now->action->showsState())
        return now->action->type == Action::Audio ? i18n("A key that mutes the microphone or the speakers shows their state, so it cannot also show its next look when pressed")
                                                  : i18n("A key that controls OBS shows OBS's state, so it cannot also show its next look when pressed");
    if (DeckKeySpec *k = keyForEdit(index))
        k->cycle = cycle;
    edited(index);
    return {};
}

QString ProfileEditor::setKeyIcon(int index, const QString &path, int look)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);
    if (index == DeckStore::MaxKeyIndex)
        return i18n("The large cell's picture is set on the cell itself");
    if (const QString why = lookProblem(index, look); !why.isEmpty())
        return why;
    if (DeckKeySpec *k = keyForEdit(index))
        (look == 0 ? k->iconPath : k->looks[look - 1].iconPath) = path;
    edited(index);
    return {};
}

QString ProfileEditor::setKeyIconFromFile(int index, const QUrl &source, int look)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);
    if (index == DeckStore::MaxKeyIndex)
        return i18n("The large cell's picture is set on the cell itself");
    if (!source.isLocalFile() && !source.scheme().isEmpty())
        return i18n("Only files on this computer can be used");
    QString err;
    const QString path = m_icons.import(source.isLocalFile() ? source.toLocalFile() : source.toString(), &err);
    if (path.isEmpty())
        return err;
    return setKeyIcon(index, path, look);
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
        return i18n("Only files on this computer can be used");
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
        return i18n("Choose an icon");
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
    next.icon.clear();
    // The rules of the profile that was there name its pages, which are gone with it. What the new one brings (a ready-made profile whose pages
    // appear by themselves) names its own pages: it keeps those, and only those that fit.
    next.apps.removeIf([&next](const AppRule &r) { return !next.page(r.page); });
    while (next.apps.size() > DeckStore::MaxAppRules)
        next.apps.removeLast();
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

namespace {
// Whether a key of a page is free: there is none, or it is empty.
bool keyFree(const DeckPage &page, int index)
{
    for (const DeckKeySpec &k : page.keys)
        if (k.index == index)
            return isBlankKey(k);
    return true;
}
// The key to use for something new: `preferred` if it is free, else the lowest free small key, else -1.
int freeSmallKey(const DeckPage &page, int preferred = -1)
{
    if (preferred >= 0 && preferred < DeckStore::MaxKeyIndex && keyFree(page, preferred))
        return preferred;
    for (int i = 0; i < DeckStore::MaxKeyIndex; ++i)
        if (keyFree(page, i))
            return i;
    return -1;
}
bool goesBack(const DeckPage &page)
{
    for (const DeckKeySpec &k : page.keys)
        for (const std::optional<NavAction> &nav : {k.nav, k.longPress.nav, k.doublePress.nav})
            if (nav && nav->op == NavAction::Back)
                return true;
    return false;
}
DeckKeySpec &keySlot(DeckPage &page, int index)
{
    for (DeckKeySpec &k : page.keys)
        if (k.index == index)
            return k;
    DeckKeySpec spec;
    spec.index = index;
    page.keys.append(spec);
    std::sort(page.keys.begin(), page.keys.end(), [](const DeckKeySpec &a, const DeckKeySpec &b) { return a.index < b.index; });
    for (DeckKeySpec &k : page.keys)
        if (k.index == index)
            return k;
    return page.keys.first(); // not reached
}
// A name that fits on a key (about twelve letters): the profile's, or its first page's, or the start of the profile's
QString nameForAKey(const QString &name, const QString &page)
{
    for (const QString &n : {name.trimmed(), page.trimmed()})
        if (!n.isEmpty() && n.size() <= 12)
            return n;
    const QString base = name.trimmed().isEmpty() ? page.trimmed() : name.trimmed();
    return base.left(11) + QChar(0x2026);
}
} // namespace

QString ProfileEditor::addPreset(const QString &id, bool keyOnFirstPage)
{
    QString err;
    const auto preset = m_presets.load(id, &err);
    if (!preset)
        return err;
    QSet<QString> taken;
    for (const DeckPage &p : std::as_const(m_p.pages))
        taken.insert(p.id);
    QHash<QString, QString> renamed; // the ids of the new pages that were taken, and what they became
    QList<DeckPage> added = preset->pages;
    for (DeckPage &page : added) {
        QString fresh = page.id;
        for (int n = 2; taken.contains(fresh); ++n)
            fresh = page.id + QLatin1Char('-') + QString::number(n);
        if (fresh != page.id)
            renamed.insert(page.id, fresh);
        taken.insert(fresh);
        page.id = fresh;
    }
    if (!renamed.isEmpty()) // a key of a new page that leads to another new page leads to it by its new id
        for (DeckPage &page : added)
            for (DeckKeySpec &k : page.keys)
                for (std::optional<NavAction> *nav : {&k.nav, &k.longPress.nav, &k.doublePress.nav})
                    if (*nav && renamed.contains((*nav)->page))
                        (*nav)->page = renamed.value((*nav)->page);
    if (added.isEmpty())
        return {};
    // The pages' rules come along (after the person's own), naming the pages under the ids they got here.
    QList<AppRule> newRules = preset->apps;
    for (AppRule &r : newRules)
        r.page = renamed.value(r.page, r.page);
    if (m_p.apps.size() + newRules.size() > DeckStore::MaxAppRules)
        return i18n("There is no room for the rules of that profile: a profile has at most %1", DeckStore::MaxAppRules);
    // Everything that can be refused is asked before anything changes. The page the profile starts on, under the id it got here, is where a
    // folder key opens; the page shown first here is where the key goes.
    DeckPage *entry = &added.first();
    for (DeckPage &page : added)
        if (page.id == renamed.value(preset->start, preset->start))
            entry = &page;
    DeckPage *shown = nullptr;
    for (DeckPage &page : m_p.pages)
        if (page.id == m_p.start)
            shown = &page;
    if (!shown)
        shown = &m_p.pages.first();
    int keyAt = -1;
    QList<int> backKeys;
    if (keyOnFirstPage) {
        keyAt = freeSmallKey(*shown);
        if (keyAt < 0)
            return i18n("The page shown first has no free key to put it on");
        if (!goesBack(*entry)) {
            if (keyFree(*entry, DeckStore::MaxKeyIndex))
                backKeys << DeckStore::MaxKeyIndex; // the large cell
            if (const int small = freeSmallKey(*entry, 10); small >= 0)
                backKeys << small;
            if (backKeys.isEmpty())
                return i18n("The first page of that profile has no free key for a way back");
        }
        entry->folder = true;
        for (int index : std::as_const(backKeys)) {
            DeckKeySpec &back = keySlot(*entry, index);
            back.nav = NavAction{NavAction::Back, QString()};
            if (index < DeckStore::MaxKeyIndex) { // the large cell shows its clock or picture, with no words
                back.text = i18n("Back");
                back.iconPath = QStringLiteral("theme:go-previous");
            }
        }
        DeckKeySpec &key = keySlot(*shown, keyAt);
        key.text = nameForAKey(preset->name, entry->name);
        key.iconPath = preset->icon.isEmpty() ? QStringLiteral("theme:folder") : preset->icon; // the profile's own picture, when it has one
        key.nav = NavAction{NavAction::Folder, entry->id};
    }
    const QString firstNew = added.first().id;
    m_p.pages.append(added);
    m_p.apps.append(newRules);
    m_selected = firstNew;
    Q_EMIT selectedPageChanged();
    edited(-1, true);
    return {};
}

QVariantMap ProfileEditor::importStudioProfile(const QUrl &file)
{
    QVariantMap out;
    out[QStringLiteral("ok")] = false;
    if (!file.isLocalFile()) {
        out[QStringLiteral("error")] = i18n("Choose a file on this computer.");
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

QString ProfileEditor::setKeyThemeIcon(int index, const QString &spec, int look)
{
    QStringList names;
    for (const QString &n : spec.split(QLatin1Char('|')))
        if (!n.trimmed().isEmpty())
            names << n.trimmed();
    if (names.isEmpty())
        return i18n("Choose an icon");
    for (const QString &n : std::as_const(names))
        if (!isIconName(n))
            return QStringLiteral("\"%1\" is not an icon name").arg(n);
    return setKeyIcon(index, QStringLiteral("theme:") + names.join(QLatin1Char('|')), look);
}

int ProfileEditor::pageReferences(const QString &id) const
{
    int n = 0;
    for (const DeckPage &p : m_p.pages)
        for (const DeckKeySpec &k : p.keys)
            for (const std::optional<NavAction> &nav : {k.nav, k.longPress.nav, k.doublePress.nav})
                if (nav && !nav->page.isEmpty() && nav->page == id)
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
    const auto blank = [](const DeckKeySpec &k) { return isBlankKey(k); };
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

QString ProfileEditor::setKeyAction(int index, const QString &kind, const QString &text, bool hold, int amount, int slot)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);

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
            return i18n("Choose left, middle or right");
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
            return i18n("Choose up, down, left or right");
        if (amount < 1 || amount > Action::maxNotches())
            return i18n("Scroll between 1 and %1 notches", Action::maxNotches());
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
    } else if (kind.startsWith(QLatin1String("obs-"))) {
        return setKeyObsAction(index, kind, text, {}, slot); // the ops with two names (a source) go through setKeyObsAction directly
    } else if (kind.startsWith(QLatin1String("audio-"))) { // the system's sound: nothing to type
        const auto op = Action::audioOpFromName(kind.mid(6));
        if (!op)
            return i18n("Unknown kind of action \"%1\"", kind);
        action = Action::fromAudio(*op);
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
            return i18n("Choose a page");
        NavAction n;
        n.op = kind == QLatin1String("goto") ? NavAction::Goto : NavAction::Folder;
        n.page = text;
        nav = n;
    } else {
        return i18n("Unknown kind of action \"%1\"", kind);
    }

    KeyBinding binding;
    binding.action = action;
    binding.nav = nav;
    return storeBinding(index, slot, binding);
}

// The rules of the ways of pressing a key: the second and third are never a hold, a key that has either acts when it comes up and
// so cannot hold its own action, and the large cell has no long or double press. Refused edits change nothing.
QString ProfileEditor::storeBinding(int index, int slot, const KeyBinding &binding)
{
    if (slot < NormalPress || slot > DoublePress)
        return i18n("There is no such way of pressing a key");
    const DeckKeySpec *now = keySpec(index);
    if (slot == NormalPress) {
        if (binding.action && binding.action->hold && now && (!now->longPress.isEmpty() || !now->doublePress.isEmpty()))
            return i18n("A key with a long or double press acts when it comes up, so it cannot be held. Take those away first.");
        if (binding.action && binding.action->showsState() && now && now->cycle)
            return binding.action->type == Action::Audio
                ? i18n("A key that mutes the microphone or the speakers shows their state, so it cannot also show its next look when pressed. Turn that off first.")
                : i18n("A key that controls OBS shows OBS's state, so it cannot also show its next look when pressed. Turn that off first.");
    } else if (!binding.isEmpty()) {
        if (index == DeckStore::MaxKeyIndex)
            return i18n("The large cell takes no long or double press");
        if (binding.action && binding.action->hold)
            return i18n("A long or double press cannot be held");
        if (now && now->action && now->action->hold)
            return i18n("Turn Hold off on the normal press first: a key with a long or double press acts when it comes up");
    }
    DeckKeySpec *k = keyForEdit(index);
    if (!k)
        return i18n("There is no page to edit");
    if (slot == LongPress) {
        k->longPress = binding;
    } else if (slot == DoublePress) {
        k->doublePress = binding;
    } else {
        k->action = binding.action;
        k->nav = binding.nav;
    }
    edited(index);
    return {};
}

QString ProfileEditor::setKeyObsAction(int index, const QString &kind, const QString &name, const QString &scene, int slot)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);
    const auto op = kind.startsWith(QLatin1String("obs-")) ? Action::obsOpFromName(kind.mid(4)) : std::nullopt;
    if (!op)
        return i18n("Unknown kind of action \"%1\"", kind);
    const auto action = Action::fromObs(*op, name, scene);
    if (!action)
        return Action::obsProblem(*op, name, scene);
    KeyBinding binding;
    binding.action = action;
    return storeBinding(index, slot, binding);
}

QString ProfileEditor::keyObsScene(int index, int slot) const
{
    const KeyBinding b = bindingOfSlot(keySpec(index), slot);
    return b.action && b.action->type == Action::Obs ? b.action->obsScene : QString();
}

QString ProfileEditor::setKeyTypeAction(int index, const QString &text, bool enter, const QString &paste, int slot)
{
    if (index < 0 || index > DeckStore::MaxKeyIndex)
        return i18n("There is no key %1", index);
    const auto action = Action::fromTypedText(text, enter, paste);
    if (!action) {
        if (!paste.trimmed().isEmpty() && !Action::keyTextProblem(paste).isEmpty())
            return Action::keyTextProblem(paste);
        return Action::typedTextProblem(QString(text).replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n')));
    }
    KeyBinding binding;
    binding.action = action;
    return storeBinding(index, slot, binding);
}

bool ProfileEditor::keyTypeEnter(int index, int slot) const
{
    const KeyBinding b = bindingOfSlot(keySpec(index), slot);
    return b.action && b.action->type == Action::Text && b.action->pressEnter;
}

QString ProfileEditor::keyTypePaste(int index, int slot) const
{
    const KeyBinding b = bindingOfSlot(keySpec(index), slot);
    if (b.action && b.action->type == Action::Text)
        return b.action->pasteKeyText();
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

void ProfileEditor::setBlankOnLock(bool on)
{
    if (on == m_p.feedback.blankOnLock)
        return;
    m_p.feedback.blankOnLock = on;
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
