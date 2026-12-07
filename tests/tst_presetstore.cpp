// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "presetstore.h"

#include <QDir>
#include <QStandardPaths>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {
void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}
QByteArray preset(const char *name, const char *description = nullptr, const char *key = "x")
{
    QByteArray j = "{\"version\":2,\"name\":\"" + QByteArray(name) + "\",";
    if (description)
        j += "\"description\":\"" + QByteArray(description) + "\",";
    j += "\"pages\":[{\"id\":\"main\",\"keys\":[{\"index\":0,\"text\":\"" + QByteArray(key) + "\"}]}]}";
    return j;
}
} // namespace

class TstPresetStore : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void presetsAreListedByNameWithTheirDescription()
    {
        QTemporaryDir d;
        write(d.filePath("zebra.json"), preset("Zebra"));
        write(d.filePath("alpha.json"), preset("Alpha", "The first one"));
        write(d.filePath("mid.json"), preset("Middle"));
        PresetStore s({d.path()});
        const auto l = s.list();
        QCOMPARE(l.size(), 3);
        QCOMPARE(l[0].name, QString("Alpha"));
        QCOMPARE(l[0].id, QString("alpha"));
        QCOMPARE(l[0].description, QString("The first one"));
        QCOMPARE(l[0].path, d.filePath("alpha.json"));
        QCOMPARE(l[1].name, QString("Middle"));
        QCOMPARE(l[2].name, QString("Zebra"));
    }
    void aPresetWithoutANameIsNamedByItsFile()
    {
        QTemporaryDir d;
        write(d.filePath("work-stuff.json"), QByteArray(R"({"version":2,"pages":[{"id":"a"}]})"));
        PresetStore s({d.path()});
        QCOMPARE(s.list().size(), 1);
        QCOMPARE(s.list()[0].name, QString("work-stuff"));
    }
    void brokenFilesAndOtherFilesAreSkipped()
    {
        QTemporaryDir d;
        write(d.filePath("good.json"), preset("Good"));
        write(d.filePath("broken.json"), "{oops");
        write(d.filePath("dangling.json"), QByteArray(R"({"version":2,"pages":[{"id":"a","keys":[{"index":0,"action":{"type":"page","op":"goto","page":"zz"}}]}]})"));
        write(d.filePath("notes.txt"), "hello");
        write(d.filePath("sub/nested.json"), preset("Nested"));
        PresetStore s({d.path()});
        QCOMPARE(s.list().size(), 1);
        QCOMPARE(s.list()[0].id, QString("good"));
    }
    void aMissingFolderIsNotAnError()
    {
        PresetStore s({QStringLiteral("/nonexistent/presets")});
        QVERIFY(s.list().isEmpty());
        QString err;
        QVERIFY(!s.load("anything", &err));
        QVERIFY(!err.isEmpty());
    }
    void anEarlierFolderOverridesALaterOneWithTheSameId()
    {
        QTemporaryDir user, system;
        write(system.filePath("default.json"), preset("System default", nullptr, "sys"));
        write(system.filePath("extra.json"), preset("Extra"));
        write(user.filePath("default.json"), preset("My default", nullptr, "mine"));
        PresetStore s({user.path(), system.path()});
        const auto l = s.list();
        QCOMPARE(l.size(), 2);
        QCOMPARE(std::count_if(l.cbegin(), l.cend(), [](const PresetInfo &i) { return i.id == "default"; }), 1);
        const auto p = s.load("default");
        QVERIFY(p);
        QCOMPARE(p->name, QString("My default"));
        QCOMPARE(p->pages[0].keys[0].text, QString("mine"));
    }
    void loadingReturnsTheProfile()
    {
        QTemporaryDir d;
        write(d.filePath("one.json"), preset("One", "d", "k"));
        PresetStore s({d.path()});
        QString err;
        const auto p = s.load("one", &err);
        QVERIFY2(p, qPrintable(err));
        QVERIFY(err.isEmpty());
        QCOMPARE(p->pages[0].keys[0].text, QString("k"));
        QVERIFY(!s.load("two", &err));
        QVERIFY(err.contains("two"));
    }
    void sortingIgnoresCase()
    {
        QTemporaryDir d;
        write(d.filePath("a.json"), preset("apple"));
        write(d.filePath("b.json"), preset("Banana"));
        write(d.filePath("c.json"), preset("cherry"));
        const auto l = PresetStore({d.path()}).list();
        QCOMPARE(l[0].name, QString("apple"));
        QCOMPARE(l[1].name, QString("Banana"));
        QCOMPARE(l[2].name, QString("cherry"));
    }
    void onlyJsonFilesCountEvenWhenTheContentIsAValidProfile()
    {
        QTemporaryDir d;
        write(d.filePath("real.json"), preset("Real"));
        write(d.filePath("copy.txt"), preset("Copy"));
        write(d.filePath("backup.json.bak"), preset("Backup"));
        const auto l = PresetStore({d.path()}).list();
        QCOMPARE(l.size(), 1);
        QCOMPARE(l[0].id, QString("real"));
    }
    void aBrokenPresetIsAnErrorWhenLoadedByName()
    {
        QTemporaryDir d;
        write(d.filePath("broken.json"), "{oops");
        QString err;
        QVERIFY(!PresetStore({d.path()}).load("broken", &err));
        QVERIFY(err.contains("broken.json"));
    }
    void hiddenNamesAreNotPresets()
    {
        QTemporaryDir d;
        write(d.filePath(".hidden.json"), preset("Hidden"));
        QVERIFY(!PresetStore({d.path()}).load(".hidden"));
        QVERIFY(!PresetStore({d.path()}).load(".."));
    }
    void anIdCannotEscapeTheFolder()
    {
        QTemporaryDir d;
        write(d.filePath("presets/ok.json"), preset("Ok"));
        write(d.filePath("secret.json"), preset("Secret"));
        QVERIFY(QDir().mkpath(d.filePath("presets/sub"))); // so that sub/../.. really resolves to the folder above
        PresetStore s({d.filePath("presets")});
        QVERIFY(!s.load("../secret"));
        QVERIFY(!s.load("../secret.json"));
        QVERIFY(!s.load("sub/../../secret"));
        QVERIFY(!s.load(""));
        QVERIFY(s.load("ok"));
    }
    void theDefaultFoldersHonourTheEnvironmentAndTheDataDirs()
    {
        QTemporaryDir d;
        qputenv("KULANZI_PRESET_DIR", d.path().toUtf8());
        const QStringList dirs = PresetStore::defaultDirs();
        qunsetenv("KULANZI_PRESET_DIR");
        QCOMPARE(dirs.first(), d.path()); // the override comes first
        const QStringList plain = PresetStore::defaultDirs();
        QVERIFY(!plain.isEmpty());
        for (const QString &p : plain)
            QVERIFY2(p.endsWith("/kulanzi/presets"), qPrintable(p));
        QVERIFY(plain.size() < dirs.size());
        QVERIFY(plain.contains(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/kulanzi/presets")); // the user's own
    }
};

QTEST_GUILESS_MAIN(TstPresetStore)
#include "tst_presetstore.moc"
