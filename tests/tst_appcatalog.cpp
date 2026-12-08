// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "appcatalog.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {

void writeDesktop(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}

QStringList ids(const QVariantList &l)
{
    QStringList out;
    for (const QVariant &v : l)
        out << v.toMap()["id"].toString();
    return out;
}

} // namespace

class TstAppCatalog : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void listsApplicationsByNameWithTheirIdAndIcon()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("org.kde.dolphin.desktop"), "[Desktop Entry]\nType=Application\nName=Dolphin\nIcon=system-file-manager\n");
        writeDesktop(d.filePath("firefox.desktop"), "[Desktop Entry]\nType=Application\nName=firefox web browser\nIcon=firefox\n");
        writeDesktop(d.filePath("kate.desktop"), "[Desktop Entry]\nType=Application\nName=Kate\n");
        const QVariantList l = AppCatalog({d.path()}).list();
        QCOMPARE(ids(l), (QStringList{"org.kde.dolphin", "firefox", "kate"})); // by name, case-insensitive: Dolphin, firefox, Kate
        QCOMPARE(l[0].toMap()["name"].toString(), QString("Dolphin"));
        QCOMPARE(l[0].toMap()["icon"].toString(), QString("system-file-manager"));
        QCOMPARE(l[2].toMap()["icon"].toString(), QString()); // no icon is fine
    }
    void leavesOutWhatIsHiddenOrNotAnApplication()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("a.desktop"), "[Desktop Entry]\nType=Application\nName=A\nNoDisplay=true\n");
        writeDesktop(d.filePath("b.desktop"), "[Desktop Entry]\nType=Application\nName=B\nHidden=true\n");
        writeDesktop(d.filePath("c.desktop"), "[Desktop Entry]\nType=Link\nName=C\nURL=x\n");
        writeDesktop(d.filePath("d.desktop"), "[Desktop Entry]\nType=Application\n"); // no name
        writeDesktop(d.filePath("e.desktop"), "[Desktop Entry]\nType=Application\nName=E\nNoDisplay=false\n");
        writeDesktop(d.filePath("f.txt"), "[Desktop Entry]\nType=Application\nName=F\n");
        writeDesktop(d.filePath("g.desktop"), "not a desktop file at all\x01\x02");
        QCOMPARE(ids(AppCatalog({d.path()}).list()), (QStringList{"e"}));
    }
    void onlyTheDesktopEntryGroupCounts()
    {
        QTemporaryDir d;
        writeDesktop(d.filePath("x.desktop"),
                     "[Desktop Entry]\nType=Application\nName=X\n\n[Desktop Action new]\nName=New window\nNoDisplay=true\nIcon=other\n");
        const QVariantList l = AppCatalog({d.path()}).list();
        QCOMPARE(l.size(), 1);
        QCOMPARE(l[0].toMap()["name"].toString(), QString("X"));
        QCOMPARE(l[0].toMap()["icon"].toString(), QString());
    }
    void anEarlierFolderWinsAndSubfoldersJoinWithADash()
    {
        QTemporaryDir user, system;
        writeDesktop(user.filePath("same.desktop"), "[Desktop Entry]\nType=Application\nName=Mine\n");
        writeDesktop(system.filePath("same.desktop"), "[Desktop Entry]\nType=Application\nName=Theirs\n");
        writeDesktop(system.filePath("kde/tool.desktop"), "[Desktop Entry]\nType=Application\nName=Tool\n");
        const QVariantList l = AppCatalog({user.path(), system.path()}).list();
        QCOMPARE(ids(l), (QStringList{"same", "kde-tool"}));
        QCOMPARE(l[0].toMap()["name"].toString(), QString("Mine"));
        // a hidden entry in the earlier folder hides the later one too
        writeDesktop(user.filePath("same.desktop"), "[Desktop Entry]\nType=Application\nName=Mine\nHidden=true\n");
        QCOMPARE(ids(AppCatalog({user.path(), system.path()}).list()), (QStringList{"kde-tool"}));
    }
    void missingFoldersAndNoFoldersGiveAnEmptyList()
    {
        QVERIFY(AppCatalog({"/no/such/folder"}).list().isEmpty());
        QVERIFY(AppCatalog(QStringList{}).list().isEmpty());
    }
    void theRealFoldersAreReadable()
    {
        const QVariantList l = AppCatalog().list(); // whatever this machine has; only the shape is checked
        for (const QVariant &v : l) {
            QVERIFY(!v.toMap()["id"].toString().isEmpty());
            QVERIFY(!v.toMap()["name"].toString().isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(TstAppCatalog)
#include "tst_appcatalog.moc"
