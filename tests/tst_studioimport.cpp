// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Every archive here is made by the test, from invented names and addresses: no file of the program that exports these
// profiles is used or needed.

#include "studioimport.h"
#include "testcatalog.h"
#include "zipbuilder.h"
#include "zipreader.h"

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>
#include <functional>

namespace {

const QString P = QStringLiteral("com.ulanzi.ulanzideck.");

QByteArray imageBytes(const char *format, int w = 64, int h = 64, QColor c = Qt::red)
{
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(c);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, format);
    return out;
}
// The smallest GIF there is (1x1): Qt can read GIFs but not write them.
QByteArray gifBytes()
{
    return QByteArray::fromHex("47494638396101000100800000ffffff00000021f90401000000002c00000000010001000002024401003b");
}
QByteArray svgBytes()
{
    return "<svg xmlns='http://www.w3.org/2000/svg' width='40' height='40'><rect width='40' height='40' fill='blue'/></svg>";
}

// One key of a page, the way the program writes it.
QJsonObject act(const QString &type, const QJsonObject &param = {}, const QString &text = {}, const QString &icon = {}, const QString &iconDef = {})
{
    QJsonObject view;
    view["Icon"] = icon;
    view["IconDef"] = iconDef;
    view["IconEx"] = QString(QStringLiteral("C:/Users/someone/AppData/Roaming/x/") + icon); // a local path of the author: must never be used
    if (!text.isNull())
        view["Text"] = text;
    return {{"Action", type.isEmpty() ? QString() : P + type}, {"ActionID", QStringLiteral("00000000-0000-0000-0000-000000000001")},
            {"ActionParam", param}, {"Name", "x"}, {"State", 0}, {"LinkedTitle", true}, {"ViewParam", QJsonArray{view}}};
}
QJsonObject website(const QString &url, const QString &text = {}, const QString &icon = {})
{
    return act("system.website", {{"Url", url}}, text, icon);
}

struct Pkg {
    QString root = "demo.ulanziProfile/";
    QByteArray prefix = "#Version: 2\n";
    QJsonObject top;
    QMap<QString, QJsonObject> pages;    // page uuid -> its Keypad actions ("col_row" -> action)
    QMap<QString, QString> names;        // page uuid -> its Name, when it has one
    QMap<QString, QByteArray> files;     // path inside the archive (after the root) -> contents
    QStringList list;                    // Pages.Pages; defaults to the pages in order of uuid
    QString model = "D200H";
    bool encoderFirst = false; // the controllers in the other order
    QJsonObject encoderActions; // what the Encoder controller (which is not a keypad) carries

    QByteArray zip() const
    {
        QJsonObject t = top;
        if (t.isEmpty()) {
            t["Device"] = QJsonObject{{"Model", model}, {"UUID", "u"}};
            t["Icon"] = "i.png";
            t["Name"] = "Demo";
            t["Version"] = 2;
            QJsonArray l;
            for (const QString &id : list.isEmpty() ? QStringList(pages.keys()) : list)
                l.append(id);
            t["Pages"] = QJsonObject{{"Current", l.isEmpty() ? QString() : l.first()}, {"Pages", l}};
        }
        QList<ZipBuilder::File> out;
        out.append({root + "manifest.json", QJsonDocument(t).toJson(), 8});
        for (auto it = pages.constBegin(); it != pages.constEnd(); ++it) {
            QJsonObject m;
            const QJsonObject keypad{{"Type", "Keypad"}, {"Actions", it.value()}};
            const QJsonObject encoder{{"Type", "Encoder"}, {"Actions", encoderActions}};
            m["Controllers"] = encoderFirst ? QJsonArray{encoder, keypad} : QJsonArray{keypad, encoder};
            m["Icon"] = "";
            m["Name"] = names.value(it.key());
            out.append({root + "Profiles/" + it.key() + "/manifest.json", QJsonDocument(m).toJson(), 8});
        }
        for (auto it = files.constBegin(); it != files.constEnd(); ++it)
            out.append({root + it.key(), it.value(), 8});
        return prefix + ZipBuilder::build(out);
    }
};

// One file of an archive, read back with the program's own reader.
QByteArray ZipReaderFor(const QByteArray &zip, const QString &name)
{
    ZipReader z(zip);
    return z.read(name);
}

const DeckKeySpec *keyAt(const DeckPage &p, int index)
{
    for (const DeckKeySpec &k : p.keys)
        if (k.index == index)
            return &k;
    return nullptr;
}

} // namespace

