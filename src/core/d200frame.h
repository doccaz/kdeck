// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QList>
#include <QtGlobal>
#include <optional>

// Wire format of the Ulanzi D200 control channel (HID interface 0, 1024-byte
// reports, no report ID). See docs/protocol.md for how each fact was verified.
namespace D200 {

constexpr int ReportSize = 1024;
constexpr int HeaderSize = 8;
constexpr int FirstPayloadMax = ReportSize - HeaderSize; // 1016

enum Command : quint16 {
    SetButtons = 0x0001,        // zip, verified
    SmallWindowData = 0x0006,   // "mode|cpu|mem|HH:MM:SS|gpu", verified; digital modes append "|12H|…" or "|24H|…"; also the keep-alive
    SetBrightness = 0x000A,     // ASCII decimal, verified
    SetLabelStyle = 0x000B,     // JSON, reported only
    PartialUpdateButtons = 0x000D, // zip, reported only
    ButtonEventCommand = 0x0101, // device to host, verified
    DeviceInfo = 0x0303,        // device to host, JSON text, verified
};

// One message as seen on the wire. For incoming frames the length field is
// always 1014 (padding), so `payload` is the whole 1016-byte body.
struct Frame {
    quint16 command = 0;
    QByteArray payload;
};

// Split a message into 1024-byte reports. The first carries the header and up to
// 1016 payload bytes (length = total size); every further report is 1024 raw
// payload bytes with no header, zero padded.
QList<QByteArray> encode(quint16 command, const QByteArray &payload);

// Parse one incoming report. nullopt when it is not a 7C 7C frame.
std::optional<Frame> decode(const QByteArray &report);

// Device bug: a continuation report whose first byte is 0x00 or 0x7C breaks the
// transfer. True when `data` (sent as the payload of a multi-report message)
// has such a byte at offset 1016 + 1024*n. The caller must change the data (for
// example the zip's padding file) and try again.
bool hasUnsafeContinuationByte(const QByteArray &data);

struct ButtonEvent {
    int index = 0;      // 0..12 = row * 5 + column; 13 = the large cell
    bool pressed = false;
    quint8 state = 0;   // first payload byte; only meaningful for the large cell
    bool isLargeCell() const { return index == 13; }
};

constexpr int ButtonCount = 13;
constexpr int LargeCellIndex = 13;
// What the deck shows for each picture, measured on the device: a key is 196x196 and the large cell 458x196 (a picture
// wider than the cell is replaced by a question mark; narrower ones are stretched).
constexpr int KeyPictureSize = 196;
constexpr int LargeCellWidth = 458;
constexpr int LargeCellHeight = 196;

// nullopt unless `frame` is a well formed ButtonEvent.
std::optional<ButtonEvent> parseButtonEvent(const Frame &frame);

} // namespace D200
