// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

// The applications installed on this desktop, read from the .desktop files, so that a per-application rule can be
// made by choosing an application instead of typing its id. The id is the desktop file's name without ".desktop"
// (a file in a subfolder takes the folder names joined with "-", as the desktop entry specification says), which is
// also what KWin reports as the window's desktop file name for most applications.
class AppCatalog
{
public:
    static QStringList defaultDirs(); // the "applications" folders of the XDG data dirs, the user's first
    explicit AppCatalog(const QStringList &dirs = defaultDirs());

    // Each entry: {id, name, icon}. Sorted by name, case-insensitive; an id found in an earlier folder hides later ones.
    // Entries that are hidden (NoDisplay, Hidden) or are not applications are left out.
    QVariantList list() const;

private:
    QStringList m_dirs;
};
