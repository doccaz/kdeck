// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The picture a key shows while it is held: the key's own picture, lightened, with a bright border.
#include "pressfeedback.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QtTest>

namespace {
QByteArray png(const QImage &img)
{
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}
QImage decode(const QByteArray &data)
{
    QImage img;
    img.loadFromData(data, "PNG");
    return img;
}
QImage solid(const QColor &c, int w = 196, int h = 196)
{
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(c);
    return img;
}
int light(const QColor &c) { return c.lightness(); }
} // namespace

class TstPressFeedback : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void theSameSizeComesBack()
    {
        const QImage out = decode(PressFeedback::highlighted(png(solid(Qt::black))));
        QCOMPARE(out.size(), QSize(196, 196));
        const QImage small = decode(PressFeedback::highlighted(png(solid(Qt::black, 64, 40))));
        QCOMPARE(small.size(), QSize(64, 40));
    }
    void theBorderIsBrightAndTheMiddleIsOnlyLightened()
    {
        const QImage out = decode(PressFeedback::highlighted(png(solid(Qt::black))));
        for (const QPoint &p : {QPoint(0, 0), QPoint(100, 0), QPoint(195, 100), QPoint(100, 195), QPoint(3, 100)})
            QCOMPARE(out.pixelColor(p), QColor(Qt::white));
        const QColor mid = out.pixelColor(98, 98);
        QVERIFY2(light(mid) > 40 && light(mid) < 120, qPrintable(mid.name())); // clearly lighter than black, far from white
    }
    void theKeyStaysReadableUnderneath()
    {
        // two different keys stay different after the highlight
        QImage img = solid(Qt::black);
        for (int y = 60; y < 140; ++y)
            for (int x = 60; x < 140; ++x)
                img.setPixelColor(x, y, QColor(200, 30, 30));
        const QImage out = decode(PressFeedback::highlighted(png(img)));
        QVERIFY(out.pixelColor(100, 100) != out.pixelColor(30, 100)); // the picture is still there
        QVERIFY(out.pixelColor(100, 100).red() > out.pixelColor(100, 100).blue());
    }
    void aColourPictureOrOneWithAlphaIsFine()
    {
        QImage img(196, 196, QImage::Format_ARGB32);
        img.fill(QColor(0, 0, 255, 128));
        const QImage out = decode(PressFeedback::highlighted(png(img)));
        QVERIFY(!out.isNull());
        QCOMPARE(out.size(), QSize(196, 196));
    }
    void anythingThatIsNotAPictureGivesNothing()
    {
        QVERIFY(PressFeedback::highlighted(QByteArray()).isEmpty());
        QVERIFY(PressFeedback::highlighted("not a picture").isEmpty());
        QVERIFY(PressFeedback::highlighted(QByteArray(1000, '\0')).isEmpty());
        QByteArray cut = png(solid(Qt::black));
        cut.truncate(cut.size() / 2);
        QVERIFY(PressFeedback::highlighted(cut).isEmpty());
    }
    void doingItTwiceDoesNotChangeTheOriginal()
    {
        const QByteArray in = png(solid(QColor(10, 20, 30)));
        const QByteArray copy = in;
        const QByteArray a = PressFeedback::highlighted(in);
        QCOMPARE(in, copy);
        QCOMPARE(PressFeedback::highlighted(in), a); // same in, same out
    }
};

QTEST_MAIN(TstPressFeedback)
#include "tst_pressfeedback.moc"
