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
