// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The profiles that ship with the system (data/presets), checked as data: they must load, make sense and fit the deck.
#include "presetstore.h"
#include "themeicon.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QtTest>
#include <functional>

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
        QCOMPARE(ids, (QStringList{"default", "notifications", "obs", "obs-clips", "obs-setups", "obs-studio-mode"}));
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
                    for (const KeyFace &f : k.looks) { // the other looks too
                        bool anyLook = false;
                        for (const QString &n : themeIconNames(f.iconPath))
                            anyLook |= available.contains(n);
                        QVERIFY2(anyLook || f.iconPath.isEmpty(), qPrintable(QString("%1/%2 key %3 look (%4): no such icon in Breeze").arg(i.id, page.id).arg(k.index).arg(f.iconPath)));
                    }
                }
        }
    }

    // --- the everyday preset -----------------------------------------------------------------
    void theDefaultHasSeveralPagesThatCycle()
    {
        const DeckProfile p = load("default");
        QVERIFY(p.pages.size() >= 5); // the Home page and at least four of the things it leads to
        QVERIFY(p.wrap);
        QCOMPARE(p.start, QString("home"));
        QCOMPARE(p.pages[0].id, QString("home")); // the first page too: the one shown first and the one Next wraps to
        QVERIFY(!p.pages[0].folder);
        QSet<QString> ids;
        int folders = 0;
        for (const DeckPage &page : p.pages) {
            QVERIFY2(!ids.contains(page.id), qPrintable(page.id));
            ids.insert(page.id);
            QVERIFY2(!page.name.isEmpty(), qPrintable(page.id));
            const DeckKeySpec *next = keyAt(page, 13);
            if (page.folder) { // opened from Home, left with Back: Next and Prev skip it, so the big cell is a way back
                ++folders;
                QVERIFY2(next && next->nav && next->nav->op == NavAction::Back, qPrintable(page.id + ": the big cell of a folder goes back"));
                const DeckKeySpec *back = keyAt(page, 10);
                QVERIFY2(back && back->nav && back->nav->op == NavAction::Back, qPrintable(page.id + ": key 11 of a folder goes back"));
                continue;
            }
            QVERIFY2(next && next->nav && next->nav->op == NavAction::Next, qPrintable(page.id + ": the big cell turns the page"));
            if (page.id == QLatin1String("home"))
                continue;
            QVERIFY2(page.keys.size() >= 9, qPrintable(page.id + " is nearly empty"));
            const DeckKeySpec *home = keyAt(page, 10);
            QVERIFY2(home && home->nav && home->nav->op == NavAction::Goto && home->nav->page == QLatin1String("home"), qPrintable(page.id + ": key 11 goes to Home"));
            QCOMPARE(home->text, QString("Home"));
        }
        QVERIFY2(folders >= 1, "the other ready-made profiles are on Home as folders");
    }
    // The main screen: one key for each of the other pages, with a name and a picture of its own, and nothing else on it that could be missed.
    // The groups are pages one goes to; the other ready-made profiles are folders, opened from Home and left with Back.
    void theHomePageLeadsToEveryOtherPageAndOnlyToThem()
    {
        const DeckProfile p = load("default");
        const DeckPage &home = p.pages[0];
        QHash<QString, bool> folderOf;
        for (int i = 1; i < p.pages.size(); ++i)
            folderOf.insert(p.pages[i].id, p.pages[i].folder);
        QSet<QString> targets, labels;
        for (const DeckKeySpec &k : home.keys) {
            if (k.index == 13)
                continue; // the big cell turns the page like everywhere else
            QVERIFY2(k.nav && (k.nav->op == NavAction::Goto || k.nav->op == NavAction::Folder), qPrintable(QString("home key %1 opens a page").arg(k.index)));
            QVERIFY2(folderOf.contains(k.nav->page), qPrintable(k.nav->page + " is not a page"));
            QVERIFY2(!targets.contains(k.nav->page), qPrintable(k.nav->page + " has two keys"));
            QCOMPARE(k.nav->op == NavAction::Folder, folderOf.value(k.nav->page)); // a folder is opened as one, anything else is gone to
            targets.insert(k.nav->page);
            QVERIFY2(!k.text.isEmpty() && k.text.size() <= 12 && !labels.contains(k.text), qPrintable(k.text));
            labels.insert(k.text);
            QVERIFY2(isThemeIcon(k.iconPath), qPrintable(k.text + ": " + k.iconPath));
            QVERIFY2(k.index < 13, qPrintable(k.text));
        }
        QSet<QString> others;
        for (int i = 1; i < p.pages.size(); ++i)
            others.insert(p.pages[i].id);
        QCOMPARE(targets, others); // every page can be reached from Home, and Home leads nowhere that does not exist
        for (int i = 1; i < p.pages.size(); ++i)
            if (!p.pages[i].folder) // the groups are named as the page is; a folder's key is shorter than its page's name
                QVERIFY2(labels.contains(p.pages[i].name), qPrintable(p.pages[i].name));
    }
    // The demo is the other ready-made profiles, kept in step with them: each folder holds the keys of its profile, as they are, except the
    // two cells that lead back (key 11 and the big cell), which the folder needs for itself.
    // The OBS ones are left out on purpose (see the next test): they are chosen from the list of ready-made profiles.
    void theFoldersOnHomeHoldTheOtherProfilesKeyForKey()
    {
        const QHash<QString, QString> folderOfPreset{{"notifications", "notes"}};
        QStringList others; // every ready-made profile that is neither this one nor an OBS one is a folder on Home
        for (const PresetInfo &i : PresetStore{{QStringLiteral(KDECK_SOURCE_PRESETS)}}.list())
            if (i.id != QLatin1String("default") && !i.id.startsWith(QLatin1String("obs")))
                others << i.id;
        others.sort();
        QStringList wanted = folderOfPreset.keys();
        wanted.sort();
        QCOMPARE(others, wanted); // so a new profile has to be put on Home, or named in the OBS rule below on purpose
        auto keysOf = [](const QString &file, const QString &page) {
            QJsonObject out;
            QFile f(QStringLiteral(KDECK_SOURCE_PRESETS "/") + file + QStringLiteral(".json"));
            if (!f.open(QIODevice::ReadOnly))
                return out; // an empty answer, which the caller refuses
            const QJsonArray pages = QJsonDocument::fromJson(f.readAll()).object().value("pages").toArray();
            for (const QJsonValue &pv : pages)
                if (page.isEmpty() || pv.toObject().value("id").toString() == page)
                    for (const QJsonValue &kv : pv.toObject().value("keys").toArray()) {
                        const QJsonObject k = kv.toObject();
                        const int index = k.value("index").toInt();
                        if (index != 10 && index != 13)
                            out.insert(QString::number(index), k);
                    }
            return out;
        };
        for (auto it = folderOfPreset.constBegin(); it != folderOfPreset.constEnd(); ++it) {
            const QJsonObject own = keysOf(it.key(), QString()), inDemo = keysOf(QStringLiteral("default"), it.value());
            QVERIFY2(!own.isEmpty(), qPrintable(it.key()));
            QVERIFY2(own == inDemo, qPrintable(it.key() + ": the folder on Home differs from the profile"));
        }
    }
    // What a new installation shows is this profile (the daemon loads it the first time it runs). A key that controls OBS makes the daemon look
    // for OBS on the address it has by default, again and again, on every machine: so nothing here controls OBS.
    void theProfileANewInstallationShowsNeverControlsObs()
    {
        const DeckProfile p = load("default");
        for (const DeckPage &page : p.pages)
            for (const DeckKeySpec &k : page.keys) {
                const QString where = page.id + " key " + QString::number(k.index);
                QVERIFY2(!k.action || k.action->type != Action::Obs, qPrintable(where));
                QVERIFY2(!k.longPress.action || k.longPress.action->type != Action::Obs, qPrintable(where));
                QVERIFY2(!k.doublePress.action || k.doublePress.action->type != Action::Obs, qPrintable(where));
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

    // --- the OBS preset ----------------------------------------------------------------------------
    // Made to work on a fresh OBS Studio: the first scene is called "Scene", the inputs "Mic/Aux" and "Desktop Audio".
    void everyKeyOfTheObsPresetControlsObs()
    {
        const DeckProfile p = load("obs");
        QCOMPARE(p.pages.size(), 1);
        QSet<QString> ops;
        for (const DeckKeySpec &k : p.pages[0].keys) {
            QVERIFY2(k.action && k.action->type == Action::Obs, qPrintable(QString("key %1").arg(k.index)));
            QVERIFY(k.action->isValid());
            ops.insert(Action::obsOpName(k.action->obsOp) + QStringLiteral(":") + k.action->target);
        }
        QCOMPARE(ops.size(), int(p.pages[0].keys.size())); // each key does something of its own
        for (const char *want : {"record:", "stream:", "virtualcam:", "studiomode:", "scene:Scene", "mute:Mic/Aux", "mute:Desktop Audio"})
            QVERIFY2(ops.contains(QString::fromLatin1(want)), want);
    }
    // Every OBS preset (the name begins with "obs"): a key that does something OBS has a state for shows it with a second look; a momentary one
    // (save the replay, a screenshot, the Studio Mode transition) has none. Each is a page of keys that all control OBS.
    static QStringList obsPresets()
    {
        QStringList ids;
        for (const PresetInfo &i : PresetStore{{QStringLiteral(KDECK_SOURCE_PRESETS)}}.list())
            if (i.id.startsWith(QLatin1String("obs")))
                ids << i.id;
        return ids;
    }
    void thereAreSeveralObsPresetsForThePersonToChooseFrom()
    {
        QVERIFY2(obsPresets().size() >= 4, qPrintable(obsPresets().join(',')));
        QSet<QString> names;
        for (const QString &id : obsPresets()) {
            const DeckProfile p = load(id);
            QVERIFY2(!p.name.isEmpty() && !names.contains(p.name), qPrintable(id)); // a name of its own, to tell it apart in the chooser
            names.insert(p.name);
        }
    }
    void everyKeyOfEveryObsPresetControlsObsAndEachDoesSomethingOfItsOwn()
    {
        for (const QString &id : obsPresets()) {
            const DeckProfile p = load(id);
            QCOMPARE(p.pages.size(), 1);
            QSet<QString> ops;
            for (const DeckKeySpec &k : p.pages[0].keys) {
                QVERIFY2(k.action && k.action->type == Action::Obs && k.action->isValid(), qPrintable(QString("%1 key %2").arg(id).arg(k.index)));
                ops.insert(Action::obsOpName(k.action->obsOp) + QStringLiteral(":") + k.action->target + QStringLiteral("@") + k.action->obsScene);
            }
            QVERIFY2(ops.size() == int(p.pages[0].keys.size()), qPrintable(id));
        }
    }
    void theObsPresetsTogetherUseEveryKindOfObsAction()
    {
        QSet<int> ops;
        for (const QString &id : obsPresets()) {
            const DeckProfile p = load(id);
            for (const DeckKeySpec &k : p.pages[0].keys)
                ops.insert(int(k.action->obsOp));
        }
        for (int op : {Action::ObsRecord, Action::ObsStream, Action::ObsVirtualCam, Action::ObsStudioMode, Action::ObsScene, Action::ObsMute,
                       Action::ObsReplayBuffer, Action::ObsSaveReplay, Action::ObsTransition, Action::ObsSceneTransition, Action::ObsPreviewScene,
                       Action::ObsScreenshot, Action::ObsSceneCollection, Action::ObsProfile, Action::ObsSource})
            QVERIFY2(ops.contains(op), qPrintable(Action::obsOpName(Action::ObsOp(op)))); // each has a key in some preset
    }
    void theObsPresetsShowWhatObsIsDoingOnTheKeysThatHaveAState()
    {
        for (const QString &id : obsPresets()) {
            const DeckProfile p = load(id);
            for (const DeckKeySpec &k : p.pages[0].keys) {
                const QString where = QString("%1 key %2 (%3)").arg(id).arg(k.index).arg(k.text);
                QVERIFY2(!k.cycle, qPrintable(where));
                if (!Action::obsShowsState(k.action->obsOp)) {
                    QVERIFY2(k.lookCount() == 1, qPrintable(where + ": a momentary action has no state to show"));
                    continue;
                }
                QVERIFY2(k.lookCount() == 2, qPrintable(where)); // off and on
                // The on look is the key itself with a badge over it (its own words and picture are kept), and the badge is the one that means
                // what the action is: red flashing for recording and streaming, amber flashing for the replay buffer, red when muted or on air,
                // green for the preview scene, blue ON for a mode that is on and blue IN USE for the chosen collection, profile or transition. Only what is running flashes.
                QVERIFY2(k.looks[0].text.isEmpty() && k.looks[0].iconPath.isEmpty(), qPrintable(where + ": the badge goes on the key's own face"));
                static const QHash<Action::ObsOp, QString> badges{
                    {Action::ObsRecord, "rec"},        {Action::ObsStream, "live"},       {Action::ObsReplayBuffer, "buffer"},
                    {Action::ObsVirtualCam, "on"},     {Action::ObsStudioMode, "on"},     {Action::ObsMute, "muted"},
                    {Action::ObsScene, "live"},        {Action::ObsPreviewScene, "preview"}, {Action::ObsSource, "on"},
                    {Action::ObsSceneTransition, "inuse"}, {Action::ObsSceneCollection, "inuse"}, {Action::ObsProfile, "inuse"}};
                QVERIFY2(badges.contains(k.action->obsOp), qPrintable(where + ": no badge is chosen for this action"));
                QCOMPARE(k.looks[0].badge, badges.value(k.action->obsOp));
                const bool running = k.action->obsOp == Action::ObsRecord || k.action->obsOp == Action::ObsStream || k.action->obsOp == Action::ObsReplayBuffer;
                QVERIFY2(k.looks[0].blink == running, qPrintable(where + ": only what is running flashes"));
            }
        }
    }
    void theObsPresetsHoldNoConnectionAndNoSecret()
    {
        for (const QString &id : obsPresets()) {
            QFile f(QStringLiteral(KDECK_SOURCE_PRESETS "/") + id + QStringLiteral(".json"));
            QVERIFY(f.open(QIODevice::ReadOnly));
            // no FIELD anywhere is a host, a port or a password (the description may say the word: it tells the person to enter them)
            std::function<void(const QJsonValue &)> walk = [&](const QJsonValue &v) {
                if (v.isArray())
                    for (const QJsonValue &x : v.toArray())
                        walk(x);
                else if (v.isObject()) {
                    const QJsonObject o = v.toObject(); // kept: iterating a temporary's begin() and end() dangles
                    for (auto it = o.begin(); it != o.end(); ++it) {
                        for (const char *field : {"password", "host", "port", "secret", "token", "url"})
                            QVERIFY2(it.key().toLower() != QLatin1String(field), qPrintable(it.key()));
                        walk(it.value());
                    }
                }
            };
            walk(QJsonDocument::fromJson(f.readAll()).object());
            QFile g(QStringLiteral(KDECK_SOURCE_PRESETS "/") + id + QStringLiteral(".json"));
            QVERIFY(g.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(g.readAll());
            QVERIFY(!text.contains("4455"));
            QVERIFY(!text.contains("127.0.0.1"));
    
        }
    }
};

QTEST_GUILESS_MAIN(TstPresets)
#include "tst_presets.moc"
