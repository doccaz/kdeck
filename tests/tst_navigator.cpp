// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "navigator.h"

#include <QSignalSpy>
#include <QtTest>

namespace {

DeckProfile profileOf(const QStringList &ids, const QString &start = {}, bool wrap = false)
{
    DeckProfile p;
    p.wrap = wrap;
    for (const QString &id : ids) {
        DeckPage page;
        page.id = id;
        p.pages.append(page);
    }
    p.start = start.isEmpty() ? ids.first() : start;
    return p;
}

NavAction nav(NavAction::Op op, const QString &page = {})
{
    NavAction n;
    n.op = op;
    n.page = page;
    return n;
}

} // namespace

class TstNavigator : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void startsOnTheStartPage()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}, "b"));
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.stack().isEmpty());
    }
    void withoutAProfileThereIsNoPage()
    {
        Navigator n;
        QVERIFY(n.current().isEmpty());
        QVERIFY(!n.handle(nav(NavAction::Next)));
        QVERIFY(!n.handle(nav(NavAction::Goto, "a")));
    }

    // --- next / prev ---------------------------------------------------------------------
    void nextAndPrevWalkThePageOrder()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("c"));
        QVERIFY(n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("b"));
    }
    void nextAndPrevStopAtTheEnds()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        QVERIFY(!n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("a"));
        n.handle(nav(NavAction::Next));
        QVERIFY(!n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("b"));
    }
    void nextLeavesAFolder()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        n.handle(nav(NavAction::Folder, "c"));
        QCOMPARE(n.stack(), QStringList{"a"});
        QVERIFY(!n.handle(nav(NavAction::Next))); // c is last
        n.handle(nav(NavAction::Prev));
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.stack().isEmpty());
    }

    void withWrapNextAndPrevGoRoundTheEnds()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}, {}, true));
        QVERIFY(n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("c"));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("a"));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("b"));
    }
    void wrapLeavesFoldersToo()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}, {}, true));
        n.handle(nav(NavAction::Folder, "c"));
        QVERIFY(n.handle(nav(NavAction::Next))); // c -> a
        QCOMPARE(n.current(), QString("a"));
        QVERIFY(n.stack().isEmpty());
    }
    void wrapWithOnePageStaysPut()
    {
        Navigator n;
        n.setProfile(profileOf({"a"}, {}, true));
        QVERIFY(!n.handle(nav(NavAction::Next)));
        QVERIFY(!n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("a"));
    }
    void aReloadedProfileChangesTheWrapSetting()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        QVERIFY(!n.handle(nav(NavAction::Prev)));
        n.setProfile(profileOf({"a", "b"}, {}, true));
        QVERIFY(n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("b"));
    }

    // --- goto ------------------------------------------------------------------------------
    void gotoJumpsToAPage()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        QVERIFY(n.handle(nav(NavAction::Goto, "c")));
        QCOMPARE(n.current(), QString("c"));
        QVERIFY(!n.handle(nav(NavAction::Goto, "c"))); // already there
        QVERIFY(!n.handle(nav(NavAction::Goto, "zzz"))); // unknown: ignored
        QCOMPARE(n.current(), QString("c"));
    }
    void gotoForgetsTheFolders()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        n.handle(nav(NavAction::Folder, "b"));
        n.handle(nav(NavAction::Goto, "c"));
        QVERIFY(n.stack().isEmpty());
        QVERIFY(!n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("c"));
    }
    void gotoTheCurrentPageStillClearsTheStack()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        n.handle(nav(NavAction::Folder, "b"));
        QVERIFY(!n.handle(nav(NavAction::Goto, "b")));
        QVERIFY(n.stack().isEmpty());
    }

    // --- folders and back ------------------------------------------------------------------
    void folderOpensAPageAndBackReturns()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        QVERIFY(n.handle(nav(NavAction::Folder, "c")));
        QCOMPARE(n.current(), QString("c"));
        QCOMPARE(n.stack(), QStringList{"a"});
        QVERIFY(n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("a"));
        QVERIFY(n.stack().isEmpty());
    }
    void foldersNest()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        n.handle(nav(NavAction::Folder, "b"));
        n.handle(nav(NavAction::Folder, "c"));
        QCOMPARE(n.stack(), (QStringList{"a", "b"}));
        n.handle(nav(NavAction::Back));
        QCOMPARE(n.current(), QString("b"));
        n.handle(nav(NavAction::Back));
        QCOMPARE(n.current(), QString("a"));
    }
    void backAtTheTopDoesNothing()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        QVERIFY(!n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("a"));
    }
    void aFolderToTheCurrentPageOrAnUnknownOneDoesNothing()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        QVERIFY(!n.handle(nav(NavAction::Folder, "a")));
        QVERIFY(!n.handle(nav(NavAction::Folder, "nope")));
        QVERIFY(n.stack().isEmpty());
    }
    void folderDepthIsLimited()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        int moved = 0;
        for (int i = 0; i < Navigator::MaxDepth + 10; ++i)
            moved += n.handle(nav(NavAction::Folder, n.current() == "a" ? "b" : "a"));
        QCOMPARE(moved, Navigator::MaxDepth);
        QCOMPARE(n.stack().size(), Navigator::MaxDepth);
        // and it can still be unwound
        for (int i = 0; i < Navigator::MaxDepth; ++i)
            QVERIFY(n.handle(nav(NavAction::Back)));
        QVERIFY(!n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("a"));
    }

    // --- the profile changes underneath ----------------------------------------------------
    void aReloadedProfileKeepsThePageWhenItStillExists()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        n.handle(nav(NavAction::Next));
        n.setProfile(profileOf({"x", "b", "c"}, "x"));
        QCOMPARE(n.current(), QString("b"));
    }
    void aReloadedProfileWithoutThePageGoesToItsStart()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        n.handle(nav(NavAction::Folder, "c"));
        n.setProfile(profileOf({"x", "y"}, "y"));
        QCOMPARE(n.current(), QString("y"));
        QVERIFY(n.stack().isEmpty());
    }
    void reloadingDropsFoldersThatNoLongerExist()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c", "d"}));
        n.handle(nav(NavAction::Folder, "b"));
        n.handle(nav(NavAction::Folder, "c"));
        n.handle(nav(NavAction::Folder, "d"));
        QCOMPARE(n.stack(), (QStringList{"a", "b", "c"}));
        n.setProfile(profileOf({"a", "c", "d"}));
        QCOMPARE(n.current(), QString("d"));
        QCOMPARE(n.stack(), (QStringList{"a", "c"}));
    }
    // --- folder pages are skipped by next and prev -----------------------------------------------
    // order: a, f1 (folder), f2 (folder), b, f3 (folder)
    static DeckProfile withFolders(bool wrap = false)
    {
        DeckProfile p = profileOf({"a", "f1", "f2", "b", "f3"}, "a", wrap);
        for (const char *id : {"f1", "f2", "f3"})
            for (DeckPage &page : p.pages)
                if (page.id == id)
                    page.folder = true;
        return p;
    }
    void nextAndPrevStepOverFolderPages()
    {
        Navigator n;
        n.setProfile(withFolders());
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("b")); // f1 and f2 are skipped
        QVERIFY(!n.handle(nav(NavAction::Next))); // f3 is a folder: b is the last page you can step to
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("a"));
        QVERIFY(!n.handle(nav(NavAction::Prev)));
    }
    void wrappingGoesRoundTheFolders()
    {
        Navigator n;
        n.setProfile(withFolders(true));
        QVERIFY(n.handle(nav(NavAction::Goto, "b")));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("a")); // past f3, round to the start
        QVERIFY(n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("b")); // back past f3
    }
    void insideAFolderNextAndPrevGoToTheNeighbouringNormalPages()
    {
        Navigator n;
        n.setProfile(withFolders());
        QVERIFY(n.handle(nav(NavAction::Folder, "f2")));
        QCOMPARE(n.current(), QString("f2"));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("b")); // the next normal page after it, folders left
        QVERIFY(n.stack().isEmpty());
        QVERIFY(n.handle(nav(NavAction::Folder, "f2")));
        QVERIFY(n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("a"));
    }
    void aFolderCanStillBeReachedByGotoAndByFolderKeys()
    {
        Navigator n;
        n.setProfile(withFolders());
        QVERIFY(n.handle(nav(NavAction::Goto, "f1")));
        QCOMPARE(n.current(), QString("f1"));
        QVERIFY(n.handle(nav(NavAction::Goto, "a")));
        QVERIFY(n.handle(nav(NavAction::Folder, "f3")));
        QVERIFY(n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("a"));
    }
    void withOnlyFoldersLeftNextAndPrevDoNothing()
    {
        DeckProfile p = withFolders(true);
        for (DeckPage &page : p.pages)
            page.folder = page.id != "a";
        Navigator n;
        n.setProfile(p);
        QVERIFY(!n.handle(nav(NavAction::Next))); // a is the only normal page, also when wrapping
        QVERIFY(!n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("a"));
        QVERIFY(n.handle(nav(NavAction::Goto, "f2")));
        QVERIFY(n.handle(nav(NavAction::Next))); // from a folder the one normal page is reached
        QCOMPARE(n.current(), QString("a"));
    }
    void aNextThatCannotMoveLeavesTheFoldersAlone()
    {
        // a is the only normal page and the current one, but it was reached through a folder key from b, so there is history
        DeckProfile p = profileOf({"a", "b"}, "b", true);
        p.pages[1].folder = true; // b is a folder
        Navigator n;
        n.setProfile(p);
        QVERIFY(n.handle(nav(NavAction::Folder, "a"))); // b -> a: the stack is [b]
        QCOMPARE(n.stack(), (QStringList{"b"}));
        QVERIFY(!n.handle(nav(NavAction::Next))); // a is the only normal page: nowhere to go
        QVERIFY(!n.handle(nav(NavAction::Prev)));
        QCOMPARE(n.current(), QString("a"));
        QCOMPARE(n.stack(), (QStringList{"b"})); // Back still works
        QVERIFY(n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("b"));
    }
    void aProfileWithoutFoldersStepsThroughEveryPageAsBefore()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QVERIFY(n.handle(nav(NavAction::Next)));
        QCOMPARE(n.current(), QString("c"));
    }

    // --- restore: the deck put back where it was, folders included -------------------------------
    void restoreReturnsToAPageAndTheFoldersBehindIt()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        QSignalSpy changed(&n, &Navigator::pageChanged);
        QVERIFY(n.restore("c", {"a", "b"}));
        QCOMPARE(n.current(), QString("c"));
        QCOMPARE(n.stack(), (QStringList{"a", "b"}));
        QCOMPARE(changed.count(), 1);
        QVERIFY(n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("a"));
        QVERIFY(!n.handle(nav(NavAction::Back)));
    }
    void restoreOnTheCurrentPageStillBringsTheFoldersBack()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b"}));
        QVERIFY(n.handle(nav(NavAction::Goto, "b"))); // no folders
        QSignalSpy changed(&n, &Navigator::pageChanged);
        QVERIFY(!n.restore("b", {"a"})); // the page did not change ...
        QCOMPARE(changed.count(), 0);
        QCOMPARE(n.stack(), (QStringList{"a"})); // ... but Back works again
        QVERIFY(n.handle(nav(NavAction::Back)));
        QCOMPARE(n.current(), QString("a"));
    }
    void restoreOfAPageThatIsGoneStartsAgainWithNoFolders()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}, "b"));
        QVERIFY(n.handle(nav(NavAction::Goto, "c")));
        QVERIFY(n.restore("gone", {"a"})); // its folders mean nothing without it
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.stack().isEmpty());
        QVERIFY(!n.handle(nav(NavAction::Back)));
    }
    void restoreDropsFoldersThatNoLongerExist()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}));
        QVERIFY(n.restore("c", {"a", "gone", "b"}));
        QCOMPARE(n.stack(), (QStringList{"a", "b"}));
    }
    void restoreKeepsTheInnermostFoldersWhenThereAreTooMany()
    {
        QStringList ids{"p"};
        for (int i = 0; i < Navigator::MaxDepth + 10; ++i)
            ids << QString("f%1").arg(i);
        Navigator n;
        n.setProfile(profileOf(ids));
        n.restore("p", ids.mid(1));
        QCOMPARE(n.stack().size(), int(Navigator::MaxDepth));
        QCOMPARE(n.stack().last(), ids.last());
    }
    void restoreWithoutAProfileDoesNothing()
    {
        Navigator n;
        QVERIFY(!n.restore("a", {"b"}));
        QVERIFY(n.current().isEmpty());
        QVERIFY(n.stack().isEmpty());
    }
    void resetGoesBackToTheStartPage()
    {
        Navigator n;
        n.setProfile(profileOf({"a", "b", "c"}, "b"));
        n.handle(nav(NavAction::Folder, "c"));
        n.reset();
        QCOMPARE(n.current(), QString("b"));
        QVERIFY(n.stack().isEmpty());
    }

    // --- signal ----------------------------------------------------------------------------
    void pageChangedIsEmittedOnlyWhenThePageChanges()
    {
        Navigator n;
        QSignalSpy spy(&n, &Navigator::pageChanged);
        n.setProfile(profileOf({"a", "b", "c"}));
        QCOMPARE(spy.size(), 1); // the first profile selects the start page
        QCOMPARE(spy.last().at(0).toString(), QString("a"));
        n.handle(nav(NavAction::Next));
        QCOMPARE(spy.size(), 2);
        QCOMPARE(spy.last().at(0).toString(), QString("b"));
        n.handle(nav(NavAction::Goto, "b")); // no change
        n.handle(nav(NavAction::Back));      // no change
        QCOMPARE(spy.size(), 2);
        n.setProfile(profileOf({"a", "b", "c"})); // same page still there
        QCOMPARE(spy.size(), 2);
        n.setProfile(profileOf({"q", "r"}));
        QCOMPARE(spy.size(), 3);
        QCOMPARE(spy.last().at(0).toString(), QString("q"));
        n.reset(); // already on the start page
        QCOMPARE(spy.size(), 3);
    }
};

QTEST_GUILESS_MAIN(TstNavigator)
#include "tst_navigator.moc"
