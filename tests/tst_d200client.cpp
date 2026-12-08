// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "d200client.h"
#include "fakeD200.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QtTest>

using namespace D200;

namespace {

QByteArray report(const QByteArray &head) { return QByteArray(head).leftJustified(1024, '\0', true); }
QByteArray hex(const char *s) { return QByteArray::fromHex(s); }

// What the device really sent for key presses (captured 2026-12-07).
QByteArray keyReport(int index, bool pressed, quint8 state = 1)
{
    QByteArray body;
    body.append(char(state)).append(char(index)).append(char(1)).append(char(pressed));
    return report(hex("7c7c0101f6030000") + body);
}

constexpr auto VerifiedLabelStyle =
    R"({"Align":"bottom","Color":16777215,"FontName":"Source Han Sans SC","ShowTitle":true,"Size":10,"Weight":80})";

QByteArray payloadOf(const QByteArray &rep, int len)
{
    return rep.mid(8, len);
}
quint16 cmdOf(const QByteArray &rep)
{
    return quint16((quint8(rep[2]) << 8) | quint8(rep[3]));
}

} // namespace

class TstD200Client : public QObject
{
    Q_OBJECT
private:
    static void fixedClock(D200Client &c)
    {
        c.setClock([] { return QDateTime(QDate(2026, 12, 7), QTime(12, 34, 56)); }); // a Monday
    }

private Q_SLOTS:
    // --- label style --------------------------------------------------------
    void labelStyleJsonIsTheVerifiedPayload()
    {
        QCOMPARE(LabelStyle{}.toJson(), QByteArray(VerifiedLabelStyle));
    }
    void labelStyleJsonFollowsTheFields()
    {
        LabelStyle s;
        s.align = "top";
        s.color = 0xFF0000;
        s.fontName = "Roboto";
        s.showTitle = false;
        s.size = 12;
        s.weight = 50;
        QCOMPARE(s.toJson(),
                 QByteArray(R"({"Align":"top","Color":16711680,"FontName":"Roboto","ShowTitle":false,"Size":12,"Weight":50})"));
    }

    // --- session start ------------------------------------------------------
    void startSendsTheLabelStyleThenTheKeepAlive()
    {
        FakeD200 f;
        D200Client c(&f);
        fixedClock(c);
        QSignalSpy conn(&c, &D200Client::connectedChanged);
        QVERIFY(c.start());
        QVERIFY(c.isStarted());
        QVERIFY(c.isConnected());
        QCOMPARE(conn.count(), 1);
        QCOMPARE(conn[0][0].toBool(), true);
        QCOMPARE(f.written.size(), 2);
        QCOMPARE(cmdOf(f.written[0]), quint16(SetLabelStyle));
        QCOMPARE(payloadOf(f.written[0], int(qstrlen(VerifiedLabelStyle))), QByteArray(VerifiedLabelStyle));
        QCOMPARE(cmdOf(f.written[1]), quint16(SmallWindowData));
        QCOMPARE(payloadOf(f.written[1], 16), QByteArray("1|0|0|12:34:56|0"));
    }
    void startFailsWithoutAnOpenTransport()
    {
        D200Client none;
        QVERIFY(!none.start());
        QVERIFY(!none.isStarted());
        FakeD200 f;
        f.unplug();
        D200Client c(&f);
        QVERIFY(!c.start());
        QVERIFY(f.written.isEmpty());
        QVERIFY(!c.isConnected());
    }
    void startingTwiceDoesNotRepeatTheStyle()
    {
        FakeD200 f;
        D200Client c(&f);
        QVERIFY(c.start());
        const int n = f.written.size();
        QVERIFY(c.start());
        QCOMPARE(f.written.size(), n);
    }

