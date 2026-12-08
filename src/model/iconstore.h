// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QSize>
#include <QString>

// Turns any picture the user picks into what the deck can show: a 196x196 PNG. The result lives in a folder this
// program manages, named by its content, so a key keeps its icon when the original is moved or deleted, the daemon
// only ever sees PNG files, and the same picture used twice is stored once.
class IconStore
{
public:
    static QString defaultDir(); // ~/.local/share/kdeck/icons
    explicit IconStore(const QString &dir = defaultDir());

    // The path of the stored icon, or an empty string (and `error` filled in) when the file is not a usable picture.
    // The picture is fitted inside `fit` without stretching, on black. Keys use 196x196; the large cell uses 458x196.
    QString import(const QString &source, QString *error = nullptr, const QSize &fit = QSize(196, 196)) const;

private:
    QString m_dir;
};
