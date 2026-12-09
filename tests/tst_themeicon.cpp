// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Theme icons on the keys: "theme:name" is drawn from the desktop's icon theme onto a black 196x196 key picture.
// Uses a tiny icon theme made in a temporary folder, so it does not depend on what is installed.
#include "deckstore.h"
#include "themeicon.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QColor lightness(const QColor &c) { return QColor::fromHslF(0, 0, c.lightnessF()); }
QImage decode(const QByteArray &png)
{
    QImage img;
    img.loadFromData(png, "PNG");
    return img;
}
void makeIcon(const QString &dir, const QString &name, const QColor &fill, int size = 64, int margin = 4)
{
    QDir().mkpath(dir + "/48x48/apps");
    QImage img(size, size, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.fillRect(QRect(margin, margin, size - 2 * margin, size - 2 * margin), fill);
    p.end();
    QVERIFY(img.save(dir + "/48x48/apps/" + name + ".png"));
}
} // namespace

class TstThemeIcon : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

private Q_SLOTS:
    void initTestCase()
    {
        QDir().mkpath(m_dir.path() + "/kdeck-test/48x48/apps");
        QFile idx(m_dir.path() + "/kdeck-test/index.theme");
        QVERIFY(idx.open(QIODevice::WriteOnly));
        idx.write("[Icon Theme]\nName=KDeck test\nDirectories=48x48/apps\n\n[48x48/apps]\nSize=48\nType=Fixed\n");
        idx.close();
        const QString base = m_dir.path() + "/kdeck-test";
        makeIcon(base, "color-icon", QColor(220, 40, 40));   // saturated: left alone
        makeIcon(base, "dark-icon", QColor(35, 38, 41));     // dark grey, like Breeze's dark-on-light glyphs: lightened
        makeIcon(base, "light-icon", QColor(240, 240, 240)); // already light: left alone
        makeIcon(base, "small-light", QColor(240, 240, 240), 64, 24); // light, but covering little: the empty margin must not count as dark
        makeIcon(base, "dark-red", QColor(120, 20, 20));    // dark but coloured: not a plain glyph, left alone
        QIcon::setThemeSearchPaths({m_dir.path()});
        QIcon::setThemeName("kdeck-test");
        QIcon::setFallbackThemeName("kdeck-test");
    }

    void theSpecIsAThemePrefixWithOptionalFallbacks()
    {
        QVERIFY(isThemeIcon("theme:firefox"));
        QVERIFY(!isThemeIcon("/home/me/theme:fake.png")); // only a leading prefix counts
        QVERIFY(!isThemeIcon("/home/me/icon.png"));
        QVERIFY(!isThemeIcon("firefox"));
        QVERIFY(!isThemeIcon(""));
        QCOMPARE(themeIconNames("theme:chromium|internet-web-browser"), (QStringList{"chromium", "internet-web-browser"}));
        QCOMPARE(themeIconNames("theme:firefox"), QStringList{"firefox"});
        QCOMPARE(themeIconNames("theme:a| b |"), (QStringList{"a", "b"})); // blanks are dropped
        QVERIFY(themeIconNames("theme:").isEmpty());
        QVERIFY(themeIconNames("/x.png").isEmpty());
    }
    // Every key has a file of its own, also when two keys show the same theme icon or the same words (the deck left a key black
    // when one key took over a file another one let go of; see DeckStore::toPageKeys).
    void twoKeysWithTheSameThemeIconOrTheSameLabelGetTheirOwnFiles()
    {
        DeckSettings s;
        DeckKeySpec a, b, c, d;
        a.index = 3;
        a.iconPath = "theme:color-icon";
        b.index = 8;
        b.iconPath = "theme:color-icon";
        c.index = 4;
        c.text = "Same"; // a label painted into a black picture, with no icon at all
        d.index = 9;
        d.text = "Same";
        s.page = {a, b, c, d};
        const auto keys = DeckStore::toPageKeys(s).keys;
        QVERIFY(!keys[3].iconData.isEmpty());
        QCOMPARE(keys[3].iconData, keys[8].iconData); // the same picture ...
        QVERIFY(keys[3].iconName != keys[8].iconName); // ... in two files
        QVERIFY(!keys[4].iconData.isEmpty()); // this binary has a graphical application, so the label is painted
        QCOMPARE(keys[4].iconData, keys[9].iconData);
        QVERIFY(keys[4].iconName != keys[9].iconName);
    }
    void anIconIsDrawnOnABlackKeyPicture()
    {
        const QImage img = decode(renderThemeIcon("theme:color-icon", false));
        QVERIFY(!img.isNull());
        QCOMPARE(img.size(), QSize(196, 196));
        QCOMPARE(img.pixelColor(0, 0), QColor(Qt::black));
        QCOMPARE(img.pixelColor(195, 195), QColor(Qt::black));
        QCOMPARE(img.pixelColor(8, 98), QColor(Qt::black));   // centred: the same space on both sides
        QCOMPARE(img.pixelColor(187, 98), QColor(Qt::black));
        QVERIFY(img.pixelColor(40, 98).red() > 150);
        QVERIFY(img.pixelColor(155, 98).red() > 150);
        const QColor mid = img.pixelColor(98, 98);
        QVERIFY2(mid.red() > 150 && mid.green() < 100, qPrintable(mid.name())); // the red icon, in the middle
    }
    void withALabelTheIconMovesUpAndShrinksToLeaveRoomForIt()
    {
        const QImage withText = decode(renderThemeIcon("theme:color-icon", true));
        const QImage noText = decode(renderThemeIcon("theme:color-icon", false));
        QVERIFY(!withText.isNull() && !noText.isNull());
        // with a label the bottom strip stays black for the deck to write on; without one the icon is bigger and centred
        for (int x : {60, 98, 136})
            QCOMPARE(withText.pixelColor(x, 185), QColor(Qt::black));
        QCOMPARE(withText.pixelColor(98, 142), QColor(Qt::black)); // the icon ends well above the label strip
        QVERIFY(withText.pixelColor(98, 120).red() > 150);
        QVERIFY(noText.pixelColor(98, 160).red() > 150); // reaches lower down
        QVERIFY(withText.pixelColor(98, 40).red() > 150); // and starts higher up
        QVERIFY(withText.pixelColor(98, 160).red() < 50);
    }
    void aMissingIconGivesNothingAndTheNextNameInTheChainIsUsed()
    {
        QVERIFY(renderThemeIcon("theme:no-such-icon", false).isEmpty());
        QVERIFY(renderThemeIcon("theme:", false).isEmpty());
        QVERIFY(renderThemeIcon("/not/a/theme/spec.png", false).isEmpty());
        const QImage viaFallback = decode(renderThemeIcon("theme:no-such-icon|color-icon", false));
        QVERIFY(!viaFallback.isNull());
        QVERIFY(viaFallback.pixelColor(98, 98).red() > 150);
        QCOMPARE(renderThemeIcon("theme:no-such-icon|color-icon", false), renderThemeIcon("theme:color-icon", false)); // same picture
        const QImage first = decode(renderThemeIcon("theme:light-icon|color-icon", false)); // the first that exists wins
        QVERIFY(first.pixelColor(98, 98).red() > 200 && first.pixelColor(98, 98).green() > 200);
    }
    void aDarkMonochromeIconIsLightenedSoItShowsOnBlack()
    {
        const QImage img = decode(renderThemeIcon("theme:dark-icon", false));
        QVERIFY(!img.isNull());
        QVERIFY2(lightness(img.pixelColor(98, 98)).lightnessF() > 0.7, qPrintable(img.pixelColor(98, 98).name()));
    }
    void anIconThatCoversLittleIsJudgedByItsOwnPixelsNotItsEmptyMargin()
    {
        const QColor c = decode(renderThemeIcon("theme:small-light", false)).pixelColor(98, 98);
        QVERIFY2(c.lightnessF() > 0.85, qPrintable(c.name())); // still light, not flipped to dark
    }
    void aDarkButColouredIconIsNotInverted()
    {
        const QColor c = decode(renderThemeIcon("theme:dark-red", false)).pixelColor(98, 98);
        QVERIFY2(c.red() > 90 && c.green() < 60 && c.blue() < 60, qPrintable(c.name())); // still dark red
    }
    void colourfulAndLightIconsKeepTheirColours()
    {
        const QColor red = decode(renderThemeIcon("theme:color-icon", false)).pixelColor(98, 98);
        QVERIFY(red.red() > 190 && red.green() < 80 && red.blue() < 80);
        const QColor light = decode(renderThemeIcon("theme:light-icon", false)).pixelColor(98, 98);
        QVERIFY(light.red() > 220 && light.green() > 220 && light.blue() > 220);
    }
    // --- in the page that goes to the deck ------------------------------------------------------------
    void aKeyWithAThemeIconGetsItsPictureInTheUpload()
    {
        DeckSettings s;
        s.page = {{0, "Red", "theme:color-icon"}, {1, {}, "theme:color-icon"}, {2, "Nope", "theme:no-such-icon"}};
        const auto r = DeckStore::toPageKeys(s);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.keys[0].text.isEmpty()); // drawn into the picture, so the deck does not add a second line on the edge
        const QImage labelled = decode(r.keys[0].iconData);
        QVERIFY(labelled.pixelColor(98, 70).red() > 150);             // the icon stays, shifted up to leave room
        QVERIFY(labelled.pixelColor(98, 190) == QColor(Qt::black));   // and the words sit above the edge
        QCOMPARE(r.keys[1].iconData, renderThemeIcon("theme:color-icon", false)); // without a label: larger, centred, untouched
        QVERIFY(r.keys[0].iconData != r.keys[1].iconData);
        QVERIFY(r.keys[0].iconName.endsWith(".png") && r.keys[0].iconName != r.keys[1].iconName);
        QVERIFY(r.keys[2].text.isEmpty());
        QVERIFY(!r.keys[2].iconData.isEmpty()); // no theme icon: a black key with the words drawn on it
        QVERIFY(D200::buildPageZip(r.keys).error.isEmpty());
    }
    void aChangedThemeIconNameIsAChangedPage()
    {
        DeckSettings a, b;
        a.page = {{0, "x", "theme:color-icon"}};
        b = a;
        QVERIFY(DeckStore::samePageContent(a, b));
        b.page[0].iconPath = "theme:light-icon";
        QVERIFY(!DeckStore::samePageContent(a, b));
    }
    void theSamePictureComesOutEveryTime()
    {
        QCOMPARE(renderThemeIcon("theme:color-icon", true), renderThemeIcon("theme:color-icon", true));
        QVERIFY(renderThemeIcon("theme:color-icon", true) != renderThemeIcon("theme:color-icon", false));
    }
};

QTEST_MAIN(TstThemeIcon)
#include "tst_themeicon.moc"