    // --- keep-alive ----------------------------------------------------------
    void defaultKeepAliveIsWellInsideTheVerifiedLimit()
    {
        D200Client c;
        QCOMPARE(c.keepAliveInterval(), D200Client::DefaultKeepAliveMs);
        QVERIFY(c.keepAliveInterval() < 10000);
        QVERIFY(c.keepAliveInterval() > 0);
    }
    void keepAliveRepeatsWhileStarted()
    {
        FakeD200 f;
        D200Client c(&f);
        c.setKeepAliveInterval(20);
        QVERIFY(c.start());
        QTRY_VERIFY(f.written.size() >= 2 + 4);
        for (int i = 1; i < f.written.size(); ++i)
            QCOMPARE(cmdOf(f.written[i]), quint16(SmallWindowData));
    }
    void keepAliveCarriesTheCurrentClock()
    {
        FakeD200 f;
        D200Client c(&f);
        int s = 0;
        c.setClock([&s] { return QDateTime(QDate(2026, 12, 7), QTime(1, 2, s++)); });
        c.setKeepAliveInterval(20);
        QVERIFY(c.start());
        QTRY_VERIFY(f.written.size() >= 4);
        QCOMPARE(payloadOf(f.written[1], 15), QByteArray("1|0|0|01:02:00|"));
        QCOMPARE(payloadOf(f.written[2], 15), QByteArray("1|0|0|01:02:01|"));
    }
    void stopStopsTheKeepAliveAndDisconnects()
    {
        FakeD200 f;
        D200Client c(&f);
        c.setKeepAliveInterval(10);
        QVERIFY(c.start());
        QSignalSpy conn(&c, &D200Client::connectedChanged);
        c.stop();
        QVERIFY(!c.isStarted());
        QVERIFY(!c.isConnected());
        QCOMPARE(conn.count(), 1);
        QCOMPARE(conn[0][0].toBool(), false);
        const int n = f.written.size();
        QTest::qWait(60);
        QCOMPARE(f.written.size(), n);
        c.stop(); // idempotent, no second signal
        QCOMPARE(conn.count(), 1);
    }
    void intervalMustBePositive()
    {
        D200Client c;
        c.setKeepAliveInterval(0);
        QCOMPARE(c.keepAliveInterval(), D200Client::DefaultKeepAliveMs);
        c.setKeepAliveInterval(-5);
        QCOMPARE(c.keepAliveInterval(), D200Client::DefaultKeepAliveMs);
        c.setKeepAliveInterval(1234);
        QCOMPARE(c.keepAliveInterval(), 1234);
    }
    void smallWindowSettingsGoOutImmediatelyAndInLaterKeepAlives()
    {
        FakeD200 f;
        D200Client c(&f);
        fixedClock(c);
        QVERIFY(c.start());
        f.written.clear();
        c.setSmallWindow({SmallWindow::Stats, 10, 20, 30});
        QCOMPARE(f.written.size(), 1);
        QCOMPARE(payloadOf(f.written[0], 19), QByteArray("0|10|20|12:34:56|30"));
        c.setKeepAliveInterval(15);
        QTRY_VERIFY(f.written.size() >= 2);
        QCOMPARE(payloadOf(f.written[1], 19), QByteArray("0|10|20|12:34:56|30"));
    }
    void smallWindowBeforeStartSendsNothing()
    {
        FakeD200 f;
        D200Client c(&f);
        c.setSmallWindow({SmallWindow::Background, 0, 0, 0});
        QVERIFY(f.written.isEmpty());
    }
    void aDigitalClockAppendsTheHourFormatAndWhatElseItShows()
    {
        FakeD200 f;
        D200Client c(&f);
        fixedClock(c);
        QVERIFY(c.start());
        f.written.clear();
        SmallWindow time;
        time.mode = SmallWindow::DigitalTime;
        c.setSmallWindow(time);
        QCOMPARE(payloadOf(f.written.last(), 23), QByteArray("203|0|0|12:34:56|0|24H|"));
        time.twelveHour = true;
        c.setSmallWindow(time);
        QCOMPARE(payloadOf(f.written.last(), 23), QByteArray("203|0|0|12:34:56|0|12H|"));
        SmallWindow weekday;
        weekday.mode = SmallWindow::DigitalTimeWeekday;
        c.setSmallWindow(weekday);
        QCOMPARE(payloadOf(f.written.last(), 26), QByteArray("201|0|0|12:34:56|0|24H|Mon"));
        SmallWindow date;
        date.mode = SmallWindow::DigitalTimeDate;
        c.setSmallWindow(date);
        QCOMPARE(payloadOf(f.written.last(), 33), QByteArray("202|0|0|12:34:56|0|24H|2026/12/07"));
        SmallWindow full;
        full.mode = SmallWindow::DigitalDateTimeWeekday;
        full.twelveHour = true;
        c.setSmallWindow(full);
        QCOMPARE(payloadOf(f.written.last(), 37), QByteArray("200|0|0|12:34:56|0|12H|2026/12/07 Mon"));
        // The analog clock keeps the five fields that were checked on the device.
        c.setSmallWindow({});
        QCOMPARE(payloadOf(f.written.last(), 16), QByteArray("1|0|0|12:34:56|0"));
    }

