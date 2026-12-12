// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The icons KDeck ships for its keys (data/icons/keys: a consistent set of glyphs; data/icons/logos: the marks of OBS Studio, Google Meet, Microsoft
// Teams and Slack). They are installed as theme icons named kdeck.<name> (kdeck.mic, kdeck.obs_studio), so a key says `theme:kdeck.mic` like any other. Here a theme is made from the
// sources the way the install lays it out, and what the deck would be given is looked at.
#include "themeicon.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QImage decode(const QByteArray &png)
{
    QImage img;
    img.loadFromData(png, "PNG");
    return img;
}
// Is there a pixel of about that colour in the picture?
bool hasColour(const QImage &img, const QColor &want, int tolerance = 40)
{
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const QColor c = img.pixelColor(x, y);
            if (qAbs(c.red() - want.red()) <= tolerance && qAbs(c.green() - want.green()) <= tolerance && qAbs(c.blue() - want.blue()) <= tolerance)
                return true;
        }
    return false;
}
// Anything lit (not black) in the picture?
int litPixels(const QImage &img)
{
    int n = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            n += img.pixelColor(x, y).lightness() > 60;
    return n;
}
const QStringList Glyphs{"mic", "speakers", "camera", "hand", "leave", "headset", "home"};
const QStringList Logos{"obs-studio", "obs-folder", "google-meet", "microsoft-teams", "slack"};
// How the install names them: kdeck.<name>, with no dash anywhere (see the test below)
QString installed(const QString &name) { return "kdeck." + QString(name).replace('-', '_'); }
} // namespace

class TstBundledIcons : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString src(const QString &sub, const QString &name) const { return QStringLiteral(KDECK_SOURCE_ICONS "/") + sub + QLatin1Char('/') + name + QStringLiteral(".svg"); }

