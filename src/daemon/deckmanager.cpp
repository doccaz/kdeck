// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckmanager.h"

#include <memory>

#include "d200transport.h"
#include "hidrawtransport.h"
#include "pagezip.h"

namespace {
constexpr int DefaultScanMs = 2000;
constexpr int MinHighlightMs = 80; // a tap must still be seen
// The deck takes about 28 single pictures a second (measured; at 30 a second the write waits for the deck, nothing is lost and it
// looked smooth). A step never comes sooner than this per picture it carries, whatever the setting says: a faster wipe would only
// make the daemon wait for the write.
constexpr int MsPerPicture = 30;
// The large cell spans the last two columns; its picture arrives with the column it starts in.
int columnOf(int index) { return index == D200::LargeCellIndex ? 3 : index % D200::PageColumns; }
}

DeckManager::DeckManager(Hooks hooks, QObject *parent)
    : QObject(parent)
    , m_hooks(std::move(hooks))
{
    m_timer.setInterval(DefaultScanMs);
    connect(&m_timer, &QTimer::timeout, this, &DeckManager::scanNow);
    m_statsTimer.setInterval(2000);
    connect(&m_statsTimer, &QTimer::timeout, this, &DeckManager::sendLargeCell);
    m_wipeTimer.setSingleShot(true);
    connect(&m_wipeTimer, &QTimer::timeout, this, &DeckManager::nextWipeStep);
    m_uploadTimer.setSingleShot(true);
    connect(&m_uploadTimer, &QTimer::timeout, this, &DeckManager::sendWaitingEdits);
    connect(&m_client, &D200Client::buttonEvent, this, &DeckManager::onButton);
    connect(&m_client, &D200Client::deviceInfoReceived, this, &DeckManager::deviceInfoReceived);
    connect(&m_client, &D200Client::connectedChanged, this, &DeckManager::onClientConnected);
}

DeckManager::Hooks DeckManager::systemHooks()
{
    auto stats = std::make_shared<SystemStats>();
    return {[] { return HidrawTransport::findDevices(); },
            [](const QString &path) -> D200Transport * {
                auto *t = new HidrawTransport;
                if (!t->open(path)) {
                    delete t;
                    return nullptr;
                }
                return t;
            },
            [stats] { return stats->sample(); }};
}

void DeckManager::setStatsInterval(int ms)
{
    if (ms > 0)
        m_statsTimer.setInterval(ms);
}

void DeckManager::sendLargeCell()
{
    D200::SmallWindow w;
    w.mode = m_settings.largeCell;
    w.twelveHour = m_settings.largeCellTwelveHour;
    if (w.mode == D200::SmallWindow::Stats && m_hooks.stats) {
        const StatsSample s = m_hooks.stats();
        w.cpu = s.cpu;
        w.mem = s.mem;
        w.gpu = s.gpu;
    }
    m_client.setSmallWindow(w); // sent at once when a session is running, otherwise kept for the session's start
}

// The numbers only need refreshing while the deck is there and shows them.
void DeckManager::updateStatsTimer()
{
    if (m_state == Connected && m_settings.largeCell == D200::SmallWindow::Stats)
        m_statsTimer.start();
    else
        m_statsTimer.stop();
}

void DeckManager::setScanInterval(int ms)
{
    if (ms > 0)
        m_timer.setInterval(ms);
}

void DeckManager::start()
{
    if (!m_running) {
        m_running = true;
        m_timer.start();
    }
    scanNow();
}

void DeckManager::stop()
{
    m_running = false;
    m_timer.stop();
    if (m_state == Connected && lightFor(m_settings, m_locked) != m_settings.brightness)
        m_client.setBrightness(m_settings.brightness); // nobody would be left to turn the deck on again
    drop();
    m_client.stop();
}

void DeckManager::scanNow()
{
    if (m_state == Connected)
        return;
    const QStringList paths = m_hooks.scan();
    if (paths.isEmpty()) {
        m_failedPath.clear();
        return;
    }
    connectTo(paths.first());
}

