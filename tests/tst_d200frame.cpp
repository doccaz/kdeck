// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "d200frame.h"

#include <QtTest>

using namespace D200;

namespace {
QByteArray padded(const QByteArray &head, int size = ReportSize)
{
    return QByteArray(head).leftJustified(size, '\0', true);
}
QByteArray hex(const char *s)
{
    return QByteArray::fromHex(s);
}
} // namespace

class TstD200Frame : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // --- encode -----------------------------------------------------------
    void encodeBrightnessMatchesCapturedPacket()
    {
        // Sent to the real device on 2026-12-07: dimmed the screens.
        const auto packets = encode(SetBrightness, "20");
        QCOMPARE(packets.size(), 1);
        QCOMPARE(packets[0], padded(hex("7c7c000a02000000") + "20"));
    }
    void encodeSmallWindowIsCommandSix()
    {
        const auto packets = encode(SmallWindowData, "1|0|0|12:34:56|0");
        QCOMPARE(packets.size(), 1);
        QCOMPARE(packets[0].left(8), hex("7c7c000610000000"));
        QCOMPARE(packets[0].mid(8, 16), QByteArray("1|0|0|12:34:56|0"));
    }
    // Measured on the device (docs/protocol.md): a wider picture for the large cell shows a question mark, so these are exact.
    void thePictureSizesAreTheOnesMeasuredOnTheDevice()
    {
        QCOMPARE(KeyPictureSize, 196);
        QCOMPARE(LargeCellWidth, 458);
        QCOMPARE(LargeCellHeight, 196);
        QCOMPARE(LargeCellIndex, 13);
    }
    void encodeEmptyPayload()
    {
        const auto packets = encode(SetBrightness, {});
        QCOMPARE(packets.size(), 1);
        QCOMPARE(packets[0], padded(hex("7c7c000a00000000")));
    }
    void commandIsBigEndianLengthIsLittleEndian()
    {
        const auto p = encode(0x0102, QByteArray(0x0304, 'x'))[0];
        QCOMPARE(quint8(p[2]), quint8(0x01));
        QCOMPARE(quint8(p[3]), quint8(0x02));
        QCOMPARE(quint8(p[4]), quint8(0x04));
        QCOMPARE(quint8(p[5]), quint8(0x03));
        QCOMPARE(quint8(p[6]), quint8(0x00));
        QCOMPARE(quint8(p[7]), quint8(0x00));
    }
    void payloadOfExactlyOneReportFitsInOne()
    {
        QCOMPARE(encode(SetButtons, QByteArray(FirstPayloadMax, 'a')).size(), 1);
    }
    void onePastOneReportNeedsTwo()
    {
        const auto packets = encode(SetButtons, QByteArray(FirstPayloadMax + 1, 'a'));
        QCOMPARE(packets.size(), 2);
        QCOMPARE(packets[1], padded("a"));
    }
    void largePayloadSplitsIntoContinuationReportsWithoutHeaders()
    {
        QByteArray data;
        for (int i = 0; i < 2500; ++i)
            data.append(char('A' + i % 26));
        const auto packets = encode(SetButtons, data);
        QCOMPARE(packets.size(), 3); // 1016 + 1024 + 460
        for (const auto &p : packets)
            QCOMPARE(p.size(), ReportSize);
        QCOMPARE(packets[0].left(4), hex("7c7c0001"));
        QCOMPARE(packets[0].mid(4, 4), hex("c4090000")); // 2500 little-endian
        QCOMPARE(packets[0].mid(8), data.left(FirstPayloadMax));
        QCOMPARE(packets[1], data.mid(FirstPayloadMax, ReportSize));
        QCOMPARE(packets[2], padded(data.mid(FirstPayloadMax + ReportSize)));
    }
    void concatenatedPacketsReproduceThePayload()
    {
        QByteArray data(5000, '\x11');
        data[1016] = 'Z';
        data[2040] = 'Y';
        const auto packets = encode(SetButtons, data);
        QByteArray joined = packets[0].mid(HeaderSize);
        for (int i = 1; i < packets.size(); ++i)
            joined += packets[i];
        QCOMPARE(joined.left(data.size()), data);
    }

    // --- decode -----------------------------------------------------------
    void decodeCapturedKeyPress()
    {
        // Captured from the device: key 0 pressed.
        const auto f = decode(padded(hex("7c7c0101f6030000" "01000101")));
        QVERIFY(f);
        QCOMPARE(f->command, quint16(ButtonEventCommand));
        QCOMPARE(f->payload.size(), FirstPayloadMax);
        QCOMPARE(f->payload.left(4), hex("01000101"));
    }
    void decodeRejectsBadMagic()
    {
        QVERIFY(!decode(padded(hex("7d7c0101f6030000"))));
        QVERIFY(!decode(padded(hex("7c7d0101f6030000"))));
    }
    void decodeRejectsShortReports()
    {
        QVERIFY(!decode({}));
        QVERIFY(!decode(hex("7c7c0101")));
        QVERIFY(decode(hex("7c7c0101f6030000"))); // exactly a header is fine, empty payload
    }
    void decodeKeepsAShortPayloadAsIs()
    {
        const auto f = decode(hex("7c7c030304000000") + "abcd");
        QVERIFY(f);
        QCOMPARE(f->command, quint16(DeviceInfo));
        QCOMPARE(f->payload, QByteArray("abcd"));
    }
    void decodeEncodeRoundTrip()
    {
        const auto f = decode(encode(SetBrightness, "75")[0]);
        QVERIFY(f);
        QCOMPARE(f->command, quint16(SetBrightness));
        QCOMPARE(f->payload.left(2), QByteArray("75"));
    }

    // --- continuation byte bug -------------------------------------------
    void shortDataIsNeverUnsafe()
    {
        QVERIFY(!hasUnsafeContinuationByte(QByteArray(1016, '\0')));
        QVERIFY(!hasUnsafeContinuationByte({}));
    }
    void firstReportBytesDoNotMatter()
    {
        QByteArray d(1500, 'a');
        d[0] = 0x00;
        d[1015] = 0x7c;
        QVERIFY(!hasUnsafeContinuationByte(d));
    }
    void zeroOrSevenCAtTheFirstContinuationByteIsUnsafe()
    {
        QByteArray d(1500, 'a');
        d[1016] = 0x00;
        QVERIFY(hasUnsafeContinuationByte(d));
        d[1016] = 0x7c;
        QVERIFY(hasUnsafeContinuationByte(d));
        d[1016] = 0x01;
        QVERIFY(!hasUnsafeContinuationByte(d));
    }
    void laterContinuationReportsAreCheckedToo()
    {
        QByteArray d(5000, 'a');
        d[1016 + 1024 * 2] = 0x7c;
        QVERIFY(hasUnsafeContinuationByte(d));
        d[1016 + 1024 * 2] = 'a';
        d[1016 + 1024 * 3] = 0x00;
        QVERIFY(hasUnsafeContinuationByte(d));
    }
    void lastByteOfDataIsCheckedWhenItStartsAReport()
    {
        QByteArray d(1017, 'a');
        d[1016] = 0x00;
        QVERIFY(hasUnsafeContinuationByte(d));
    }
    void nonStartingOffsetsAreIgnored()
    {
        QByteArray d(5000, 'a');
        d[1017] = 0x00;
        d[2039] = 0x7c;
        d[2041] = 0x00;
        QVERIFY(!hasUnsafeContinuationByte(d));
    }

    // --- button events ----------------------------------------------------
    void keyPressAndRelease()
    {
        auto e = parseButtonEvent({ButtonEventCommand, hex("01000101")});
        QVERIFY(e);
        QCOMPARE(e->index, 0);
        QVERIFY(e->pressed);
        QVERIFY(!e->isLargeCell());
        e = parseButtonEvent({ButtonEventCommand, hex("01000100")});
        QVERIFY(e);
        QVERIFY(!e->pressed);
    }
    void everyKeyIndexParses()
    {
        for (int i = 0; i < ButtonCount; ++i) {
            QByteArray p = hex("01000101");
            p[1] = char(i);
            const auto e = parseButtonEvent({ButtonEventCommand, p});
            QVERIFY2(e, qPrintable(QString::number(i)));
            QCOMPARE(e->index, i);
        }
    }
    void largeCellKeepsItsCounterState()
    {
        auto e = parseButtonEvent({ButtonEventCommand, hex("c80d0101")});
        QVERIFY(e);
        QVERIFY(e->isLargeCell());
        QCOMPARE(e->index, 13);
        QCOMPARE(e->state, quint8(0xc8));
        QVERIFY(e->pressed);
        e = parseButtonEvent({ButtonEventCommand, hex("cb0d0101")});
        QCOMPARE(e->state, quint8(0xcb));
        e = parseButtonEvent({ButtonEventCommand, hex("010d0100")});
        QVERIFY(e);
        QVERIFY(!e->pressed);
        QCOMPARE(e->state, quint8(0x01));
    }
    void parsesFromAFullIncomingReport()
    {
        const auto f = decode(padded(hex("7c7c0101f6030000" "01050101")));
        QVERIFY(f);
        const auto e = parseButtonEvent(*f);
        QVERIFY(e);
        QCOMPARE(e->index, 5);
    }
    void rejectsWrongCommand()
    {
        QVERIFY(!parseButtonEvent({DeviceInfo, hex("01000101")}));
    }
    void rejectsOutOfRangeIndex()
    {
        QVERIFY(!parseButtonEvent({ButtonEventCommand, hex("010e0101")}));
        QVERIFY(!parseButtonEvent({ButtonEventCommand, hex("01ff0101")}));
    }
    void rejectsMalformedPayload()
    {
        QVERIFY(!parseButtonEvent({ButtonEventCommand, hex("010001")}));      // short
        QVERIFY(!parseButtonEvent({ButtonEventCommand, {}}));
        QVERIFY(!parseButtonEvent({ButtonEventCommand, hex("01000001")}));    // constant byte must be 1
        QVERIFY(!parseButtonEvent({ButtonEventCommand, hex("01000102")}));    // pressed is 0 or 1
    }
};

QTEST_APPLESS_MAIN(TstD200Frame)
#include "tst_d200frame.moc"
