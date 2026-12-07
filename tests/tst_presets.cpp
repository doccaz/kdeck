// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The profiles that ship with the system (data/presets), checked as data: they must load, make sense and fit the deck.
#include "presetstore.h"
#include "themeicon.h"

#include <QDir>
#include <QDirIterator>
#include <QRegularExpression>
#include <QSet>
#include <QtTest>

namespace {
const DeckKeySpec *keyAt(const DeckPage &p, int index)
{
    for (const DeckKeySpec &k : p.keys)
        if (k.index == index)
            return &k;
    return nullptr;
}
} // namespace

class TstPresets : public QObject
{
    Q_OBJECT
    PresetStore store{{QStringLiteral(KDECK_SOURCE_PRESETS)}};

    DeckProfile load(const QString &id)
    {
        QString err;
        const auto p = store.load(id, &err);
        if (!p)
            qWarning("%s", qPrintable(err));
        return p.value_or(DeckProfile());
    }

private Q_SLOTS:
    void theShippedPresetsAreTheExpectedOnes()
    {
        QStringList ids;
        for (const PresetInfo &i : store.list())
            ids << i.id;
        ids.sort();
        QCOMPARE(ids, (QStringList{"default", "notifications"}));
        for (const PresetInfo &i : store.list()) {
            QVERIFY2(!i.name.isEmpty() && i.name != i.id, qPrintable(i.id)); // a real name
            QVERIFY2(i.description.size() > 20, qPrintable(i.id));
        }
    }
    void everyPresetLoadsAndRoundTrips()
    {
        for (const PresetInfo &i : store.list()) {
            const DeckProfile p = load(i.id);
            QVERIFY2(!p.pages.isEmpty(), qPrintable(i.id));
            const auto again = DeckStore::parseProfile(DeckStore::serializeProfile(p));
            QVERIFY2(again.ok(), qPrintable(i.id + ": " + again.error));
            QVERIFY(again.profile == p);
        }
    }
    void everyLabelFitsAKey()
    {
        for (const PresetInfo &i : store.list()) {
            const DeckProfile prof = load(i.id); // a named profile: never iterate a member of a temporary
            for (const DeckPage &page : prof.pages)
                for (const DeckKeySpec &k : page.keys) {
                    QVERIFY2(k.text.size() <= 12, qPrintable(QString("%1/%2 key %3: \"%4\"").arg(i.id, page.id).arg(k.index).arg(k.text)));
                    QVERIFY2(k.index != 13 || k.text.isEmpty(), "the large cell cannot show a label");
                }
        }
    }
    void noKeyHasTwoMeaningsOrNone()
    {
        for (const PresetInfo &i : store.list()) {
            const DeckProfile prof = load(i.id);
            for (const DeckPage &page : prof.pages)
                for (const DeckKeySpec &k : page.keys)
                    QVERIFY2(k.action.has_value() != k.nav.has_value(), qPrintable(QString("%1/%2 key %3").arg(i.id, page.id).arg(k.index)));
        }
    }

    // --- icons ------------------------------------------------------------------------------------
    void everyKeyButTheLargeCellHasAThemeIconAndTheLargeCellHasNone()
    {
        for (const PresetInfo &i : store.list()) {
            const DeckProfile prof = load(i.id);
            for (const DeckPage &page : prof.pages)
                for (const DeckKeySpec &k : page.keys) {
                    const QString where = QString("%1/%2 key %3").arg(i.id, page.id).arg(k.index);
                    if (k.index == 13) {
                        QVERIFY2(k.iconPath.isEmpty(), qPrintable(where + ": the large cell shows no key icon"));
                        continue;
                    }
                    QVERIFY2(isThemeIcon(k.iconPath), qPrintable(where + ": " + k.iconPath));
                    const QStringList names = themeIconNames(k.iconPath);
                    QVERIFY2(!names.isEmpty(), qPrintable(where));
                    for (const QString &n : names)
                        QVERIFY2(QRegularExpression("^[a-z0-9][a-z0-9._-]*$").match(n).hasMatch(), qPrintable(where + ": bad icon name \"" + n + "\""));
                }
        }
    }
    void noTwoKeysOnAPageShareAnIcon()
    {
        for (const PresetInfo &i : store.list()) {
            const DeckProfile prof = load(i.id);
            for (const DeckPage &page : prof.pages) {
                QSet<QString> seen;
                for (const DeckKeySpec &k : page.keys) {
                    if (k.iconPath.isEmpty())
                        continue;
                    QVERIFY2(!seen.contains(k.iconPath), qPrintable(i.id + "/" + page.id + ": " + k.iconPath));
                    seen.insert(k.iconPath);
                }
            }
        }
    }
    // Every key needs at least one name of its chain in the standard theme: a typo would otherwise leave a bare label.
    // The other names are application icons that exist only when the application is installed. Skipped without Breeze.
    void everyIconChainHasANameThatTheBreezeThemeShips()
    {
        QStringList roots;
        for (const char *r : {"/usr/share/icons/breeze", "/usr/share/icons/hicolor"})
            if (QDir(QString::fromLatin1(r)).exists())
                roots << QString::fromLatin1(r);
        if (!QDir("/usr/share/icons/breeze").exists())
            QSKIP("the Breeze icon theme is not installed here");
        QSet<QString> available;
        for (const QString &root : roots) {
            QDirIterator it(root, {"*.svg", "*.png"}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                available.insert(it.fileInfo().completeBaseName());
            }
        }
        for (const PresetInfo &i : store.list()) {
            const DeckProfile prof = load(i.id);
            for (const DeckPage &page : prof.pages)
                for (const DeckKeySpec &k : page.keys) {
                    if (k.iconPath.isEmpty())
                        continue;
                    bool any = false;
                    for (const QString &n : themeIconNames(k.iconPath))
                        any |= available.contains(n);
                    QVERIFY2(any, qPrintable(QString("%1/%2 key %3 (%4): no such icon in Breeze").arg(i.id, page.id).arg(k.index).arg(k.iconPath)));
                }
        }
    }

