// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// Builds the zip the D200 expects for SetButtons / PartialUpdateButtons:
// `manifest.json` and `icons/<name>` at the zip root, deflate level 1, no
// directory entries, no extra fields. Layout verified on hardware, see
// docs/protocol.md.
namespace D200 {

struct PageKey {
    int index = 0;        // 0..12 = row * 5 + column (the large cell is not supported yet)
    QString text;         // optional label
    QString iconName;     // file name inside icons/, e.g. "test.png"; empty = no icon
    QByteArray iconData;  // PNG, 196x196 recommended
};

struct PageZip {
    QByteArray data;       // empty when `error` is set
    int dummyRetries = 0;  // how many times a dummy.txt had to grow to dodge the continuation-byte bug
    QString error;
};

constexpr int PageColumns = 5;

// "col_row" key used by manifest.json for a key index.
QString manifestKey(int index);

PageZip buildPageZip(const QList<PageKey> &keys);

} // namespace D200
