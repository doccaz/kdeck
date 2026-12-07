// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "iconstore.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

namespace {

QString makeImage(const QString &path, int w, int h, const QColor &c, QImage::Format f = QImage::Format_RGB32, const char *fmt = "PNG")
{
    QImage img(w, h, f);
    img.fill(c);
    img.save(path, fmt);
    return path;
}

} // namespace

class TstIconStore : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void anImageBecomesA196SquarePngInTheStore()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.filePath("icons"));
        QString err;
        const QString out = s.import(makeImage(src.filePath("big.png"), 500, 500, Qt::red), &err);
        QVERIFY2(!out.isEmpty(), qPrintable(err));
        QVERIFY(out.startsWith(dst.filePath("icons")));
        QVERIFY(out.endsWith(".png"));
        QImage img(out);
        QCOMPARE(img.size(), QSize(196, 196));
        QCOMPARE(img.pixelColor(100, 100), QColor(Qt::red));
        QFile f(out);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.read(8) == QByteArray::fromHex("89504e470d0a1a0a")); // really a PNG
    }
    void aNonSquareImageKeepsItsShapeOnABlackBackground()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString out = s.import(makeImage(src.filePath("wide.png"), 400, 100, Qt::green));
        QVERIFY(!out.isEmpty());
        QImage img(out);
        QCOMPARE(img.size(), QSize(196, 196));
        QCOMPARE(img.pixelColor(98, 98), QColor(Qt::green));  // the picture, in the middle
        QCOMPARE(img.pixelColor(98, 5), QColor(Qt::black));   // the bars above it
        QCOMPARE(img.pixelColor(98, 190), QColor(Qt::black)); // and below
    }
    void aSmallImageIsScaledUp()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString out = s.import(makeImage(src.filePath("small.png"), 16, 16, Qt::blue));
        QCOMPARE(QImage(out).size(), QSize(196, 196));
        QCOMPARE(QImage(out).pixelColor(100, 100), QColor(Qt::blue));
    }
    void transparencyBecomesBlack()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString out = s.import(makeImage(src.filePath("t.png"), 50, 50, Qt::transparent, QImage::Format_ARGB32));
        QCOMPARE(QImage(out).pixelColor(100, 100), QColor(Qt::black));
    }
    void otherFormatsWork()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        QVERIFY(!s.import(makeImage(src.filePath("a.jpg"), 300, 200, Qt::yellow, QImage::Format_RGB32, "JPG")).isEmpty());
        QVERIFY(!s.import(makeImage(src.filePath("a.bmp"), 30, 20, Qt::cyan, QImage::Format_RGB32, "BMP")).isEmpty());
    }
    void theNameIsAContentHash()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString out = s.import(makeImage(src.filePath("a.png"), 100, 100, Qt::red));
        QCOMPARE(QFileInfo(out).completeBaseName().size(), 16);
        QVERIFY(QRegularExpression("^[0-9a-f]{16}$").match(QFileInfo(out).completeBaseName()).hasMatch());
    }
    void theSameImageTwiceIsOneFile()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString a = s.import(makeImage(src.filePath("a.png"), 100, 100, Qt::red));
        const QString b = s.import(makeImage(src.filePath("b.png"), 100, 100, Qt::red));
        QCOMPARE(a, b);
        QCOMPARE(QDir(dst.path()).entryList(QDir::Files).size(), 1);
    }
    void differentImagesAreDifferentFiles()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString a = s.import(makeImage(src.filePath("a.png"), 100, 100, Qt::red));
        const QString b = s.import(makeImage(src.filePath("b.png"), 100, 100, Qt::blue));
        QVERIFY(a != b);
        QCOMPARE(QDir(dst.path()).entryList(QDir::Files).size(), 2);
    }
    void theStoredCopyOutlivesTheOriginal()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        const QString orig = makeImage(src.filePath("a.png"), 100, 100, Qt::red);
        const QString out = s.import(orig);
        QVERIFY(QFile::remove(orig));
        QVERIFY(QFile::exists(out));
    }
    void missingAndBrokenFilesGiveAnError()
    {
        QTemporaryDir src, dst;
        IconStore s(dst.path());
        QString err;
        QVERIFY(s.import(src.filePath("nope.png"), &err).isEmpty());
        QVERIFY(err.contains("nope.png"));
        QFile f(src.filePath("junk.png"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("this is not an image");
        f.close();
        err.clear();
        QVERIFY(s.import(src.filePath("junk.png"), &err).isEmpty());
        QVERIFY(!err.isEmpty());
        QVERIFY(QDir(dst.path()).entryList(QDir::Files).isEmpty()); // nothing was stored
    }
    void aStoreThatCannotBeWrittenIsAnError()
    {
        QTemporaryDir src;
        IconStore s("/proc/nonexistent/icons");
        QString err;
        QVERIFY(s.import(makeImage(src.filePath("a.png"), 10, 10, Qt::red), &err).isEmpty());
        QVERIFY(!err.isEmpty());
    }
    void theDefaultFolderIsUnderTheUsersData()
    {
        QVERIFY(IconStore::defaultDir().endsWith("/kulanzi/icons"));
    }
};

QTEST_GUILESS_MAIN(TstIconStore)
#include "tst_iconstore.moc"
