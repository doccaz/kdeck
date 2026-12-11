// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The badge drawn over a key's picture to show what OBS (or anything else) is doing: a coloured strip with a word across the top.
// The tests look at colours and places, not at the letters on the marks: a machine without fonts draws the mark and no letters.
#include "deckstore.h"
#include "keybadge.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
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
QImage black()
{
    QImage img(196, 196, QImage::Format_RGB32);
    img.fill(Qt::black);
    return img;
}
// Is there a pixel of about that colour in the rectangle?
bool hasColour(const QImage &img, const QRect &r, const QColor &want, int tolerance = 14)
{
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x) {
            const QColor c = img.pixelColor(x, y);
            if (qAbs(c.red() - want.red()) <= tolerance && qAbs(c.green() - want.green()) <= tolerance && qAbs(c.blue() - want.blue()) <= tolerance)
                return true;
        }
    return false;
}
bool anythingDrawn(const QImage &img, const QRect &r)
{
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x)
            if (img.pixelColor(x, y) != QColor(Qt::black))
                return true;
    return false;
}
const QRect Strip(0, 0, 196, BadgeStripHeight);                       // where a badge goes: the strip across the top
const QRect Elsewhere(0, BadgeStripHeight + 2, 196, 196 - BadgeStripHeight - 2); // and where nothing is drawn
} // namespace

class TstKeyBadge : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void theBadgesAreTheSixThatTheFileFormatKnows()
    {
        QCOMPARE(DeckStore::badgeNames(), (QStringList{"rec", "live", "preview", "on", "inuse", "muted", "buffer"}));
        for (const QString &b : DeckStore::badgeNames())
            QVERIFY(DeckStore::isBadge(b));
        QVERIFY(!DeckStore::isBadge("") && !DeckStore::isBadge("REC") && !DeckStore::isBadge("green"));
    }
    void everyBadgeIsDrawnInItsOwnColourInTheTopRightStripAndNowhereElse()
    {
        // red is on air or recording, green is preview, amber is running without being on air, blue is a mode that is on
        const QList<QPair<QString, QColor>> colours{{"rec", QColor("#e5484d")},  {"live", QColor("#e5484d")}, {"preview", QColor("#30a46c")},
                                                    {"on", QColor("#3daee9")},   {"inuse", QColor("#3daee9")}, {"muted", QColor("#e5484d")}, {"buffer", QColor("#f5a524")}};
        for (const auto &c : colours) {
            const QImage out = decode(paintKeyBadge(png(black()), c.first));
            QVERIFY2(!out.isNull() && out.size() == QSize(196, 196), qPrintable(c.first));
            QVERIFY2(hasColour(out, Strip, c.second), qPrintable(c.first + ": its colour is in the strip"));
            QVERIFY2(!anythingDrawn(out, Elsewhere), qPrintable(c.first + ": nothing below the strip"));
        }
    }
    void theBadgesCanBeToldApart()
    {
        QList<QImage> all;
        for (const QString &b : DeckStore::badgeNames())
            all << decode(paintKeyBadge(png(black()), b));
        for (int i = 0; i < all.size(); ++i)
            for (int j = i + 1; j < all.size(); ++j)
                QVERIFY2(all[i] != all[j], qPrintable(DeckStore::badgeNames()[i] + " and " + DeckStore::badgeNames()[j] + " look the same"));
    }
    void theRestOfThePictureIsKept()
    {
        QImage base(196, 196, QImage::Format_RGB32);
        base.fill(QColor("#336699"));
        const QImage out = decode(paintKeyBadge(png(base), "rec"));
        QCOMPARE(out.pixelColor(10, 150), QColor("#336699")); // well below the strip
        QCOMPARE(out.pixelColor(98, 98), QColor("#336699"));
        QCOMPARE(out.pixelColor(10, BadgeStripHeight + 4), QColor("#336699"));  // just under the strip
        QVERIFY(out != base);
    }
    void noBadgeAnUnknownBadgeOrAPictureThatCannotBeReadChangeNothing()
    {
        const QByteArray p = png(black());
        QCOMPARE(paintKeyBadge(p, QString()), p);
        QCOMPARE(paintKeyBadge(p, "nope"), p);
        QCOMPARE(paintKeyBadge(p, "REC"), p); // the names are exact
        const QByteArray notAPicture("not a png");
        QCOMPARE(paintKeyBadge(notAPicture, "rec"), notAPicture);
    }
    // What goes to the deck: the key's picture with the badge on it while the badge is lit, and the plain picture while it is dark (the other half of
    // a flash), and the same picture as before for a key that has no badge.
    void theBadgeIsInThePictureThatGoesToTheDeckOnlyWhileItIsLit()
    {
        QTemporaryDir d;
        QImage icon(196, 196, QImage::Format_RGB32);
        icon.fill(QColor("#224466"));
        QVERIFY(icon.save(d.filePath("i.png")));
        DeckSettings s;
        DeckKeySpec k;
        k.index = 1;
        k.iconPath = d.filePath("i.png");
        s.page = {k};
        const auto plain = DeckStore::toPageKeys(s);
        QVERIFY2(plain.ok(), qPrintable(plain.error));
        s.page[0].badge = "rec";
        s.page[0].blink = true;
        const auto lit = DeckStore::toPageKeys(s);
        QVERIFY2(lit.ok(), qPrintable(lit.error));
        s.page[0].badgeLit = false;
        const auto dark = DeckStore::toPageKeys(s);
        QVERIFY2(dark.ok(), qPrintable(dark.error));
        QVERIFY(lit.keys[1].iconData != plain.keys[1].iconData);
        QVERIFY(hasColour(decode(lit.keys[1].iconData), Strip, QColor("#e5484d")));
        QCOMPARE(dark.keys[1].iconData, plain.keys[1].iconData); // the dark half is the key as it is
        QCOMPARE(dark.keys[1].iconName, plain.keys[1].iconName);
        QVERIFY(lit.keys[1].iconName != plain.keys[1].iconName); // another picture is another file: the manager sees the change
        QCOMPARE(lit.keys[0].iconData, plain.keys[0].iconData); // the other keys are not touched
    }
    void aKeyWithNoPictureStartsFromBlack()
    {
        const QImage out = decode(paintKeyBadge(QByteArray(), "live"));
        QVERIFY(!out.isNull());
        QCOMPARE(out.size(), QSize(196, 196));
        QVERIFY(hasColour(out, Strip, QColor("#e5484d")));
    }
};

QTEST_MAIN(TstKeyBadge)
#include "tst_keybadge.moc"
