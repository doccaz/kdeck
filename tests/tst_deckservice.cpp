// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckservice.h"
#include "deckworld.h"

#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

namespace {

QByteArray readFile(const QString &p)
{
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void writeRaw(const QString &p, const QByteArray &d)
{
    QFile f(p);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(d);
}
// What the written brightness packets say, in order.
QStringList brightnesses(const QList<QByteArray> &written)
{
    QStringList b;
    for (const auto &r : written)
        if (cmdOf(r) == D200::SetBrightness)
            b << QString::fromLatin1(r.mid(8, 3).split('\0').first());
    return b;
}


DeckKeySpec textKey(int index, const QString &text)
{
    DeckKeySpec k;
    k.index = index;
    k.text = text;
    return k;
}
DeckKeySpec navKey(int index, NavAction::Op op, const QString &page = {}, const QString &text = {})
{
    DeckKeySpec k;
    k.index = index;
    k.text = text;
    NavAction n;
    n.op = op;
    n.page = page;
    k.nav = n;
    return k;
}
NavAction navAction(NavAction::Op op, const QString &page = {})
{
    NavAction n;
    n.op = op;
    n.page = page;
    return n;
}
// Three pages a, b, c; each shows its own letter on key 0.
DeckProfile threePages()
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
        DeckPage page;
        page.id = id;
        page.keys = {textKey(0, id.toUpper())};
        p.pages.append(page);
    }
    p.start = QStringLiteral("a");
    return p;
}
// Four pages a b c d, and three rules: kdenlive shows page c, a Jira tab in firefox shows page d, dolphin shows page b.
DeckProfile fourPagesWithRules()
{
    DeckProfile p = threePages();
    DeckPage d;
    d.id = QStringLiteral("d");
    d.keys = {textKey(0, QStringLiteral("D"))};
    p.pages.append(d);
    p.apps = {{"org.kde.kdenlive", {}, "c"}, {"firefox", "Jira", "d"}, {"org.kde.dolphin", {}, "b"}};
    return p;
}

// Three pages with two rules: kdenlive shows page c, a Jira tab in firefox shows page b.
DeckProfile withRules()
{
    DeckProfile p = threePages();
    p.apps = {{"org.kde.kdenlive", {}, "c"}, {"firefox", "Jira", "b"}};
    return p;
}
int uploads(const QList<QByteArray> &written)
{
    int n = 0;
    for (const auto &r : written)
        if (cmdOf(r) == D200::SetButtons || cmdOf(r) == D200::PartialUpdateButtons) // a full page or only what changed
            ++n;
    return n;
}

// Two pages whose first rows show different pictures, one in each of the five columns, so that going from a to b is a wipe of five
// steps. `dir` holds the pictures.
DeckProfile pagesWithPictures(const QString &dir)
{
    auto icon = [&](int n) {
        const QString path = QStringLiteral("%1/p%2.png").arg(dir).arg(n);
        if (!QFile::exists(path)) {
            QImage img(196, 196, QImage::Format_RGB32);
            img.fill(QColor::fromHsv((n * 41) % 360, 200, 60 + (n * 13) % 120));
            img.save(path);
        }
        return path;
    };
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    int n = 0;
    for (const QString &id : {QStringLiteral("a"), QStringLiteral("b")}) {
        DeckPage page;
        page.id = id;
        for (int i = 0; i < 5; ++i) {
            DeckKeySpec k;
            k.index = i;
            k.iconPath = icon(n++);
            page.keys.append(k);
        }
        p.pages.append(page);
    }
    p.start = QStringLiteral("a");
    p.feedback.transitionMs = 30;
    return p;
}
// pagesWithPictures with looks on keys 2 and 3 of page a: key 2 has two more (pictures 20 and 21), key 3 one more (picture 22).
DeckProfile profileWithLooks(const QString &dir)
{
    DeckProfile p = pagesWithPictures(dir);
    auto icon = [&](int n) {
        const QString path = QStringLiteral("%1/l%2.png").arg(dir).arg(n);
        if (!QFile::exists(path)) {
            QImage img(196, 196, QImage::Format_RGB32);
            img.fill(QColor::fromHsv((n * 67) % 360, 220, 150));
            img.save(path);
        }
        return path;
    };
    p.pages[0].keys[2].looks = {{{}, icon(20)}, {{}, icon(21)}};
    p.pages[0].keys[2].cycle = true;
    p.pages[0].keys[3].looks = {{{}, icon(22)}};
    // a key on page b too
    p.pages[1].keys[2].looks = {{{}, icon(23)}};
    return p;
}
// The picture file name key `index` of `page` has when it shows look `look`.
QString nameOfLook(const DeckProfile &p, const QString &page, int index, int look)
{
    DeckSettings s = p.settingsFor(page);
    for (DeckKeySpec &k : s.page)
        if (k.index == index)
            k = k.shownAs(look);
    for (const auto &k : DeckStore::toPageKeys(s).keys)
        if (k.index == index)
            return k.iconName;
    return {};
}

// The picture file name each of the first five keys has on the page the service shows now.
QMap<int, QString> pictureNames(const DeckService &s)
{
    QMap<int, QString> out;
    for (const auto &k : DeckStore::toPageKeys(s.settings()).keys)
        if (k.index < 5)
            out.insert(k.index, k.iconName);
    return out;
}
QMap<int, QString> firstRow(const QMap<int, QString> &shown)
{
    QMap<int, QString> out;
    for (int i = 0; i < 5; ++i)
        out.insert(i, shown.value(i));
    return out;
}

// A service on a saved profile with rules and a short debounce.
struct Rig {
    QTemporaryDir dir;
    World w;
    std::unique_ptr<DeckService> s;
    explicit Rig(const DeckProfile &p = withRules())
    {
        DeckStore::saveProfile(dir.filePath("deck.json"), p);
        s = std::make_unique<DeckService>(w.hooks(), dir.filePath("deck.json"));
        s->setWindowDelay(5);
        s->start();
    }
    void focus(const QString &desktopFile, const QString &caption = {}, const QString &cls = {})
    {
        s->windowChanged(desktopFile, cls.isEmpty() ? desktopFile : cls, caption);
        QTest::qWait(40);
    }
};

// Page a: key 2 has a look that flashes a recording badge, key 3 one with a steady badge, key 4 none; page b has no looks at all.
DeckProfile profileWithBadges(const QString &iconDir)
{
    QImage img(196, 196, QImage::Format_RGB32);
    img.fill(QColor("#224466"));
    img.save(iconDir + "/k.png");
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    DeckPage a, b;
    a.id = "a";
    b.id = "b";
    auto key = [&](int index, const QString &text) {
        DeckKeySpec k;
        k.index = index;
        k.text = text;
        k.iconPath = iconDir + "/k.png";
        return k;
    };
    DeckKeySpec flashing = key(2, "Rec"), steady = key(3, "On");
    KeyFace flash, hold;
    flash.badge = "rec";
    flash.blink = true;
    hold.badge = "on";
    flashing.looks = {flash};
    steady.looks = {hold};
    a.keys = {flashing, steady, key(4, "Plain")};
    b.keys = {textKey(0, "B")};
    p.pages = {a, b};
    p.start = "a";
    return p;
}
// What the flash tests share: a rig with a deck connected, the badge profile, and the file name key 2 has without its badge.
struct Flash {
    QTemporaryDir icons;
    std::unique_ptr<Rig> r;
    FakeD200 *f = nullptr;
    QString plain; // the file name of key 2 as it is without its badge
    Flash()
    {
        r = std::make_unique<Rig>(profileWithBadges(icons.path()));
        r->s->setFlashInterval(3600 * 1000);
        r->w.paths = {"/dev/hidraw15"};
        r->s->manager()->scanNow();
        f = r->w.last();
        plain = uploadedKeys(f->written, D200::SetButtons).first().value(2);
        f->written.clear();
    }
    QList<QMap<int, QString>> partials() const { return uploadedKeys(f->written, D200::PartialUpdateButtons); }
};
} // namespace

