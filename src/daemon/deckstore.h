// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "action.h"
#include "d200client.h"

#include <QList>
#include <QString>
#include <optional>

// What the daemon puts on the device: brightness, label style and the current page.
// Stored as JSON v1 (default ~/.config/kulanzi/deck.json). Icons are referenced by
// file path and read when the page is uploaded.
struct DeckKeySpec {
    int index = 0;      // 0..12 = the keys, 13 = the large cell (an action only: it cannot be drawn on yet)
    QString text;
    QString iconPath;   // PNG file, empty = no icon
    std::optional<Action> action; // what pressing the key does on the desktop
    bool operator==(const DeckKeySpec &o) const
    {
        return index == o.index && text == o.text && iconPath == o.iconPath && action == o.action;
    }
};

struct DeckSettings {
    int brightness = 86; // the Windows app's default
    D200::LabelStyle labelStyle;
    QList<DeckKeySpec> page;
    // Page order matters (it is the upload order), label style compares by what is sent to the device.
    bool operator==(const DeckSettings &o) const
    {
        return brightness == o.brightness && labelStyle.toJson() == o.labelStyle.toJson() && page == o.page;
    }
};

namespace DeckStore {

constexpr int MaxKeyIndex = 13; // the large cell

struct LoadResult {
    DeckSettings settings;
    QString error; // empty on success; a missing file is not an error (defaults are returned)
    bool ok() const { return error.isEmpty(); }
};

QString defaultPath();
// The same JSON as the file, for D-Bus and tests. `error` is empty on success.
LoadResult parse(const QByteArray &json);
QByteArray serialize(const DeckSettings &settings);
LoadResult load(const QString &path);
// Atomic (write to a temporary file, then rename).
bool save(const QString &path, const DeckSettings &settings, QString *error = nullptr);

struct PageResult {
    QList<D200::PageKey> keys;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

// The action of every key that has one.
ActionBindings bindingsFrom(const DeckSettings &settings);
// Do the two settings put the same thing on the keys' displays? Actions do not count, and neither do keys that
// show nothing. A page upload is only needed when this is false.
bool samePageContent(const DeckSettings &a, const DeckSettings &b);

// Reads the icon files. Icons must be PNG; each is stored in the zip under a name made from
// its content hash, so identical files share one entry and different files never collide.
// Keys with no text and no icon, and the large cell, are left out: there is nothing to draw on them.
PageResult toPageKeys(const DeckSettings &settings);

} // namespace DeckStore
