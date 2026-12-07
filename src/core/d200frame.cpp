// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "d200frame.h"

#include <QtEndian>

namespace D200 {

namespace {
constexpr char Magic0 = 0x7c;
constexpr char Magic1 = 0x7c;
}

QList<QByteArray> encode(quint16 command, const QByteArray &payload)
{
    QByteArray first;
    first.reserve(ReportSize);
    first.append(Magic0).append(Magic1);

    char cmd[2];
    qToBigEndian(command, cmd);
    first.append(cmd, 2);

    char len[4];
    qToLittleEndian(quint32(payload.size()), len);
    first.append(len, 4);

    first.append(payload.left(FirstPayloadMax));
    first.resize(ReportSize, '\0');

    QList<QByteArray> packets{first};
    for (qsizetype off = FirstPayloadMax; off < payload.size(); off += ReportSize) {
        QByteArray chunk = payload.mid(off, ReportSize);
        chunk.resize(ReportSize, '\0');
        packets.append(chunk);
    }
    return packets;
}

std::optional<Frame> decode(const QByteArray &report)
{
    if (report.size() < HeaderSize || report[0] != Magic0 || report[1] != Magic1)
        return std::nullopt;
    Frame f;
    f.command = qFromBigEndian<quint16>(report.constData() + 2);
    f.payload = report.mid(HeaderSize, FirstPayloadMax);
    return f;
}

bool hasUnsafeContinuationByte(const QByteArray &data)
{
    for (qsizetype off = FirstPayloadMax; off < data.size(); off += ReportSize) {
        const quint8 b = quint8(data[off]);
        if (b == 0x00 || b == 0x7c)
            return true;
    }
    return false;
}

std::optional<ButtonEvent> parseButtonEvent(const Frame &frame)
{
    if (frame.command != ButtonEventCommand || frame.payload.size() < 4)
        return std::nullopt;
    const quint8 state = quint8(frame.payload[0]);
    const int index = quint8(frame.payload[1]);
    const quint8 constant = quint8(frame.payload[2]);
    const quint8 pressed = quint8(frame.payload[3]);
    if (constant != 1 || pressed > 1 || index > LargeCellIndex)
        return std::nullopt;
    return ButtonEvent{index, pressed == 1, state};
}

} // namespace D200