class TstDeckService : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<DeckManager::State>();
        qRegisterMetaType<D200::ButtonEvent>();
    }

    // --- transitions and press feedback --------------------------------------------------------------
    void aPageKeyBringsTheNewPageInColumnByColumn()
    {
        QTemporaryDir icons;
        Rig r(pagesWithPictures(icons.path()));
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        QVERIFY(r.s->navigate(navAction(NavAction::Next)));
        QCOMPARE(uploads(f->written), 1); // the first column at once
        QTRY_COMPARE_WITH_TIMEOUT(uploads(f->written), 5, 3000);
        QCOMPARE(firstRow(deckShows(f->written)), pictureNames(*r.s));
    }
    void aSwitchToTheApplicationsPageIsAWipeToo()
    {
        QTemporaryDir icons;
        DeckProfile p = pagesWithPictures(icons.path());
        p.apps = {{"firefox", {}, "b"}};
        Rig r(p);
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        r.focus("firefox");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QTRY_COMPARE_WITH_TIMEOUT(uploads(f->written), 5, 3000);
        QCOMPARE(firstRow(deckShows(f->written)), pictureNames(*r.s));
        f->written.clear();
        r.focus("org.kde.kate"); // and back
        QCOMPARE(r.s->currentPage(), QString("a"));
        QTRY_COMPARE_WITH_TIMEOUT(uploads(f->written), 5, 3000);
        QCOMPARE(firstRow(deckShows(f->written)), pictureNames(*r.s));
    }
    void anEditOfTheProfileIsOnTheDeckAtOnce()
    {
        QTemporaryDir icons;
        Rig r(pagesWithPictures(icons.path()));
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        DeckProfile p = pagesWithPictures(icons.path());
        for (int i = 0; i < 5; ++i)
            p.pages[0].keys[i].iconPath = p.pages[1].keys[i].iconPath; // page a now looks like page b
        QVERIFY(r.s->updateProfile(p));
        QCOMPARE(uploads(f->written), 1);
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons)[0].keys(), (QList<int>{0, 1, 2, 3, 4}));
        QTest::qWait(300);
        QCOMPARE(uploads(f->written), 1);
    }
    void aReloadOfTheFileIsOnTheDeckAtOnce()
    {
        QTemporaryDir icons;
        Rig r(pagesWithPictures(icons.path()));
        r.s->setReloadDelay(10);
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        DeckProfile p = pagesWithPictures(icons.path());
        for (int i = 0; i < 5; ++i)
            p.pages[0].keys[i].iconPath = p.pages[1].keys[i].iconPath;
        QVERIFY(DeckStore::saveProfile(r.dir.filePath("deck.json"), p)); // somebody edits the file by hand
        QTRY_COMPARE_WITH_TIMEOUT(uploads(f->written), 1, 3000);
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons)[0].keys(), (QList<int>{0, 1, 2, 3, 4}));
        QTest::qWait(300);
        QCOMPARE(uploads(f->written), 1);
    }
    void theFeedbackSettingsAreSavedAndChangingThemUploadsNothing()
    {
        QTemporaryDir icons;
        Rig r(pagesWithPictures(icons.path()));
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        DeckSettings s = r.s->settings();
        QVERIFY(s.feedback.transition == Feedback::TransitionWipe); // on by default
        s.feedback.transition = Feedback::TransitionNone;
        s.feedback.press = Feedback::PressNone;
        s.feedback.transitionMs = 200;
        QVERIFY(r.s->updateSettings(s));
        QVERIFY(f->written.isEmpty());
        QVERIFY(r.s->settings().feedback == s.feedback);
        const auto saved = DeckStore::loadProfile(r.dir.filePath("deck.json"));
        QVERIFY(saved.ok());
        QVERIFY(saved.profile.feedback == s.feedback);
        // and the next page key is one upload, with no wipe and no highlight
        QVERIFY(r.s->navigate(navAction(NavAction::Next)));
        QCOMPARE(uploads(f->written), 1);
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons)[0].keys(), (QList<int>{0, 1, 2, 3, 4}));
        QTest::qWait(300);
        QCOMPARE(uploads(f->written), 1);
    }

    // --- the folders come back with the page when an application's rule lets go ---------------------------
    void backStillWorksAfterAnApplicationsPageIsLeft()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b"))); // a -> b, a folder
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("c"));
        r.focus("org.kde.kate"); // no rule: back to where the person was
        QCOMPARE(r.s->currentPage(), QString("b"));
        QVERIFY(r.s->navigate(navAction(NavAction::Back)));
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(!r.s->navigate(navAction(NavAction::Back)));
    }
    void aFolderOpenedInsideTheApplicationsPageIsNotTakenHome()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b")));
        r.focus("org.kde.kdenlive"); // page c
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "d"))); // a folder inside the application's page
        QCOMPARE(r.s->currentPage(), QString("d"));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QVERIFY(r.s->navigate(navAction(NavAction::Back)));
        QCOMPARE(r.s->currentPage(), QString("a")); // the home's folder, not the one from page c
        QVERIFY(!r.s->navigate(navAction(NavAction::Back)));
    }
    void goingFromOneRuleToAnotherKeepsTheFirstHome()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b")));
        r.focus("org.kde.kdenlive"); // c
        r.focus("firefox", "Jira board"); // d: another rule, the home is still the page before the first
        QCOMPARE(r.s->currentPage(), QString("d"));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QVERIFY(r.s->navigate(navAction(NavAction::Back)));
        QCOMPARE(r.s->currentPage(), QString("a"));
    }
    void aRuleWhosePageIsTheOneAlreadyShownStillGivesBackItsFolders()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b")));
        r.focus("org.kde.dolphin"); // its rule shows page b, which is already there
        QCOMPARE(r.s->currentPage(), QString("b"));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QVERIFY(r.s->navigate(navAction(NavAction::Back)));
        QCOMPARE(r.s->currentPage(), QString("a"));
    }
    void aRulePageShownByHandAndNotInAFolderIsNotWhereLeavingGoesBackTo()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Goto, "b"))); // by hand, and it is the page of the dolphin rule
        r.focus("org.kde.dolphin");
        QCOMPARE(r.s->currentPage(), QString("b"));
        r.focus("org.kde.kate"); // no rule: not stranded on the application's page
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(!r.s->appRuleActive());
    }
    void aHomePageThatWasDeletedMeanwhileGoesToTheStartPage()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b")));
        r.focus("org.kde.kdenlive");
        DeckProfile p = fourPagesWithRules();
        p.pages.removeAt(1); // page b goes
        p.apps.removeLast(); // and so does the dolphin rule, which pointed at it
        QVERIFY(r.s->updateProfile(p));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(!r.s->navigate(navAction(NavAction::Back)));
    }
    void foldersThatWereDeletedMeanwhileAreSkippedOnTheWayBack()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b")));
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "d"))); // a -> b -> d
        r.focus("org.kde.kdenlive");
        DeckProfile p = fourPagesWithRules();
        p.pages.removeAt(1); // page b goes while the rule is in force
        p.apps.removeLast(); // with the dolphin rule that pointed at it
        QVERIFY(r.s->updateProfile(p));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("d"));
        QVERIFY(r.s->navigate(navAction(NavAction::Back)));
        QCOMPARE(r.s->currentPage(), QString("a")); // b is not there to go back to
        QVERIFY(!r.s->navigate(navAction(NavAction::Back)));
    }
    void leavingARuleIsStillOnePageChangeAndTheFoldersAreRememberedOnlyOnce()
    {
        Rig r(fourPagesWithRules());
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b")));
        r.focus("org.kde.kdenlive");
        QSignalSpy page(r.s.get(), &DeckService::currentPageChanged);
        r.focus("org.kde.kate");
        QCOMPARE(page.count(), 1);
        // a second round: the folder the person is in now is remembered afresh
        QVERIFY(r.s->navigate(navAction(NavAction::Back))); // a
        r.focus("org.kde.kdenlive");
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(!r.s->navigate(navAction(NavAction::Back)));
    }

    // --- several looks on one key ---------------------------------------------------------------------------------
    void aLookIsShownByRedrawingOnlyThatKey()
    {
        QTemporaryDir icons;
        const DeckProfile prof = profileWithLooks(icons.path());
        Rig r(prof);
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        QSignalSpy spy(r.s.get(), &DeckService::keyLookChanged);
        QVERIFY(r.s->setKeyLook("a", 2, 1));
        const auto sent = uploadedKeys(f->written, D200::PartialUpdateButtons);
        QCOMPARE(sent.size(), 1);
        QCOMPARE(sent[0].keys(), (QList<int>{2}));
        QCOMPARE(sent[0][2], nameOfLook(prof, "a", 2, 1));
        QCOMPARE(r.s->keyLook("a", 2), 1);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy[0][0].toString(), QString("a"));
        QCOMPARE(spy[0][1].toInt(), 2);
        QCOMPARE(spy[0][2].toInt(), 1);
        QVERIFY(r.s->setKeyLook("a", 2, 2));
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons).last()[2], nameOfLook(prof, "a", 2, 2));
        QVERIFY(r.s->setKeyLook("a", 2, 0)); // back to its own look
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons).last()[2], nameOfLook(prof, "a", 2, 0));
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons).size(), 3); // nothing but those three redraws
        QTest::qWait(200);
        QCOMPARE(uploadedKeys(f->written, D200::PartialUpdateButtons).size(), 3); // and never a wipe
    }
    // --- badges that flash --------------------------------------------------------------------------------------------------------
    // The flash is a runtime phase kept by the service and put into what the manager is given: it is never in the settings, the profile, a signal or
    // a bus property. The tests drive the ticks themselves (the timer's interval is made too long to fire) and read what went to the fake deck.
    void aKeyOnAFlashingLookFlashesItsBadgeAndNothingElseDoes()
    {
        Flash x;
        QVERIFY(!x.r->s->flashing());
        QVERIFY(x.r->s->setKeyLook("a", 2, 1));
        QVERIFY(x.r->s->flashing());
        QVERIFY(x.r->s->badgeLit()); // it starts lit: the badge is there at once
        QCOMPARE(x.partials().size(), 1);
        const QString lit = x.partials().last().value(2);
        QVERIFY(!lit.isEmpty() && lit != x.plain); // the badge is in the picture
        for (int i = 0; i < 6; ++i) {
            x.f->written.clear();
            x.r->s->tickFlash();
            QCOMPARE(x.r->s->badgeLit(), i % 2 == 1);
            QCOMPARE(x.partials().size(), 1);
            QCOMPARE(x.partials()[0].keys(), (QList<int>{2})); // only the key that flashes is sent
            QCOMPARE(x.partials()[0].value(2), i % 2 == 0 ? x.plain : lit); // dark is the key as it is, lit is the key with its badge
        }
    }
    void aTickIsNotAChangeAnyoneIsToldAbout()
    {
        Flash x;
        QVERIFY(x.r->s->setKeyLook("a", 2, 1));
        const DeckSettings before = x.r->s->settings();
        const DeckProfile profile = x.r->s->profile();
        QSignalSpy settings(x.r->s.get(), &DeckService::settingsChanged), looks(x.r->s.get(), &DeckService::keyLookChanged),
            profileChanged(x.r->s.get(), &DeckService::profileChanged), page(x.r->s.get(), &DeckService::currentPageChanged);
        for (int i = 0; i < 6; ++i)
            x.r->s->tickFlash();
        QCOMPARE(settings.count(), 0);
        QCOMPARE(looks.count(), 0);
        QCOMPARE(profileChanged.count(), 0);
        QCOMPARE(page.count(), 0);
        QVERIFY(x.r->s->settings() == before);
        QVERIFY(x.r->s->profile() == profile);
        QCOMPARE(x.r->s->keyLook("a", 2), 1);
    }
    void aSteadyBadgeAndAKeyWithNoBadgeDoNotMakeTheDeckFlash()
    {
        Flash x;
        QVERIFY(x.r->s->setKeyLook("a", 3, 1)); // a badge that stays lit
        QCOMPARE(x.partials().size(), 1);       // drawn once
        QVERIFY(!x.r->s->flashing());
        x.f->written.clear();
        x.r->s->tickFlash(); // nothing is flashing: nothing to do
        QCOMPARE(x.partials().size(), 0);
        QVERIFY(x.r->s->badgeLit());
    }
    void theFlashStopsWhereItsLookStopsAndStartsLitWhenItComesBack()
    {
        Flash x;
        QVERIFY(x.r->s->setKeyLook("a", 2, 1));
        x.r->s->tickFlash(); // dark
        QVERIFY(!x.r->s->badgeLit());
        QVERIFY(x.r->s->setKeyLook("a", 2, 0)); // the look goes: the flash stops, and the key is its own face
        QVERIFY(!x.r->s->flashing());
        QCOMPARE(x.partials().last().value(2), x.plain);
        QVERIFY(x.r->s->setKeyLook("a", 2, 1)); // and when it comes back it starts lit, not where it left off
        QVERIFY(x.r->s->flashing() && x.r->s->badgeLit());
        // another page has nothing that flashes: the timer stops there, and the page we come back to starts lit
        x.r->s->tickFlash();
        QVERIFY(!x.r->s->badgeLit());
        QVERIFY(x.r->s->navigate(navAction(NavAction::Goto, "b")));
        QVERIFY(!x.r->s->flashing());
        QVERIFY(x.r->s->navigate(navAction(NavAction::Goto, "a")));
        QVERIFY(x.r->s->flashing() && x.r->s->badgeLit());
    }
    void theFlashFollowsTheDeckBeingThere()
    {
        Flash x;
        QVERIFY(x.r->s->setKeyLook("a", 2, 1));
        QVERIFY(x.r->s->flashing());
        x.f->unplug(); // nothing to flash on
        QTRY_VERIFY(!x.r->s->flashing());
        x.r->w.paths = {"/dev/hidraw15"};
        x.r->s->manager()->scanNow(); // and it is back, with the look as it was
        QTRY_VERIFY(x.r->s->flashing());
        QVERIFY(x.r->s->badgeLit());
    }
    void aTickWaitsWhileAKeyIsHeldDown()
    {
        Flash x;
        QVERIFY(x.r->s->setKeyLook("a", 2, 1));
        x.f->inject(keyReport(4, true)); // a key is held: its highlight is on the deck
        x.f->written.clear();
        x.r->s->tickFlash(); // would put the page back over the highlight
        QCOMPARE(x.partials().size(), 0);
        QVERIFY(x.r->s->badgeLit()); // and the phase is where it was: the next tick tries again
        x.f->inject(keyReport(4, false));
        QTest::qWait(400); // the highlight is let go
        x.r->s->tickFlash();
        QVERIFY(!x.r->s->badgeLit());
        QCOMPARE(x.partials().size() >= 1, true);
    }

    void sayingTheSameLookAgainDoesNothing()
    {
        QTemporaryDir icons;
        Rig r(profileWithLooks(icons.path()));
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        QVERIFY(r.s->setKeyLook("a", 2, 1));
        f->written.clear();
        QSignalSpy spy(r.s.get(), &DeckService::keyLookChanged);
        QVERIFY(r.s->setKeyLook("a", 2, 1));
        QVERIFY(f->written.isEmpty());
        QCOMPARE(spy.count(), 0);
    }
    void aLookThatCannotExistIsRefusedAndChangesNothing()
    {
        QTemporaryDir icons;
        Rig r(profileWithLooks(icons.path()));
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        QSignalSpy spy(r.s.get(), &DeckService::keyLookChanged);
        QVERIFY(!r.s->setKeyLook("nope", 2, 1));  // no such page
        QVERIFY(!r.s->setKeyLook("a", 7, 1));     // no such key
        QVERIFY(!r.s->setKeyLook("a", 0, 1));     // a key without looks
        QVERIFY(!r.s->setKeyLook("a", 0, 0));     // not even to say it has its own look
        QVERIFY(!r.s->setKeyLook("a", 2, 3));     // key 2 has looks 0..2
        QVERIFY(!r.s->setKeyLook("a", 2, -1));
        QVERIFY(!r.s->setKeyLook("a", 99, 0));
        QVERIFY(f->written.isEmpty());
        QCOMPARE(spy.count(), 0);
        QCOMPARE(r.s->keyLook("a", 2), 0);
        QCOMPARE(r.s->keyLook("nope", 2), 0); // asking about what is not there is look 1
    }
    void aKeyAdvancesThroughItsLooksAndWrapsRound()
    {
        QTemporaryDir icons;
        Rig r(profileWithLooks(icons.path()));
        QVERIFY(r.s->advanceKeyLook("a", 2)); // 0 -> 1
        QVERIFY(r.s->advanceKeyLook("a", 2)); // 1 -> 2
        QCOMPARE(r.s->keyLook("a", 2), 2);
        QVERIFY(r.s->advanceKeyLook("a", 2)); // 2 -> 0
        QCOMPARE(r.s->keyLook("a", 2), 0);
        QVERIFY(!r.s->advanceKeyLook("a", 0)); // nothing to advance to
        QVERIFY(r.s->advanceKeyLook("a", 3));
        QVERIFY(r.s->advanceKeyLook("a", 3)); // two looks: back and forth
        QCOMPARE(r.s->keyLook("a", 3), 0);
    }
    // What a script reads from the daemon and writes back must never carry a look as the key's own face.
    void theSettingsAreTheKeysOwnLooksAndWritingThemBackKeepsEverything()
    {
        QTemporaryDir icons;
        const DeckProfile prof = profileWithLooks(icons.path());
        Rig r(prof);
        QVERIFY(r.s->setKeyLook("a", 2, 2));
        QVERIFY(r.s->setKeyLook("a", 3, 1));
        const DeckSettings seen = r.s->settings(); // what D-Bus Settings serialises
        QCOMPARE(seen.page[2].iconPath, prof.pages[0].keys[2].iconPath); // key 2's own picture, not look 3
        QCOMPARE(seen.page[2].looks.size(), 2);
        QVERIFY(seen.page[2].cycle);
        DeckSettings changed = seen; // a script: read, change the brightness, write
        changed.brightness = 33;
        QVERIFY(r.s->updateSettings(changed));
        const auto saved = DeckStore::loadProfile(r.dir.filePath("deck.json"));
        QVERIFY(saved.ok());
        QCOMPARE(saved.profile.brightness, 33);
        QCOMPARE(saved.profile.pages[0].keys[2].iconPath, prof.pages[0].keys[2].iconPath);
        QCOMPARE(saved.profile.pages[0].keys[2].looks.size(), 2);
        QVERIFY(saved.profile.pages[0].keys[2].cycle);
        QCOMPARE(saved.profile.pages[0].keys[3].iconPath, prof.pages[0].keys[3].iconPath);
        // the looks are still the ones that were showing
        QCOMPARE(r.s->keyLook("a", 2), 2);
        QCOMPARE(r.s->keyLook("a", 3), 1);
    }
    void aLookIsNotWrittenToTheFile()
    {
        QTemporaryDir icons;
        Rig r(profileWithLooks(icons.path()));
        QVERIFY(r.s->setKeyLook("a", 2, 1));
        QVERIFY(r.s->setBrightness(40)); // something that does write the file
        const QByteArray file = readFile(r.dir.filePath("deck.json"));
        QVERIFY(!file.contains("keyLook") && !file.contains("\"look\""));
    }
    void aLookOnAPageThatIsNotShowingIsKeptAndShownWhenThePageComes()
    {
        QTemporaryDir icons;
        const DeckProfile prof = profileWithLooks(icons.path());
        Rig r(prof);
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        QVERIFY(r.s->setKeyLook("b", 2, 1)); // page b is not showing
        QVERIFY(f->written.isEmpty());       // nothing to draw
        QVERIFY(r.s->navigate(navAction(NavAction::Next)));
        QTRY_COMPARE_WITH_TIMEOUT(uploads(f->written), 5, 3000);
        QCOMPARE(deckShows(f->written)[2], nameOfLook(prof, "b", 2, 1));
    }
    void aLookIsKeptWhileTheKeyIsLeftAloneAndWhenAnotherThingIsEdited()
    {
        QTemporaryDir icons;
        const DeckProfile prof = profileWithLooks(icons.path());
        Rig r(prof);
        QVERIFY(r.s->setKeyLook("a", 2, 2));
        DeckProfile edited = prof;
        edited.brightness = 20;
        edited.pages[0].keys[0].iconPath = prof.pages[0].keys[1].iconPath; // another key of the page changes
        QVERIFY(r.s->updateProfile(edited));
        QCOMPARE(r.s->keyLook("a", 2), 2);
        QVERIFY(r.s->navigate(navAction(NavAction::Next)));
        QVERIFY(r.s->navigate(navAction(NavAction::Prev)));
        QCOMPARE(r.s->keyLook("a", 2), 2); // and across a trip to another page
    }
    void aLookIsForgottenWhenItsKeyIsEditedOrIsNotThatKeyAnymore()
    {
        QTemporaryDir icons;
        const DeckProfile prof = profileWithLooks(icons.path());
        Rig r(prof);
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        QVERIFY(r.s->setKeyLook("a", 2, 2));
        // its looks are edited: the look number means something else now
        DeckProfile edited = prof;
        edited.pages[0].keys[2].looks = {{{}, edited.pages[0].keys[3].looks[0].iconPath}};
        f->written.clear();
        QVERIFY(r.s->updateProfile(edited));
        QCOMPARE(r.s->keyLook("a", 2), 0);
        QCOMPARE(deckShows(f->written)[2], nameOfLook(edited, "a", 2, 0)); // back on the key's own look, drawn
        // only a look's picture is changed, the number of looks stays: look 2 is not the same look any more
        QVERIFY(r.s->setKeyLook("a", 2, 1));
        DeckProfile retouched = edited;
        retouched.pages[0].keys[2].looks[0].iconPath = prof.pages[0].keys[2].looks[1].iconPath;
        QVERIFY(r.s->updateProfile(retouched));
        QCOMPARE(r.s->keyLook("a", 2), 0);
        QVERIFY(r.s->updateProfile(edited));
        // two keys swap places (a drag in the panel): the look does not follow to the key that is there now
        QVERIFY(r.s->setKeyLook("a", 3, 1));
        DeckProfile swapped = edited;
        std::swap(swapped.pages[0].keys[2], swapped.pages[0].keys[3]);
        swapped.pages[0].keys[2].index = 2;
        swapped.pages[0].keys[3].index = 3;
        QVERIFY(r.s->updateProfile(swapped));
        QCOMPARE(r.s->keyLook("a", 3), 0); // key 3 is now the one that used to be key 2
        QCOMPARE(r.s->keyLook("a", 2), 0);
    }
    void aLookIsForgottenWithItsPage()
    {
        QTemporaryDir icons;
        const DeckProfile prof = profileWithLooks(icons.path());
        Rig r(prof);
        QVERIFY(r.s->setKeyLook("b", 2, 1));
        DeckProfile without = prof;
        without.pages.removeAt(1);
        QVERIFY(r.s->updateProfile(without));
        QVERIFY(r.s->updateProfile(prof)); // the page comes back, as a new page
        QCOMPARE(r.s->keyLook("b", 2), 0);
    }

    // --- start -------------------------------------------------------------------
    void withoutAFileTheDefaultsGoToTheDevice()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QCOMPARE(s.settings().brightness, 86);
        QCOMPARE(brightnesses(w.last()->written), QStringList{"86"});
        QVERIFY(!QFile::exists(d.filePath("deck.json"))); // nothing is written until something changes
        QVERIFY(s.lastError().isEmpty());
    }
    void startCreatesTheDirectory()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("a/b/deck.json"));
        s.start();
        QVERIFY(QDir(d.filePath("a/b")).exists());
    }
    void theFileIsLoadedAndSentToTheDevice()
    {
        QTemporaryDir d;
        DeckSettings f;
        f.brightness = 40;
        f.page = {{0, "Mute", {}}};
        QVERIFY(DeckStore::save(d.filePath("deck.json"), f));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QVERIFY(s.settings() == f);
        QCOMPARE(brightnesses(w.last()->written), QStringList{"40"});
        QVERIFY(commands(w.last()->written).contains(D200::SetButtons));
    }
    void aBrokenFileStartsWithDefaultsAndIsLeftAlone()
    {
        QTemporaryDir d;
        writeRaw(d.filePath("deck.json"), "{broken");
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        QSignalSpy err(&s, &DeckService::errorOccurred);
        s.start();
        QCOMPARE(err.count(), 1);
        QVERIFY(err[0][0].toString().contains("deck.json"));
        QVERIFY(!s.lastError().isEmpty());
        QCOMPARE(s.settings().brightness, 86);
        QCOMPARE(s.manager()->state(), DeckManager::Connected); // the daemon still works
        QCOMPARE(readFile(d.filePath("deck.json")), QByteArray("{broken"));
    }
    void overwritingABrokenFileKeepsACopy()
    {
        QTemporaryDir d;
        writeRaw(d.filePath("deck.json"), "{broken");
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        DeckSettings n;
        n.brightness = 20;
        QVERIFY(s.updateSettings(n));
        QCOMPARE(readFile(d.filePath("deck.json.broken")), QByteArray("{broken"));
        QVERIFY(DeckStore::loadProfile(d.filePath("deck.json")).ok());
        QVERIFY(s.lastError().isEmpty());
        // a later save does not touch the copy again
        writeRaw(d.filePath("deck.json.broken"), "kept");
        n.brightness = 21;
        QVERIFY(s.updateSettings(n));
        QCOMPARE(readFile(d.filePath("deck.json.broken")), QByteArray("kept"));
    }
    void aStaleBrokenCopyIsReplaced()
    {
        QTemporaryDir d;
        writeRaw(d.filePath("deck.json.broken"), "stale");
        writeRaw(d.filePath("deck.json"), "{new-breakage");
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        DeckSettings n;
        n.brightness = 5;
        QVERIFY(s.updateSettings(n));
        QCOMPARE(readFile(d.filePath("deck.json.broken")), QByteArray("{new-breakage"));
    }
    void startingTwiceIsHarmless()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        s.start();
        QCOMPARE(w.opens, 1);
    }


    // --- pages -----------------------------------------------------------------------------
    void aVersion1FileIsOnePageCalledMain()
    {
        QTemporaryDir d;
        DeckSettings f;
        f.page = {{0, "x", {}}};
        QVERIFY(DeckStore::save(d.filePath("deck.json"), f));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QCOMPARE(s.profile().pages.size(), 1);
        QCOMPARE(s.currentPage(), QString("main"));
        QVERIFY(s.settings() == f);
    }
    // --- first run: a ready-made profile instead of an empty deck ------------------------------------
    void withNoFileTheFirstRunProfileIsShownButNotSaved()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        const DeckProfile preset = threePages();
        QVERIFY(s.setFirstRunProfile(preset));
        s.start();
        QVERIFY(s.profile() == preset);
        QCOMPARE(s.currentPage(), QString("a"));
        QCOMPARE(s.settings().page[0].text, QString("A"));
        QCOMPARE(uploads(w.last()->written), 1); // the deck shows it
        QVERIFY(!QFile::exists(d.filePath("deck.json"))); // but nothing is written until the user changes something
    }
    // Whatever is built before start() (the part that talks to OBS decides from the profile whether to connect) learns of the pages
    // that start() reads, with the signal that announces any change of the pages.
    void startingAnnouncesTheProfileItLoadedOnce()
    {
        QTemporaryDir d;
        World w;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        DeckService s(w.hooks(), d.filePath("deck.json"));
        QSignalSpy profile(&s, &DeckService::profileChanged);
        s.start();
        QCOMPARE(profile.count(), 1);
        QVERIFY(s.profile() == threePages()); // and it is already the loaded one when the signal is received
        s.start(); // again: nothing new
        QCOMPARE(profile.count(), 1);
    }
    void startingAnnouncesTheFirstRunProfileToo()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        QVERIFY(s.setFirstRunProfile(threePages()));
        QSignalSpy profile(&s, &DeckService::profileChanged);
        s.start();
        QCOMPARE(profile.count(), 1);
    }
    void startingWithNothingToLoadOrAFileThatCannotBeReadAnnouncesNothing()
    {
        QTemporaryDir d;
        World w;
        DeckService none(w.hooks(), d.filePath("none/deck.json"));
        QSignalSpy a(&none, &DeckService::profileChanged);
        none.start();
        QCOMPARE(a.count(), 0); // no file and no first-run profile: the defaults stay, and they are nothing new
        QFile f(d.filePath("broken.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ not json");
        f.close();
        DeckService broken(w.hooks(), d.filePath("broken.json"));
        QSignalSpy b(&broken, &DeckService::profileChanged);
        broken.start();
        QCOMPARE(b.count(), 0);
    }
    void theFirstChangeSavesTheWholePreset()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setFirstRunProfile(threePages());
        s.start();
        QVERIFY(s.setBrightness(20));
        const auto saved = DeckStore::loadProfile(d.filePath("deck.json"));
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        QCOMPARE(saved.profile.pages.size(), 3);
        QCOMPARE(saved.profile.brightness, 20);
    }
    void anExistingFileAlwaysWinsOverTheFirstRunProfile()
    {
        QTemporaryDir d;
        DeckProfile mine = DeckStore::defaultProfile();
        mine.pages[0].keys = {textKey(2, "Mine")};
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), mine));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setFirstRunProfile(threePages());
        s.start();
        QVERIFY(s.profile() == mine);
    }
    void aBrokenFileDoesNotCountAsFirstRun()
    {
        QTemporaryDir d;
        writeRaw(d.filePath("deck.json"), "{broken");
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setFirstRunProfile(threePages());
        s.start();
        QVERIFY(s.profile() == DeckStore::defaultProfile()); // they had a file; do not replace it by surprise
        QVERIFY(!s.lastError().isEmpty());
    }
    void anInvalidFirstRunProfileIsRefused()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        DeckProfile none;
        QVERIFY(!s.setFirstRunProfile(none));
        DeckProfile dangling = threePages();
        dangling.pages[0].keys.append(navKey(5, NavAction::Goto, "ghost"));
        QVERIFY(!s.setFirstRunProfile(dangling));
        s.start();
        QVERIFY(s.profile() == DeckStore::defaultProfile());
    }
    void noFileMeansTheDefaultProfile()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QVERIFY(s.profile() == DeckStore::defaultProfile());
        QCOMPARE(s.currentPage(), QString("main"));
    }
    void theStartPageIsWhatTheDeviceShows()
    {
        QTemporaryDir d;
        DeckProfile p = threePages();
        p.start = "b";
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), p));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QCOMPARE(s.currentPage(), QString("b"));
        QCOMPARE(s.settings().page[0].text, QString("B"));
        QCOMPARE(uploads(w.last()->written), 1);
    }
    void navigatingSwitchesThePageOnTheDeviceWithoutTouchingTheFile()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        const QByteArray before = readFile(d.filePath("deck.json"));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        w.last()->written.clear();
        QSignalSpy page(&s, &DeckService::currentPageChanged);
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        QSignalSpy profile(&s, &DeckService::profileChanged);
        QVERIFY(s.navigate(navAction(NavAction::Next)));
        QCOMPARE(s.currentPage(), QString("b"));
        QCOMPARE(s.settings().page[0].text, QString("B"));
        QCOMPARE(uploads(w.last()->written), 1);
        QCOMPARE(page.count(), 1);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(profile.count(), 0); // the profile itself did not change
        QCOMPARE(readFile(d.filePath("deck.json")), before);
        QTest::qWait(400); // and the file watcher has nothing to react to
        QCOMPARE(readFile(d.filePath("deck.json")), before);
        QCOMPARE(uploads(w.last()->written), 1);
    }
    // --- per-application pages ----------------------------------------------------------------------
    // --- per-application pages (Rig is defined above) ---
    void aWindowWithARuleShowsItsPageAndLeavingGoesBack()
    {
        Rig r;
        QCOMPARE(r.s->currentPage(), QString("a"));
        r.focus("org.kde.kdenlive", "Project");
        QCOMPARE(r.s->currentPage(), QString("c"));
        QVERIFY(r.s->appRuleActive());
        r.focus("org.kde.kate", "x");
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(!r.s->appRuleActive());
    }
    void leavingGoesBackToThePageThePersonChose()
    {
        Rig r;
        QVERIFY(r.s->navigate(navAction(NavAction::Next))); // by hand, to b
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("c"));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("b"));
    }
    void aWindowWithoutARuleLeavesThePageAloneWhenNoRuleWasInForce()
    {
        Rig r;
        QVERIFY(r.s->navigate(navAction(NavAction::Next)));
        r.focus("org.kde.kate");
        r.focus("org.kde.dolphin");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QVERIFY(!r.s->appRuleActive());
    }
    void titleChangesInsideTheSameRuleDoNotUndoAPageChosenByHand()
    {
        Rig r;
        r.focus("firefox", "Jira board", "firefox");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QVERIFY(r.s->navigate(navAction(NavAction::Next))); // inside the application's pages, to c
        r.focus("firefox", "Jira ticket PROJ-12", "firefox"); // the title changed, the rule is the same
        QCOMPARE(r.s->currentPage(), QString("c"));
        r.focus("firefox", "News", "firefox"); // no longer Jira: no rule, so back
        QCOMPARE(r.s->currentPage(), QString("a"));
    }
    void movingFromOneRuleToAnotherKeepsTheOriginalHome()
    {
        Rig r;
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("c"));
        r.focus("firefox", "Jira");
        QCOMPARE(r.s->currentPage(), QString("b"));
        QCOMPARE(r.s->homePage(), QString("a"));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("a"));
    }
    void windowsThatReportNothingOrBelongToTheDesktopChangeNothing()
    {
        Rig r;
        r.focus("org.kde.kdenlive");
        r.s->windowChanged({}, {}, {}); // lock screen, task switcher
        QTest::qWait(40);
        QCOMPARE(r.s->currentPage(), QString("c"));
        for (const char *shell : {"org.kde.plasmashell", "org.kde.krunner", "org.kde.kcmshell6", "org.kde.systemsettings"}) {
            r.focus(shell, "x");
            QCOMPARE(r.s->currentPage(), QString("c"));
        }
        QVERIFY(DeckService::ignoresWindow("", "kcmshell6")); // by class too
        QVERIFY(!DeckService::ignoresWindow("org.kde.kate", "kate"));
        QVERIFY(!DeckService::ignoresWindow({}, {}));
    }
    void windowsReportedInQuickSuccessionAreDebounced()
    {
        Rig r;
        r.s->setWindowDelay(80);
        QSignalSpy pages(r.s.get(), &DeckService::currentPageChanged);
        r.s->windowChanged("org.kde.kdenlive", "org.kde.kdenlive", ""); // Alt-Tab passes through these
        QTest::qWait(20);
        r.s->windowChanged("org.kde.kate", "kate", "");
        QTest::qWait(20);
        QCOMPARE(pages.count(), 0); // still waiting
        QTest::qWait(150);
        QCOMPARE(pages.count(), 0); // and where it settled has no rule and none was in force
        QCOMPARE(r.s->currentPage(), QString("a"));
        r.s->windowChanged("org.kde.kate", "kate", "");
        r.s->windowChanged("org.kde.kdenlive", "org.kde.kdenlive", "");
        QTest::qWait(200);
        QCOMPARE(pages.count(), 1);
        QCOMPARE(r.s->currentPage(), QString("c"));
    }
    void removingTheRuleOfTheFocusedWindowGoesHome()
    {
        Rig r;
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("c"));
        DeckProfile p = withRules();
        p.apps = {{"firefox", "Jira", "b"}};
        QVERIFY(r.s->updateProfile(p));
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(!r.s->appRuleActive());
    }
    void changingThePageOfTheRuleOfTheFocusedWindowMovesThere()
    {
        Rig r;
        r.focus("org.kde.kdenlive");
        DeckProfile p = withRules();
        p.apps[0].page = "b";
        QVERIFY(r.s->updateProfile(p));
        QCOMPARE(r.s->currentPage(), QString("b"));
        QCOMPARE(r.s->homePage(), QString("a"));
    }
    void addingARuleForTheFocusedWindowAppliesAtOnce()
    {
        DeckProfile none = threePages();
        Rig r(none);
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("a"));
        QVERIFY(r.s->updateProfile(withRules()));
        QCOMPARE(r.s->currentPage(), QString("c"));
    }
    void ifTheHomePageIsDeletedTheStartPageIsUsed()
    {
        Rig r;
        QVERIFY(r.s->navigate(navAction(NavAction::Next))); // home = b
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("c"));
        DeckProfile p = withRules();
        p.pages.removeAt(1); // b
        p.apps = {{"org.kde.kdenlive", {}, "c"}};
        QVERIFY(r.s->updateProfile(p));
        r.focus("org.kde.kate");
        QCOMPARE(r.s->currentPage(), QString("a"));
    }
    void switchingBecauseOfAWindowForgetsFoldersAndNeverWritesTheFile()
    {
        DeckProfile p = withRules();
        p.pages[0].keys.append(navKey(1, NavAction::Folder, "b", "Open b"));
        Rig r(p);
        const QByteArray before = readFile(r.dir.filePath("deck.json"));
        QVERIFY(r.s->navigate(navAction(NavAction::Folder, "b"))); // a folder
        r.focus("org.kde.kdenlive");
        QCOMPARE(r.s->currentPage(), QString("c"));
        QVERIFY(r.s->navigate(navAction(NavAction::Back)) == false); // no folder to go back from: a goto left none
        r.focus("org.kde.kate");
        QTest::qWait(400);
        QCOMPARE(readFile(r.dir.filePath("deck.json")), before);
    }
    void windowReportsBeforeTheServiceRunsAreIgnored()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), withRules()));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setWindowDelay(5);
        QVERIFY(s.updateProfile(withRules())); // the rules are known, the service has not been started
        QCOMPARE(s.profile().apps.size(), 2);
        s.windowChanged("org.kde.kdenlive", "org.kde.kdenlive", "");
        QTest::qWait(40);
        QVERIFY(!s.appRuleActive());
        QCOMPARE(s.currentPage(), QString("a"));
    }
    void stoppingTheServiceDropsAWindowReportThatIsStillWaiting()
    {
        Rig r;
        r.s->setWindowDelay(60);
        r.s->windowChanged("org.kde.kdenlive", "org.kde.kdenlive", "");
        r.s->stop();
        QTest::qWait(150);
        QVERIFY(!r.s->appRuleActive());
        QCOMPARE(r.s->currentPage(), QString("a"));
    }
    void aPageSwitchBecauseOfAWindowReachesTheDevice()
    {
        Rig r;
        r.w.paths = {"/dev/hidraw15"};
        r.s->manager()->scanNow();
        auto *f = r.w.last();
        f->written.clear();
        r.focus("org.kde.kdenlive");
        QCOMPARE(uploads(f->written), 1);
        r.s->windowChanged("org.kde.kate", "kate", "");
        QTest::qWait(40);
        QCOMPARE(uploads(f->written), 2);
    }
    void navigationThatGoesNowhereDoesNothing()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        w.last()->written.clear();
        QSignalSpy page(&s, &DeckService::currentPageChanged);
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        QVERIFY(!s.navigate(navAction(NavAction::Prev))); // already on the first page
        QVERIFY(!s.navigate(navAction(NavAction::Back)));
        QVERIFY(!s.navigate(navAction(NavAction::Goto, "nope")));
        QCOMPARE(page.count(), 0);
        QCOMPARE(changed.count(), 0);
        QVERIFY(w.last()->written.isEmpty());
    }
    void aPageWithTheSameLabelsButOtherActionsChangesBindingsNotTheScreen()
    {
        QTemporaryDir d;
        DeckProfile p = threePages();
        Action act;
        act.type = Action::Keys;
        act.keys = {30};
        p.pages[1].keys = p.pages[0].keys; // same label on key 0
        p.pages[1].keys[0].action = act;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), p));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        w.last()->written.clear();
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        QVERIFY(s.navigate(navAction(NavAction::Next)));
        QCOMPARE(uploads(w.last()->written), 0); // the display already shows this
        QCOMPARE(changed.count(), 1);            // but what the keys do changed
        QVERIFY(s.settings().page[0].action.has_value());
    }
    void foldersAndBackWorkThroughTheService()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QVERIFY(s.navigate(navAction(NavAction::Folder, "c")));
        QCOMPARE(s.currentPage(), QString("c"));
        QVERIFY(s.navigate(navAction(NavAction::Back)));
        QCOMPARE(s.currentPage(), QString("a"));
    }
    void anUpdateEditsOnlyTheCurrentPage()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        s.navigate(navAction(NavAction::Next)); // page b
        DeckSettings v = s.settings();
        v.brightness = 20;
        v.page = {textKey(2, "New")};
        QString err;
        QVERIFY2(s.updateSettings(v, &err), qPrintable(err));
        const auto saved = DeckStore::loadProfile(d.filePath("deck.json"));
        QVERIFY2(saved.ok(), qPrintable(saved.error));
        QCOMPARE(saved.profile.brightness, 20);
        QCOMPARE(saved.profile.pages[1].keys.size(), 1);
        QCOMPARE(saved.profile.pages[1].keys[0].text, QString("New"));
        QCOMPARE(saved.profile.pages[0].keys[0].text, QString("A")); // untouched
        QCOMPARE(saved.profile.pages[2].keys[0].text, QString("C"));
        QCOMPARE(s.currentPage(), QString("b")); // and we are still on it
        QVERIFY(s.settings() == v);
    }
    void brightnessAppliesToEveryPage()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QVERIFY(s.setBrightness(30));
        s.navigate(navAction(NavAction::Next));
        QCOMPARE(s.settings().brightness, 30);
        QCOMPARE(s.profile().brightness, 30);
    }
    void updateProfileValidatesSavesAndAnnounces()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        w.last()->written.clear(); // what the connection itself sent (the large cell's picture) is not under test
        QSignalSpy profile(&s, &DeckService::profileChanged);
        QSignalSpy changed(&s, &DeckService::settingsChanged);

        DeckProfile bad = threePages();
        bad.pages[0].keys.append(navKey(5, NavAction::Goto, "ghost"));
        QString err;
        QVERIFY(!s.updateProfile(bad, &err));
        QVERIFY(err.contains("ghost"));
        QVERIFY(!QFile::exists(d.filePath("deck.json")));
        QCOMPARE(profile.count(), 0);

        const DeckProfile good = threePages();
        QVERIFY2(s.updateProfile(good, &err), qPrintable(err));
        QVERIFY(s.profile() == good);
        QCOMPARE(profile.count(), 1);
        QCOMPARE(changed.count(), 1);
        QVERIFY(DeckStore::loadProfile(d.filePath("deck.json")).profile == good);
        QCOMPARE(uploads(w.last()->written), 1);

        QVERIFY(s.updateProfile(good)); // identical: nothing more
        QCOMPARE(profile.count(), 1);
    }
    void editingAnotherPageChangesTheProfileButNotWhatTheDeviceShows()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        w.last()->written.clear();
        QSignalSpy profile(&s, &DeckService::profileChanged);
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        QSignalSpy page(&s, &DeckService::currentPageChanged);
        DeckProfile p = threePages();
        p.pages[2].keys[0].text = "Sea"; // page c; we are on a
        QVERIFY(s.updateProfile(p));
        QCOMPARE(profile.count(), 1);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(page.count(), 0);
        QCOMPARE(uploads(w.last()->written), 0);
    }
    void ourOwnSaveIsNotAnnouncedAgainWhenTheWatcherSeesIt()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QSignalSpy profile(&s, &DeckService::profileChanged);
        QVERIFY(s.updateProfile(threePages()));
        QTest::qWait(300);
        QCOMPARE(profile.count(), 1);
    }
    // --- the large cell ------------------------------------------------------------------------------
    void theLargeCellModeIsSavedAndReachesTheDevice()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        w.last()->written.clear();
        DeckProfile p = s.profile();
        p.largeCell = D200::SmallWindow::Background;
        QVERIFY(s.updateProfile(p));
        QCOMPARE(smallWindows(w.last()->written).size(), 1);
        QVERIFY(smallWindows(w.last()->written).first().startsWith("2|"));
        QCOMPARE(int(DeckStore::loadProfile(d.filePath("deck.json")).profile.largeCell), int(D200::SmallWindow::Background));
    }
    void updatingTheViewKeepsTheLargeCellModeItCarries()
    {
        QTemporaryDir d;
        DeckProfile p = threePages();
        p.largeCell = D200::SmallWindow::Stats;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), p));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QCOMPARE(int(s.settings().largeCell), int(D200::SmallWindow::Stats)); // the view carries it
        DeckSettings v = s.settings();
        v.brightness = 33;
        QVERIFY(s.updateSettings(v)); // as D-Bus SetSettings does with the file's version 1 form
        QCOMPARE(int(s.profile().largeCell), int(D200::SmallWindow::Stats));
        v.largeCell = D200::SmallWindow::Clock;
        QVERIFY(s.updateSettings(v));
        QCOMPARE(int(s.profile().largeCell), int(D200::SmallWindow::Clock));
        QCOMPARE(int(DeckStore::loadProfile(d.filePath("deck.json")).profile.largeCell), int(D200::SmallWindow::Clock));
    }
    void brightnessAndPageChangesLeaveTheLargeCellAlone()
    {
        QTemporaryDir d;
        DeckProfile p = threePages();
        p.largeCell = D200::SmallWindow::Background;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), p));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QVERIFY(s.setBrightness(10));
        s.navigate(navAction(NavAction::Next));
        QCOMPARE(int(s.profile().largeCell), int(D200::SmallWindow::Background));
        QCOMPARE(int(s.settings().largeCell), int(D200::SmallWindow::Background));
    }
    void aProfileWithoutPagesIsRejected()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        DeckProfile none;
        QString err;
        QVERIFY(!s.updateProfile(none, &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(s.profile() == DeckStore::defaultProfile());
    }
    void anEditToTheCurrentPagesOwnFileEntryKeepsThePosition()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        s.navigate(navAction(NavAction::Next)); // b
        DeckProfile edited = threePages();
        edited.pages[1].keys[0].text = "Bee";
        QSignalSpy profile(&s, &DeckService::profileChanged);
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), edited)); // as another process would
        QVERIFY(profile.wait(2000));
        QCOMPARE(s.currentPage(), QString("b"));
        QCOMPARE(s.settings().page[0].text, QString("Bee"));
    }
    void anEditThatRemovesTheCurrentPageGoesToTheStartPage()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        s.navigate(navAction(NavAction::Goto, "c"));
        DeckProfile edited = threePages();
        edited.pages.removeLast();
        QSignalSpy page(&s, &DeckService::currentPageChanged);
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), edited));
        QVERIFY(page.wait(2000));
        QCOMPARE(s.currentPage(), QString("a"));
    }
    void aReplugShowsTheCurrentPageNotTheFirst()
    {
        QTemporaryDir d;
        QVERIFY(DeckStore::saveProfile(d.filePath("deck.json"), threePages()));
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        s.navigate(navAction(NavAction::Goto, "c"));
        w.last()->unplug();
        w.paths = {};
        s.manager()->scanNow();
        w.paths = {"/dev/hidraw15"};
        s.manager()->scanNow();
        QCOMPARE(s.manager()->state(), DeckManager::Connected);
        QCOMPARE(uploads(w.last()->written), 1);
        QCOMPARE(s.manager()->settings().page[0].text, QString("C"));
        QCOMPARE(s.currentPage(), QString("c"));
    }
    void navigatingBeforeStartIsHarmless()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        QVERIFY(!s.navigate(navAction(NavAction::Next)));
    }

    // --- updates ---------------------------------------------------------------------
    void anUpdateIsSavedSentAndAnnounced()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        DeckSettings n;
        n.brightness = 20;
        n.page = {{1, "Cam", {}}};
        QString err;
        QVERIFY2(s.updateSettings(n, &err), qPrintable(err));
        QCOMPARE(changed.count(), 1);
        QVERIFY(s.settings() == n);
        {
            const auto saved = DeckStore::loadProfile(d.filePath("deck.json"));
            QVERIFY(saved.ok() && saved.profile.settingsFor(saved.profile.start) == n);
        }
        QCOMPARE(brightnesses(w.last()->written), (QStringList{"86", "20"}));
    }
    void anIdenticalUpdateDoesNothing()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        QVERIFY(s.updateSettings(s.settings()));
        QCOMPARE(changed.count(), 0);
        QVERIFY(!QFile::exists(d.filePath("deck.json")));
    }
    void anInvalidUpdateIsRefusedWholesale()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        const int writes = int(w.last()->written.size());
        DeckSettings bad;
        bad.brightness = 101;
        QString err;
        QVERIFY(!s.updateSettings(bad, &err));
        QVERIFY(!err.isEmpty());
        bad.brightness = 50;
        bad.page = {{1, "a", {}}, {1, "b", {}}}; // duplicate key
        QVERIFY(!s.updateSettings(bad));
        bad.page = {{13, {}, "/x.png"}}; // the large cell takes a label, not a key icon
        QVERIFY(!s.updateSettings(bad));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(s.settings().brightness, 86);
        QCOMPARE(int(w.last()->written.size()), writes);
        QVERIFY(!QFile::exists(d.filePath("deck.json")));
    }
    void setBrightnessValidatesAndPersists()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QVERIFY(!s.setBrightness(-1));
        QVERIFY(!s.setBrightness(101));
        QVERIFY(s.setBrightness(35));
        QCOMPARE(DeckStore::loadProfile(d.filePath("deck.json")).profile.brightness, 35);
        QCOMPARE(brightnesses(w.last()->written), (QStringList{"86", "35"}));
        QVERIFY(s.setBrightness(0));
        QVERIFY(s.setBrightness(100));
    }
    void anUnwritableFileIsReportedAndNothingChanges()
    {
        World w;
        DeckService s(w.hooks(), "/proc/nonexistent/deck.json");
        s.start();
        DeckSettings n;
        n.brightness = 10;
        QString err;
        QVERIFY(!s.updateSettings(n, &err));
        QVERIFY(!err.isEmpty());
        QCOMPARE(s.settings().brightness, 86);
    }

    // --- following the file -----------------------------------------------------------
    void anExternalEditIsAppliedToTheDevice()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        DeckSettings e;
        e.brightness = 33;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), e)); // as another process would
        QTRY_COMPARE(s.settings().brightness, 33);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(brightnesses(w.last()->written), (QStringList{"86", "33"}));
    }
    void ourOwnSavesDoNotEcho()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QSignalSpy changed(&s, &DeckService::settingsChanged);
        QVERIFY(s.setBrightness(25));
        QTest::qWait(200);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(brightnesses(w.last()->written), (QStringList{"86", "25"}));
    }
    void severalExternalEditsInARowAreAllSeen()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        for (int b : {10, 20, 30}) {
            DeckSettings e;
            e.brightness = b;
            QVERIFY(DeckStore::save(d.filePath("deck.json"), e)); // atomic replace each time
            QTRY_COMPARE(s.settings().brightness, b);
        }
        QCOMPARE(brightnesses(w.last()->written), (QStringList{"86", "10", "20", "30"}));
    }
    void aFileCreatedLaterIsPickedUp()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("sub/deck.json"));
        s.setReloadDelay(20);
        s.start();
        DeckSettings e;
        e.brightness = 44;
        QVERIFY(DeckStore::save(d.filePath("sub/deck.json"), e));
        QTRY_COMPARE(s.settings().brightness, 44);
    }
    void anInvalidExternalEditKeepsTheCurrentSettings()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QVERIFY(s.setBrightness(50));
        QSignalSpy err(&s, &DeckService::errorOccurred);
        const int writes = int(w.last()->written.size());
        writeRaw(d.filePath("deck.json"), R"({"version":1,"brightness":900})");
        QTRY_COMPARE(err.count(), 1);
        QCOMPARE(s.settings().brightness, 50);
        QCOMPARE(int(w.last()->written.size()), writes);
        QVERIFY(!s.lastError().isEmpty());
        // fixing the file clears the error and applies it
        DeckSettings e;
        e.brightness = 60;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), e));
        QTRY_COMPARE(s.settings().brightness, 60);
        QVERIFY(s.lastError().isEmpty());
    }
    void theSameProblemIsReportedOnlyOnce()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QSignalSpy err(&s, &DeckService::errorOccurred);
        writeRaw(d.filePath("deck.json"), R"({"version":1,"brightness":900})");
        QTRY_COMPARE(err.count(), 1);
        writeRaw(d.filePath("deck.json"), R"({"version":1,"brightness":900})"); // touched again, same problem
        QTest::qWait(250);
        QCOMPARE(err.count(), 1);
        writeRaw(d.filePath("deck.json"), "{not json at all"); // a different problem
        QTRY_COMPARE(err.count(), 2);
    }
    void aFileBrokenWhileRunningIsAlsoBackedUpWhenOverwritten()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QVERIFY(s.setBrightness(50));
        QSignalSpy err(&s, &DeckService::errorOccurred);
        writeRaw(d.filePath("deck.json"), "{broken while running");
        QTRY_COMPARE(err.count(), 1);
        QVERIFY(s.setBrightness(51));
        QCOMPARE(readFile(d.filePath("deck.json.broken")), QByteArray("{broken while running"));
    }
    void lastErrorChangedFiresWhenTheErrorIsSetAndWhenItClears()
    {
        QTemporaryDir d;
        writeRaw(d.filePath("deck.json"), "{broken");
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        QSignalSpy le(&s, &DeckService::lastErrorChanged);
        s.start();
        QCOMPARE(le.count(), 1); // set
        DeckSettings e;
        e.brightness = 77;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), e)); // someone fixes the file
        QTRY_COMPARE(le.count(), 2); // cleared
        QVERIFY(s.lastError().isEmpty());
        QVERIFY(s.setBrightness(78));
        QCOMPARE(le.count(), 2); // nothing to clear any more
    }
    void aDeletedFileKeepsTheCurrentSettings()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        QVERIFY(s.setBrightness(42));
        QSignalSpy err(&s, &DeckService::errorOccurred);
        QVERIFY(QFile::remove(d.filePath("deck.json")));
        QTest::qWait(200);
        QCOMPARE(s.settings().brightness, 42);
        QCOMPARE(err.count(), 0);
    }
    void stopDisconnectsTheDevice()
    {
        QTemporaryDir d;
        World w;
        w.paths = {"/dev/hidraw15"};
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.start();
        QCOMPARE(s.manager()->state(), DeckManager::Connected);
        s.stop();
        QCOMPARE(s.manager()->state(), DeckManager::NoDevice);
    }
    void stoppingStopsFollowingTheFile()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        s.stop();
        DeckSettings e;
        e.brightness = 11;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), e));
        QTest::qWait(200);
        QCOMPARE(s.settings().brightness, 86);
    }
    void startAfterStopLoadsTheFileAgain()
    {
        QTemporaryDir d;
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        s.setReloadDelay(20);
        s.start();
        s.stop();
        DeckSettings e;
        e.brightness = 12;
        QVERIFY(DeckStore::save(d.filePath("deck.json"), e));
        s.start();
        QCOMPARE(s.settings().brightness, 12);
    }

    // --- forwarding ---------------------------------------------------------------------
    void managerSignalsAreForwarded()
    {
        QTemporaryDir d;
        DeckSettings f;
        f.page = {{0, "x", "/nonexistent/icon.png"}}; // makes the manager report an error on connect
        QVERIFY(DeckStore::save(d.filePath("deck.json"), f));
        World w;
        DeckService s(w.hooks(), d.filePath("deck.json"));
        QSignalSpy st(&s, &DeckService::stateChanged);
        QSignalSpy err(&s, &DeckService::errorOccurred);
        QSignalSpy keys(&s, &DeckService::buttonEvent);
        QSignalSpy info(&s, &DeckService::deviceInfoReceived);
        s.start();
        w.paths = {"/dev/hidraw15"};
        s.manager()->scanNow();
        QCOMPARE(st.count(), 1);
        QCOMPARE(err.count(), 1);
        QVERIFY(err[0][0].toString().contains("icon.png"));
        w.last()->inject(keyReport(2, true));
        QCOMPARE(keys.count(), 1);
        w.last()->inject(QByteArray(QByteArray::fromHex("7c7c0303f6030000") + "{}").leftJustified(1024, '\0', true));
        QCOMPARE(info.count(), 1);
    }
};

QTEST_MAIN(TstDeckService)
#include "tst_deckservice.moc"
