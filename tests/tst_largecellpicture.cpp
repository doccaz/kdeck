// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The picture for the large cell (458x196): an optional picture or theme icon and optional text, drawn by the host because
// the deck draws no label there.
#include "largecellpicture.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QImage decode(const QByteArray &png)
{
    QImage img;
    img.loadFromData(png, "PNG");
    return img;
}
QString solid(const QString &dir, const QString &name, int w, int h, const QColor &c)
{
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(c);
    img.save(dir + "/" + name);
    return dir + "/" + name;
}
QRect boundsOfNonBlack(const QImage &img)
{
    int x0 = img.width(), y0 = img.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            if (img.pixelColor(x, y) != QColor(Qt::black)) {
                x0 = qMin(x0, x); y0 = qMin(y0, y); x1 = qMax(x1, x); y1 = qMax(y1, y);
            }
    return x1 < 0 ? QRect() : QRect(QPoint(x0, y0), QPoint(x1, y1));
}
bool anyNonBlack(const QImage &img, const QRect &r)
{
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x)
            if (img.pixelColor(x, y) != QColor(Qt::black))
                return true;
    return false;
}
int whitish(const QImage &img, const QRect &r)
{
    int n = 0;
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x)
            n += img.pixelColor(x, y).lightnessF() > 0.8;
    return n;
}
} // namespace

class TstLargeCellPicture : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

