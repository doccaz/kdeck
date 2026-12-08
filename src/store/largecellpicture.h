// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QString>

// The picture that goes behind the large cell: exactly 458x196 (the deck shows a question mark for a wider one), black unless
// told otherwise. The deck draws no label there, so the text is drawn into the picture here.
//   picture: a picture file (any format Qt reads; kept in proportion, centred on black), a theme icon ("theme:name|fallback")
//            or empty. One that cannot be read is simply left out: never an error.
//   text:    one line, white with a dark outline, shrunk to fit. At the bottom of a picture, beside a theme icon, or centred
//            when there is nothing else.
// A PNG, or empty when there is no graphical application to draw with.
QByteArray renderLargeCellPicture(const QString &picture, const QString &text);

// Draws `text` at the bottom right of an existing large-cell PNG (the clock or the load is drawn over this picture
// by the deck). `size` and `rgb` are the label settings (0xRRGGBB). `inset` is the clear pixels below the words;
// 16 is the gap that keeps them off the edge. The size is shrunk only when the line would not fit. An empty line,
// a picture that cannot be read, or no graphical application leaves `png` unchanged.
QByteArray paintLargeCellLabel(const QByteArray &png, const QString &text, int size = 10, int rgb = 0xFFFFFF, int inset = 16);

// Draws `text` centred along the bottom of a key picture (196x196), `inset` pixels above the edge. The deck itself
// always draws a label on that edge and has no spacing of its own, so the words are drawn here and the zip text is
// left empty. `size` is a pixel size. An empty picture starts from black. An empty line, or no graphical application,
// leaves `png` unchanged.
QByteArray paintKeyLabel(const QByteArray &png, const QString &text, int size, int rgb, int inset);
