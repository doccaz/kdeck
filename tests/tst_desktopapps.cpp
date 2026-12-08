// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Which desktop file an application id means, on made-up folders, and that the daemon's lookup and the panel's list agree.
#include "appcatalog.h"
#include "desktopapps.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {
void writeDesktop(const QString &path, const QString &name, bool hidden = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\n%2").arg(name, hidden ? QStringLiteral("NoDisplay=true\n") : QString()).toUtf8());
}
}

class TstDesktopApps : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void idsAreFileNamesWithFolderSeparatorsAsDashes()
    {
        QCOMPARE(DesktopApps::idForRelativePath(QStringLiteral("firefox.desktop")), QString("firefox"));
        QCOMPARE(DesktopApps::idForRelativePath(QStringLiteral("kde/tool.desktop")), QString("kde-tool"));
        QCOMPARE(DesktopApps::idForRelativePath(QStringLiteral("a/b/c.desktop")), QString("a-b-c"));
        QCOMPARE(DesktopApps::idForRelativePath(QStringLiteral("org.kde.kcalc.desktop")), QString("org.kde.kcalc"));
    }
    void aFileIsFoundByItsId()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("firefox.desktop"), "Firefox");
        writeDesktop(d.filePath("org.kde.kcalc.desktop"), "KCalc");
        QCOMPARE(DesktopApps::fileForId(QStringLiteral("firefox"), {d.path()}), d.filePath("firefox.desktop"));
        QCOMPARE(DesktopApps::fileForId(QStringLiteral("org.kde.kcalc"), {d.path()}), d.filePath("org.kde.kcalc.desktop"));
        QVERIFY(DesktopApps::fileForId(QStringLiteral("nosuchapp"), {d.path()}).isEmpty());
        QVERIFY(DesktopApps::fileForId(QStringLiteral("firefox"), {}).isEmpty());
        QVERIFY(DesktopApps::fileForId(QStringLiteral("firefox"), {QStringLiteral("/no/such/folder")}).isEmpty());
    }
    void aSubfolderFileIsFoundByItsDashedId()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("kde/tool.desktop"), "Tool");
        QCOMPARE(DesktopApps::fileForId(QStringLiteral("kde-tool"), {d.path()}), d.filePath("kde/tool.desktop"));
        QVERIFY(DesktopApps::fileForId(QStringLiteral("tool"), {d.path()}).isEmpty()); // not the id of that file
    }
    void aFileThatSitsDirectlyBeatsASubfolderOneWithTheSameId()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("kde-tool.desktop"), "Direct");
        writeDesktop(d.filePath("kde/tool.desktop"), "Nested");
        QCOMPARE(DesktopApps::fileForId(QStringLiteral("kde-tool"), {d.path()}), d.filePath("kde-tool.desktop"));
    }
    void anEarlierFolderWinsEvenWhenTheEntryIsHidden()
    {
        QTemporaryDir user, system;
        writeDesktop(user.filePath("same.desktop"), "Mine", true);
        writeDesktop(system.filePath("same.desktop"), "Theirs");
        writeDesktop(system.filePath("other.desktop"), "Other");
        QCOMPARE(DesktopApps::fileForId(QStringLiteral("same"), {user.path(), system.path()}), user.filePath("same.desktop"));
        QCOMPARE(DesktopApps::fileForId(QStringLiteral("other"), {user.path(), system.path()}), system.filePath("other.desktop"));
    }
    void idsThatAreNotPlainAreNeverLookedUp()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("firefox.desktop"), "Firefox");
        QDir().mkpath(d.filePath("sub"));
        for (const QString &bad : {QString("../firefox"), QString("sub/../firefox"), QString("/etc/passwd"), QString("firefox/"), QString(""), QString("-firefox"),
                                   QString("a b"), QString(".hidden"), QString(QStringLiteral("firefox") + QChar(0))})
            QVERIFY2(DesktopApps::fileForId(bad, {d.filePath("sub"), d.path()}).isEmpty(), qPrintable(bad));
    }
    void theDaemonsLookupAndThePanelsListAgreeOnEveryId()
    {
        QTemporaryDir user, system;
        writeDesktop(user.filePath("a.desktop"), "A from user");
        writeDesktop(user.filePath("kde/b.desktop"), "B nested in user");
        writeDesktop(system.filePath("a.desktop"), "A from system");
        writeDesktop(system.filePath("b.desktop"), "B direct in system");
        writeDesktop(system.filePath("kde-b.desktop"), "B dashed in system");
        writeDesktop(system.filePath("deep/er/c.desktop"), "C deep");
        writeDesktop(system.filePath("hidden.desktop"), "Hidden", true);
        const QStringList dirs{user.path(), system.path()};
        const QVariantList apps = AppCatalog(dirs).list();
        QVERIFY(apps.size() >= 4);
        for (const QVariant &v : apps) {
            const QString id = v.toMap()["id"].toString();
            const QString file = DesktopApps::fileForId(id, dirs);
            QVERIFY2(!file.isEmpty(), qPrintable(id));
            // the file the daemon would start is the one whose name the panel shows
            QFile f(file);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY2(QString::fromUtf8(f.readAll()).contains("Name=" + v.toMap()["name"].toString() + "\n"), qPrintable(id));
        }
    }
};

QTEST_GUILESS_MAIN(TstDesktopApps)
#include "tst_desktopapps.moc"
