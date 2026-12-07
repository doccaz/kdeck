// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckmanager.h"
#include "fakeD200.h"

#include <QPointer>

namespace DeckWorld {

quint16 cmdOf(const QByteArray &rep) { return quint16((quint8(rep[2]) << 8) | quint8(rep[3])); }

QList<quint16> commands(const QList<QByteArray> &reports)
{
    // Continuation reports of a multi-report message have no header; the page used in
    // most tests fits one report, so every report here starts with 7C 7C.
    QList<quint16> c;
    for (const auto &r : reports)
        c.append(cmdOf(r));
    return c;
}

// The text of every small-window packet ("mode|cpu|mem|HH:MM:SS|gpu"), in order.
QStringList smallWindows(const QList<QByteArray> &reports)
{
    QStringList out;
    for (const auto &r : reports)
        if (cmdOf(r) == D200::SmallWindowData)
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
