// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "action.h"
#include "appcatalog.h"
#include "deckstore.h"
#include "iconstore.h"

#include <QMap>
#include <QStringList>

// Brings a layout exported from Ulanzi Studio (a *.ulanziDeckProfile, a zip) across: the pages, the keys' labels and
// pictures, and what the keys do where KDeck has the same thing. The file is somebody else's, so it is treated as hostile:
//  - it is read in memory with bounded sizes (ZipReader) and nothing in it is ever used as a path;
//  - pictures are decoded only as PNG, JPEG, GIF, WebP, BMP or SVG up to 4096 px, and stored as the program's own 196x196 PNGs;
//  - the file can never choose what runs: a website key becomes an Open action and only for http, https and mailto addresses; a key
//    that opens a Windows program starts an installed application only by a fixed table of well-known names or an unambiguous exact
//    match, never with arguments; every other kind of key maps to a key combination or to nothing. It never creates an action that
//    opens a file;
//  - a text key becomes a Text action, but the file's "press Enter afterwards" is never imported and a text with a line break is
//    left without an action (pasted into a terminal, either could run something the file chose);
//  - the result is checked the way a saved profile is, and refused if it would not load.
// What cannot be carried over is reported, not guessed at: the key keeps its label and picture but has no action.
struct StudioImportResult {
    DeckProfile profile;       // pages and start page; every other setting is the default (the caller keeps the user's)
    QString error;             // not empty: nothing was imported
    QString profileName;       // the name the file gives itself
    QStringList notes;         // what was left out or changed, one line each, for the person importing
    int pages = 0;
    int keys = 0;              // keys that show something or do something
    bool ok() const { return error.isEmpty(); }
};

class StudioImport
{
public:
    static constexpr int MaxPages = 32;
    static constexpr int MaxFileSize = 64 * 1024 * 1024;
    static constexpr int MaxPictureSize = 8 * 1024 * 1024; // bytes, one picture
    static constexpr int MaxPicturePixels = 4096;          // width and height
    static constexpr int MaxLabel = 40;

    // `apps` is what is installed here: the keys that open a Windows program are matched against it. It is read when needed.
    explicit StudioImport(const IconStore &icons, const AppCatalog &apps = AppCatalog());

    StudioImportResult fromFile(const QString &path) const;
    StudioImportResult fromBytes(const QByteArray &zip) const;

    // --- the translations, public so that they can be tested one by one --------------------------------
    // "Ctrl+Shift+D", "Win+Alt+R", "回车", "Alt+空格": the text of a key combination in KDeck's form ("ctrl+shift+d"), or an
    // empty string when a key is not one KDeck has. Windows' names and the Chinese names the program writes on a Chinese
    // system are both understood. NumPad Enter becomes Enter and the right Alt key becomes Alt.
    static QString hotkeyToKeyText(const QString &hotkey);
    // "Volumn_Down" (sic), "Play_Pause", "Next_Track": the media key, or an empty string.
    static QString multimediaToKeyText(const QString &name);
    // An Open action for an http, https or mailto address; nothing for anything else (no spaces, quotes, backslashes or control
    // characters, at most 900 characters). Never a file: a path named inside somebody else's file is not ours to open.
    static std::optional<Action> websiteAction(const QString &address);
    // "C:\\Program Files\\Mozilla Firefox\\firefox.exe" -> "firefox": the program's name, lower case, without folders or .exe/.lnk.
    static QString windowsProgramName(const QString &path);
    // The desktop id of the installed application that stands for a Windows program, or an empty string. A table of well-known
    // programs is tried first, the first one that is installed winning; otherwise the name must match exactly one installed
    // application (its id, the last part of its id, or its name, ignoring case). `installed` is AppCatalog::list().
    static QString installedAppFor(const QString &programName, const QVariantList &installed);

private:
    IconStore m_icons;
    AppCatalog m_apps;
};
