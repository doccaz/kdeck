// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckactions.h"

#include "audioactions.h"
#include "desktopnotifier.h"
#include "obsactions.h"

#include <KLocalizedString>
#include <QPointer>

void DeckActions::setObsActions(ObsActions *obs)
{
    if (!obs) {
        m_engine.setObsRunner(nullptr);
        return;
    }
    m_engine.setObsRunner([obs = QPointer<ObsActions>(obs)](const Action &action, std::function<void(const QString &)> done) {
        if (obs)
            obs->run(action, std::move(done));
        else
            done(i18n("OBS control is not available"));
    });
}

void DeckActions::setAudioActions(AudioActions *audio)
{
    if (!audio) {
        m_engine.setAudioRunner(nullptr);
        return;
    }
    m_engine.setAudioRunner([audio = QPointer<AudioActions>(audio)](const Action &action, std::function<void(const QString &)> done) {
        if (audio)
            audio->run(action, std::move(done));
        else
            done(i18n("Audio control is not available"));
    });
}

DeckActions::DeckActions(DeckService *service, InputSender *sender, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_engine(sender)
{
    // A Text action goes through Klipper's clipboard, a Notify action to the desktop's notification service. (Tests replace
    // these before pressing anything.)
    m_engine.setClipboard(&m_clipboard);
    m_engine.setNotifier([](const QString &title, const QString &body) { return showDesktopNotification(title, body); });
    connect(service, &DeckService::buttonEvent, this, &DeckActions::onKey);
    connect(service, &DeckService::settingsChanged, this, &DeckActions::refreshBindings);
    connect(service, &DeckService::stateChanged, this, [this](DeckManager::State s) {
        if (s == DeckManager::Connected) {
            refreshBindings(); // the file was loaded before the device was looked for
        } else {
            m_engine.releaseAll(); // the device went away: nothing may stay held
            m_gestures.reset();    // and no press may be half way to something
            m_cycling.clear();
        }
    });
    connect(service->manager(), &DeckManager::screenLockedChanged, this, [this](bool locked) {
        if (!locked)
            return;
        m_engine.abandon(); // nothing may stay held, or go on typing into the lock screen
        m_gestures.reset();
        m_cycling.clear();
    });
    connect(&m_gestures, &KeyGestures::gesture, this, &DeckActions::onGesture);
    // The times of a long and of a double press. Studio's 600 ms and a 300 ms wait are the defaults; KDECK_LONG_PRESS_MS and
    // KDECK_DOUBLE_PRESS_MS change them (for trying them out on a real deck). A value that is not a sensible number is ignored.
    KeyGestures::Timings times = m_gestures.timings();
    bool ok = false;
    const int longMs = qEnvironmentVariableIntValue("KDECK_LONG_PRESS_MS", &ok);
    if (ok && longMs >= 100 && longMs <= 5000)
        times.longMs = longMs;
    const int doubleMs = qEnvironmentVariableIntValue("KDECK_DOUBLE_PRESS_MS", &ok);
    if (ok && doubleMs >= 50 && doubleMs <= 2000)
        times.doubleMs = doubleMs;
    m_gestures.setTimings(times);
    connect(&m_engine, &ActionEngine::errorChanged, this, &DeckActions::errorChanged);
    connect(&m_engine, &ActionEngine::errorReported, this, &DeckActions::errorReported);
    refreshBindings();
}

void DeckActions::onKey(const D200::ButtonEvent &e)
{
    // A key with a long or a double press waits to find out how it was pressed. The release of a page key that moved the deck
    // lands here too, on the new page: the detector ignores a release it has no press for.
    if (m_gestures.handles(e.index)) {
        m_gestures.onKey(e.index, e.pressed);
        return;
    }
    // A plain key that cycles through its looks: remember the page at the press, move on at the release.
    if (e.pressed && cycles(e.index))
        m_cycling.insert(e.index, m_service->currentPage());
    if (!e.pressed) {
        const QString page = m_cycling.take(e.index);
        if (!page.isEmpty())
            m_service->advanceKeyLook(page, e.index);
    }
    // Only a press moves the deck. The release of a page key needs no care: by then the page may have changed,
    // but the engine ignores a release for a key it never saw pressed.
    if (e.pressed) {
        for (const DeckKeySpec &k : m_service->settings().page) {
            if (k.index == e.index && k.nav) {
                m_service->navigate(*k.nav);
                return;
            }
        }
    }
    m_engine.onKey(e.index, e.pressed);
}

void DeckActions::onGesture(int key, KeyGestures::Gesture what)
{
    const auto it = m_layout.constFind(key);
    if (it == m_layout.constEnd())
        return;
    // The page the key is on, taken before running anything: a page key moves the deck.
    const QString page = m_service->currentPage();
    const bool cycle = what == KeyGestures::Tap && cycles(key);
    // A copy: running it may move the deck, which replaces the layout under the iterator.
    const KeyBinding binding = what == KeyGestures::Tap ? it->normal : what == KeyGestures::Long ? it->longPress : it->doublePress;
    if (binding.nav)
        m_service->navigate(*binding.nav);
    else if (binding.action)
        m_engine.trigger(*binding.action);
    if (cycle) // a key with a long or a double press moves its look on a tap, after what the tap does
        m_service->advanceKeyLook(page, key);
}

bool DeckActions::cycles(int key) const
{
    for (const DeckKeySpec &k : m_service->settings().page)
        if (k.index == key)
            return k.cycle;
    return false;
}

void DeckActions::refreshBindings()
{
    const ActionBindings wanted = DeckStore::bindingsFrom(m_service->settings());
    if (!(wanted == m_engine.bindings())) // a brightness change must not let go of a held key
        m_engine.setBindings(wanted);
    const DeckStore::GestureLayout layout = DeckStore::gestureLayoutFrom(m_service->settings());
    if (!(layout == m_layout)) { // ... nor drop a press that is half way to being a long or a double one
        m_layout = layout;
        QMap<int, KeyGestures::KeyConfig> keys;
        for (auto it = layout.cbegin(); it != layout.cend(); ++it)
            keys.insert(it.key(), {!it->longPress.isEmpty(), !it->doublePress.isEmpty()});
        m_gestures.setKeys(keys);
    }
}
