// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckservice.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

DeckService::DeckService(DeckManager::Hooks hooks, const QString &path, QObject *parent)
    : QObject(parent)
    , m_manager(std::move(hooks))
    , m_profile(DeckStore::defaultProfile())
    , m_path(path)
{
    m_nav.setProfile(m_profile);
    m_reload.setSingleShot(true);
    m_reload.setInterval(150);
    connect(&m_reload, &QTimer::timeout, this, &DeckService::reload);
    m_windowTimer.setSingleShot(true);
    m_windowTimer.setInterval(150);
    connect(&m_windowTimer, &QTimer::timeout, this, &DeckService::evaluateWindow);
    m_flashTimer.setInterval(500);
    connect(&m_flashTimer, &QTimer::timeout, this, &DeckService::tickFlash);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &DeckService::arm);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &DeckService::arm);

    connect(&m_manager, &DeckManager::stateChanged, this, &DeckService::stateChanged);
    connect(&m_manager, &DeckManager::buttonEvent, this, &DeckService::buttonEvent);
    connect(&m_manager, &DeckManager::deviceInfoReceived, this, &DeckService::deviceInfoReceived);
    connect(&m_manager, &DeckManager::errorOccurred, this, &DeckService::report);
    // a deck that comes or goes starts or stops the flash
    connect(&m_manager, &DeckManager::stateChanged, this, [this] { syncFlashing(resolved(m_nav.current(), m_settings)); });
}

void DeckService::setReloadDelay(int ms)
{
    if (ms > 0)
        m_reload.setInterval(ms);
}

bool DeckService::setFirstRunProfile(const DeckProfile &profile)
{
    if (!DeckStore::parseProfile(DeckStore::serializeProfile(profile)).ok())
        return false;
    m_firstRun = profile;
    return true;
}

void DeckService::start()
{
    if (m_running)
        return;
    m_running = true;

    const QString dir = QFileInfo(m_path).absolutePath();
    QDir().mkpath(dir);

    bool loaded = false;
    if (QFileInfo::exists(m_path)) {
        const auto r = DeckStore::loadProfile(m_path);
        if (r.ok()) {
            m_fileBroken = false;
            m_profile = r.profile;
            m_nav.setProfile(m_profile);
            showCurrent();
            loaded = true;
        } else {
            m_fileBroken = true;
            report(r.error); // the defaults stay in force
        }
    } else if (m_firstRun) { // no file at all: the user has never changed anything
        m_profile = *m_firstRun;
        m_nav.setProfile(m_profile);
        showCurrent();
        loaded = true;
    }

    m_watcher.addPath(dir);
    if (QFileInfo::exists(m_path))
        m_watcher.addPath(m_path);
    m_manager.start();
    // The pages that were just read are news to everything built before start() (the part that talks to OBS decides from the profile
    // whether to connect, and the daemon builds it first).
    if (loaded)
        Q_EMIT profileChanged();
}

void DeckService::stop()
{
    if (!m_running)
        return;
    m_running = false;
    m_reload.stop();
    m_windowTimer.stop();
    m_flashTimer.stop();
    m_badgeLit = true;
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    m_manager.stop();
}

bool DeckService::updateSettings(const DeckSettings &settings, QString *error)
{
    const auto check = DeckStore::parse(DeckStore::serialize(settings));
    if (!check.ok()) {
        if (error)
            *error = check.error;
        return false;
    }
    DeckProfile p = m_profile;
    p.brightness = settings.brightness;
    p.labelStyle = settings.labelStyle;
    p.largeCell = settings.largeCell;
    p.largeCellPicture = settings.largeCellPicture;
    p.largeCellText = settings.largeCellText;
    p.largeCellTwelveHour = settings.largeCellTwelveHour;
    p.largeCellLabelSize = settings.largeCellLabelSize;
    p.labelInset = settings.labelInset;
    p.feedback = settings.feedback;
    for (DeckPage &page : p.pages)
        if (page.id == m_nav.current())
            page.keys = settings.page;
    return updateProfile(p, error);
}

bool DeckService::updateProfile(const DeckProfile &profile, QString *error)
{
    const auto check = DeckStore::parseProfile(DeckStore::serializeProfile(profile));
    if (!check.ok()) {
        if (error)
            *error = check.error;
        return false;
    }
    if (profile == m_profile)
        return true;

    if (m_fileBroken && QFile::exists(m_path)) {
        QFile::remove(m_path + QStringLiteral(".broken"));
        QFile::copy(m_path, m_path + QStringLiteral(".broken"));
    }
    if (!DeckStore::saveProfile(m_path, profile, error))
        return false;
    m_fileBroken = false;
    setLastError(QString());
    applyProfile(profile);
    if (m_running && QFileInfo::exists(m_path) && !m_watcher.files().contains(m_path))
        m_watcher.addPath(m_path);
    return true;
}