private Q_SLOTS:
    void initTestCase()
    {
        QDir().mkpath(m_dir.path() + "/theme/48x48/apps");
        QFile idx(m_dir.path() + "/theme/index.theme");
        QVERIFY(idx.open(QIODevice::WriteOnly));
        idx.write("[Icon Theme]\nName=T\nDirectories=48x48/apps\n\n[48x48/apps]\nSize=48\nType=Fixed\n");
        idx.close();
        QImage ic(64, 64, QImage::Format_ARGB32);
        ic.fill(Qt::transparent);
        QPainter p(&ic);
        p.fillRect(QRect(4, 4, 56, 56), QColor(220, 40, 40));
        p.end();
        QVERIFY(ic.save(m_dir.path() + "/theme/48x48/apps/red-icon.png"));
        QIcon::setThemeSearchPaths({m_dir.path()});
        QIcon::setThemeName("theme");
        QIcon::setFallbackThemeName("theme");
    }

    void itIsAlwaysExactlyTheCellsSize()
    {
        for (const auto &args : QList<std::pair<QString, QString>>{{{}, {}}, {{}, "Hello"}, {"theme:red-icon", {}}, {"theme:red-icon", "Hi"}, {"/no/such.png", "x"}}) {
            const QImage img = decode(renderLargeCellPicture(args.first, args.second));
            QVERIFY2(!img.isNull(), qPrintable(args.first + "|" + args.second));
            QCOMPARE(img.size(), QSize(458, 196)); // a wider picture shows a question mark on the deck
        }
    }
    void withNothingToShowItIsPlainBlack()
    {
        const QImage img = decode(renderLargeCellPicture({}, {}));
        QVERIFY(!anyNonBlack(img, QRect(0, 0, 458, 196)));
    }
    void textAloneIsCentredOnBlack()
    {
        const QImage img = decode(renderLargeCellPicture({}, "Hello"));
        QVERIFY(anyNonBlack(img, QRect(100, 60, 258, 76)));
        QVERIFY(!anyNonBlack(img, QRect(0, 0, 458, 30)));    // top stays black
        QVERIFY(!anyNonBlack(img, QRect(0, 166, 458, 30)));  // and bottom
        QVERIFY(!anyNonBlack(img, QRect(0, 0, 40, 196)));    // and the sides
        QVERIFY(whitish(img, QRect(100, 60, 258, 76)) > 200); // readable: bright text
    }
    void aWiderPictureFitsAndATallerOneIsCentredWithBlackSides()
    {
        const QString wide = solid(m_dir.path(), "wide.png", 458, 196, QColor(0, 200, 0));
        const QImage a = decode(renderLargeCellPicture(wide, {}));
        QCOMPARE(a.pixelColor(2, 2), QColor(0, 200, 0)); // fills the whole cell
        QCOMPARE(a.pixelColor(455, 193), QColor(0, 200, 0));
        const QString tall = solid(m_dir.path(), "tall.png", 100, 200, QColor(0, 0, 220));
        const QImage b = decode(renderLargeCellPicture(tall, {}));
        QCOMPARE(b.pixelColor(229, 98), QColor(0, 0, 220)); // in the middle
        QCOMPARE(b.pixelColor(20, 98), QColor(Qt::black));  // black sides: the proportions are kept
        QCOMPARE(b.pixelColor(437, 98), QColor(Qt::black));
        const QString big = solid(m_dir.path(), "huge.png", 4000, 1500, QColor(200, 0, 200)); // far larger than the cell
        QCOMPARE(decode(renderLargeCellPicture(big, {})).size(), QSize(458, 196));
    }
    void aSmallPictureIsScaledUpToTheCell()
    {
        const QString small = solid(m_dir.path(), "small.png", 23, 10, QColor(250, 120, 0));
        const QImage img = decode(renderLargeCellPicture(small, {}));
        QVERIFY(img.pixelColor(229, 98).red() > 200 && img.pixelColor(229, 98).blue() < 40);
        QVERIFY(img.pixelColor(10, 10).red() > 200); // reaches the corner: 23:10 is about the cell's own proportions
    }
    void textOnAPictureSitsAtTheBottomAndTheRestOfThePictureShows()
    {
        const QString pic = solid(m_dir.path(), "pic.png", 458, 196, QColor(40, 60, 160));
        const QImage img = decode(renderLargeCellPicture(pic, "Caption"));
        QCOMPARE(img.pixelColor(20, 20), QColor(40, 60, 160)); // the picture above is untouched
        QCOMPARE(img.pixelColor(440, 20), QColor(40, 60, 160));
        QVERIFY(whitish(img, QRect(60, 130, 338, 62)) > 150);  // the caption, bright, in the bottom strip
        QVERIFY(whitish(img, QRect(0, 0, 458, 100)) == 0);     // none higher up
    }
    void aThemeIconIsCentredAloneOrBesideItsText()
    {
        const QImage alone = decode(renderLargeCellPicture("theme:red-icon", {}));
        QVERIFY(alone.pixelColor(229, 98).red() > 150 && alone.pixelColor(229, 98).green() < 100); // in the middle
        QCOMPARE(alone.pixelColor(20, 98), QColor(Qt::black));
        const QImage withText = decode(renderLargeCellPicture("theme:red-icon", "Red"));
        QVERIFY(whitish(withText, QRect(220, 50, 220, 100)) > 100);                       // the text on the right
        QVERIFY(withText.pixelColor(90, 98).red() > 150 && withText.pixelColor(90, 98).green() < 100); // the icon on the left
        QVERIFY(withText.pixelColor(229, 98).red() < 100 || whitish(withText, QRect(220, 50, 220, 100)) > 0);
    }
    void anIconAloneIsBiggerThanOneBesideText()
    {
        const QImage alone = decode(renderLargeCellPicture("theme:red-icon", {}));
        const QImage beside = decode(renderLargeCellPicture("theme:red-icon", "Red"));
        QVERIFY(alone.pixelColor(229, 30).red() > 150);   // reaches high and low: about 168 px
        QVERIFY(alone.pixelColor(229, 166).red() > 150);
        QVERIFY(beside.pixelColor(90, 30).red() < 50);    // 140 px: leaves room above and below
        QVERIFY(beside.pixelColor(90, 98).red() > 150);
    }
    void longerTextIsDrawnSmallerNotJustCutOff()
    {
        const QRect shortBox = boundsOfNonBlack(decode(renderLargeCellPicture({}, "Hi")));
        const QRect longBox = boundsOfNonBlack(decode(renderLargeCellPicture({}, "A medium length caption here")));
        QVERIFY(!shortBox.isNull() && !longBox.isNull());
        QVERIFY2(longBox.height() < shortBox.height(), qPrintable(QString("%1 vs %2").arg(longBox.height()).arg(shortBox.height())));
        QVERIFY(longBox.width() > shortBox.width());
        QVERIFY(longBox.width() <= 458 - 2 * 16 + 8); // but it fits the cell
    }
    void textOnABrightPictureKeepsADarkOutlineSoItStaysReadable()
    {
        const QString white = solid(m_dir.path(), "white.png", 458, 196, Qt::white);
        const QImage img = decode(renderLargeCellPicture(white, "Caption"));
        int dark = 0;
        for (int y = 130; y < 190; ++y)
            for (int x = 60; x < 400; ++x)
                dark += img.pixelColor(x, y).lightnessF() < 0.3;
        QVERIFY2(dark > 100, qPrintable(QString::number(dark))); // the outline (and nothing but the text itself is dark)
        QCOMPARE(img.pixelColor(5, 5), QColor(Qt::white));
    }
    void blanksAroundTheTextAreIgnored()
    {
        QCOMPARE(renderLargeCellPicture({}, "  Hi  "), renderLargeCellPicture({}, "Hi"));
        QCOMPARE(renderLargeCellPicture({}, "   "), renderLargeCellPicture({}, {})); // blanks alone: nothing to draw
    }
    void longTextShrinksToFitAndStaysInsideTheCell()
    {
        const QImage img = decode(renderLargeCellPicture({}, QString("A very long caption that cannot possibly fit at a large size ").repeated(2)));
        QVERIFY(anyNonBlack(img, QRect(20, 40, 418, 116))); // something is drawn
        QVERIFY(!anyNonBlack(img, QRect(0, 0, 8, 196)));    // nothing touches the edges
        QVERIFY(!anyNonBlack(img, QRect(450, 0, 8, 196)));
    }
    void aMissingOrBrokenPictureLeavesTheTextAlone()
    {
        const QImage missing = decode(renderLargeCellPicture("/no/such/file.png", "Only text"));
        QVERIFY(!missing.isNull());
        QVERIFY(whitish(missing, QRect(60, 60, 338, 76)) > 100);
        QFile f(m_dir.path() + "/junk.png");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not an image");
        f.close();
        const QImage junk = decode(renderLargeCellPicture(m_dir.path() + "/junk.png", {}));
        QCOMPARE(junk.size(), QSize(458, 196));
        QVERIFY(!anyNonBlack(junk, QRect(0, 0, 458, 196))); // black, not an error
    }
    void anUnknownThemeIconLeavesTheTextAlone()
    {
        const QImage img = decode(renderLargeCellPicture("theme:no-such-icon", "Text"));
        QVERIFY(whitish(img, QRect(60, 60, 338, 76)) > 100);
    }
    void aCornerLabelSitsAtTheBottomRightAndLeavesTheRestAlone()
    {
        QImage black(458, 196, QImage::Format_RGB32);
        black.fill(Qt::black);
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        black.save(&buf, "PNG");
        const QImage img = decode(paintLargeCellLabel(png, "Next >", 32, 0xFFFFFF));
        QCOMPARE(img.size(), QSize(458, 196));
        QVERIFY(whitish(img, QRect(280, 140, 170, 50)) > 40);          // the words, bottom right
        QVERIFY(!anyNonBlack(img, QRect(0, 0, 458, 120)));              // the clock's area stays clear
        QVERIFY(!anyNonBlack(img, QRect(0, 140, 180, 50)));             // and the bottom left
        QCOMPARE(paintLargeCellLabel(png, "   "), png);                 // nothing to draw
        const QImage small = decode(paintLargeCellLabel(png, "Next >", 14, 0xFF2040));
        const QImage large = decode(paintLargeCellLabel(png, "Next >", 40, 0xFF2040));
        const auto reds = [](const QImage &img) {
            int n = 0;
            for (int y = 120; y < 196; ++y)
                for (int x = 250; x < 458; ++x) {
                    const QColor c = img.pixelColor(x, y);
                    n += c.red() > 180 && c.green() < 80 && c.blue() < 120;
                }
            return n;
        };
        QVERIFY(reds(small) > 20);
        QVERIFY(reds(large) > reds(small));                              // the settings size is the pixel size
        QVERIFY(whitish(small, QRect(250, 120, 208, 76)) == 0);          // and the colour is the settings colour
        QVERIFY(!anyNonBlack(small, QRect(0, 0, 458, 100)));
    }
    void aLargerInsetLiftsTheLabelOffTheEdge()
    {
        QImage black(458, 196, QImage::Format_RGB32);
        black.fill(Qt::black);
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        black.save(&buf, "PNG");
        const QImage low = decode(paintLargeCellLabel(png, "Next >", 32, 0xFFFFFF, 4));
        const QImage high = decode(paintLargeCellLabel(png, "Next >", 32, 0xFFFFFF, 48));
        QVERIFY(boundsOfNonBlack(high).bottom() < boundsOfNonBlack(low).bottom() - 20);
        QVERIFY(!anyNonBlack(low, QRect(0, 192, 458, 4)));   // even a small gap stays off the last rows
        QVERIFY(!anyNonBlack(high, QRect(0, 160, 458, 36)));
        const QImage key = decode(paintKeyLabel({}, "Mute", 32, 0xAAFF00, 16));
        QCOMPARE(key.size(), QSize(196, 196));
        QVERIFY(anyNonBlack(key, QRect(20, 140, 156, 40)));
        QVERIFY(!anyNonBlack(key, QRect(0, 188, 196, 8)));    // the default gap, clear of the edge
        QCOMPARE(paintKeyLabel({}, "   ", 32, 0xFFFFFF, 16), QByteArray());
    }
    void theSamePictureComesOutEveryTime()
    {
        QCOMPARE(renderLargeCellPicture("theme:red-icon", "Red"), renderLargeCellPicture("theme:red-icon", "Red"));
        QVERIFY(renderLargeCellPicture("theme:red-icon", "Red") != renderLargeCellPicture("theme:red-icon", "Blue"));
    }
};

QTEST_MAIN(TstLargeCellPicture)
#include "tst_largecellpicture.moc"
