// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QJsonObject>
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

// `font`, when set, is written into every key as ViewParam[0].Font, which is where Studio puts the
// style. On firmware 5.3.1 the face still did not change. An empty object leaves the field out.
PageZip buildPageZip(const QList<PageKey> &keys, const QJsonObject &font = {});

} // namespace D200
