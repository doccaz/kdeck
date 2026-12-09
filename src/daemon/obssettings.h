// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Where OBS Studio's WebSocket server is and the password for it. Kept in a file of its own (~/.config/kdeck/obs.json, readable by its
// owner only) and NOT in the profile: the profile is a property anyone on the session bus can read and it is exported in presets, and
// a password does not belong in either.
#pragma once

#include <QString>

struct ObsConnection {
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 4455; // obs-websocket's default
    QString password;    // empty: the server asks for none
    bool operator==(const ObsConnection &o) const { return host == o.host && port == o.port && password == o.password; }
};

namespace ObsSettings {
constexpr int MaxPasswordLength = 1000;

QString defaultPath();
// The file's connection. A missing file gives the defaults (*exists false, no error); a file that cannot be used gives the defaults, *exists
// true and the reason in *error.
ObsConnection load(const QString &path, bool *exists, QString *error);
// Writes it (atomically, mode 0600). Refuses a connection that cannot be used, saying why in *error.
bool save(const QString &path, const ObsConnection &connection, QString *error);
// Why a host, a port or a password cannot be used (empty when it can).
QString problem(const ObsConnection &connection);
} // namespace ObsSettings
