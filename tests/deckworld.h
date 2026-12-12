// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckmanager.h"
#include "fakeD200.h"
#include "zipreader.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>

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

struct Message {
    quint16 command = 0;
    QByteArray payload;
};

// Every message in the order sent, each payload put back together from its reports.
QList<Message> messages(const QList<QByteArray> &reports)
{
    QList<Message> out;
    for (int i = 0; i < reports.size(); ++i) {
        const QByteArray &r = reports[i];
        if (!startsMessage(r))
            continue;
        const int len = int(quint32(quint8(r[4])) | quint32(quint8(r[5])) << 8 | quint32(quint8(r[6])) << 16 | quint32(quint8(r[7])) << 24);
        QByteArray payload = r.mid(8, qMin(len, r.size() - 8));
        for (int j = i + 1; j < reports.size() && payload.size() < len && !startsMessage(reports[j]); ++j)
            payload += reports[j].left(len - payload.size());
        out.append({cmdOf(r), payload});
    }
    return out;
}

// The payload of every message with this command, in the order sent.
QList<QByteArray> payloads(const QList<QByteArray> &reports, quint16 command)
{
    QList<QByteArray> out;
    for (const Message &m : messages(reports))
        if (m.command == command)
            out.append(m.payload);
    return out;
}

// The keys of one upload's zip: key index -> the picture's file name. (The large cell is index 13.)
QMap<int, QString> keysOfZip(const QByteArray &zip)
{
    QMap<int, QString> keys;
    ZipReader z(zip);
    const QJsonObject manifest = QJsonDocument::fromJson(z.read(QStringLiteral("manifest.json"))).object();
    for (auto it = manifest.begin(); it != manifest.end(); ++it) {
        const QStringList pos = it.key().split('_');
        if (pos.size() != 2)
            continue;
        const int index = pos[1].toInt() * 5 + pos[0].toInt(); // "column_row"
        const QJsonArray view = it.value().toObject().value("ViewParam").toArray();
        keys.insert(index, view.isEmpty() ? QString() : view[0].toObject().value("Icon").toString().mid(6)); // after "icons/"
    }
    return keys;
}

// What each upload with this command put on the deck, one map per message in the order sent.
QList<QMap<int, QString>> uploadedKeys(const QList<QByteArray> &reports, quint16 command)
{
    QList<QMap<int, QString>> out;
    for (const QByteArray &zip : payloads(reports, command))
        out.append(keysOfZip(zip));
    return out;
}

// What the deck shows once every upload (full or partial, in the order sent) is on it: an upload merges into what was there.
QMap<int, QString> deckShows(const QList<QByteArray> &reports)
{
    QMap<int, QString> shown;
    for (const Message &m : messages(reports))
        if (m.command == D200::SetButtons || m.command == D200::PartialUpdateButtons)
            shown.insert(keysOfZip(m.payload)); // QMap::insert(QMap) overwrites key by key
    return shown;
}

// When each upload (full or partial) started, in ms on the fake deck's clock, in the order sent, with its command. `written` may have been
// cleared since the first write, so the times are matched from the end.
struct UploadAt {
    qint64 at = 0;
    quint16 command = 0;
};
QList<UploadAt> uploadTimes(const FakeD200 *f)
{
    QList<UploadAt> out;
    const int skip = int(f->writtenAt.size() - f->written.size());
    for (int i = 0; i < f->written.size(); ++i)
        if (startsMessage(f->written[i]) && (cmdOf(f->written[i]) == D200::SetButtons || cmdOf(f->written[i]) == D200::PartialUpdateButtons))
            out.append({f->writtenAt[skip + i], cmdOf(f->written[i])});
    return out;
}

// What a real deck shows: like deckShows(), but a partial update that starts between `safeMs` and `lossMs` after the upload before it is NOT drawn.
// Measured on the D200 (docs/protocol.md, 2026-12-09 and 2026-12-12): the second of two partial updates was lost at 5, 10 and 34 ms after the first and
// drawn at 0, 2, 15, 20, 30, 40, 50, 60, 68, 80, 100 ms, so there is a band where it is lost sometimes (the model loses it always, to be strict), and
// sends that follow each other at once (a key's highlight and the page change it causes) have always worked. Writes here are instant, so a start is also an end.
QMap<int, QString> lossyDeckShows(const FakeD200 *f, int lossMs = 50, int safeMs = 4)
{
    QMap<int, QString> shown;
    const QList<Message> msgs = messages(f->written);
    const QList<UploadAt> times = uploadTimes(f);
    int n = 0;
    qint64 previous = -1000000;
    for (const Message &m : msgs) {
        if (m.command != D200::SetButtons && m.command != D200::PartialUpdateButtons)
            continue;
        const qint64 at = times[n++].at;
        const bool lost = m.command == D200::PartialUpdateButtons && at - previous >= safeMs && at - previous < lossMs;
        previous = at;
        if (!lost)
            shown.insert(keysOfZip(m.payload));
    }
    return shown;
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

    // No gap between two partial updates: most tests count updates as they are made. (The daemon keeps a gap, because the real deck loses
    // an update that comes too soon after another; see the tests of the gap in tst_deckmanager.)
    DeckManager::Hooks hooks()
    {
        DeckManager::Hooks h{[this] { ++scans; return paths; },
                             [this](const QString &) -> D200Transport * {
                                 ++opens;
                                 if (failOpen)
                                     return nullptr;
                                 auto *f = new FakeD200;
                                 made.append(f);
                                 return f;
                             }};
        h.uploadGapMs = 0;
        return h;
    }
    FakeD200 *last() const { return made.isEmpty() ? nullptr : made.last().data(); }
};

} // namespace DeckWorld

using namespace DeckWorld;
