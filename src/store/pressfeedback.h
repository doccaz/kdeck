// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>

// What a key looks like while it is held. The keycap's own movement is physical; this is the host's answer, drawn into the same
// picture the key already shows, so the key's meaning stays readable: it is lightened and gets a bright border.
namespace PressFeedback {

// A PNG in, a PNG of the same size out. An empty array for anything that is not a picture.
QByteArray highlighted(const QByteArray &png);

} // namespace PressFeedback
