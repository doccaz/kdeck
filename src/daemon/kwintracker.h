// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>

/// Loads KDeck's tracker script into KWin through its scripting D-Bus API (no installation
/// or kwinrc change needed) and reloads it whenever KWin restarts. The script itself reports the
/// focused window back to the daemon.
class KWinTracker : public QObject
{
    Q_OBJECT
public:
    static constexpr const char *ScriptName = "kdeck-tracker";

    explicit KWinTracker(const QDBusConnection &bus, QObject *parent = nullptr);
    void setServiceName(const QString &name) { m_service = name; }

    void start(const QString &scriptPath);
    void stop();
    bool isInstalled() const { return m_installed; }

Q_SIGNALS:
    void installedChanged(bool installed);
    void failed(const QString &message);

private:
    void install();
    void setInstalled(bool v);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    QString m_service = QStringLiteral("org.kde.KWin");
    QString m_path;
    bool m_started = false;
    bool m_installing = false;
    bool m_installed = false;
};
