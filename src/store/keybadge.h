// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QString>

constexpr int BadgeStripHeight = 30; // the pixels at the top of a key that a badge covers

// Draws a status badge (one of DeckStore::badgeNames) over a key's picture (196x196): a coloured strip across the top with a word on it that says
// what the look means. The words are the iconography of broadcast and recording equipment and are not translated; the colour is never the only
// difference between two badges.
//   rec     red strip, REC       recording
//   live    red strip, LIVE      on air
//   preview green strip, PVW     the scene that is next
//   on      blue strip, ON       a mode that is on
//   inuse   blue strip, IN USE   the one of several that is chosen (a scene collection, a profile, a transition)
//   muted   red strip, MUTED     muted
//   buffer  amber strip, REPLAY  running without being on air (the replay buffer)
// An empty picture starts from black. An empty or unknown badge, a picture that cannot be read, or no graphical application leaves `png` unchanged.
QByteArray paintKeyBadge(const QByteArray &png, const QString &badge);
