// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// A key's icon can be a file or an icon from the desktop's theme, written "theme:name". Several names may be given,
// separated by "|"; the first one the theme has is used ("theme:chromium|internet-web-browser").
bool isThemeIcon(const QString &spec);
QStringList themeIconNames(const QString &spec);

// The key picture for a theme icon: the icon drawn on a black 196x196 PNG. With a label the icon is smaller and sits
// higher, leaving the bottom strip for the text the deck draws; without one it is larger and centred. Dark single-colour
// icons (a light theme's glyphs) are lightened so they show on black. Empty when no name in the spec is in the theme, or
// when there is no graphical application to ask (the daemon and the panel have one; a bare test may not).
QByteArray renderThemeIcon(const QString &spec, bool hasLabel);
