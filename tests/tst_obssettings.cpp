// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Where OBS listens and its password: a file of its own, readable by its owner only, never part of the profile (which is shown over
// D-Bus and exported in presets).
#include "obssettings.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TstObsSettings : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString path(const char *name) const { return m_dir.filePath(QString::fromLatin1(name)); }
    static QByteArray read(const QString &p)
    {
        QFile f(p);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static void write(const QString &p, const QByteArray &b)
    {
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(b);
    }

private Q_SLOTS:
    void aMissingFileGivesTheDefaultsAndSaysItIsMissing()
    {
        bool exists = true;
        QString err;
        const ObsConnection c = ObsSettings::load(path("none.json"), &exists, &err);
        QVERIFY(!exists);
        QVERIFY(err.isEmpty()); // not having a file is not an error
        QCOMPARE(c.host, QString("127.0.0.1"));
        QCOMPARE(int(c.port), 4455);
        QVERIFY(c.password.isEmpty());
    }
    void whatIsSavedIsLoadedAgain()
    {
        ObsConnection c;
        c.host = "streaming-pc.local";
        c.port = 4466;
        c.password = QString::fromUtf8("p\xc3\xa1ss \"w\\rd\" \xf0\x9f\x94\x91");
        QString err;
        QVERIFY2(ObsSettings::save(path("a.json"), c, &err), qPrintable(err));
        bool exists = false;
        const ObsConnection back = ObsSettings::load(path("a.json"), &exists, &err);
        QVERIFY(exists);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(back == c);
    }
    void theFileIsReadableByItsOwnerOnlyAlsoWhenItReplacesOneThatWasNot()
    {
        QFile::remove(path("p.json"));
        write(path("p.json"), "{}");
        QVERIFY(QFile::setPermissions(path("p.json"), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther));
        ObsConnection c;
        c.password = "secret";
        QString err;
        QVERIFY2(ObsSettings::save(path("p.json"), c, &err), qPrintable(err));
        QCOMPARE(QFile::permissions(path("p.json")) & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther),
                 QFileDevice::Permissions());
        QVERIFY(QFile::permissions(path("p.json")) & QFile::ReadOwner);
        QVERIFY(QFile::permissions(path("p.json")) & QFile::WriteOwner);
        // and a new file is made that way from the start
        QVERIFY(ObsSettings::save(path("q.json"), c, &err));
        QCOMPARE(QFile::permissions(path("q.json")) & ~(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser), QFileDevice::Permissions());
    }
    void aPasswordIsNotWrittenWhenThereIsNone()
    {
        QString err;
        QVERIFY(ObsSettings::save(path("n.json"), ObsConnection(), &err));
        const QJsonObject o = QJsonDocument::fromJson(read(path("n.json"))).object();
        QVERIFY(!o.contains("password"));
        QCOMPARE(o.value("host").toString(), QString("127.0.0.1"));
        QCOMPARE(o.value("port").toInt(), 4455);
    }
    void aFileThatCannotBeUsedGivesTheDefaultsAndTheReason()
    {
        struct Bad {
            const char *name;
            QByteArray body;
            const char *why;
        };
        const QList<Bad> bad{{"notjson", "this is not json", "valid"},
                             {"array", "[1,2]", "object"},
                             {"port0", R"({"host":"h","port":0})", "port"},
                             {"port70000", R"({"host":"h","port":70000})", "port"},
                             {"portstr", R"({"host":"h","port":"4455"})", "port"},
                             {"portfrac", R"({"host":"h","port":4455.5})", "port"},
                             {"hostnum", R"({"host":5,"port":4455})", "host"},
                             {"hostempty", R"({"host":"","port":4455})", "host"},
                             {"hostspace", R"({"host":"a b","port":4455})", "host"},
                             {"hostslash", R"({"host":"a/b","port":4455})", "host"},
                             {"pwnum", R"({"host":"h","port":4455,"password":5})", "password"}};
        for (const Bad &b : bad) {
            write(path("bad.json"), b.body);
            bool exists = false;
            QString err;
            const ObsConnection c = ObsSettings::load(path("bad.json"), &exists, &err);
            QVERIFY2(exists, b.name);
            QVERIFY2(err.contains(b.why, Qt::CaseInsensitive), b.name);
            QVERIFY2(c == ObsConnection(), b.name);
        }
    }
    void missingFieldsTakeTheirDefaults()
    {
        write(path("part.json"), R"({"password":"x"})");
        QString err;
        bool exists = false;
        const ObsConnection c = ObsSettings::load(path("part.json"), &exists, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(c.host, QString("127.0.0.1"));
        QCOMPARE(int(c.port), 4455);
        QCOMPARE(c.password, QString("x"));
    }
    void theWholeRangeOfPortsIsAccepted()
    {
        for (int port : {1, 4455, 65535}) {
            write(path("ports.json"), QByteArray("{\"host\":\"h\",\"port\":") + QByteArray::number(port) + "}");
            QString err;
            bool exists = false;
            const ObsConnection c = ObsSettings::load(path("ports.json"), &exists, &err);
            QVERIFY2(err.isEmpty(), qPrintable(err));
            QCOMPARE(int(c.port), port);
        }
    }
    void aConnectionThatCannotBeUsedIsNotSaved()
    {
        QString err;
        ObsConnection c;
        c.port = 0;
        QVERIFY(!ObsSettings::save(path("x.json"), c, &err));
        QVERIFY(err.contains("port", Qt::CaseInsensitive));
        QVERIFY(!QFile::exists(path("x.json")));
        c = ObsConnection();
        c.host = "bad host";
        QVERIFY(!ObsSettings::save(path("x.json"), c, &err));
        QVERIFY(err.contains("host", Qt::CaseInsensitive));
        c = ObsConnection();
        c.password = QString(300, QLatin1Char('x')); // OBS passwords are short; a megabyte is not one
        c.password = QString(5000, QLatin1Char('x'));
        QVERIFY(!ObsSettings::save(path("x.json"), c, &err));
        QVERIFY(err.contains("password", Qt::CaseInsensitive));
        c.password = QString(ObsSettings::MaxPasswordLength, QLatin1Char('x'));
        QVERIFY(ObsSettings::save(path("x.json"), c, &err));
    }
    void savingInAFolderThatIsNotThereSaysWhy()
    {
        QString err;
        QVERIFY(!ObsSettings::save(path("nodir/obs.json"), ObsConnection(), &err));
        QVERIFY(!err.isEmpty());
    }
    void theDefaultPathIsInTheConfigFolderBesideTheProfile()
    {
        const QString p = ObsSettings::defaultPath();
        QVERIFY(p.endsWith("/kdeck/obs.json"));
    }
};

QTEST_GUILESS_MAIN(TstObsSettings)
#include "tst_obssettings.moc"
