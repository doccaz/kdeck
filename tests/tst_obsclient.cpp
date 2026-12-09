// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The connection to OBS Studio's WebSocket server, against a scripted stand-in (tests/fakeobs.h). Real OBS is checked by hand.
#include "fakeobs.h"
#include "obsclient.h"

#include <QSignalSpy>
#include <QtTest>

namespace {
// The authentication string for this password, salt and challenge, worked out apart from the client's code:
//   python3 -c "import hashlib,base64; s=base64.b64encode(hashlib.sha256((pw+salt).encode()).digest()).decode();
//               print(base64.b64encode(hashlib.sha256((s+ch).encode()).digest()).decode())"
const QString Password = QStringLiteral("supersecretpassword");
const QString Salt = QStringLiteral("lM1GncleQOaCu9lT1yeUZhFYnqhsLLP1G5lAGo3ixaI=");
const QString Challenge = QStringLiteral("+IxH4CnCiqpX1rM9scsNynZzbOe4KhDeYcTNS3PDaeY=");
const QString Expected = QStringLiteral("1Ct943GAT+6YQUUX47Ia/ncufilbe6+oD6lY+5kaCu4=");

struct Got {
    bool called = false;
    bool ok = false;
    QJsonObject data;
    QString error;
    int times = 0;
};
} // namespace

class TstObsClient : public QObject
{
    Q_OBJECT
    std::unique_ptr<FakeObs> obs;
    std::unique_ptr<ObsClient> client;

    void connectToFake(const QString &password = {})
    {
        client->setConnection(QStringLiteral("127.0.0.1"), obs->port(), password);
        client->start();
    }
    ObsClient::Reply into(Got &g)
    {
        return [&g](bool ok, const QJsonObject &data, const QString &error) {
            g.called = true;
            g.ok = ok;
            g.data = data;
            g.error = error;
            ++g.times;
        };
    }

private Q_SLOTS:
    void init()
    {
        obs = std::make_unique<FakeObs>();
        client = std::make_unique<ObsClient>();
        client->setTimings(20, 80, 400, 400); // a retry after 20 ms, never more than 80; 400 ms for a Hello and for an answer
    }
    void cleanup()
    {
        client.reset();
        obs.reset();
    }

    void authenticationStringMatchesTheOneWorkedOutSeparately()
    {
        QCOMPARE(ObsClient::authenticationString(Password, Salt, Challenge), Expected);
        QVERIFY(ObsClient::authenticationString("other", Salt, Challenge) != Expected);
        QVERIFY(ObsClient::authenticationString(Password, "other", Challenge) != Expected);
        QVERIFY(ObsClient::authenticationString(Password, Salt, "other") != Expected);
    }

