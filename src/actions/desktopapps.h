// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QString>
#include <QStringList>

// Which desktop file an application id means. The daemon (to start an application) and the control panel (to list them) must agree,
// so both use these rules: the folders are the "applications" folders of the XDG data dirs, the user's first; an id is the file's
// path below its folder without ".desktop", with folder separators turned into dashes (kde/tool.desktop is "kde-tool"); and when a
// folder earlier in the list has the id, it is the one that counts, even if a later folder has it too.
namespace DesktopApps {

QStringList defaultDirs();
// "kde/tool.desktop" -> "kde-tool"
QString idForRelativePath(QString relativePath);
// The path of the desktop file for an id, or an empty string when none of the folders has it (or the id is not a plain id).
QString fileForId(const QString &id, const QStringList &dirs = defaultDirs());

} // namespace DesktopApps
