// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckservice.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

DeckService::DeckService(DeckManager::Hooks hooks, const QString &path, QObject *parent)
    : QObject(parent)
    , m_manager(std::move(hooks))
    , m_path(path)
{
    m_reload.setSingleShot(true);
    m_reload.setInterval(150);
    connect(&m_reload, &QTimer::timeout, this, &DeckService::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &DeckService::arm);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &DeckService::arm);

    connect(&m_manager, &DeckManager::stateChanged, this, &DeckService::stateChanged);
    connect(&m_manager, &DeckManager::buttonEvent, this, &DeckService::buttonEvent);
    connect(&m_manager, &DeckManager::deviceInfoReceived, this, &DeckService::deviceInfoReceived);
    connect(&m_manager, &DeckManager::errorOccurred, this, &DeckService::report);
}

void DeckService::setReloadDelay(int ms)
{
    if (ms > 0)
        m_reload.setInterval(ms);
}

void DeckService::start()
{
    if (m_running)
        return;
    m_running = true;

    const QString dir = QFileInfo(m_path).absolutePath();
    QDir().mkpath(dir);

    if (QFileInfo::exists(m_path)) {
        const auto r = DeckStore::load(m_path);
        if (r.ok()) {
            m_fileBroken = false;
            m_manager.setSettings(r.settings);
        } else {
            m_fileBroken = true;
            report(r.error); // the defaults stay in force
        }
    }

    m_watcher.addPath(dir);
    if (QFileInfo::exists(m_path))
        m_watcher.addPath(m_path);
    m_manager.start();
}

void DeckService::stop()
{
    if (!m_running)
        return;
    m_running = false;
    m_reload.stop();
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
    if (settings == m_manager.settings())
        return true;

    if (m_fileBroken && QFile::exists(m_path)) {
        QFile::remove(m_path + QStringLiteral(".broken"));
        QFile::copy(m_path, m_path + QStringLiteral(".broken"));
    }
    if (!DeckStore::save(m_path, settings, error))
        return false;
    m_fileBroken = false;
    setLastError(QString());
    m_manager.setSettings(settings);
    if (m_running && QFileInfo::exists(m_path) && !m_watcher.files().contains(m_path))
        m_watcher.addPath(m_path);
    Q_EMIT settingsChanged();
    return true;
}

bool DeckService::setBrightness(int percent)
{
    if (percent < 0 || percent > 100)
        return false;
    DeckSettings s = m_manager.settings();
    s.brightness = percent;
    return updateSettings(s);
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

    const auto r = DeckStore::load(m_path);
    if (!r.ok()) {
        m_fileBroken = true;
        if (r.error != m_lastError)
            report(r.error);
        return;
    }
    m_fileBroken = false;
    setLastError(QString());
    if (r.settings == m_manager.settings())
        return; // our own save, or an edit that changed nothing
    m_manager.setSettings(r.settings);
    Q_EMIT settingsChanged();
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