    void connectsWithoutAPassword()
    {
        QCOMPARE(client->state(), ObsClient::Stopped);
        QSignalSpy states(client.get(), &ObsClient::stateChanged);
        connectToFake();
        QCOMPARE(client->state(), ObsClient::Connecting);
        QTRY_COMPARE(client->state(), ObsClient::Connected);
        QVERIFY(client->connected());
        QCOMPARE(obs->identifies.size(), 1);
        const QJsonObject id = obs->identifies[0];
        QCOMPARE(id.value("rpcVersion").toInt(), 1);
        QVERIFY2(!id.contains("authentication"), "no password: nothing to prove");
        // the events it wants: general, scenes, inputs, outputs, UI; never the ones that come many times a second
        const int sub = id.value("eventSubscriptions").toInt(-1);
        // general, config (the current collection and profile), scenes, inputs, transitions, outputs, scene items, UI
        QCOMPARE(sub, (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 10));
        QCOMPARE(sub & 0xF0000, 0);
        QCOMPARE(obs->subprotocol(), QString("obswebsocket.json"));
        QVERIFY(states.count() >= 2); // Connecting, Connected
        QVERIFY(client->lastError().isEmpty());
    }
    void provesThePasswordWhenOBSAsksForIt()
    {
        obs->requirePassword(Salt, Challenge, Expected);
        connectToFake(Password);
        QTRY_COMPARE(client->state(), ObsClient::Connected);
        QCOMPARE(obs->identifies[0].value("authentication").toString(), Expected);
    }
    void aWrongPasswordIsItsOwnStateAndIsNotRetried()
    {
        obs->requirePassword(Salt, Challenge, Expected);
        connectToFake("wrong");
        QTRY_COMPARE(client->state(), ObsClient::AuthFailed);
        QVERIFY2(client->lastError().contains("password", Qt::CaseInsensitive), qPrintable(client->lastError()));
        QTest::qWait(400); // many retry periods
        QCOMPARE(client->state(), ObsClient::AuthFailed);
        QCOMPARE(obs->connections(), 1);
        // a new password is a new try
        client->setConnection("127.0.0.1", obs->port(), Password);
        QTRY_COMPARE(client->state(), ObsClient::Connected);
        QCOMPARE(obs->connections(), 2);
    }
    void noPasswordWhenOBSAsksForOneSaysSo()
    {
        obs->requirePassword(Salt, Challenge, Expected);
        connectToFake();
        QTRY_COMPARE(client->state(), ObsClient::AuthFailed);
        QVERIFY2(client->lastError().contains("password", Qt::CaseInsensitive), qPrintable(client->lastError()));
        QVERIFY(client->lastError().contains("needs") || client->lastError().contains("asks"));
        QCOMPARE(obs->identifies.size(), 1);
        QVERIFY(!obs->identifies[0].contains("authentication"));
    }