    // --- label style at runtime ------------------------------------------------
    void changingTheLabelStyleWhileStartedSendsIt()
    {
        FakeD200 f;
        D200Client c(&f);
        QVERIFY(c.start());
        f.written.clear();
        LabelStyle s;
        s.size = 14;
        c.setLabelStyle(s);
        QCOMPARE(f.written.size(), 1);
        QCOMPARE(cmdOf(f.written[0]), quint16(SetLabelStyle));
        QVERIFY(payloadOf(f.written[0], 120).contains("\"Size\":14"));
    }
    void aLabelStyleSetBeforeStartIsUsedByStart()
    {
        FakeD200 f;
        D200Client c(&f);
        LabelStyle s;
        s.fontName = "Roboto";
        c.setLabelStyle(s);
        QVERIFY(f.written.isEmpty());
        QVERIFY(c.start());
        QVERIFY(payloadOf(f.written[0], 120).contains("\"FontName\":\"Roboto\""));
    }

    // --- brightness -----------------------------------------------------------
    void brightnessSendsAsciiDecimal()
    {
        FakeD200 f;
        D200Client c(&f);
        QVERIFY(c.setBrightness(20));
        QCOMPARE(f.written.size(), 1);
        QCOMPARE(f.written[0], report(hex("7c7c000a02000000") + "20"));
        QVERIFY(c.setBrightness(100));
        QCOMPARE(payloadOf(f.written[1], 3), QByteArray("100"));
        QVERIFY(c.setBrightness(0));
        QCOMPARE(payloadOf(f.written[2], 1), QByteArray("0"));
    }
    void brightnessOutOfRangeIsRefused()
    {
        FakeD200 f;
        D200Client c(&f);
        QVERIFY(!c.setBrightness(-1));
        QVERIFY(!c.setBrightness(101));
        QVERIFY(f.written.isEmpty());
    }
    void brightnessFailsWhenTheWriteFails()
    {
        FakeD200 f;
        D200Client c(&f);
        f.setFailWrites(true);
        QVERIFY(!c.setBrightness(50));
        D200Client none;
        QVERIFY(!none.setBrightness(50));
    }

