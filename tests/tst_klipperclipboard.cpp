// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The clipboard through Klipper, against a stand-in for it on a private bus. (The real Klipper and the real clipboard are never
// touched by a test.) Contents are checked, never printed: a clipboard can hold a password.
#include "actionengine.h"
#include "klipperclipboard.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>
#include <linux/input-event-codes.h>

namespace {

// What Klipper exposes: /klipper, interface org.kde.klipper.klipper.
class FakeKlipper : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.klipper.klipper")
public:
    QString held;
    bool failing = false;
    int slowMs = 0;
    int gets = 0, sets = 0;
public Q_SLOTS:
    Q_SCRIPTABLE QString getClipboardContents()
    {
        ++gets;
        if (slowMs)
            QTest::qWait(slowMs);
        if (failing) {
            sendErrorReply(QDBusError::Failed, QStringLiteral("no clipboard"));
            return QString();
        }
        return held;
    }
    Q_SCRIPTABLE void setClipboardContents(const QString &text)
    {
        ++sets;
        if (slowMs)
            QTest::qWait(slowMs);
        if (failing) {
            sendErrorReply(QDBusError::Failed, QStringLiteral("no clipboard"));
            return;
        }
        held = text;
    }
};

struct Sender : InputSender {
    QList<std::pair<int, bool>> events;
    bool available() override { return true; }
    QString error() const override { return QString(); }
    void press(int c) override { events.append({c, true}); }
    void release(int c) override { events.append({c, false}); }
};

} // namespace

class TstKlipperClipboard : public QObject
{
    Q_OBJECT
    QDBusConnection m_client{QStringLiteral("unconnected")};
    QString m_name;
    FakeKlipper *m_klipper = nullptr;

    struct Answer {
        bool done = false;
        bool ok = false;
        QString text;
        qint64 ms = -1; ///< how long after the call the answer arrived (taken inside the callback)
    };
    // Calls read() / write() and waits for the answer. False when no answer came in time (never mistaken for "not ok").
    bool readIt(KlipperClipboard &c, Answer &a)
    {
        a = Answer();
        QElapsedTimer tm;
        tm.start();
        c.read([&a, &tm](bool ok, const QString &t) { a = {true, ok, t, tm.elapsed()}; });
        return QTest::qWaitFor([&a] { return a.done; }, 3000);
    }
    bool writeIt(KlipperClipboard &c, const QString &text, Answer &a)
    {
        a = Answer();
        QElapsedTimer tm;
        tm.start();
        c.write(text, [&a, &tm](bool ok) { a = {true, ok, QString(), tm.elapsed()}; });
        return QTest::qWaitFor([&a] { return a.done; }, 3000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY2(QDBusConnection::sessionBus().isConnected(), "run under dbus-run-session");
        m_client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("klipper-client"));
        QVERIFY(m_client.isConnected());
        m_name = QStringLiteral("org.kde.klipper.test%1").arg(QCoreApplication::applicationPid());
    }
    void init()
    {
        m_klipper = new FakeKlipper;
        m_klipper->held = QStringLiteral("original");
        QVERIFY(QDBusConnection::sessionBus().registerService(m_name));
        QVERIFY(QDBusConnection::sessionBus().registerObject(QStringLiteral("/klipper"), m_klipper, QDBusConnection::ExportScriptableSlots));
    }
    void cleanup()
    {
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/klipper"));
        QDBusConnection::sessionBus().unregisterService(m_name);
        delete m_klipper;
        m_klipper = nullptr;
    }