bool DeckService::navigate(const NavAction &action)
{
    if (!m_nav.handle(action))
        return false;
    showCurrent(DeckManager::Change::Navigation);
    Q_EMIT currentPageChanged();
    Q_EMIT settingsChanged();
    return true;
}

// Takes a new profile (already validated, and saved when it came from us) and tells everyone what changed.
void DeckService::applyProfile(const DeckProfile &profile)
{
    const QString pageBefore = m_nav.current();
    const DeckSettings viewBefore = m_settings;
    m_profile = profile;
    m_nav.setProfile(m_profile);
    pruneLooks();
    showCurrent();
    if (m_nav.current() != pageBefore)
        Q_EMIT currentPageChanged();
    Q_EMIT profileChanged();
    if (m_window && m_running)
        evaluateWindow(); // the rules may have changed under the window that is focused
    if (!(m_settings == viewBefore))
        Q_EMIT settingsChanged();
}

void DeckService::showCurrent(DeckManager::Change how)
{
    m_settings = m_profile.settingsFor(m_nav.current());
    if (how == DeckManager::Change::Navigation || !m_flashTimer.isActive())
        m_badgeLit = true; // a flash starts lit, and so does the page that comes in
    const DeckSettings shown = resolved(m_nav.current(), m_settings);
    m_manager.setSettings(shown, how);
    syncFlashing(shown, how == DeckManager::Change::Navigation);
}

void DeckService::syncFlashing(const DeckSettings &shown, bool restart)
{
    bool any = false;
    for (const DeckKeySpec &k : shown.page)
        any = any || (k.blink && !k.badge.isEmpty());
    if (any && m_manager.state() == DeckManager::Connected) {
        if (restart || !m_flashTimer.isActive())
            m_flashTimer.start(); // (a full interval before the first tick: a page that is coming in is not cut short)
    } else if (m_flashTimer.isActive() || !m_badgeLit) {
        m_flashTimer.stop();
        m_badgeLit = true;
    }
}

void DeckService::tickFlash()
{
    if (!m_flashTimer.isActive() || m_manager.state() != DeckManager::Connected)
        return;
    if (m_manager.busyDrawing())
        return; // a page is coming in or a key is held: the next tick tries again, and the phase stays where it is
    m_badgeLit = !m_badgeLit;
    m_manager.setSettings(resolved(m_nav.current(), m_settings));
}

QString DeckService::faceSignature(const DeckKeySpec &key)
{
    QString s = key.text + QLatin1Char('\x1f') + key.iconPath;
    for (const KeyFace &f : key.looks)
        s += QLatin1Char('\x1e') + f.text + QLatin1Char('\x1f') + f.iconPath + QLatin1Char('\x1f') + f.badge + (f.blink ? QLatin1String("\x1f!") : QLatin1String());
    return s;
}

// A state is only meaningful for the key it was chosen on: when that key's looks are edited, or another key stands at its place, it goes.
void DeckService::pruneLooks()
{
    for (auto page = m_looks.begin(); page != m_looks.end();) {
        const DeckPage *p = m_profile.page(page.key());
        if (!p) {
            page = m_looks.erase(page);
            continue;
        }
        for (auto key = page->begin(); key != page->end();) {
            const DeckKeySpec *spec = nullptr;
            for (const DeckKeySpec &k : p->keys)
                if (k.index == key.key())
                    spec = &k;
            if (!spec || spec->lookCount() <= key->look || faceSignature(*spec) != key->signature)
                key = page->erase(key);
            else
                ++key;
        }
        ++page;
    }
}

DeckSettings DeckService::resolved(const QString &page, const DeckSettings &settings)
{
    DeckSettings out = settings;
    const auto pageLooks = m_looks.constFind(page);
    for (DeckKeySpec &k : out.page)
        if (k.lookCount() > 1) {
            int look = 0;
            if (pageLooks != m_looks.constEnd()) {
                const auto st = pageLooks->constFind(k.index);
                if (st != pageLooks->constEnd() && st->signature == faceSignature(k))
                    look = st->look;
            }
            k = k.shownAs(look);
            if (k.blink && !k.badge.isEmpty())
                k.badgeLit = m_badgeLit; // only a badge that flashes has a dark half
        }
    return out;
}

int DeckService::keyLook(const QString &page, int index) const
{
    return m_looks.value(page).value(index).look;
}

bool DeckService::setKeyLook(const QString &page, int index, int look)
{
    const DeckPage *p = m_profile.page(page);
    if (!p)
        return false;
    const DeckKeySpec *spec = nullptr;
    for (const DeckKeySpec &k : p->keys)
        if (k.index == index)
            spec = &k;
    if (!spec || look < 0 || look >= spec->lookCount() || spec->lookCount() < 2)
        return false;
    if (keyLook(page, index) == look)
        return true;
    LookState st;
    st.look = look;
    st.signature = faceSignature(*spec);
    if (look == 0)
        m_looks[page].remove(index); // look 1 is the default: nothing to remember
    else
        m_looks[page][index] = st;
    if (page == m_nav.current())
        showCurrent(DeckManager::Change::Edit);
    Q_EMIT keyLookChanged(page, index, look);
    return true;
}