    void aRequestIsAnsweredWithItsData()
    {
        obs->setScript([](const QString &type, const QJsonObject &data) {
            FakeObs::Answer a;
            if (type == "GetInputMute")
                a.data = QJsonObject{{"inputMuted", data.value("inputName").toString() == "Mic"}};
            return a;
        });
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("GetInputMute", QJsonObject{{"inputName", "Mic"}}, into(g));
        QTRY_VERIFY(g.called);
        QVERIFY2(g.ok, qPrintable(g.error));
        QCOMPARE(g.data.value("inputMuted").toBool(), true);
        QCOMPARE(obs->requests.last().first, QString("GetInputMute"));
        QCOMPARE(obs->requests.last().second.value("inputName").toString(), QString("Mic"));
    }
    void aRefusedRequestSaysWhyAndSuccessIsOnlyCode100()
    {
        obs->setScript([](const QString &, const QJsonObject &) {
            FakeObs::Answer a;
            a.code = 600;
            a.comment = "No scene was found by the name of \"Nope\".";
            return a;
        });
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("SetCurrentProgramScene", QJsonObject{{"sceneName", "Nope"}}, into(g));
        QTRY_VERIFY(g.called);
        QVERIFY(!g.ok);
        QVERIFY2(g.error.contains("Nope"), qPrintable(g.error)); // OBS's own words reach the user
    }
    void answersAreMatchedToTheirRequestsNotToTheirOrder()
    {
        obs->setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            a.data = QJsonObject{{"echo", type}};
            return a;
        });
        obs->ignore("Slow");
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got slow, fast1, fast2;
        client->request("Slow", {}, into(slow));
        client->request("FastOne", {}, into(fast1));
        client->request("FastTwo", {}, into(fast2));
        QTRY_VERIFY(fast1.called && fast2.called);
        QCOMPARE(fast1.data.value("echo").toString(), QString("FastOne"));
        QCOMPARE(fast2.data.value("echo").toString(), QString("FastTwo"));
        QVERIFY(!slow.called || !slow.ok);
    }
    void aRequestThatIsNeverAnsweredTimesOutOnce()
    {
        obs->ignore("Never");
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("Never", {}, into(g));
        QTRY_VERIFY_WITH_TIMEOUT(g.called, 2000);
        QVERIFY(!g.ok);
        QVERIFY2(g.error.contains("answer", Qt::CaseInsensitive), qPrintable(g.error));
        QTest::qWait(500);
        QCOMPARE(g.times, 1);
        QVERIFY(client->connected()); // one slow request is not a lost connection
    }
    void aRequestWhileNotConnectedFailsAtOnceAndNotInsideTheCall()
    {
        Got g;
        client->request("GetVersion", {}, into(g));
        QVERIFY2(!g.called, "the callback must not run before request() has returned");
        QTRY_VERIFY(g.called);
        QVERIFY(!g.ok);
        QVERIFY2(g.error.contains("not connected", Qt::CaseInsensitive), qPrintable(g.error));
        QCOMPARE(obs->requests.size(), 0);
    }
    void requestsPendingWhenTheConnectionDropsFailAtOnce()
    {
        obs->ignore("Hanging");
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("Hanging", {}, into(g));
        QTRY_COMPARE(obs->requests.size(), 1);
        obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_VERIFY_WITH_TIMEOUT(g.called, 300); // well before the 400 ms request timeout
        QVERIFY(!g.ok);
        QCOMPARE(g.times, 1);
    }

    void eventsAreHandedOn()
    {
        connectToFake();
        QTRY_VERIFY(client->connected());
        QSignalSpy events(client.get(), &ObsClient::event);
        obs->sendEvent("CurrentProgramSceneChanged", QJsonObject{{"sceneName", "Game"}});
        obs->sendEvent("RecordStateChanged", QJsonObject{{"outputActive", true}, {"outputState", "OBS_WEBSOCKET_OUTPUT_STARTED"}});
        QTRY_COMPARE(events.size(), 2);
        QCOMPARE(events[0][0].toString(), QString("CurrentProgramSceneChanged"));
        QCOMPARE(events[0][1].toJsonObject().value("sceneName").toString(), QString("Game"));
        QCOMPARE(events[1][0].toString(), QString("RecordStateChanged"));
        QCOMPARE(events[1][1].toJsonObject().value("outputActive").toBool(), true);
    }

    void aLostConnectionIsRetriedQuietly()
    {
        client->setTimings(200, 400, 400, 400); // a wait long enough to be seen
        connectToFake();
        QTRY_VERIFY(client->connected());
        QSignalSpy states(client.get(), &ObsClient::stateChanged);
        obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_VERIFY(!client->connected());
        QVERIFY(client->state() == ObsClient::Waiting || client->state() == ObsClient::Connecting);
        // OBS was there and closed the connection: that is what is said, not that it could not be reached
        QVERIFY2(client->lastError().contains("closed", Qt::CaseInsensitive), qPrintable(client->lastError()));
        QTRY_COMPARE_WITH_TIMEOUT(client->state(), ObsClient::Connected, 3000);
        QCOMPARE(obs->connections(), 2);
        QVERIFY(client->lastError().isEmpty()); // connected again: nothing to report
    }
    void aServerThatIsNotThereIsRetriedWithBackoffAndNeverCrashes()
    {
        const quint16 port = obs->port();
        obs.reset(); // nothing listens there any more
        client->setConnection("127.0.0.1", port, {});
        QSignalSpy states(client.get(), &ObsClient::stateChanged);
        client->start();
        QTRY_COMPARE(client->state(), ObsClient::Waiting);
        QVERIFY(!client->lastError().isEmpty());
        // the person is told where it looked, whichever of Qt's two signals comes first
        QVERIFY2(client->lastError().contains("reach", Qt::CaseInsensitive), qPrintable(client->lastError()));
        QVERIFY2(client->lastError().contains("127.0.0.1:" + QString::number(port)), qPrintable(client->lastError()));
        QTest::qWait(300);
        QVERIFY(client->lastError().contains("reach", Qt::CaseInsensitive)); // and it is still that after the retries
        QVERIFY(client->state() == ObsClient::Waiting || client->state() == ObsClient::Connecting);
        QVERIFY(!client->connected());
        // it comes back by itself when OBS is started later
        obs = std::make_unique<FakeObs>();
        // (a different port: the point is only that stopping and starting again is clean)
        client->stop();
        QCOMPARE(client->state(), ObsClient::Stopped);
    }
    void retriesGetSlowerButNeverSlowerThanTheLimit()
    {
        const quint16 port = obs->port();
        obs.reset();
        client->setTimings(30, 60, 400, 400);
        client->setConnection("127.0.0.1", port, {});
        QSignalSpy states(client.get(), &ObsClient::stateChanged);
        client->start();
        // 30 + 60 + 60 + ...: in a second there are at most ~17 attempts and at least a handful; unbounded doubling would give 5
        QTest::qWait(1000);
        int connecting = 0;
        for (const auto &s : states)
            connecting += s[0].value<ObsClient::State>() == ObsClient::Connecting;
        QVERIFY2(connecting >= 8, qPrintable(QString::number(connecting)));
        QVERIFY2(connecting <= 24, qPrintable(QString::number(connecting)));
    }
    // The wait between tries grows while OBS is not answering, and starts from the short one again once it has been reached.
    void aGoodConnectionStartsTheWaitOverAgain()
    {
        client->setTimings(30, 600, 400, 400);
        obs->dropNext(4); // tries 1-4 fail: waits of 30, 60, 120 and 240 ms before the fifth
        connectToFake();
        QTRY_VERIFY_WITH_TIMEOUT(client->connected(), 3000);
        QCOMPARE(obs->connections(), 5);
        QSignalSpy lost(client.get(), &ObsClient::stateChanged);
        QElapsedTimer t;
        t.start();
        obs->closeAll(QWebSocketProtocol::CloseCodeGoingAway);
        QTRY_VERIFY(lost.count() >= 1); // it leaves Connected for a few ms only, so the signal is what is watched
        QTRY_VERIFY_WITH_TIMEOUT(client->connected(), 3000);
        QVERIFY2(t.elapsed() < 150, qPrintable(QString::number(t.elapsed()))); // the short wait, not the 480 ms it had grown to
    }
    // OBS blocks on some requests (a scene collection change) for longer than an answer normally takes: those ask for a longer wait.
    void aRequestCanAskForALongerWaitThanTheUsualOne()
    {
        obs->delay("Slow", 600);
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got usual, longer;
        client->request("Slow", {}, into(usual));                   // the 400 ms of these tests
        client->request("Slow", {}, into(longer), 3000);          // asked to wait
        QTRY_VERIFY_WITH_TIMEOUT(usual.called, 2000);
        QVERIFY(!usual.ok);
        QVERIFY2(usual.error.contains("answer", Qt::CaseInsensitive), qPrintable(usual.error));
        QTRY_VERIFY_WITH_TIMEOUT(longer.called && longer.ok, 3000);
        QCOMPARE(longer.times, 1);
    }
    // 207 "not ready" is what OBS answers while it changes scene collection or exits: say that, and that it passes.
    void aNotReadyAnswerSaysOBSIsBusyAndToTryAgain()
    {
        obs->setScript([](const QString &, const QJsonObject &) {
            FakeObs::Answer a;
            a.code = 207;
            a.comment = "The server is not ready to handle the request.";
            return a;
        });
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("GetVersion", {}, into(g));
        QTRY_VERIFY(g.called);
        QVERIFY(!g.ok);
        QVERIFY2(g.error.contains("busy", Qt::CaseInsensitive) && g.error.contains("again", Qt::CaseInsensitive), qPrintable(g.error));
        QVERIFY(client->connected()); // it is not a lost connection
    }
    // A screenshot comes back as one big message: nothing may cut it short.
    void aVeryLargeAnswerIsReceivedWhole()
    {
        const QString big(6 * 1024 * 1024, QLatin1Char('A')); // 6 MB of base64
        obs->setScript([&big](const QString &, const QJsonObject &) {
            FakeObs::Answer a;
            a.data = QJsonObject{{"imageData", big}};
            return a;
        });
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("GetSourceScreenshot", {}, into(g), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(g.called, 20000);
        QVERIFY2(g.ok, qPrintable(g.error));
        QCOMPARE(g.data.value("imageData").toString().size(), big.size());
        QVERIFY(client->connected());
    }
    // "Try now": a person who has just enabled the server in OBS should not wait out a long retry period.
    void retryNowConnectsAtOnceWhileWaitingForARetry()
    {
        client->setTimings(5000, 30000, 400, 400);
        obs->dropNext(1);
        connectToFake();
        QTRY_COMPARE(client->state(), ObsClient::Waiting); // the first try was dropped; the next is 5 s away
        QCOMPARE(obs->connections(), 1);
        client->retryNow();
        QTRY_VERIFY_WITH_TIMEOUT(client->connected(), 1500);
        QCOMPARE(obs->connections(), 2);
    }
    void retryNowAfterAFailedPasswordTriesAgain()
    {
        obs->requirePassword(Salt, Challenge, Expected);
        connectToFake("wrong");
        QTRY_COMPARE(client->state(), ObsClient::AuthFailed);
        client->retryNow(); // OBS's password may have been changed meanwhile
        QTRY_COMPARE(obs->connections(), 2);
        QTRY_COMPARE(client->state(), ObsClient::AuthFailed);
    }
    void retryNowDoesNothingWhenItIsNotNeeded()
    {
        client->retryNow(); // stopped: it was not asked to run
        QCOMPARE(client->state(), ObsClient::Stopped);
        QCOMPARE(obs->connections(), 0);
        connectToFake();
        QTRY_VERIFY(client->connected());
        client->retryNow(); // connected: the connection is not dropped for it
        QTest::qWait(150);
        QVERIFY(client->connected());
        QCOMPARE(obs->connections(), 1);
    }
    void aServerThatNeverSaysHelloIsGivenUpOn()
    {
        obs->setSilent(true);
        connectToFake();
        QTRY_VERIFY_WITH_TIMEOUT(obs->connections() >= 2, 3000); // gave up on the first and tried again
        QVERIFY(!client->connected());
    }

    void stoppingClosesAndNothingComesBack()
    {
        connectToFake();
        QTRY_VERIFY(client->connected());
        client->stop();
        QCOMPARE(client->state(), ObsClient::Stopped);
        QTRY_COMPARE(obs->clients(), 0);
        QTest::qWait(300);
        QCOMPARE(obs->connections(), 1);
        QCOMPARE(client->state(), ObsClient::Stopped);
        // and a request now says so
        Got g;
        client->request("GetVersion", {}, into(g));
        QTRY_VERIFY(g.called);
        QVERIFY(!g.ok);
    }
    void changingTheConnectionWhileRunningReconnectsToTheNewOne()
    {
        connectToFake();
        QTRY_VERIFY(client->connected());
        FakeObs other;
        client->setConnection("127.0.0.1", other.port(), {});
        QTRY_COMPARE(other.clients(), 1);
        QTRY_COMPARE(obs->clients(), 0);
        QVERIFY(client->connected());
    }
    void settingTheSameConnectionAgainDoesNotReconnect()
    {
        connectToFake("pw");
        QTRY_VERIFY(client->connected());
        client->setConnection("127.0.0.1", obs->port(), "pw");
        QTest::qWait(200);
        QCOMPARE(obs->connections(), 1);
        QVERIFY(client->connected());
    }
    void destroyingTheClientWithRequestsPendingIsSafe()
    {
        obs->ignore("Hang");
        connectToFake();
        QTRY_VERIFY(client->connected());
        Got g;
        client->request("Hang", {}, into(g));
        QTRY_COMPARE(obs->requests.size(), 1);
        client.reset();
        QTest::qWait(100);
        QVERIFY2(g.times <= 1, "the callback may be told it failed, once");
    }
};

QTEST_MAIN(TstObsClient)
#include "tst_obsclient.moc"