    // --- the everyday preset -----------------------------------------------------------------
    void theDefaultHasSeveralPagesThatCycle()
    {
        const DeckProfile p = load("default");
        QVERIFY(p.pages.size() >= 4);
        QVERIFY(p.wrap);
        QCOMPARE(p.start, p.pages[0].id);
        QSet<QString> ids;
        for (const DeckPage &page : p.pages) {
            QVERIFY2(!ids.contains(page.id), qPrintable(page.id));
            ids.insert(page.id);
            QVERIFY2(!page.name.isEmpty(), qPrintable(page.id));
            QVERIFY2(page.keys.size() >= 9, qPrintable(page.id + " is nearly empty"));
            const DeckKeySpec *next = keyAt(page, 13);
            QVERIFY2(next && next->nav && next->nav->op == NavAction::Next, qPrintable(page.id + ": the big cell turns the page"));
            const DeckKeySpec *prev = keyAt(page, 10);
            QVERIFY2(prev && prev->nav && prev->nav->op == NavAction::Prev, qPrintable(page.id + ": key 11 goes back"));
        }
    }
    void theDefaultNeverRepeatsALabelOnAPage()
    {
        const DeckProfile prof3 = load("default"); // a named profile: never iterate a member of a temporary
        for (const DeckPage &page : prof3.pages) {
            QSet<QString> seen;
            for (const DeckKeySpec &k : page.keys) {
                if (k.text.isEmpty())
                    continue;
                QVERIFY2(!seen.contains(k.text), qPrintable(page.id + ": " + k.text));
                seen.insert(k.text);
            }
        }
    }
    void theDefaultRunsPlainProgramNamesNotPathsOrShells()
    {
        int programs = 0;
        const DeckProfile prof4 = load("default"); // a named profile: never iterate a member of a temporary
        for (const DeckPage &page : prof4.pages)
            for (const DeckKeySpec &k : page.keys)
                if (k.action && k.action->type == Action::Run) {
                    ++programs;
                    QVERIFY2(!k.action->program.contains('/') && !k.action->program.contains(' ') && !k.action->program.contains(';'), qPrintable(k.action->program));
                }
        QVERIFY(programs >= 8); // a launcher page
    }
    void theDefaultCoversTheCommonThings()
    {
        // not every key, but the ones people expect to find: browsers, a file manager, a terminal, media and tab keys
        QSet<QString> texts, programs;
        QSet<QString> combos;
        const DeckProfile prof5 = load("default"); // a named profile: never iterate a member of a temporary
        for (const DeckPage &page : prof5.pages)
            for (const DeckKeySpec &k : page.keys) {
                texts.insert(k.text);
                if (k.action && k.action->type == Action::Run)
                    programs.insert(k.action->program);
                if (k.action && k.action->type == Action::Keys)
                    combos.insert(k.action->keyText());
            }
        for (const char *p : {"firefox", "dolphin", "konsole", "kate", "systemsettings", "spectacle"})
            QVERIFY2(programs.contains(QString::fromLatin1(p)), p);
        QVERIFY(programs.contains("chromium") || programs.contains("google-chrome-stable") || programs.contains("brave")); // a Chromium-family browser
        for (const char *c : {"ctrl+t", "ctrl+w", "ctrl+shift+t", "alt+left", "alt+right", "playpause", "volumeup", "volumedown", "mute", "ctrl+c", "ctrl+v", "ctrl+z", "meta+d", "meta+l"})
            QVERIFY2(combos.contains(QString::fromLatin1(c)), c);
    }

    // --- the notification test preset ----------------------------------------------------------
    void everyKeyOfTheNotificationPresetNotifies()
    {
        const DeckProfile p = load("notifications");
        QCOMPARE(p.pages.size(), 1);
        int notifying = 0;
        QSet<QString> titles;
        for (const DeckKeySpec &k : p.pages[0].keys) {
            QVERIFY2(k.action && k.action->type == Action::Notify, qPrintable(QString("key %1").arg(k.index)));
            QVERIFY(k.action->isValid());
            titles.insert(k.action->title);
            ++notifying;
        }
        QVERIFY(notifying >= 13);
        QCOMPARE(titles.size(), notifying); // each one is different, so you can tell which key was pressed
        QVERIFY(keyAt(p.pages[0], 13)); // the large cell notifies too
    }
    void theNotificationPresetCoversTheInterestingCases()
    {
        bool titleOnly = false, longBody = false, nonLatin = false, markup = false;
        const DeckProfile p = load("notifications"); // kept alive: iterating a member of a temporary would dangle
        for (const DeckKeySpec &k : p.pages[0].keys) {
            const Action &a = *k.action;
            titleOnly |= a.message.isEmpty();
            longBody |= a.message.size() > 150;
            const QString both = a.title + a.message;
            for (QChar c : both)
                nonLatin |= c.unicode() > 0x2000;
            markup |= a.title.contains('<') || a.message.contains('&');
        }
        QVERIFY(titleOnly);
        QVERIFY(longBody);
        QVERIFY(nonLatin);
        QVERIFY(markup);
    }
};

QTEST_GUILESS_MAIN(TstPresets)
#include "tst_presets.moc"