bool DeckService::advanceKeyLook(const QString &page, int index)
{
    const DeckPage *p = m_profile.page(page);
    if (!p)
        return false;
    for (const DeckKeySpec &k : p->keys)
        if (k.index == index && k.lookCount() > 1)
            return setKeyLook(page, index, (keyLook(page, index) + 1) % k.lookCount());
    return false;
}

void DeckService::setWindowDelay(int ms)
{
    if (ms > 0)
        m_windowTimer.setInterval(ms);
}

bool DeckService::ignoresWindow(const QString &desktopFile, const QString &windowClass)
{
    static const QStringList ignored = {
        QStringLiteral("org.kde.plasmashell"), QStringLiteral("plasmashell"), // panels, the desktop, popups
        QStringLiteral("org.kde.krunner"), QStringLiteral("krunner"),         // the launcher
        QStringLiteral("org.kde.kcmshell6"), QStringLiteral("kcmshell6"),     // our control panel is one of these
        QStringLiteral("org.kde.systemsettings"), QStringLiteral("systemsettings"),
        QStringLiteral("org.kde.kdeck"), QStringLiteral("kdeck-daemon"),
    };
    for (const QString &id : {desktopFile, windowClass})
        if (!id.isEmpty() && ignored.contains(id, Qt::CaseInsensitive))
            return true;
    return false;
}

void DeckService::windowChanged(const QString &desktopFile, const QString &windowClass, const QString &caption)
{
    if (desktopFile.isEmpty() && windowClass.isEmpty() && caption.isEmpty())
        return; // nothing is focused (lock screen, task switcher)
    if (ignoresWindow(desktopFile, windowClass))
        return;
    m_pendingWindow = Window{desktopFile, windowClass, caption};
    if (m_running)
        m_windowTimer.start();
}

// Looks at the last window that was reported (or at the last one that counted, after the profile changed).
void DeckService::evaluateWindow()
{
    if (m_pendingWindow) {
        m_window = m_pendingWindow;
        m_pendingWindow.reset();
    }
    if (!m_window)
        return;
    const AppRule *hit = DeckStore::matchAppRule(m_profile.apps, m_window->desktopFile, m_window->windowClass, m_window->caption);
    NavAction go;
    go.op = NavAction::Goto;
    if (hit) {
        if (m_activeRule && *m_activeRule == *hit)
            return; // still the same rule: whatever page the person moved to inside the application stays
        if (!m_activeRule) {
            // Remembered once: a rule that follows another one does not replace it. When the page is already the rule's own (the person pressed
            // its key by hand) and no folder is open, there is nothing to go back to: leaving then goes to the start page, otherwise the deck
            // would stay on, say, the Meet keys long after the call.
            const bool alreadyThere = m_nav.current() == hit->page && m_nav.stack().isEmpty();
            m_home = alreadyThere ? QString() : m_nav.current();
            m_homeFolders = alreadyThere ? QStringList() : m_nav.stack();
        }
        m_activeRule = *hit;
        go.page = hit->page;
        navigate(go);
    } else if (m_activeRule) {
        m_activeRule.reset();
        returnHome();
    }
}

// Going to a page forgets the folders, so the way back is put back with the page: otherwise Back would do nothing in a folder
// that was open when an application took over, and the deck could not get out of it.
void DeckService::returnHome()
{
    const bool moved = m_nav.restore(m_home, m_homeFolders);
    m_home.clear();
    m_homeFolders.clear();
    if (!moved)
        return; // the page is the one showing: nothing to draw
    showCurrent(DeckManager::Change::Navigation);
    Q_EMIT currentPageChanged();
    Q_EMIT settingsChanged();
}

bool DeckService::setBrightness(int percent)
{
    if (percent < 0 || percent > 100)
        return false;
    DeckProfile p = m_profile;
    p.brightness = percent;
    return updateProfile(p);
}

void DeckService::arm()
{
    if (m_running)
        m_reload.start();
}

void DeckService::reload()
{
    if (!m_running)
        return;
    // An atomic replace drops the old file from the watcher: watch the new one.
    if (QFileInfo::exists(m_path) && !m_watcher.files().contains(m_path))
        m_watcher.addPath(m_path);
    if (!QFileInfo::exists(m_path))
        return; // deleted: keep what we have

    const auto r = DeckStore::loadProfile(m_path);
    if (!r.ok()) {
        m_fileBroken = true;
        if (r.error != m_lastError)
            report(r.error);
        return;
    }
    m_fileBroken = false;
    setLastError(QString());
    if (r.profile == m_profile)
        return; // our own save, or an edit that changed nothing
    applyProfile(r.profile);
}

void DeckService::report(const QString &message)
{
    setLastError(message);
    Q_EMIT errorOccurred(message);
}

void DeckService::setLastError(const QString &message)
{
    if (m_lastError == message)
        return;
    m_lastError = message;
    Q_EMIT lastErrorChanged();
}
