// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "daemonlink.h"
#include "profileeditor.h"

#include <KQuickConfigModule>

// The System Settings module. It edits a working copy of the daemon's profile and sends it back with Apply;
// it never touches deck.json itself.
class KulanziKCM : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(ProfileEditor *editor READ editor CONSTANT)
    Q_PROPERTY(DaemonLink *daemon READ daemon CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveErrorChanged)
public:
    KulanziKCM(QObject *parent, const KPluginMetaData &metaData);
    ProfileEditor *editor() { return &m_editor; }
    DaemonLink *daemon() { return &m_link; }
    QString version() const { return m_version; }
    QString saveError() const { return m_saveError; }

    void load() override; // Reset: drop the edits and take the daemon's profile
    void save() override; // Apply: send the edited profile to the daemon

Q_SIGNALS:
    void saveErrorChanged();

private:
    ProfileEditor m_editor;
    DaemonLink m_link;
    QString m_version;
    QString m_saveError;
};
