// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "kcm.h"

#include <KPluginFactory>

K_PLUGIN_CLASS_WITH_JSON(KulanziKCM, "kcm_kulanzi.json")

KulanziKCM::KulanziKCM(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
    , m_version(metaData.version())
{
    setButtons(Apply);
    setRepresentsDefaults(false); // there is no sensible "default deck": Default would only erase the user's pages
    connect(&m_editor, &ProfileEditor::dirtyChanged, this, [this] { setNeedsSave(m_editor.dirty()); });
    connect(&m_link, &DaemonLink::profileReceived, this, [this] { m_editor.setBase(m_link.profile()); });
    connect(&m_link, &DaemonLink::applyFinished, this, [this](bool ok, const QString &error) {
        if (ok)
            m_editor.markSaved();
        const QString shown = ok ? QString() : error;
        if (shown != m_saveError) {
            m_saveError = shown;
            Q_EMIT saveErrorChanged();
        }
    });
    m_link.start();
    if (m_link.loaded())
        m_editor.setBase(m_link.profile());
}

void KulanziKCM::load()
{
    m_editor.revert();
}

void KulanziKCM::save()
{
    m_link.apply(m_editor.toJson());
}

#include "kcm.moc"