void DeckManager::connectTo(const QString &path)
{
    D200Transport *t = m_hooks.open(path);
    if (!t || !t->isOpen()) {
        delete t;
        if (path != m_failedPath)
            Q_EMIT errorOccurred(QStringLiteral("cannot open %1").arg(path));
        m_failedPath = path;
        return;
    }
    m_failedPath.clear();
    t->setParent(this);
    m_transport = t;
    m_path = path;

    m_client.setLabelStyle(m_settings.labelStyle); // not started yet: stored, sent by start()
    sendLargeCell();                               // likewise
    m_client.setTransport(t);
    if (!m_client.start()) {
        drop();
        Q_EMIT errorOccurred(QStringLiteral("cannot start a session on %1").arg(path));
        return;
    }
    apply();
    setState(Connected);
    updateStatsTimer(); // after the state change: the timer only runs while connected
}

void DeckManager::drop()
{
    const bool wasConnected = m_state == Connected;
    forgetShown(); // a new session starts with a full upload
    m_state = NoDevice; // before touching the client, so its connectedChanged(false) is ignored
    m_statsTimer.stop();
    m_path.clear();
    m_client.stop();
    m_client.setTransport(nullptr);
    if (m_transport) {
        m_transport->disconnect(this);
        m_transport->deleteLater();
        m_transport = nullptr;
    }
    if (wasConnected)
        Q_EMIT stateChanged(NoDevice);
}

void DeckManager::apply()
{
    cancelWipe(); // the whole page goes out now
    m_client.setBrightness(lightFor(m_settings, m_locked));
    const auto page = DeckStore::toPageKeys(m_settings);
    if (!page.ok()) {
        Q_EMIT errorOccurred(page.error);
        return;
    }
    // With nothing to draw on the keys they are left alone (the factory theme stays), but the large cell always gets its
    // black picture, which is the last entry: otherwise the deck draws its logo behind the clock.
    const QList<D200::PageKey> toSend = DeckStore::hasVisibleContent(m_settings) ? page.keys : QList<D200::PageKey>{page.keys.last()};
    QString err;
    if (!uploadKeys(toSend, true, &err))
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
}

bool DeckManager::uploadKeys(const QList<D200::PageKey> &keys, bool full, QString *err)
{
    QList<D200::PageKey> toSend = keys;
    const bool diff = !full && !m_shown.isEmpty();
    if (diff) {
        toSend.clear();
        for (const auto &k : keys)
            if (differs(k))
                toSend.append(k);
        if (toSend.isEmpty())
            return true; // the deck already shows all of it
    }
    if (!sendPage(toSend, diff, err)) {
        forgetShown(); // unknown now: the next upload is a full one
        return false;
    }
    if (!diff) {
        m_shown.clear();
        m_flashed.clear(); // every key was drawn again
    }
    for (const auto &k : toSend) {
        m_shown.insert(k.index, k);
        m_flashed.remove(k.index); // drawn over the highlight
    }
    return true;
}

bool DeckManager::sendPage(const QList<D200::PageKey> &keys, bool partial, QString *err)
{
    if (!m_client.uploadPage(keys, partial, err))
        return false;
    m_lastUpload.restart(); // the deck is busy with it from now
    return true;
}

// The real deck loses a partial update that arrives while it is still drawing the one before (measured with a trace of the writes: a
// second update 34 ms after the first was never drawn, one 68 ms after it was). An edit that would start inside the gap waits for it,
// and everything that has changed by then goes out as one update, so a burst of edits costs one update and shows its last state.
bool DeckManager::holdBack()
{
    if (m_hooks.uploadGapMs <= 0 || m_shown.isEmpty() || !m_lastUpload.isValid())
        return false;
    const qint64 waited = m_lastUpload.elapsed();
    if (waited >= m_hooks.uploadGapMs)
        return false;
    if (!m_uploadTimer.isActive())
        m_uploadTimer.start(int(m_hooks.uploadGapMs - waited));
    return true;
}

