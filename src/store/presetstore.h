// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckstore.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

struct PresetInfo {
    QString id;          // the file name without ".json"
    QString name;        // the profile's name, or the id
    QString description;
    QString path;
};

// Ready-made profiles shipped with the system (and any the user adds): *.json files in the presets folders.
// Only files that are valid profiles are listed. When two folders have a preset with the same id, the earlier folder wins.
class PresetStore
{
public:
    // $KULANZI_PRESET_DIR first when set (for development and tests), then <data dir>/kulanzi/presets for the user's
    // data dir and the system ones, in that order.
    static QStringList defaultDirs();
    explicit PresetStore(const QStringList &dirs = defaultDirs());

    QList<PresetInfo> list() const; // sorted by name
    // `error` says why when nothing comes back. An id is a plain file name: it can never point outside the folders.
    std::optional<DeckProfile> load(const QString &id, QString *error = nullptr) const;

private:
    QStringList m_dirs;
};