private Q_SLOTS:
    void initTestCase()
    {
        // the install's layout: glyphs under actions, logos under apps, both named kdeck.<name>
        const QString theme = m_dir.path() + "/kdeck-test";
        QDir().mkpath(theme + "/scalable/actions");
        QDir().mkpath(theme + "/scalable/apps");
        for (const QString &n : Glyphs)
            QVERIFY2(QFile::copy(src("keys", n), theme + "/scalable/actions/" + installed(n) + ".svg"), qPrintable(n));
        for (const QString &n : Logos)
            QVERIFY2(QFile::copy(src("logos", n), theme + "/scalable/apps/" + installed(n) + ".svg"), qPrintable(n));
        QFile idx(theme + "/index.theme");
        QVERIFY(idx.open(QIODevice::WriteOnly));
        idx.write("[Icon Theme]\nName=KDeck test\nDirectories=scalable/actions,scalable/apps\n\n"
                  "[scalable/actions]\nSize=48\nMinSize=8\nMaxSize=512\nType=Scalable\n\n[scalable/apps]\nSize=48\nMinSize=8\nMaxSize=512\nType=Scalable\n");
        idx.close();
        QIcon::setThemeSearchPaths({m_dir.path()});
        QIcon::setThemeName("kdeck-test");
        QIcon::setFallbackThemeName("kdeck-test");
    }

    void everyIconIsAnSvgThatHasNothingActiveInIt()
    {
        for (const QString &sub : {QStringLiteral("keys"), QStringLiteral("logos")}) {
            QDirIterator it(QStringLiteral(KDECK_SOURCE_ICONS "/") + sub, {"*"}, QDir::Files);
            int n = 0;
            while (it.hasNext()) {
                QFile f(it.next());
                QVERIFY(f.open(QIODevice::ReadOnly));
                const QByteArray text = f.readAll().toLower();
                QVERIFY2(it.fileName().endsWith(".svg"), qPrintable(it.fileName()));
                for (const char *bad : {"<script", "javascript:", "onload=", "onclick=", "<foreignobject", "<image", "href=\"http", "href='http", "@import", "url(http"})
                    QVERIFY2(!text.contains(bad), qPrintable(it.fileName() + " contains " + bad)); // pictures only: nothing that runs, nothing fetched
                ++n;
            }
            QVERIFY2(n >= 4, qPrintable(sub));
        }
    }
    void everyNamedIconIsThereAndNothingElse()
    {
        for (const QString &sub : {QStringLiteral("keys"), QStringLiteral("logos")}) {
            QStringList have;
            QDirIterator it(QStringLiteral(KDECK_SOURCE_ICONS "/") + sub, {"*.svg"}, QDir::Files);
            while (it.hasNext()) {
                it.next();
                have << it.fileInfo().completeBaseName();
            }
            have.sort();
            QStringList want = sub == "keys" ? Glyphs : Logos;
            want.sort();
            QCOMPARE(have, want); // a new icon is listed here on purpose (and in the licence notes)
        }
    }
    void everyGlyphDrawsLightOnTheDeckAndItsOwnColourIsKept()
    {
        for (const QString &n : Glyphs) {
            const QImage img = decode(renderThemeIcon("theme:" + installed(n), false));
            QVERIFY2(!img.isNull() && img.width() == 196, qPrintable(n));
            QVERIFY2(litPixels(img) > 1500, qPrintable(n + ": it must be drawn, and light on the black key")); // not inverted away into black
        }
        QVERIFY(hasColour(decode(renderThemeIcon("theme:kdeck.leave", false)), QColor("#e5484d"))); // the hang-up is red
        QVERIFY(hasColour(decode(renderThemeIcon("theme:kdeck.mic", false)), QColor("#e8eaed")));
    }
    void theLogosKeepTheirOwnColours()
    {
        QVERIFY(hasColour(decode(renderThemeIcon("theme:kdeck.google_meet", false)), QColor("#00832d"))); // Meet's green
        QVERIFY(hasColour(decode(renderThemeIcon("theme:kdeck.google_meet", false)), QColor("#0066da"))); // and blue
        for (const QString &n : Logos) {
            const QImage img = decode(renderThemeIcon("theme:" + installed(n), true));
            QVERIFY2(litPixels(img) > 1500, qPrintable(n));
        }
        // OBS's mark is a dark disc with white blades in a white ring. It is dark and has no colour, which is what a dark glyph looks like; those are
        // lightened for the black key, and the mark must not be (a light disc with dark blades is not the mark).
        const QImage obs = decode(renderThemeIcon("theme:kdeck.obs_studio", false));
        QVERIFY2(obs.pixelColor(98, 98).lightness() < 60 || obs.pixelColor(70, 70).lightness() < 60, "the disc is dark");
        int dark = 0, light = 0;
        for (int y = 40; y < 156; ++y)
            for (int x = 40; x < 156; ++x)
                (obs.pixelColor(x, y).lightness() < 70 ? dark : light)++;
        QVERIFY2(dark > light, qPrintable(QString("dark %1, light %2: the disc must be the larger part").arg(dark).arg(light)));
        QVERIFY(hasColour(obs, QColor("#ffffff"), 30)); // the ring and the blades
    }
    void ourOwnIconsAreNeverInvertedButOtherDarkGlyphsStillAre()
    {
        // a dark unsaturated glyph under another name is lightened as before (the Breeze ones are dark on a light theme)
        QDir().mkpath(m_dir.path() + "/kdeck-test/scalable/apps");
        QFile f(m_dir.path() + "/kdeck-test/scalable/apps/dark-glyph.svg");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 48 48'><rect x='8' y='8' width='32' height='32' fill='#232629'/></svg>");
        f.close();
        QFile::copy(m_dir.path() + "/kdeck-test/scalable/apps/dark-glyph.svg", m_dir.path() + "/kdeck-test/scalable/apps/kdeck-dark-glyph.svg");
        QIcon::setThemeName("kdeck-test"); // read the folder again
        const QImage theirs = decode(renderThemeIcon("theme:dark-glyph", false));
        const QImage ours = decode(renderThemeIcon("theme:kdeck.dark_glyph", false));
        QVERIFY2(theirs.pixelColor(98, 98).lightness() > 150, "another dark glyph is lightened");
        QVERIFY2(ours.pixelColor(98, 98).lightness() < 60, "a kdeck. icon is drawn as it is");
    }
    // The desktop's icon loader falls back from a name with a dash to the part before it: kdeck-obs-studio -> kdeck-obs -> kdeck, and kdeck is KDeck's own
    // icon. A profile's `theme:kdeck-obs-studio|folder` then showed the application's icon where the icon is not installed, and never reached `folder`.
    // So these names have no dash, and the presets name no icon that starts with "kdeck-".
    void ourIconNamesHaveNoDashAndNoPresetNamesAnIconThatStartsWithKdeckDash()
    {
        for (const QString &n : Glyphs + Logos) {
            QVERIFY2(installed(n).startsWith("kdeck.") && !installed(n).contains('-'), qPrintable(installed(n)));
            QVERIFY2(installed(n) != "kdeck", "the application's own icon is kdeck");
        }
        QDirIterator it(QStringLiteral(KDECK_SOURCE_PRESETS), {"*.json"}, QDir::Files);
        int presets = 0;
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(f.readAll());
            QVERIFY2(!text.contains(QRegularExpression("theme:[^\"]*\\bkdeck-"))  // an icon chain that has a name beginning with kdeck-
                     && !text.contains(QRegularExpression("\\|kdeck-")),
                     qPrintable(it.fileName() + " names an icon that starts with kdeck-"));
            ++presets;
        }
        QVERIFY(presets >= 7);
    }
    void theOBSFolderIsAFolderWithTheOBSMarkOnIt()
    {
        const QImage img = decode(renderThemeIcon("theme:kdeck.obs_folder", true));
        QVERIFY(!img.isNull());
        // the folder is light, wide, and fills most of the width; the OBS disc is dark and sits in the middle of it
        int lightInRow = 0;
        for (int x = 0; x < img.width(); ++x)
            lightInRow += img.pixelColor(x, 40).lightness() > 180; // a row near the top of the folder body
        QVERIFY2(lightInRow > 80, qPrintable(QString::number(lightInRow)));
        QVERIFY2(img.pixelColor(98, 55).lightness() < 70, "the OBS disc is dark, in the middle of the folder");
        QVERIFY(hasColour(img, QColor("#e8eaed"), 20)); // the folder's own colour
    }
    void aChainFallsBackToAThemeIconThatExists()
    {
        // a name from the chain that the theme lacks is skipped, as for any theme icon
        const QImage img = decode(renderThemeIcon("theme:not-an-icon|kdeck.mic", false));
        QVERIFY(litPixels(img) > 1500);
    }
};

QTEST_MAIN(TstBundledIcons)
#include "tst_bundledicons.moc"