    void readReturnsWhatKlipperHolds()
    {
        KlipperClipboard c(m_client, m_name);
        Answer a;
        QVERIFY(readIt(c, a));
        QVERIFY(a.ok);
        QCOMPARE(a.text, QStringLiteral("original"));
        QCOMPARE(m_klipper->gets, 1);
    }
    void writeSetsWhatKlipperHolds()
    {
        KlipperClipboard c(m_client, m_name);
        Answer a;
        QVERIFY(writeIt(c, QStringLiteral("new text"), a));
        QVERIFY(a.ok);
        QCOMPARE(m_klipper->held, QStringLiteral("new text"));
        QCOMPARE(m_klipper->sets, 1);
    }
    void everyKindOfTextSurvivesTheTripBothWays()
    {
        KlipperClipboard c(m_client, m_name);
        const QStringList texts = {QString(), QStringLiteral("café 你好"), QStringLiteral("line\nbreak\ttab"),
                                   QStringLiteral("\U0001F468‍\U0001F469‍\U0001F467 ❤️ \U0001F1E7\U0001F1F7"), QString(100000, QLatin1Char('x')),
                                   QStringLiteral("quotes \" ' \\ and $(not run) `x`")};
        for (const QString &t : texts) {
            Answer w, a;
            QVERIFY(writeIt(c, t, w));
            QVERIFY(w.ok);
            QCOMPARE(m_klipper->held, t);
            QVERIFY(readIt(c, a));
            QVERIFY(a.ok);
            QVERIFY2(a.text == t, "the text came back different");
        }
    }
    void answersNeverComeInsideTheCall()
    {
        KlipperClipboard c(m_client, m_name);
        bool inside = true;
        bool called = false;
        c.read([&](bool, const QString &) { called = true; });
        inside = called;
        QVERIFY(!inside);
        QTRY_VERIFY(called);
        called = false;
        c.write(QStringLiteral("x"), [&](bool) { called = true; });
        QVERIFY(!called);
        QTRY_VERIFY(called);
    }
    void withoutKlipperBothCallsReportFailureQuickly()
    {
        KlipperClipboard c(m_client, QStringLiteral("org.kde.klipper.nobodyhome"));
        QElapsedTimer t;
        t.start();
        Answer r, w;
        QVERIFY(readIt(c, r));
        QVERIFY(!r.ok);
        QVERIFY(writeIt(c, QStringLiteral("x"), w));
        QVERIFY(!w.ok);
        QVERIFY2(t.elapsed() < 1500, "a missing service must not make the daemon wait");
    }
    void anErrorFromKlipperIsReportedAsFailure()
    {
        m_klipper->failing = true;
        KlipperClipboard c(m_client, m_name);
        Answer r, w;
        QVERIFY(readIt(c, r));
        QVERIFY(!r.ok);
        QVERIFY(writeIt(c, QStringLiteral("x"), w));
        QVERIFY(!w.ok);
        QCOMPARE(m_klipper->held, QStringLiteral("original"));
    }
    void aServiceThatAnswersTooSlowlyIsGivenUpOn()
    {
        m_klipper->slowMs = 400;
        KlipperClipboard c(m_client, m_name, 100);
        Answer a;
        QVERIFY(readIt(c, a));
        QVERIFY(!a.ok);
        QVERIFY2(a.ms >= 80 && a.ms < 350, qPrintable(QString("the answer was due after about 100 ms and came after %1 ms").arg(a.ms)));
        QTest::qWait(500); // the late reply, ignored
    }
    void destroyingTheClipboardDropsAnswersStillOnTheirWay()
    {
        bool called = false;
        {
            KlipperClipboard c(m_client, m_name);
            c.read([&called](bool, const QString &) { called = true; });
            c.write(QStringLiteral("x"), [&called](bool) { called = true; });
        }
        QTest::qWait(300);
        QVERIFY(!called);
    }
    void aTextActionGoesThroughTheWholeSequenceOnTheBus()
    {
        // The engine, the Klipper adapter and a fake Klipper together: text set, pasted, the original put back.
        Sender sender;
        ActionEngine engine(&sender);
        KlipperClipboard c(m_client, m_name);
        engine.setClipboard(&c);
        engine.setTextTimings({5, 20, 20, 1500});
        ActionBindings b;
        b.set(0, *Action::fromTypedText(QStringLiteral("Thanks! \U0001F44D"), true));
        engine.setBindings(b);
        engine.onKey(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(m_klipper->sets == 2, 4000); // the text, then the original
        QTRY_COMPARE(m_klipper->held, QStringLiteral("original"));
        QCOMPARE(sender.events.size(), 6); // ctrl+v, then Enter
        QCOMPARE(sender.events.at(0).first, int(KEY_LEFTCTRL));
        QCOMPARE(sender.events.at(1).first, int(KEY_V));
        QCOMPARE(sender.events.at(4).first, int(KEY_ENTER));
        QVERIFY(engine.error().isEmpty());
    }
    void withoutKlipperATextActionSaysSoAndTypesNothing()
    {
        Sender sender;
        ActionEngine engine(&sender);
        KlipperClipboard c(m_client, QStringLiteral("org.kde.klipper.nobodyhome"));
        engine.setClipboard(&c);
        ActionBindings b;
        b.set(0, *Action::fromTypedText(QStringLiteral("hi"), false));
        engine.setBindings(b);
        engine.onKey(0, true);
        QTRY_VERIFY_WITH_TIMEOUT(!engine.error().isEmpty(), 3000);
        QVERIFY(sender.events.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstKlipperClipboard)
#include "tst_klipperclipboard.moc"