    // --- page upload -----------------------------------------------------------
    void uploadSendsTheZipAsSetButtons()
    {
        FakeD200 f;
        D200Client c(&f);
        const QList<PageKey> keys{{0, "TEST", "t.png", QByteArray(300, 'p')}, {1, "KDeck", {}, {}}};
        const auto zip = buildPageZip(keys, QJsonDocument::fromJson(LabelStyle{}.toJson()).object());
        QVERIFY(zip.error.isEmpty());
        QString err;
        QVERIFY(c.uploadPage(keys, false, &err));
        QVERIFY(err.isEmpty());
        QCOMPARE(f.written, encode(SetButtons, zip.data));
    }
    void partialUploadUsesTheOtherCommand()
    {
        FakeD200 f;
        D200Client c(&f);
        QVERIFY(c.uploadPage({{2, "x", {}, {}}}, true));
        QCOMPARE(cmdOf(f.written[0]), quint16(PartialUpdateButtons));
    }
    void bigUploadsGoOutAsSeveralReportsInOrder()
    {
        FakeD200 f;
        D200Client c(&f);
        QByteArray icon(4000, 0); // incompressible, so the zip needs several reports
        quint32 x = 12345;
        for (int i = 0; i < icon.size(); ++i) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            icon[i] = char(x & 0xff);
        }
        const QList<PageKey> keys{{0, {}, "a.png", icon}};
        const auto zip = buildPageZip(keys, QJsonDocument::fromJson(LabelStyle{}.toJson()).object());
        QVERIFY(c.uploadPage(keys));
        QVERIFY(f.written.size() >= 4);
        QCOMPARE(f.written, encode(SetButtons, zip.data));
    }
    void aBadPageIsRefusedBeforeAnythingIsWritten()
    {
        FakeD200 f;
        D200Client c(&f);
        QString err;
        QVERIFY(!c.uploadPage({{99, "x", {}, {}}}, false, &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(f.written.isEmpty());
    }
    void uploadFailsWhenAWriteFails()
    {
        FakeD200 f;
        D200Client c(&f);
        f.setFailWrites(true);
        QString err;
        QVERIFY(!c.uploadPage({{0, "x", {}, {}}}, false, &err));
        QVERIFY(!err.isEmpty());
        D200Client none;
        QVERIFY(!none.uploadPage({{0, "x", {}, {}}}));
    }

    // --- incoming ---------------------------------------------------------------
    void keyEventsBecomeSignals()
    {
        FakeD200 f;
        D200Client c(&f);
        QSignalSpy spy(&c, &D200Client::buttonEvent);
        f.inject(keyReport(0, true));
        f.inject(keyReport(0, false));
        f.inject(keyReport(12, true));
        QCOMPARE(spy.count(), 3);
        const auto e0 = spy[0][0].value<ButtonEvent>();
        QCOMPARE(e0.index, 0);
        QVERIFY(e0.pressed);
        QVERIFY(!spy[1][0].value<ButtonEvent>().pressed);
        QCOMPARE(spy[2][0].value<ButtonEvent>().index, 12);
    }
    void theLargeCellComesThroughWithItsCounter()
    {
        FakeD200 f;
        D200Client c(&f);
        QSignalSpy spy(&c, &D200Client::buttonEvent);
        f.inject(keyReport(13, true, 0xc8));
        QCOMPARE(spy.count(), 1);
        const auto e = spy[0][0].value<ButtonEvent>();
        QVERIFY(e.isLargeCell());
        QCOMPARE(e.state, quint8(0xc8));
    }
    void garbageAndMalformedReportsAreIgnored()
    {
        FakeD200 f;
        D200Client c(&f);
        QSignalSpy keys(&c, &D200Client::buttonEvent);
        QSignalSpy info(&c, &D200Client::deviceInfoReceived);
        f.inject({});
        f.inject(QByteArray(1024, 'x'));
        f.inject(report(hex("7c7c0101f6030000") + hex("01ff0101"))); // index out of range
        f.inject(report(hex("7c7c0101f6030000") + hex("01000102"))); // pressed = 2
        f.inject(report(hex("7c7c010bf6030000")));                    // the upload acknowledgement
        QCOMPARE(keys.count(), 0);
        QCOMPARE(info.count(), 0);
    }
    void deviceInfoTextIsDeliveredWithoutThePadding()
    {
        FakeD200 f;
        D200Client c(&f);
        QSignalSpy spy(&c, &D200Client::deviceInfoReceived);
        f.inject(report(hex("7c7c0303f6030000") + "{\"Model\": \"D200\"}"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy[0][0].toByteArray(), QByteArray("{\"Model\": \"D200\"}"));
    }

    // --- device loss and replug -----------------------------------------------------
    void unplugStopsTheKeepAliveAndReportsDisconnected()
    {
        FakeD200 f;
        D200Client c(&f);
        c.setKeepAliveInterval(10);
        QVERIFY(c.start());
        QSignalSpy conn(&c, &D200Client::connectedChanged);
        f.unplug();
        QCOMPARE(conn.count(), 1);
        QCOMPARE(conn[0][0].toBool(), false);
        QVERIFY(!c.isConnected());
        QVERIFY(c.isStarted()); // still wants a session once a transport is back
        const int n = f.written.size();
        QTest::qWait(60);
        QCOMPARE(f.written.size(), n);
    }
    void stoppingAfterAnUnplugDoesNotAnnounceDisconnectTwice()
    {
        FakeD200 f;
        D200Client c(&f);
        QVERIFY(c.start());
        f.unplug();
        QSignalSpy conn(&c, &D200Client::connectedChanged);
        c.stop();
        QCOMPARE(conn.count(), 0);
    }
    void replacingTheTransportRestartsTheSession()
    {
        FakeD200 oldDev;
        D200Client c(&oldDev);
        fixedClock(c);
        QVERIFY(c.start());
        oldDev.unplug();
        FakeD200 newDev;
        QSignalSpy conn(&c, &D200Client::connectedChanged);
        c.setTransport(&newDev);
        QCOMPARE(conn.count(), 1);
        QCOMPARE(conn[0][0].toBool(), true);
        QVERIFY(c.isConnected());
        QCOMPARE(newDev.written.size(), 2);
        QCOMPARE(cmdOf(newDev.written[0]), quint16(SetLabelStyle));
        QCOMPARE(cmdOf(newDev.written[1]), quint16(SmallWindowData));
    }
    void theOldTransportIsForgottenAfterAReplace()
    {
        FakeD200 a, b;
        D200Client c(&a);
        QSignalSpy keys(&c, &D200Client::buttonEvent);
        c.setTransport(&b);
        a.inject(keyReport(1, true));
        QCOMPARE(keys.count(), 0);
        b.inject(keyReport(1, true));
        QCOMPARE(keys.count(), 1);
        QVERIFY(c.setBrightness(30));
        QVERIFY(a.written.isEmpty());
        QCOMPARE(b.written.size(), 1);
    }
    void settingATransportOnAStoppedClientDoesNotStartIt()
    {
        FakeD200 f;
        D200Client c;
        c.setTransport(&f);
        QVERIFY(f.written.isEmpty());
        QVERIFY(!c.isStarted());
    }
    void aDeletedTransportIsHandled()
    {
        auto *f = new FakeD200;
        D200Client c(f);
        QVERIFY(c.start());
        delete f;
        QVERIFY(!c.isConnected());
        QVERIFY(!c.setBrightness(10));
    }
};

QTEST_MAIN(TstD200Client)
#include "tst_d200client.moc"
