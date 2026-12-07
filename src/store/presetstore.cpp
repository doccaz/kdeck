// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "presetstore.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

QStringList PresetStore::defaultDirs()
{
    QStringList dirs;
    const QString override = qEnvironmentVariable("KULANZI_PRESET_DIR");
    if (!override.isEmpty())
        dirs << override;
    for (const QString &d : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
        dirs << d + QStringLiteral("/kulanzi/presets");
    return dirs;
}

PresetStore::PresetStore(const QStringList &dirs)
    : m_dirs(dirs)
{
}

QList<PresetInfo> PresetStore::list() const
{
    QList<PresetInfo> out;
    QSet<QString> seen;
    for (const QString &dir : m_dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : files) {
            const QString id = fi.completeBaseName();
            if (seen.contains(id))
                continue; // an earlier folder has it
            const auto r = DeckStore::loadProfile(fi.absoluteFilePath());
            if (!r.ok())
                continue;
            seen.insert(id);
            out.append({id, r.profile.name.isEmpty() ? id : r.profile.name, r.profile.description, fi.absoluteFilePath()});
        }
    }
    std::sort(out.begin(), out.end(), [](const PresetInfo &a, const PresetInfo &b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    return out;
}

std::optional<DeckProfile> PresetStore::load(const QString &id, QString *error) const
{
    auto fail = [&](const QString &why) -> std::optional<DeckProfile> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    if (id.isEmpty() || id.contains(QLatin1Char('/')) || id.contains(QLatin1Char('\\')) || id.startsWith(QLatin1Char('.')))
        return fail(QStringLiteral("\"%1\" is not a preset name").arg(id));
    for (const QString &dir : m_dirs) {
        const QString path = QDir(dir).absoluteFilePath(id + QStringLiteral(".json"));
        if (!QFileInfo::exists(path))
            continue;
        const auto r = DeckStore::loadProfile(path);
        if (!r.ok())
            return fail(r.error);
        return r.profile;
    }
    return fail(QStringLiteral("There is no preset \"%1\"").arg(id));
}