void DeckManager::sendWaitingEdits()
{
    if (m_state != Connected)
        return;
    if (holdBack())
        return; // something else (a key coming back from its highlight) was drawn since this was scheduled: wait out what is left of the gap
    const auto page = DeckStore::toPageKeys(m_settings);
    QString err;
    if (!page.ok())
        Q_EMIT errorOccurred(page.error);
    else if (!uploadKeys(page.keys, false, &err))
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
}

bool DeckManager::differs(const D200::PageKey &k) const
{
    if (m_flashed.contains(k.index))
        return true; // the deck shows the highlight, whatever m_shown says
    const auto it = m_shown.constFind(k.index);
    return it == m_shown.constEnd() || it->text != k.text || it->iconName != k.iconName || it->iconData != k.iconData;
}

void DeckManager::forgetShown()
{
    m_shown.clear();
    m_flashed.clear();
    m_uploadTimer.stop(); // what was waiting is not on a deck any more; the next session starts with a full upload
    cancelWipe();
}

// --- press feedback ----------------------------------------------------------------------------------------------------------------
void DeckManager::onButton(const D200::ButtonEvent &event)
{
    // The highlight goes up before anyone else hears of the press, so a page key lights up the key that was pressed and not
    // whatever the new page has there. A press also ends a wipe that is still arriving: the new page's actions are already in
    // force, so what the person sees must be that page, whole.
    if (event.pressed) {
        if (m_locked)
            return; // nothing may happen behind the lock screen (releases still pass, to finish what was begun before it)
        finishWipe();
        pressKey(event.index);
    } else {
        releaseKey(event.index);
    }
    Q_EMIT buttonEvent(event);
}

void DeckManager::pressKey(int index)
{
    if (m_state != Connected || m_settings.feedback.press != Feedback::PressHighlight)
        return;
    const auto lit = m_flashed.find(index);
    if (lit != m_flashed.end()) { // already lit (a quick second press): keep it lit for this one too
        lit->since.restart();
        lit->released = false;
        lit->id = ++m_flashCount;
        return;
    }
    const auto base = m_shown.constFind(index);
    if (base == m_shown.constEnd())
        return; // not known what the key shows: nothing to light up, and nothing to come back to
    const D200::PageKey look = DeckStore::pressedLook(*base);
    if (look.iconData.isEmpty())
        return;
    QString err;
    if (!sendPage({look}, true, &err)) {
        forgetShown();
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
        return;
    }
    Flash f;
    f.since.start();
    f.id = ++m_flashCount;
    m_flashed.insert(index, f);
}

void DeckManager::releaseKey(int index)
{
    const auto lit = m_flashed.find(index);
    if (lit == m_flashed.end())
        return;
    const qint64 left = MinHighlightMs - lit->since.elapsed();
    if (left <= 0) {
        restoreKey(index);
        return;
    }
    lit->released = true;
    const quint64 id = lit->id;
    QTimer::singleShot(left, this, [this, index, id] {
        const auto f = m_flashed.constFind(index);
        if (f != m_flashed.constEnd() && f->id == id && f->released)
            restoreKey(index);
    });
}

// Draws what the key is meant to show: the CURRENT picture, which a page change since the press may have replaced.
void DeckManager::restoreKey(int index)
{
    if (m_state == Connected && holdBack())
        return; // too soon after the last update to be drawn: the key stays marked as lit, so sendWaitingEdits() draws it again, with what else has changed
    m_flashed.remove(index);
    const auto base = m_shown.constFind(index);
    if (base == m_shown.constEnd() || m_state != Connected)
        return;
    QString err;
    if (!sendPage({*base}, true, &err)) {
        forgetShown();
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
    }
}

// --- page transition -------------------------------------------------------------------------------------------------------------
bool DeckManager::startWipe(const QList<D200::PageKey> &keys)
{
    if (m_shown.isEmpty())
        return false; // nothing known to wipe over: a full upload
    QMap<int, QList<D200::PageKey>> columns; // in order, left to right
    for (const auto &k : keys)
        if (differs(k))
            columns[columnOf(k.index)].append(k);
    if (columns.size() < 2)
        return false; // one column (or none) arriving is the same as a plain upload
    m_wipe = columns.values();
    nextWipeStep();
    return true;
}

