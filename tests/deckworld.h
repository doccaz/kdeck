// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckmanager.h"
#include "fakeD200.h"

#include <QPointer>

namespace DeckWorld {

quint16 cmdOf(const QByteArray &rep) { return quint16((quint8(rep[2]) << 8) | quint8(rep[3])); }

// A message starts with 7C 7C; its payload may continue in reports that have no header.
bool startsMessage(const QByteArray &r) { return r.size() >= 8 && quint8(r[0]) == 0x7c && quint8(r[1]) == 0x7c; }

QList<quint16> commands(const QList<QByteArray> &reports)
{
    QList<quint16> c;
    for (const auto &r : reports)
        if (startsMessage(r))
            c.append(cmdOf(r));
    return c;
}

// The payload of the last message with this command, put back together from its reports.
QByteArray lastPayload(const QList<QByteArray> &reports, quint16 command)
{
    QByteArray out;
    for (int i = 0; i < reports.size(); ++i) {
        const QByteArray &r = reports[i];
        if (!startsMessage(r) || cmdOf(r) != command)
            continue;
        const int len = int(quint32(quint8(r[4])) | quint32(quint8(r[5])) << 8 | quint32(quint8(r[6])) << 16 | quint32(quint8(r[7])) << 24);
        QByteArray payload = r.mid(8, qMin(len, r.size() - 8));
        for (int j = i + 1; j < reports.size() && payload.size() < len && !startsMessage(reports[j]); ++j)
            payload += reports[j].left(len - payload.size());
        out = payload;
    }
    return out;
}

// The file names inside the zip of the last SetButtons message, read from its central directory.
QStringList lastUploadEntries(const QList<QByteArray> &reports, quint16 command = D200::SetButtons)
{
    const QByteArray zip = lastPayload(reports, command);
    QStringList names;
    for (int p = zip.indexOf(QByteArray("PK\x01\x02", 4)); p >= 0; p = zip.indexOf(QByteArray("PK\x01\x02", 4), p + 4)) {
        const int nameLen = quint8(zip[p + 28]) | quint8(zip[p + 29]) << 8;
        names << QString::fromLatin1(zip.mid(p + 46, nameLen));
    }
    return names;
}

// The text of every small-window packet ("mode|cpu|mem|HH:MM:SS|gpu"), in order.
QStringList smallWindows(const QList<QByteArray> &reports)
{
    QStringList out;
    for (const auto &r : reports)
        if (startsMessage(r) && cmdOf(r) == D200::SmallWindowData)
            out << QString::fromLatin1(r.mid(8).split('\0').first());
    return out;
}

QByteArray keyReport(int index, bool pressed)
{
    QByteArray body;
    body.append(char(1)).append(char(index)).append(char(1)).append(char(pressed));
    return QByteArray(QByteArray::fromHex("7c7c0101f6030000") + body).leftJustified(1024, '\0', true);
}

// A fake world: a list of device paths the scan returns, and the transports handed out.
struct World {
    QStringList paths;
    int scans = 0;
    int opens = 0;
    bool failOpen = false;
    QList<QPointer<FakeD200>> made;

    DeckManager::Hooks hooks()
    {
        return {[this] { ++scans; return paths; },
                [this](const QString &) -> D200Transport * {
                    ++opens;
                    if (failOpen)
                        return nullptr;
                    auto *f = new FakeD200;
                    made.append(f);
                    return f;
                }};
    }
    FakeD200 *last() const { return made.isEmpty() ? nullptr : made.last().data(); }
};

} // namespace DeckWorld

using namespace DeckWorld;