class TstStudioImport : public QObject
{
    Q_OBJECT
    QTemporaryDir m_icons;
    QTemporaryDir m_appsDir; // the "installed applications" of these tests: made up, never this machine's
    void app(const QString &id, const QString &name, const QString &subfolder = QString()) const
    {
        const QString dir = subfolder.isEmpty() ? m_appsDir.path() : m_appsDir.filePath(subfolder);
        QDir().mkpath(dir);
        QFile f(dir + QLatin1Char('/') + id + QStringLiteral(".desktop"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\n").arg(name).toUtf8());
    }
    StudioImport imp() const { return StudioImport(IconStore(m_icons.path()), AppCatalog({m_appsDir.path()})); }
    StudioImportResult run(const Pkg &p) const { return imp().fromBytes(p.zip()); }
    static bool notesMention(const StudioImportResult &r, const QString &s)
    {
        for (const QString &n : r.notes)
            if (n.contains(s))
                return true;
        return false;
    }

private Q_SLOTS:
    void initTestCase()
    {
        app("firefox", "Firefox");
        app("google-chrome", "Google Chrome");
        app("microsoft-edge-beta", "Microsoft Edge (beta)");
        app("microsoft-edge", "Microsoft Edge");
        app("org.kde.kcalc", "KCalc");
        app("org.kde.plasma-systemmonitor", "System Monitor");
        app("org.kde.kate", "Kate");
        app("chrome-aaaa-Default", "Google Drive");
        app("chrome-bbbb-Default", "Google Drive");
        app("zebra-draw", "Zebra Draw");
        app("org.example.Quokka", "Quokka Viewer");
        app("same-a", "Twin App");
        app("same-b", "Twin App");
    }
    // --- the whole thing ---------------------------------------------------------------------------------
    void importsPagesLabelsPicturesAndActions()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", website("https://example.com/a?b=1&c=2", "Site", "Images/s.png")},
                        {"1_0", act("system.hotkey", {{"Hotkey", "Ctrl+Shift+D"}}, "Mark")},
                        {"0_1", act("system.multimedia", {{"Hotkey", "Volumn_Up"}})},
                        {"4_1", act("page.next")},
                        {"2_2", act("page.prev", {}, "Back")}};
        p.pages["b"] = {{"0_0", act("page.prev")}};
        p.files["Profiles/a/Images/s.png"] = imageBytes("PNG");
        p.list = {"a", "b"};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.pages, 2);
        QCOMPARE(r.profileName, QString("Demo"));
        QCOMPARE(r.profile.pages[0].name, QString("Page 1"));
        QCOMPARE(r.profile.pages[1].name, QString("Page 2"));
        QCOMPARE(r.profile.start, r.profile.pages[0].id);
        const DeckPage &a = r.profile.pages[0];
        // "col_row": index = row * 5 + col
        const DeckKeySpec *site = keyAt(a, 0);
        QVERIFY(site);
        QCOMPARE(site->text, QString("Site"));
        QVERIFY(QFileInfo::exists(site->iconPath));
        QVERIFY(site->action);
        QCOMPARE(site->action->type, Action::Open);
        QCOMPARE(site->action->target, QString("https://example.com/a?b=1&c=2"));
        const DeckKeySpec *hot = keyAt(a, 1);
        QVERIFY(hot && hot->action);
        QCOMPARE(hot->action->keyText(), QString("ctrl+shift+d"));
        const DeckKeySpec *vol = keyAt(a, 5);
        QVERIFY(vol && vol->action);
        QCOMPARE(vol->action->keyText(), QString("volumeup"));
        const DeckKeySpec *next = keyAt(a, 9);
        QVERIFY(next && next->nav);
        QCOMPARE(next->nav->op, NavAction::Next);
        const DeckKeySpec *prev = keyAt(a, 12);
        QVERIFY(prev && prev->nav);
        QCOMPARE(prev->nav->op, NavAction::Prev);
        QCOMPARE(prev->text, QString("Back"));
        QCOMPARE(r.keys, 6);
        QVERIFY(notesMention(r, "Website keys (1)") || notesMention(r, "website key"));
        // it loads like any saved profile
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(back.profile.pages == r.profile.pages);
    }
    void theManifestMayBeAtTheTopOrInsideTheSingleFolder()
    {
        Pkg inFolder;
        inFolder.pages["a"] = {{"0_0", act("page.next")}};
        QVERIFY(run(inFolder).ok());
        Pkg atTop = inFolder;
        atTop.root = "";
        QVERIFY(run(atTop).ok());
        Pkg noPrefix = inFolder;
        noPrefix.prefix.clear();
        QVERIFY(run(noPrefix).ok());
    }
    void anArchiveWithoutExactlyOneManifestIsRefused()
    {
        Pkg two;
        two.pages["a"] = {{"0_0", act("page.next")}};
        QByteArray z = ZipBuilder::build({{"one/manifest.json", "{}", 8}, {"two/manifest.json", "{}", 8}});
        QVERIFY(!imp().fromBytes(z).ok());
        QVERIFY(!imp().fromBytes(ZipBuilder::build({{"readme.txt", "x", 8}})).ok());
        QVERIFY(!imp().fromBytes(ZipBuilder::build({})).ok());
        QVERIFY(!imp().fromBytes("not a zip at all").ok());
        QVERIFY(!imp().fromBytes(QByteArray()).ok());
    }
    void onlyD200ProfilesAreAccepted()
    {
        for (const char *model : {"D200", "D200H", "D200X", "d200h"}) {
            Pkg p;
            p.model = model;
            p.pages["a"] = {{"0_0", act("page.next")}};
            QVERIFY2(run(p).ok(), model);
        }
        for (const char *model : {"AU05", "D100N", "Dial", "K1"}) {
            Pkg p;
            p.model = model;
            p.pages["a"] = {{"0_0", act("page.next")}};
            const auto r = run(p);
            QVERIFY2(!r.ok(), model);
            QVERIFY2(r.error.contains(model), qPrintable(r.error));
        }
        // no device at all: accepted
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.next")}};
        p.top = QJsonObject{{"Name", "x"}, {"Pages", QJsonObject{{"Pages", QJsonArray{"a"}}}}};
        QVERIFY(run(p).ok());
        // the model's text cannot inject anything odd into the message
        Pkg q;
        q.model = QString("X<b>\nY") + QString(100, 'z');
        q.pages["a"] = {{"0_0", act("page.next")}};
        const auto r = run(q);
        QVERIFY(!r.ok());
        QVERIFY(!r.error.contains('<'));
        QVERIFY(!r.error.contains('\n'));
    }

    // --- the keys' actions ------------------------------------------------------------------------------
    void websiteAddressesAreOpenedOnlyWhenTheyAreSafe_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("https") << "https://example.com/" << true;
        QTest::newRow("http") << "http://example.com" << true;
        QTest::newRow("upper case scheme") << "HTTPS://EXAMPLE.COM/X" << true;
        QTest::newRow("mailto") << "mailto:someone@example.com" << true;
        QTest::newRow("query and fragment") << "https://example.com/a?b=1&c=2#top" << true;
        QTest::newRow("shell characters stay data") << "https://example.com/a;b|c$(d)`e`&f>g" << true;
        QTest::newRow("percent encoded") << "https://example.com/a%20b" << true;
        QTest::newRow("surrounding spaces trimmed") << "  https://example.com/  " << true;
        QTest::newRow("javascript") << "javascript:alert(1)" << false;
        QTest::newRow("file") << "file:///etc/passwd" << false;
        QTest::newRow("ftp") << "ftp://example.com/" << false;
        QTest::newRow("file with a host") << "file://example.com/etc/passwd" << false;
        QTest::newRow("ssh") << "ssh://example.com/" << false;
        QTest::newRow("data") << "data:text/html,<script>1</script>" << false;
        QTest::newRow("option") << "--help" << false;
        QTest::newRow("option with value") << "-oProxyCommand=evil" << false;
        QTest::newRow("scheme only") << "https://" << false;
        QTest::newRow("no scheme") << "example.com" << false;
        QTest::newRow("space inside") << "https://example.com/a b" << false;
        QTest::newRow("quote") << "https://example.com/\"" << false;
        QTest::newRow("backslash") << "https://example.com/\\x" << false;
        QTest::newRow("newline") << "https://example.com/\nx" << false;
        QTest::newRow("tab") << "https://example.com/\tx" << false;
        QTest::newRow("nul") << QString("https://example.com/") + QChar(0) + "x" << false;
        QTest::newRow("line separator") << QString(QString("https://example.com/") + QChar(0x2028) + "x") << false;
        QTest::newRow("no host") << "https:///path" << false;
        QTest::newRow("trailing separator is trimmed") << QString(QString("https://example.com/") + QChar(0x2028)) << true;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("blank") << "   " << false;
        QTest::newRow("leading option then url") << "-x https://example.com/" << false;
        QTest::newRow("900 characters") << (QString("https://example.com/") + QString(880, 'a')) << true;
        QTest::newRow("901 characters") << (QString("https://example.com/") + QString(881, 'a')) << false;
    }
    void websiteAddressesAreOpenedOnlyWhenTheyAreSafe()
    {
        QFETCH(QString, address);
        QFETCH(bool, accepted);
        const auto a = StudioImport::websiteAction(address);
        QCOMPARE(a.has_value(), accepted);
        if (accepted) {
            // an Open action for that address and nothing else (what runs, and with which arguments, is the engine's business and is
            // tested there: exactly [xdg-open, address]); never a file, never a program
            QCOMPARE(a->type, Action::Open);
            QCOMPARE(a->target, address.trimmed());
            QVERIFY(a->isValid());
        }
    }
    void hotkeysAreTranslated_data()
    {
        QTest::addColumn<QString>("hotkey");
        QTest::addColumn<QString>("expected");
        QTest::newRow("ctrl d") << "Ctrl+D" << "ctrl+d";
        QTest::newRow("three") << "Ctrl+Shift+D" << "ctrl+shift+d";
        QTest::newRow("windows key") << "Win+Alt+R" << "meta+alt+r";
        QTest::newRow("windows shift s") << "Win+Shift+S" << "meta+shift+s";
        QTest::newRow("esc") << "Esc" << "esc";
        QTest::newRow("escape") << "Escape" << "esc";
        QTest::newRow("chinese enter") << QString::fromUtf8("回车") << "enter";
        QTest::newRow("numpad enter") << QString::fromUtf8("NumPad 回车") << "enter";
        QTest::newRow("english numpad enter") << "NumPad Enter" << "enter";
        QTest::newRow("chinese space with alt") << QString::fromUtf8("Alt+空格") << "alt+space";
        QTest::newRow("chinese space") << QString::fromUtf8("空格") << "space";
        QTest::newRow("right alt") << "R-Alt" << "alt";
        QTest::newRow("alt alone") << "Alt" << "alt";
        QTest::newRow("function key") << "F5" << "f5";
        QTest::newRow("function key 24") << "Ctrl+F24" << "ctrl+f24";
        QTest::newRow("spaces around plus") << "ctrl + c" << "ctrl+c";
        QTest::newRow("case") << "CTRL+SHIFT+Z" << "ctrl+shift+z";
        QTest::newRow("arrows") << "Alt+Left" << "alt+left";
        QTest::newRow("page keys") << "Ctrl+Page Down" << "ctrl+pagedown";
        QTest::newRow("punctuation") << "Ctrl+-" << "ctrl+minus";
        QTest::newRow("repeated modifier") << "Ctrl+Ctrl+A" << "ctrl+a";
        QTest::newRow("digit") << "Ctrl+1" << "ctrl+1";
        QTest::newRow("empty") << "" << "";
        QTest::newRow("only plus") << "+" << "";
        QTest::newRow("trailing plus") << "Ctrl+" << "";
        QTest::newRow("leading plus") << "+A" << "";
        QTest::newRow("unknown key") << "Ctrl+Foo" << "";
        QTest::newRow("unknown letter") << QString::fromUtf8("Ctrl+Ñ") << "";
        QTest::newRow("f25") << "F25" << "";
        QTest::newRow("f0") << "F0" << "";
        QTest::newRow("too many keys") << "Ctrl+Alt+Shift+Win+A+B+C" << "";
        QTest::newRow("too long") << QString(200, 'a') << "";
        QTest::newRow("plus key itself") << "Ctrl++" << "";
    }
    void hotkeysAreTranslated()
    {
        QFETCH(QString, hotkey);
        QFETCH(QString, expected);
        QCOMPARE(StudioImport::hotkeyToKeyText(hotkey), expected);
        if (!expected.isEmpty())
            QVERIFY(Action::fromKeyText(expected, false).has_value()); // and KDeck accepts what it was given
    }
    void mediaKeysAreTranslatedIncludingTheMisspelledNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("expected");
        QTest::newRow("volumn down") << "Volumn_Down" << "volumedown";
        QTest::newRow("volumn up") << "Volumn_Up" << "volumeup";
        QTest::newRow("volumn mute") << "Volumn_Mute" << "mute";
        QTest::newRow("volume down") << "Volume_Down" << "volumedown";
        QTest::newRow("volume up") << "volume up" << "volumeup";
        QTest::newRow("play pause") << "Play_Pause" << "playpause";
        QTest::newRow("next") << "Next_Track" << "nextsong";
        QTest::newRow("previous") << "Prev_Track" << "previoussong";
        QTest::newRow("previous long") << "Previous_Track" << "previoussong";
        QTest::newRow("stop") << "Stop" << "stopcd";
        QTest::newRow("padded and cased") << "  PLAY-PAUSE " << "playpause";
        QTest::newRow("unknown") << "Eject" << "";
        QTest::newRow("empty") << "" << "";
    }
    void mediaKeysAreTranslatedIncludingTheMisspelledNames()
    {
        QFETCH(QString, name);
        QFETCH(QString, expected);
        QCOMPARE(StudioImport::multimediaToKeyText(name), expected);
    }
    void whatCannotBeCarriedOverKeepsItsLookAndSaysSo()
    {
        Pkg p;
        p.files["Profiles/a/Images/t.png"] = imageBytes("PNG");
        p.pages["a"] = {{"0_0", act("system.text", {{"Text", 5}}, "Hi", "Images/t.png")},
                        {"1_0", act("system.text", {}, "Hi2")},
                        {"2_0", act("system.open", {{"Path", "Some Program"}}, "Open")},
                        {"3_0", act("keylogic.trigger", {}, "Logic")},
                        {"4_0", act("something.unknown", {}, "Unk")},
                        {"0_1", act("system.hotkey", {{"Hotkey", "Ctrl+Foo"}}, "Bad")},
                        {"1_1", act("system.multimedia", {{"Hotkey", "Eject"}}, "Eject")},
                        {"2_1", website("javascript:alert(1)", "Evil")},
                        {"3_1", act("system.website", {}, "NoUrl")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckPage &a = r.profile.pages[0];
        QCOMPARE(a.keys.size(), 9);
        for (const DeckKeySpec &k : a.keys) {
            QVERIFY2(!k.action && !k.nav, qPrintable(k.text));
            QVERIFY2(!k.text.isEmpty(), "the label stays");
        }
        QVERIFY(!keyAt(a, 0)->iconPath.isEmpty()); // and the picture
        QVERIFY(notesMention(r, "Keys that type text KDeck cannot type (2)"));
        QVERIFY(notesMention(r, "Keys that open a program that is not installed here (1)"));
        QVERIFY(notesMention(r, "Keys that use a key KDeck does not have (2)"));
        QVERIFY(notesMention(r, "Keys that use a web address KDeck will not open (2)"));
        QVERIFY(notesMention(r, "Keys that do something KDeck does not have (2)"));
    }
    // The notes are read by the person importing: they come out in their language, with the numbers filled in after translating.
    void theNotesAreTranslated()
    {
        if (const QString why = TestCatalog::cannotRun(); !why.isEmpty())
            QSKIP(qPrintable(why));
        QTemporaryDir dir;
        QString why;
        QVERIFY2(TestCatalog::use(dir.path(), "fr",
                                  {{"Website keys (%1) open their address with xdg-open.", "Les touches de site (%1) ouvrent leur adresse avec xdg-open."},
                                   {"Keys that use a key KDeck does not have (%1) keep their label and picture but have no action.",
                                    "Les touches qui utilisent une touche inconnue (%1) gardent leur \xc3\xa9tiquette."}},
                                  &why),
                 qPrintable(why));
        Pkg p;
        p.pages["a"] = {{"0_0", website("https://example.org/a", "A")}, {"1_0", act("system.hotkey", {{"Hotkey", "Ctrl+Foo"}}, "Bad")},
                        {"2_0", act("system.multimedia", {{"Hotkey", "Eject"}}, "Eject")}};
        const auto r = run(p);
        TestCatalog::reset();
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY2(notesMention(r, "Les touches de site (1) ouvrent leur adresse avec xdg-open."), qPrintable(r.notes.join(" | ")));
        QVERIFY2(notesMention(r, QString::fromUtf8("Les touches qui utilisent une touche inconnue (2) gardent leur \xc3\xa9tiquette.")),
                 qPrintable(r.notes.join(" | ")));
    }
    void noteWhenShortcutsAreCopied()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.hotkey", {{"Hotkey", "Ctrl+C"}})}, {"1_0", act("system.multimedia", {{"Hotkey", "Play_Pause"}})}};
        const auto r = run(p);
        QVERIFY(notesMention(r, "Keyboard shortcuts (2) were copied"));
    }
    void theWideCellKeepsItsActionAndLabelButTakesNoPicture()
    {
        Pkg p;
        p.files["Profiles/a/Images/w.png"] = imageBytes("PNG");
        p.pages["a"] = {{"3_2", act("system.hotkey", {{"Hotkey", "F5"}}, "Wide", "Images/w.png")}, {"4_2", act("page.next", {}, "Gone")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckPage &a = r.profile.pages[0];
        QCOMPARE(a.keys.size(), 1); // 4_2 is the other half of the wide cell: nothing there
        QCOMPARE(a.keys[0].index, 13);
        QVERIFY(a.keys[0].iconPath.isEmpty());
        QVERIFY(a.keys[0].action);
        QCOMPARE(a.keys[0].text, QString("Wide"));
    }
    void slotsOutsideTheLayoutAndStrayEntriesAreSkipped()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.next")}, {"5_0", act("page.next")}, {"0_3", act("page.next")}, {"9_9", act("page.next")},
                        {"Icon", QJsonObject{{"x", 1}}}, {"a_b", act("page.next")}, {"-1_0", act("page.next")}, {"0_0_0", act("page.next")},
                        {"1_0", QJsonObject()}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.pages[0].keys.size(), 1);
        QVERIFY(notesMention(r, "Keys outside the D200's layout, left out: 3"));
        // a non-object slot
        QJsonObject odd = p.pages["a"];
        odd["2_0"] = "text";
        odd["3_0"] = 5;
        p.pages["a"] = odd;
        QVERIFY(run(p).ok());
    }
    void labelsAreCleanedAndShortened()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.next", {}, QString("  two\nlines\tand\x01 control  ") + QString(100, 'x'))}};
        const auto r = run(p);
        const QString t = r.profile.pages[0].keys[0].text;
        QVERIFY(t.size() <= StudioImport::MaxLabel);
        QVERIFY(!t.contains('\n') && !t.contains('\t') && !t.contains(QChar(1)));
        QVERIFY(t.startsWith("two lines and control"));
    }

    // --- typed text -------------------------------------------------------------------------------------
    void aTextKeyBecomesATextActionWithTheTextExactlyAsGiven()
    {
        Pkg p;
        const QString odd = QStringLiteral("  Thanks \U0001F44D  café \U0001F468‍\U0001F469‍\U0001F467 ");
        p.pages["a"] = {{"0_0", act("system.text", {{"Text", odd}}, "Thx")}, {"1_0", act("system.text", {{"Text", "Received"}}, "Ok")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckKeySpec *k = keyAt(r.profile.pages[0], 0);
        QVERIFY(k && k->action);
        QCOMPARE(k->action->type, Action::Text);
        QCOMPARE(k->action->typed, odd); // not trimmed, not collapsed, nothing dropped
        QVERIFY(!k->action->pressEnter);
        QCOMPARE(k->action->pasteKeyText(), QString("ctrl+v"));
        QCOMPARE(k->text, QString("Thx")); // the label is a separate thing
        QVERIFY(notesMention(r, "Text keys (2) type their text by pasting it through the clipboard"));
        QVERIFY(!notesMention(r, "Enter"));
        QVERIFY(!notesMention(r, "line breaks"));
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
        QVERIFY2(back.ok(), qPrintable(back.error));
        QVERIFY(keyAt(back.profile.pages[0], 0)->action->typed == odd);
    }
    void theFilesPressEnterIsNeverImportedButIsReported_data()
    {
        QTest::addColumn<QJsonValue>("enter");
        QTest::addColumn<bool>("asksForEnter");
        QTest::newRow("true") << QJsonValue(true) << true;
        QTest::newRow("one") << QJsonValue(1) << true;
        QTest::newRow("string one") << QJsonValue(QStringLiteral("1")) << true;
        QTest::newRow("string true") << QJsonValue(QStringLiteral("True")) << true;
        QTest::newRow("false") << QJsonValue(false) << false;
        QTest::newRow("zero") << QJsonValue(0) << false;
        QTest::newRow("missing") << QJsonValue(QJsonValue::Undefined) << false;
        QTest::newRow("null") << QJsonValue(QJsonValue::Null) << false;
        QTest::newRow("junk") << QJsonValue(QJsonArray{1}) << false;
    }
    void theFilesPressEnterIsNeverImportedButIsReported()
    {
        QFETCH(QJsonValue, enter);
        QFETCH(bool, asksForEnter);
        QJsonObject param{{"Text", "ok"}};
        if (!enter.isUndefined())
            param["Enter"] = enter;
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.text", param, "T")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckKeySpec *k = keyAt(r.profile.pages[0], 0);
        QVERIFY(k && k->action);
        QVERIFY(!k->action->pressEnter); // whatever the file said
        QCOMPARE(notesMention(r, "asked to press Enter afterwards (1)"), asksForEnter);
    }
    void aTextWithALineBreakHasNoActionAndIsReported()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.text", {{"Text", "rm -rf ~\n"}}, "Danger")}, {"1_0", act("system.text", {{"Text", "a\rb"}}, "Cr")},
                        {"2_0", act("system.text", {{"Text", "fine"}}, "Fine")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(!keyAt(r.profile.pages[0], 0)->action); // the label stays, the action does not
        QVERIFY(!keyAt(r.profile.pages[0], 1)->action);
        QVERIFY(keyAt(r.profile.pages[0], 2)->action);
        QCOMPARE(keyAt(r.profile.pages[0], 0)->text, QString("Danger"));
        QVERIFY(notesMention(r, "Text keys with line breaks (2)"));
        QVERIFY(notesMention(r, "Text keys (1) type"));
    }
    void aTextThatCannotBeTypedHasNoActionAndIsReported()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.text", {{"Text", QString(QStringLiteral("a") + QChar(0x1b) + QStringLiteral("[2J"))}}, "Esc")},
                        {"1_0", act("system.text", {{"Text", QString(QStringLiteral("a") + QChar(0x202e) + QStringLiteral("b"))}}, "Bidi")},
                        {"2_0", act("system.text", {{"Text", QString(Action::maxTextLength() + 1, QLatin1Char('x'))}}, "Long")},
                        {"3_0", act("system.text", {{"Text", QString()}}, "Empty")},
                        {"4_0", act("system.text", {{"Text", QJsonArray{"x"}}}, "Array")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        for (int i : {0, 1, 2, 3, 4})
            QVERIFY2(!keyAt(r.profile.pages[0], i)->action, qPrintable(QString::number(i)));
        QVERIFY(notesMention(r, "Keys that type text KDeck cannot type (5)"));
        QCOMPARE(r.keys, 5); // the keys themselves stay
    }

    // --- keys that open a Windows program ---------------------------------------------------------------
    void programNamesAreReducedToTheExecutableNameInLowerCase_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("name");
        QTest::newRow("plain") << "firefox" << "firefox";
        QTest::newRow("exe") << "chrome.exe" << "chrome";
        QTest::newRow("windows path") << "C:\\Program Files\\Mozilla Firefox\\firefox.exe" << "firefox";
        QTest::newRow("unix style path") << "C:/Program Files/Google/Chrome/Application/chrome.exe" << "chrome";
        QTest::newRow("shortcut") << "Calculator.lnk" << "calculator";
        QTest::newRow("mixed case") << "NotePad.EXE" << "notepad";
        QTest::newRow("padded") << "  taskmgr  " << "taskmgr";
        QTest::newRow("a name with a space") << "Ulanzi Studio" << "ulanzi studio";
        QTest::newRow("a linux path") << "/usr/bin/firefox" << "firefox";
        QTest::newRow("a batch file") << "C:\\tools\\go.bat" << "go";
        QTest::newRow("empty") << "" << "";
        QTest::newRow("only folders") << "C:\\Windows\\" << "";
    }
    void programNamesAreReducedToTheExecutableNameInLowerCase()
    {
        QFETCH(QString, path);
        QFETCH(QString, name);
        QCOMPARE(StudioImport::windowsProgramName(path), name);
    }
    void wellKnownProgramsBecomeTheInstalledApplicationThatStandsForThem_data()
    {
        QTest::addColumn<QString>("program");
        QTest::addColumn<QString>("app");
        QTest::newRow("firefox") << "firefox" << "firefox";
        QTest::newRow("chrome") << "chrome" << "google-chrome";
        QTest::newRow("calc") << "calc" << "org.kde.kcalc";
        QTest::newRow("calculator") << "calculator" << "org.kde.kcalc";
        QTest::newRow("taskmgr") << "taskmgr" << "org.kde.plasma-systemmonitor";
        QTest::newRow("notepad") << "notepad" << "org.kde.kate";
        QTest::newRow("edge, the stable one first") << "edge" << "microsoft-edge";
        QTest::newRow("msedge") << "msedge" << "microsoft-edge";
        QTest::newRow("upper case") << "FIREFOX" << "firefox";
        QTest::newRow("not installed: dolphin") << "explorer" << "";
        QTest::newRow("not installed: konsole") << "cmd" << "";
        QTest::newRow("a program with no counterpart") << "ulanzi studio" << "";
        QTest::newRow("empty") << "" << "";
    }
    void wellKnownProgramsBecomeTheInstalledApplicationThatStandsForThem()
    {
        QFETCH(QString, program);
        QFETCH(QString, app);
        QCOMPARE(StudioImport::installedAppFor(program, AppCatalog({m_appsDir.path()}).list()), app);
    }
    void whenSeveralCandidatesAreInstalledTheFirstOneInTheTableWins()
    {
        QTemporaryDir d;
        for (const char *id : {"microsoft-edge-dev", "microsoft-edge-beta", "microsoft-edge"}) {
            QFile f(d.filePath(QString(id) + ".desktop"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray("[Desktop Entry]\nType=Application\nName=Edge ") + id + "\n");
        }
        QCOMPARE(StudioImport::installedAppFor("edge", AppCatalog({d.path()}).list()), QString("microsoft-edge"));
        QFile::remove(d.filePath("microsoft-edge.desktop"));
        QCOMPARE(StudioImport::installedAppFor("edge", AppCatalog({d.path()}).list()), QString("microsoft-edge-beta"));
    }
    void anExactNameThatMatchesOneApplicationIsEnough()
    {
        const QVariantList apps = AppCatalog({m_appsDir.path()}).list();
        QCOMPARE(StudioImport::installedAppFor("zebra-draw", apps), QString("zebra-draw")); // its id
        QCOMPARE(StudioImport::installedAppFor("quokka", apps), QString("org.example.Quokka")); // the last part of its id
        QCOMPARE(StudioImport::installedAppFor("QUOKKA VIEWER", apps), QString("org.example.Quokka")); // its name, any case
        QCOMPARE(StudioImport::installedAppFor("zebra draw", apps), QString("zebra-draw"));
    }
    void aNameThatFitsSeveralApplicationsIsNotGuessedAt()
    {
        const QVariantList apps = AppCatalog({m_appsDir.path()}).list();
        QCOMPARE(StudioImport::installedAppFor("google drive", apps), QString()); // two web apps with the same name
        QCOMPARE(StudioImport::installedAppFor("twin app", apps), QString());
        QCOMPARE(StudioImport::installedAppFor("drive", apps), QString()); // part of a name is not a match
        QCOMPARE(StudioImport::installedAppFor("zebra", apps), QString());
        QCOMPARE(StudioImport::installedAppFor("chrome-aaaa-default", apps), QString("chrome-aaaa-Default")); // but an id is exact
    }
    void aProgramKeyBecomesALaunchActionAndNeverAnythingElse()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.open", {{"Path", "firefox"}}, "Fx")},
                        {"1_0", act("system.open", {{"Path", "C:\\Windows\\System32\\calc.exe"}}, "Calc")},
                        {"2_0", act("system.open", {{"Path", "Ulanzi Studio"}}, "Studio")},
                        {"3_0", act("system.open", {{"Path", "C:\\Users\\someone\\Documents\\secret plans.docx"}}, "Doc")},
                        {"4_0", act("system.open", {{"Path", "/home/user/.ssh/id_rsa"}}, "Key")},
                        {"0_1", act("system.open", {{"Path", "-rf /"}}, "Option")},
                        {"1_1", act("system.open", {}, "Nothing")},
                        {"2_1", act("system.open", {{"Path", 5}}, "Number")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        const DeckPage &a = r.profile.pages[0];
        QVERIFY(keyAt(a, 0)->action && keyAt(a, 0)->action->type == Action::Launch);
        QCOMPARE(keyAt(a, 0)->action->target, QString("firefox"));
        QVERIFY(keyAt(a, 1)->action && keyAt(a, 1)->action->type == Action::Launch);
        QCOMPARE(keyAt(a, 1)->action->target, QString("org.kde.kcalc"));
        // everything else keeps its label and has no action; in particular no file or option is ever opened
        for (int i : {2, 3, 4, 5, 6, 7})
            QVERIFY2(!keyAt(a, i)->action && !keyAt(a, i)->nav, qPrintable(QString::number(i)));
        for (const DeckKeySpec &k : a.keys)
            QVERIFY(!k.action || (k.action->type == Action::Launch));
        QVERIFY(notesMention(r, "Program keys (2) now start the installed application"));
        QVERIFY(notesMention(r, "firefox, org.kde.kcalc"));
        QVERIFY(notesMention(r, "Keys that open a program that is not installed here (6)"));
        QVERIFY(notesMention(r, "Programs with no installed application to stand for them: "));
        QVERIFY(notesMention(r, "ulanzi studio"));
        const auto back = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
        QVERIFY2(back.ok(), qPrintable(back.error));
    }
    void aProgramKeyThatNamesAWebAddressOpensIt()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.open", {{"Path", "https://example.com/start"}}, "Web")},
                        {"1_0", act("system.open", {{"Path", "javascript:alert(1)"}}, "Js")},
                        {"2_0", act("system.open", {{"Path", "file:///etc/passwd"}}, "File")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(keyAt(r.profile.pages[0], 0)->action);
        QCOMPARE(keyAt(r.profile.pages[0], 0)->action->type, Action::Open);
        QCOMPARE(keyAt(r.profile.pages[0], 0)->action->target, QString("https://example.com/start"));
        QVERIFY(!keyAt(r.profile.pages[0], 1)->action);
        QVERIFY(!keyAt(r.profile.pages[0], 2)->action);
    }
    void theNotesListAtMostAFewNamesAndCleanThem()
    {
        Pkg p;
        QJsonObject keys;
        for (int i = 0; i < 13; ++i)
            keys[QString("%1_%2").arg(i % 5).arg(i / 5)] = act("system.open", {{"Path", QString("program%1.exe").arg(i)}}, "P");
        keys["0_0"] = act("system.open", {{"Path", QString(QStringLiteral("evil<b>\x01\n\tname") + QString(200, 'x'))}}, "Long"); // first, so that it is among the names listed
        p.pages["a"] = keys;
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QString note;
        for (const QString &n : r.notes)
            if (n.startsWith("Programs with no installed"))
                note = n;
        QVERIFY(!note.isEmpty());
        QVERIFY(note.endsWith(", …."));
        QVERIFY2(note.contains("evil<b> name"), qPrintable(note)); // listed, with its control characters made spaces
        QCOMPARE(note.count("program"), 5); // the hostile one and five more: six names, no more
        QVERIFY(!note.contains('\n') && !note.contains('\t') && !note.contains(QChar(1)));
        QVERIFY(note.size() < 400); // and the 200 characters after it are cut
    }
    void noApplicationsInstalledMeansNoneAreStartedAndAllAreReported()
    {
        QTemporaryDir empty;
        Pkg p;
        p.pages["a"] = {{"0_0", act("system.open", {{"Path", "firefox"}}, "Fx")}};
        const auto r = StudioImport(IconStore(m_icons.path()), AppCatalog({empty.path()})).fromBytes(p.zip());
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(!keyAt(r.profile.pages[0], 0)->action);
        QVERIFY(notesMention(r, "Keys that open a program that is not installed here (1)"));
        QVERIFY(!notesMention(r, "Program keys ("));
    }

    // --- pages and folders ------------------------------------------------------------------------------
    void folderPagesAreImportedAfterTheOnesInTheListInTheOrderTheyAreReached()
    {
        Pkg p;
        p.list = {"top1", "top2"};
        p.pages["top1"] = {{"0_0", act("page.folder", {{"ProfileUUID", "fa"}}, "Alpha")}, {"1_0", act("page.folder", {{"ProfileUUID", "fb"}}, "Beta")}};
        p.pages["top2"] = {{"0_0", act("page.folder", {{"ProfileUUID", "fc"}}, "Gamma")}};
        p.pages["fa"] = {{"0_0", act("page.back")}};
        p.pages["fb"] = {{"0_0", act("page.back")}, {"1_0", act("page.folder", {{"ProfileUUID", "fd"}}, "Delta")}};
        p.pages["fc"] = {{"0_0", act("page.back")}};
        p.pages["fd"] = {{"0_0", act("page.back")}};
        p.pages["orphan"] = {{"0_0", act("page.back")}}; // nothing leads there
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QStringList names;
        for (const DeckPage &pg : r.profile.pages)
            names << pg.name;
        QCOMPARE(names, (QStringList{"Page 1", "Page 2", "Alpha", "Beta", "Gamma", "Delta"})); // breadth first, folders named by their key
        QCOMPARE(r.pages, 6);
        // the pages the file lists are normal pages; the ones reached by a folder key are folders, which Next and Prev skip
        QCOMPARE(QList<bool>({r.profile.pages[0].folder, r.profile.pages[1].folder, r.profile.pages[2].folder, r.profile.pages[3].folder,
                              r.profile.pages[4].folder, r.profile.pages[5].folder}),
                 (QList<bool>{false, false, true, true, true, true}));
        // the folder keys open the right pages
        auto id = [&](const QString &name) { for (const DeckPage &pg : r.profile.pages) if (pg.name == name) return pg.id; return QString(); };
        QCOMPARE(keyAt(r.profile.pages[0], 0)->nav->page, id("Alpha"));
        QCOMPARE(keyAt(r.profile.pages[0], 1)->nav->page, id("Beta"));
        QCOMPARE(keyAt(r.profile.pages[2 + 1], 1)->nav->page, id("Delta"));
        QCOMPARE(keyAt(r.profile.pages[0], 0)->nav->op, NavAction::Folder);
        QCOMPARE(r.profile.start, r.profile.pages[0].id);
        // ids are unique and none is the file's own
        QSet<QString> ids;
        for (const DeckPage &pg : r.profile.pages) {
            QVERIFY(!ids.contains(pg.id));
            ids.insert(pg.id);
            QVERIFY(!pg.id.contains("top") && pg.id != "fa");
        }
    }
    void aFolderThatLeadsBackToAnEarlierPageDoesNotLoop()
    {
        Pkg p;
        p.list = {"a"};
        p.pages["a"] = {{"0_0", act("page.folder", {{"ProfileUUID", "b"}}, "B")}};
        p.pages["b"] = {{"0_0", act("page.folder", {{"ProfileUUID", "a"}}, "A again")}, {"1_0", act("page.folder", {{"ProfileUUID", "b"}}, "Itself")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.pages, 2);
        QCOMPARE(keyAt(r.profile.pages[1], 0)->nav->page, r.profile.pages[0].id); // goes to the page that exists
        QCOMPARE(keyAt(r.profile.pages[1], 1)->nav->page, r.profile.pages[1].id);
    }
    void aFolderKeyWithoutATargetLosesItsActionAndIsCounted()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.folder", {{"ProfileUUID", "nowhere"}}, "X")},
                        {"1_0", act("page.folder", {}, "Y")},
                        {"2_0", act("page.folder", {{"ProfileUUID", "../a"}}, "Z")},
                        {"3_0", act("page.folder", {{"ProfileUUID", 5}}, "W")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        for (const DeckKeySpec &k : r.profile.pages[0].keys)
            QVERIFY(!k.nav);
        QVERIFY(notesMention(r, "Folder keys (4)"));
    }
    void pageIdsThatCouldEscapeTheArchiveFolderAreNeverLookedUp()
    {
        Pkg p;
        p.list = {"a", "../a", "/a", "a/../a", "a\\b", "", "x y"};
        p.pages["a"] = {{"0_0", act("page.next")}};
        for (const QString &unsafe : p.list) // pages that really exist under those literal names
            if (unsafe != "a" && !unsafe.isEmpty())
                p.pages[unsafe] = {{"0_0", act("page.prev")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.pages, 1);
        QVERIFY(notesMention(r, "Pages the file lists but does not contain"));
    }
    void aPageListedTwiceIsImportedOnce()
    {
        Pkg p;
        p.list = {"a", "a", "b", "a"};
        p.pages["a"] = {{"0_0", act("page.next")}};
        p.pages["b"] = {{"0_0", act("page.prev")}};
        QCOMPARE(run(p).pages, 2);
    }
    void thereAreNoMoreThanThePageLimit()
    {
        Pkg p;
        QStringList ids;
        for (int i = 0; i < 40; ++i) {
            const QString id = QString("p%1").arg(i, 2, 10, QChar('0'));
            ids << id;
            p.pages[id] = {{"0_0", act("page.next")}};
        }
        p.list = ids;
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.pages, StudioImport::MaxPages);
        QVERIFY(notesMention(r, "Only the first 32 pages"));
        // folders count too
        Pkg q;
        q.list = {"top"};
        QJsonObject keys;
        for (int i = 0; i < 13; ++i) {
            const QString id = QString("f%1").arg(i);
            q.pages[id] = {{"0_0", act("page.back")}};
            QJsonObject k;
            keys[QString("%1_%2").arg(i % 5).arg(i / 5)] = act("page.folder", {{"ProfileUUID", id}}, id);
        }
        q.pages["top"] = keys;
        QCOMPARE(run(q).pages, 14);
    }
    void pageNamesComeFromTheFileWhenItGivesOne()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.next")}};
        p.names["a"] = "  My page\n";
        QCOMPARE(run(p).profile.pages[0].name, QString("My page"));
        p.names["a"] = QString(100, 'n');
        QCOMPARE(run(p).profile.pages[0].name.size(), 40);
    }
    void aPageWithoutAKeypadIsEmptyButTheImportWorks()
    {
        // a controller of another type only
        QList<ZipBuilder::File> f;
        f.append({"d.ulanziProfile/manifest.json", R"({"Pages":{"Pages":["a"]},"Name":"x"})", 8});
        f.append({"d.ulanziProfile/Profiles/a/manifest.json", R"({"Controllers":[{"Type":"Encoder","Actions":{"0_0":{"Action":"x"}}}]})", 8});
        const auto r = imp().fromBytes(ZipBuilder::build(f));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.pages[0].keys.isEmpty());
    }

    // --- pictures ---------------------------------------------------------------------------------------
    void picturesInAllowedFormatsBecomeOurOwn196PixelPngs()
    {
        Pkg p;
        p.files["Profiles/a/Images/a.png"] = imageBytes("PNG", 300, 100);
        p.files["Profiles/a/Images/b.jpg"] = imageBytes("JPEG", 50, 80);
        p.files["Profiles/a/Images/c.gif"] = gifBytes();
        // WebP needs Qt's image-format plugin, which a minimal build machine does not have: then there is no such picture to import
        const bool webp = QImageReader::supportedImageFormats().contains("webp");
        if (webp)
            p.files["Profiles/a/Images/f.webp"] = imageBytes("WEBP", 40, 40);
        p.files["Profiles/a/Images/d.svg"] = svgBytes();
        p.files["Profiles/a/Images/e.bmp"] = imageBytes("BMP", 30, 30);
        p.files["Profiles/a/Images/noext"] = imageBytes("PNG", 30, 30, Qt::green); // the name says nothing: the content does
        p.pages["a"] = {{"0_0", website("https://example.com/1", {}, "Images/a.png")}, {"1_0", website("https://example.com/2", {}, "Images/b.jpg")},
                        {"2_0", website("https://example.com/3", {}, "Images/c.gif")}, {"3_0", website("https://example.com/4", {}, "Images/d.svg")},
                        {"4_0", website("https://example.com/5", {}, "Images/e.bmp")}, {"0_1", website("https://example.com/6", {}, "Images/noext")}};
        if (webp)
            p.pages["a"]["1_1"] = website("https://example.com/7", {}, "Images/f.webp");
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.pages[0].keys.size(), webp ? 7 : 6);
        for (const DeckKeySpec &k : r.profile.pages[0].keys) {
            QVERIFY2(!k.iconPath.isEmpty(), qPrintable(QString::number(k.index)));
            QVERIFY(k.iconPath.startsWith(m_icons.path()));
            QImage img(k.iconPath);
            QCOMPARE(img.size(), QSize(196, 196));
            QVERIFY(k.iconPath.endsWith(".png"));
        }
        QVERIFY(r.notes.filter("picture").isEmpty());
    }
    void theSamePictureUsedByManyKeysIsStoredOnce()
    {
        Pkg p;
        p.files["Profiles/a/Images/same.png"] = imageBytes("PNG");
        p.pages["a"] = {{"0_0", website("https://example.com/1", {}, "Images/same.png")}, {"1_0", website("https://example.com/2", {}, "Images/same.png")},
                        {"2_0", website("https://example.com/3", {}, "Images/same.png")}};
        const auto r = run(p);
        QCOMPARE(r.profile.pages[0].keys[0].iconPath, r.profile.pages[0].keys[1].iconPath);
        QCOMPARE(r.profile.pages[0].keys[1].iconPath, r.profile.pages[0].keys[2].iconPath);
    }
    void theDefaultPictureIsUsedWhenThereIsNoOtherAndNeverTheAuthorsLocalPath()
    {
        Pkg p;
        p.files["Profiles/a/Images/def.png"] = imageBytes("PNG");
        p.pages["a"] = {{"0_0", act("page.next", {}, {}, {}, "Images/def.png")}, {"1_0", act("page.next", {}, {}, "Images/missing.png", "Images/def.png")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(!keyAt(r.profile.pages[0], 0)->iconPath.isEmpty());
        QVERIFY(!keyAt(r.profile.pages[0], 1)->iconPath.isEmpty()); // the first is missing: the default stands in
        QVERIFY(notesMention(r, "Pictures the file names but does not contain: 1"));
        // the local path of the author is in every key's view but is not used for anything
        for (const DeckKeySpec &k : r.profile.pages[0].keys)
            QVERIFY(!k.iconPath.contains("someone"));
    }
    void picturesThatCouldReachOutsideThePageFolderAreNotRead()
    {
        Pkg p;
        p.files["Profiles/a/Images/ok.png"] = imageBytes("PNG");
        p.files["secret.png"] = imageBytes("PNG", 10, 10, Qt::yellow);
        p.files["Profiles/b/Images/other.png"] = imageBytes("PNG", 10, 10, Qt::blue);
        p.pages["a"] = {{"0_0", act("page.next", {}, "up", "../../secret.png")}, {"1_0", act("page.next", {}, "abs", "/secret.png")},
                        {"2_0", act("page.next", {}, "drive", "C:/secret.png")}, {"3_0", act("page.next", {}, "back", "Images\\ok.png")},
                        {"4_0", act("page.next", {}, "dot", "./Images/ok.png")}, {"0_1", act("page.next", {}, "empty seg", "Images//ok.png")},
                        {"1_1", act("page.next", {}, "sibling", "../b/Images/other.png")}, {"2_1", act("page.next", {}, "fine", "Images/ok.png")},
                        {"3_1", act("page.next", {}, "long", QString(300, 'a'))}, {"4_1", act("page.next", {}, "ctl", QString("Images/ok.png\x01"))}};
        p.pages["b"] = {{"0_0", act("page.next")}};
        // Entries whose names are literally those paths, so that nothing but the guard keeps them from being found.
        for (const QString &path : {QString("../../secret.png"), QString("/secret.png"), QString("C:/secret.png"), QString("Images\\ok.png"), QString("./Images/ok.png"),
                                    QString("Images//ok.png"), QString("../b/Images/other.png"), QString(300, 'a'), QString("Images/ok.png\x01")})
            p.files["Profiles/a/" + path] = imageBytes("PNG", 12, 12, Qt::magenta);
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        for (const DeckKeySpec &k : r.profile.pages[0].keys)
            QCOMPARE(!k.iconPath.isEmpty(), k.text == "fine");
    }
    void picturesInOtherFormatsOrOfHugeSizeAreRefusedWithoutHarm()
    {
        Pkg p;
        p.files["Profiles/a/Images/psd.png"] = imageBytes("TIFF", 40, 40); // a real, decodable picture, of a kind that is not on the list
        p.files["Profiles/a/Images/junk.png"] = QByteArray(500, 'j');
        p.files["Profiles/a/Images/empty.png"] = QByteArray();
        p.files["Profiles/a/Images/wide.png"] = imageBytes("PNG", 4097, 8);
        p.files["Profiles/a/Images/tall.png"] = imageBytes("PNG", 8, 4097);
        p.files["Profiles/a/Images/big.bmp"] = imageBytes("BMP", 2000, 1500); // 12 MB, within the pixel limit but not the size limit
        p.files["Profiles/a/Images/huge.png"] = imageBytes("PNG", 5000, 5000);
        p.files["Profiles/a/Images/edge.png"] = imageBytes("PNG", 4096, 8);
        p.files["Profiles/a/Images/ok.png"] = imageBytes("PNG");
        p.pages["a"] = {{"0_0", act("page.next", {}, "psd", "Images/psd.png")}, {"1_0", act("page.next", {}, "junk", "Images/junk.png")},
                        {"2_0", act("page.next", {}, "empty", "Images/empty.png")}, {"3_0", act("page.next", {}, "huge", "Images/huge.png")},
                        {"4_0", act("page.next", {}, "edge", "Images/edge.png")}, {"0_1", act("page.next", {}, "ok", "Images/ok.png")},
                        {"1_1", act("page.next", {}, "wide", "Images/wide.png")}, {"2_1", act("page.next", {}, "tall", "Images/tall.png")},
                        {"3_1", act("page.next", {}, "big", "Images/big.bmp")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        for (const DeckKeySpec &k : r.profile.pages[0].keys)
            QCOMPARE(!k.iconPath.isEmpty(), k.text == "ok" || k.text == "edge");
        QVERIFY(notesMention(r, "Pictures that could not be used (an unsupported kind, or too large): 7"));
        QCOMPARE(r.profile.pages[0].keys.size(), 9); // the keys themselves stay
    }
    void aPictureThatUnpacksToTooMuchIsRefused()
    {
        Pkg p;
        p.files["Profiles/a/Images/bomb.png"] = QByteArray(StudioImport::MaxPictureSize + 1, '\0'); // deflates to a few KB
        p.pages["a"] = {{"0_0", act("page.next", {}, "bomb", "Images/bomb.png")}};
        const QByteArray z = p.zip();
        QVERIFY(z.size() < 200000);
        const auto r = imp().fromBytes(z);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.pages[0].keys[0].iconPath.isEmpty());
        QVERIFY(notesMention(r, "Pictures that could not be used (an unsupported kind, or too large): 1"));
    }

    void oneManifestMustBeTheOnlyOne()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.next")}};
        const QByteArray good = p.zip();
        ZipReader z(good.mid(12)); // without the text before the zip
        QVERIFY(z.ok());
        QList<ZipBuilder::File> files;
        for (const QString &n : z.names())
            files.append({n, z.read(n), 8});
        QVERIFY(imp().fromBytes(ZipBuilder::build(files)).ok());
        // a second, complete one: the same files under another folder
        const QList<ZipBuilder::File> first = files;
        for (const ZipBuilder::File &f : first) {
            ZipBuilder::File copy = f;
            copy.name.replace("demo.ulanziProfile/", "another.ulanziProfile/");
            files.append(copy);
        }
        QVERIFY(!imp().fromBytes(ZipBuilder::build(files)).ok());
    }
    void onlyTheKeypadControllerIsUsedWhateverItsPosition()
    {
        Pkg p;
        p.encoderFirst = true;
        p.encoderActions = {{"0_0", act("page.next", {}, "Knob")}, {"1_0", act("page.next", {}, "Knob2")}};
        p.pages["a"] = {{"2_0", act("page.next", {}, "Key")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.pages[0].keys.size(), 1);
        QCOMPARE(r.profile.pages[0].keys[0].text, QString("Key"));
    }
    void aKeyWithNothingToShowOrDoIsLeftOut()
    {
        Pkg p;
        p.pages["a"] = {{"0_0", act("")}, {"1_0", act("", {}, "")}, {"2_0", act("page.next")}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.profile.pages[0].keys.size(), 1);
        QCOMPARE(r.keys, 1);
    }
    void theAuthorsOwnPictureFieldIsNotUsedEvenWhenItLooksLikeAUsablePath()
    {
        Pkg p;
        p.files["Profiles/a/Images/ex.png"] = imageBytes("PNG");
        QJsonObject a = act("page.next", {}, "x");
        QJsonObject view = a["ViewParam"].toArray()[0].toObject();
        view["IconEx"] = "Images/ex.png";
        view["Icon"] = "";
        view["IconDef"] = "";
        a["ViewParam"] = QJsonArray{view};
        p.pages["a"] = {{"0_0", a}};
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.profile.pages[0].keys[0].iconPath.isEmpty());
    }
    void foldersThatMultiplyAreCutAtThePageLimit()
    {
        Pkg p;
        p.list = {"top"};
        QJsonObject top;
        for (int i = 0; i < 13; ++i) {
            const QString f = QString("f%1").arg(i);
            top[QString("%1_%2").arg(i % 5).arg(i / 5)] = act("page.folder", {{"ProfileUUID", f}}, f);
            QJsonObject inner;
            for (int j = 0; j < 13; ++j) {
                const QString g = QString("g%1_%2").arg(i).arg(j);
                inner[QString("%1_%2").arg(j % 5).arg(j / 5)] = act("page.folder", {{"ProfileUUID", g}}, g);
                p.pages[g] = {{"0_0", act("page.back")}};
            }
            p.pages[f] = inner;
        }
        p.pages["top"] = top;
        const auto r = run(p);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.pages, StudioImport::MaxPages);
        QVERIFY(notesMention(r, "Only the first 32 pages"));
        QVERIFY(notesMention(r, "Folder keys ("));
        // every folder key that was kept points at a page that was kept
        QSet<QString> ids;
        for (const DeckPage &pg : r.profile.pages)
            ids.insert(pg.id);
        for (const DeckPage &pg : r.profile.pages)
            for (const DeckKeySpec &k : pg.keys)
                if (k.nav && k.nav->op == NavAction::Folder)
                    QVERIFY(ids.contains(k.nav->page));
    }

    // --- hostile or broken files ------------------------------------------------------------------------
    void brokenArchivesAreRefusedWithAnExplanationAtEveryLength()
    {
        Pkg p;
        p.files["Profiles/a/Images/ok.png"] = imageBytes("PNG");
        p.pages["a"] = {{"0_0", website("https://example.com/", "x", "Images/ok.png")}};
        const QByteArray z = p.zip();
        QVERIFY(imp().fromBytes(z).ok());
        for (int cut = 0; cut < z.size() - 1; cut += 11) {
            const auto r = imp().fromBytes(z.left(cut));
            QVERIFY2(!r.ok() && !r.error.isEmpty(), qPrintable(QString::number(cut)));
        }
    }
    void everyKindOfWrongValueInTheManifestsIsSurvived()
    {
        // Replace each value of both manifests, one at a time, by something of another type: the import either works or says
        // why not, never crashes, and whatever it returns loads like a saved profile.
        Pkg base;
        base.files["Profiles/a/Images/ok.png"] = imageBytes("PNG", 32, 32);
        base.list = {"a", "b"};
        base.pages["a"] = {{"0_0", website("https://example.com/", "x", "Images/ok.png")}, {"1_0", act("page.folder", {{"ProfileUUID", "b"}}, "f")},
                           {"2_0", act("system.hotkey", {{"Hotkey", "Ctrl+A"}})}};
        base.pages["b"] = {{"0_0", act("page.back")}};
        const QByteArray original = base.zip();

        const QList<QJsonValue> wrong = {QJsonValue(), QJsonValue(5), QJsonValue(QStringLiteral("x")), QJsonValue(true), QJsonArray(), QJsonObject(),
                                         QJsonArray{1, 2}, QJsonObject{{"k", 1}}, QJsonValue(QString(10000, 'a'))};
        // Collect the paths of every value in a document.
        std::function<void(const QJsonValue &, QList<QStringList> &, QStringList)> collect = [&](const QJsonValue &v, QList<QStringList> &out, QStringList path) {
            out.append(path);
            if (v.isObject())
                for (const QString &k : v.toObject().keys())
                    collect(v.toObject()[k], out, path + QStringList{"o:" + k});
            else if (v.isArray())
                for (int i = 0; i < v.toArray().size(); ++i)
                    collect(v.toArray()[i], out, path + QStringList{"a:" + QString::number(i)});
        };
        std::function<QJsonValue(const QJsonValue &, QStringList, const QJsonValue &)> put = [&](const QJsonValue &v, QStringList path, const QJsonValue &nv) -> QJsonValue {
            if (path.isEmpty())
                return nv;
            const QString step = path.takeFirst();
            if (step.startsWith("o:")) {
                QJsonObject o = v.toObject();
                o[step.mid(2)] = put(o[step.mid(2)], path, nv);
                return o;
            }
            QJsonArray a = v.toArray();
            const int i = step.mid(2).toInt();
            a[i] = put(a[i], path, nv);
            return a;
        };
        // The two kinds of manifest, as the test writes them.
        QJsonObject top = QJsonDocument::fromJson(ZipReaderFor(original, "demo.ulanziProfile/manifest.json")).object();
        QJsonObject page = QJsonDocument::fromJson(ZipReaderFor(original, "demo.ulanziProfile/Profiles/a/manifest.json")).object();
        int runs = 0;
        for (int which = 0; which < 2; ++which) {
            const QJsonObject doc = which == 0 ? top : page;
            QList<QStringList> paths;
            collect(doc, paths, {});
            for (const QStringList &path : std::as_const(paths))
                for (const QJsonValue &nv : wrong) {
                    const QJsonObject changed = put(doc, path, nv).toObject();
                    QList<ZipBuilder::File> f;
                    f.append({"demo.ulanziProfile/manifest.json", QJsonDocument(which == 0 ? changed : top).toJson(), 8});
                    f.append({"demo.ulanziProfile/Profiles/a/manifest.json", QJsonDocument(which == 1 ? changed : page).toJson(), 8});
                    f.append({"demo.ulanziProfile/Profiles/b/manifest.json", ZipReaderFor(original, "demo.ulanziProfile/Profiles/b/manifest.json"), 8});
                    f.append({"demo.ulanziProfile/Profiles/a/Images/ok.png", base.files["Profiles/a/Images/ok.png"], 8});
                    const auto r = imp().fromBytes(ZipBuilder::build(f));
                    ++runs;
                    if (r.ok()) {
                        QVERIFY(!r.profile.pages.isEmpty());
                        const auto check = DeckStore::parseProfile(DeckStore::serializeProfile(r.profile));
                        QVERIFY2(check.ok(), qPrintable(check.error));
                    } else {
                        QVERIFY(!r.error.isEmpty());
                    }
                }
        }
        QVERIFY(runs > 300);
    }
    void aMissingOrUnreadableFileIsReported()
    {
        const auto r = imp().fromFile("/no/such/file.ulanziDeckProfile");
        QVERIFY(!r.ok());
        QVERIFY(r.error.contains("open"));
        QTemporaryFile f;
        QVERIFY(f.open());
        Pkg p;
        p.pages["a"] = {{"0_0", act("page.next")}};
        f.write(p.zip());
        f.flush();
        const auto ok = imp().fromFile(f.fileName());
        QVERIFY2(ok.ok(), qPrintable(ok.error));
        QCOMPARE(ok.pages, 1);
    }
    void nothingUsableMeansNoProfileAtAll()
    {
        Pkg p; // lists a page that has no manifest
        p.list = {"ghost"};
        p.pages["other"] = {{"0_0", act("page.next")}};
        const auto r = run(p);
        QVERIFY(!r.ok());
        QVERIFY(r.profile.pages.isEmpty());
        Pkg q;
        q.top = QJsonObject{{"Pages", QJsonObject{{"Pages", QJsonArray()}}}};
        QVERIFY(!run(q).ok());
        Pkg w;
        w.top = QJsonObject{{"Pages", QJsonArray{"a"}}};
        QVERIFY(!run(w).ok());
    }
};

QTEST_MAIN(TstStudioImport)
#include "tst_studioimport.moc"