void DeckManager::nextWipeStep()
{
    if (m_wipe.isEmpty())
        return;
    if (m_state != Connected || m_shown.isEmpty()) {
        cancelWipe();
        return;
    }
    const QList<D200::PageKey> step = m_wipe.takeFirst();
    QString err;
    if (!uploadKeys(step, false, &err)) { // forgets what the deck shows, which ends the wipe
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
        return;
    }
    if (!m_wipe.isEmpty())
        // (never closer than the gap: the deck drops an update that comes too soon after the one before it, see holdBack())
        m_wipeTimer.start(qMax(qMax(m_settings.feedback.transitionMs, int(step.size()) * MsPerPicture), m_hooks.uploadGapMs));
}

void DeckManager::finishWipe()
{
    if (m_wipe.isEmpty())
        return;
    QList<D200::PageKey> rest;
    for (const auto &step : m_wipe)
        rest += step;
    cancelWipe(); // first: the upload below may fail, which forgets everything
    QString err;
    if (m_state == Connected && !m_shown.isEmpty() && holdBack())
        return; // too soon after the last column: sendWaitingEdits() sends what the deck lacks of the page when the gap is over
    if (m_state == Connected && !m_shown.isEmpty() && !uploadKeys(rest, false, &err))
        Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
}

void DeckManager::cancelWipe()
{
    m_wipeTimer.stop();
    m_wipe.clear();
}

void DeckManager::setSettings(const DeckSettings &settings, Change how)
{
    const DeckSettings old = m_settings;
    m_settings = settings;
    const bool styleChanged = old.labelStyle.toJson() != settings.labelStyle.toJson();
    if (styleChanged)
        m_client.setLabelStyle(settings.labelStyle); // sent right away when a session is running
    if (old.largeCell != settings.largeCell || old.largeCellTwelveHour != settings.largeCellTwelveHour) {
        if (m_state == Connected)
            sendLargeCell(); // without a device there is nothing to send to; connecting sends it
        updateStatsTimer();
    }
    if (m_state != Connected)
        return;
    if (lightFor(old, m_locked) != lightFor(settings, m_locked))
        m_client.setBrightness(lightFor(settings, m_locked));
    // A later 0x000B changes size and leaves the drawn face as it is. The page is uploaded again so
    // the style, including ViewParam.Font, matches what Studio sends. Firmware 5.3.1 still uses one face and one weight.
    if (styleChanged || !DeckStore::samePageContent(old, settings)) {
        cancelWipe(); // a newer page replaces the one that was still arriving
        m_uploadTimer.stop(); // an edit that was waiting is part of this one (or waits again below, for what is left of the gap)
        const auto page = DeckStore::toPageKeys(settings);
        QString err;
        if (!page.ok())
            Q_EMIT errorOccurred(page.error);
        else if (how == Change::Navigation && !styleChanged && settings.feedback.transition == Feedback::TransitionWipe && startWipe(page.keys))
            return; // the columns are on their way
        else if (!styleChanged && holdBack())
            return; // too soon after the last update: sendWaitingEdits() sends it, with whatever else has changed by then
        else if (!uploadKeys(page.keys, styleChanged, &err))
            Q_EMIT errorOccurred(QStringLiteral("page upload failed: %1").arg(err));
    }
}

void DeckManager::setScreenLocked(bool locked)
{
    if (locked == m_locked)
        return;
    const int before = lightFor(m_settings, m_locked);
    m_locked = locked;
    if (m_state == Connected && before != lightFor(m_settings, m_locked))
        m_client.setBrightness(lightFor(m_settings, m_locked));
    Q_EMIT screenLockedChanged(locked);
}

void DeckManager::applyNow()
{
    if (m_state == Connected)
        apply();
}

void DeckManager::setState(State s)
{
    if (m_state == s)
        return;
    m_state = s;
    Q_EMIT stateChanged(s);
}

void DeckManager::onClientConnected(bool connected)
{
    if (!connected && m_state == Connected)
        drop();
}
