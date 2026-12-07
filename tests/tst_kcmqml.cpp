// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Loads the real KCM QML offscreen, as the KCM host would, over a fake module object.
// KULANZI_SCREENSHOT_DIR=dir renders PNGs of the main states (use these for visual checks instead of the real screen).
#include "daemonlink.h"
#include "deckdbus.h"
#include "deckworld.h"
#include "iconstore.h"
#include "profileeditor.h"

#include <KLocalizedContext>
#include <KLocalizedString>

#include <QDBusConnection>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <functional>
#include <memory>

struct FakeKcm : QObject {
    Q_OBJECT
    Q_PROPERTY(ProfileEditor *editor READ editor CONSTANT)
    Q_PROPERTY(DaemonLink *daemon READ daemon CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString saveError READ saveError CONSTANT)
public:
    FakeKcm(ProfileEditor *e, DaemonLink *d) : m_e(e), m_d(d) {}
    ProfileEditor *editor() { return m_e; }
    DaemonLink *daemon() { return m_d; }
    QString version() const { return QStringLiteral(KULANZI_VERSION); }
    QString saveError() const { return {}; }
    ProfileEditor *m_e;
    DaemonLink *m_d;
};

namespace {

DeckProfile demoProfile()
{
    DeckProfile p = DeckStore::defaultProfile();
    p.pages.clear();
    auto key = [](int i, const QString &text, std::optional<Action> a = {}, std::optional<NavAction> n = {}) {
        DeckKeySpec k;
        k.index = i;
        k.text = text;
        k.action = a;
        k.nav = n;
        return k;
    };
    auto nav = [](NavAction::Op op, const QString &page = {}) {
        NavAction n;
        n.op = op;
        n.page = page;
        return n;
    };
    Action undo = *Action::fromKeyText("ctrl+z", false);
    Action term = *Action::fromCommandText("konsole");
    DeckPage a;
    a.id = "a";
    a.name = "Work";
    a.keys = {key(0, "Undo", undo), key(1, "Terminal", term), key(2, "Docs", {}, nav(NavAction::Folder, "c")), key(4, "Next", {}, nav(NavAction::Next)),
              key(7, "Mute", *Action::fromKeyText("m", false)), key(13, {}, *Action::fromKeyText("f5", false))};
    DeckPage b;
    b.id = "b";
    b.name = "Media";
    b.keys = {key(0, "Prev", {}, nav(NavAction::Prev)), key(1, "Play", *Action::fromKeyText("space", false))};
    DeckPage c;
    c.id = "c";
    c.name = "Docs";
    c.keys = {key(0, "Back", {}, nav(NavAction::Back))};
    p.pages = {a, b, c};
    p.start = "a";
    return p;
}

} // namespace

class TstKcmQml : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<ProfileEditor> m_editor;
    std::unique_ptr<DaemonLink> m_link;
    std::unique_ptr<FakeKcm> m_kcm;
    QQuickView *m_view = nullptr;

    QQuickView *makeView(int width = 673, int height = 720)
    {
        auto *v = new QQuickView;
        v->setResizeMode(QQuickView::SizeRootObjectToView);
        v->engine()->rootContext()->setContextObject(new KLocalizedContext(v->engine()));
        v->rootContext()->setContextProperty(QStringLiteral("kcm"), m_kcm.get());
        v->setSource(QUrl::fromLocalFile(QStringLiteral(KCM_QML_MAIN)));
        if (v->status() != QQuickView::Ready) {
            for (const auto &e : v->errors())
                qWarning("%s", qPrintable(e.toString()));
            delete v;
            return nullptr;
        }
        v->resize(width, height);
        v->show();
        QTest::qWaitForWindowExposed(v);
        QCoreApplication::processEvents();
        return v;
    }
    // Quick items are children of each other visually, not as QObjects, so findChildren does not see them.
    static void collect(QQuickItem *item, const QString &name, QList<QQuickItem *> &out)
    {
        if (item->objectName() == name)
            out << item;
        for (QQuickItem *c : item->childItems())
            collect(c, name, out);
    }
    QList<QQuickItem *> all(const char *name)
    {
        QList<QQuickItem *> out;
        collect(m_view->rootObject(), QString::fromLatin1(name), out);
        return out;
    }
    QObject *find(const char *name)
    {
        const auto l = all(name);
        return l.isEmpty() ? nullptr : l.first();
    }
    QList<QQuickItem *> cells()
    {
        QList<QQuickItem *> out = all("keyCell");
        std::sort(out.begin(), out.end(), [](QQuickItem *a, QQuickItem *b) { return a->property("cellIndex").toInt() < b->property("cellIndex").toInt(); });
        return out;
    }
    void shot(const QString &name)
    {
        const QString dir = qEnvironmentVariable("KULANZI_SCREENSHOT_DIR");
        if (dir.isEmpty())
            return;
        QDir().mkpath(dir);
        QVERIFY(m_view->grabWindow().save(QStringLiteral("%1/kcm_%2.png").arg(dir, name)));
    }

private Q_SLOTS:
    void initTestCase() { KLocalizedString::setApplicationDomain("kcm_kulanzi"); }
    void init()
    {
        m_editor = std::make_unique<ProfileEditor>();
        m_editor->setBase(demoProfile());
        m_link = std::make_unique<DaemonLink>(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("qmlprobe")));
        m_kcm = std::make_unique<FakeKcm>(m_editor.get(), m_link.get());
        m_view = nullptr;
    }
    void cleanup()
    {
        delete m_view;
        m_view = nullptr;
    }

    void theRealQmlLoadsWithoutErrors()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(m_view->rootObject());
        shot("daemon_missing");
    }
    void aMissingDaemonIsExplained()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto *msg = qobject_cast<QQuickItem *>(find("daemonMissing"));
        QVERIFY(msg);
        QVERIFY(msg->isVisible());
        QVERIFY(msg->property("text").toString().contains("daemon"));
    }
    void fourteenCellsAreLaidOutAsTheDeck()
    {
        m_view = makeView();
        QVERIFY(m_view);
        const auto c = cells();
        QCOMPARE(c.size(), 14);
        // rows of five, the last row of three keys and the wide cell
        for (int i = 0; i < 13; ++i) {
            QCOMPARE(c[i]->property("cellIndex").toInt(), i);
            QVERIFY2(qAbs(c[i]->width() - c[0]->width()) < 1.0, "keys are the same size");
        }
        QVERIFY(qAbs(c[1]->x() - c[0]->x()) > c[0]->width() * 0.9);   // next to each other
        QVERIFY(c[5]->y() > c[0]->y() + c[0]->height() * 0.9);        // second row below
        QVERIFY(c[10]->y() > c[5]->y() + c[5]->height() * 0.9);       // third row below
        QVERIFY(qAbs(c[5]->x() - c[0]->x()) < 1.0);                   // column 0 lines up
        QVERIFY(qAbs(c[12]->x() - c[2]->x()) < 1.0);                  // key 12 is in column 2
        QVERIFY(c[13]->width() > c[0]->width() * 1.9);                // the large cell spans two columns
        QVERIFY(qAbs(c[13]->x() - c[3]->x()) < 1.0);                  // from column 3
        QVERIFY(qAbs(c[13]->y() - c[10]->y()) < 1.0);                 // on the last row
        QVERIFY(c[13]->property("isLarge").toBool());
        QVERIFY(c[4]->x() + c[4]->width() <= m_view->width());        // fits the window
    }
    void everyKeyIsInItsExactRowAndColumnAndTheKeysFillTheWidth()
    {
        m_view = makeView();
        QVERIFY(m_view);
        const auto c = cells();
        const qreal step = c[1]->x() - c[0]->x(); // key width plus the gap
        const qreal gap = step - c[0]->width();
        QVERIFY(gap > 0);
        for (int i = 0; i < 13; ++i) {
            QVERIFY2(qAbs(c[i]->x() - c[0]->x() - (i % 5) * step) < 1.0, qPrintable(QString("column of key %1").arg(i)));
            QVERIFY2(qAbs(c[i]->y() - c[0]->y() - (i / 5) * step) < 1.0, qPrintable(QString("row of key %1").arg(i)));
        }
        // five columns exactly span the grid: nothing is wasted at the right edge
        const qreal gridWidth = c[0]->parentItem()->width();
        QVERIFY(qAbs((c[4]->x() + c[4]->width()) - gridWidth) < 1.0);
        QVERIFY(qAbs(c[13]->x() + c[13]->width() - gridWidth) < 1.0);
        QVERIFY(qAbs(c[13]->width() - (2 * c[0]->width() + gap)) < 1.0);
    }
    void changingPageForgetsTheSelectedKey()
    {
        m_view = makeView();
        QVERIFY(m_view);
        const auto c = cells();
        QTest::mouseClick(m_view, Qt::LeftButton, {}, c[1]->mapToScene(QPointF(c[1]->width() / 2, c[1]->height() / 2)).toPoint());
        QCOMPARE(m_view->rootObject()->property("selectedKey").toInt(), 1);
        m_editor->selectPage("b");
        QTRY_COMPARE(m_view->rootObject()->property("selectedKey").toInt(), -1);
    }
    void discardMyChangesTakesTheDaemonsVersion()
    {
        m_view = makeView();
        QVERIFY(m_view);
        m_editor->setBrightness(10);
        DeckProfile other = demoProfile();
        other.brightness = 50;
        m_editor->setBase(other);
        auto *conflict = qobject_cast<QQuickItem *>(find("externalChange"));
        QTRY_VERIFY(conflict->isVisible());
        QTest::qWait(600);
        QQuickItem *button = nullptr;
        std::function<void(QQuickItem *)> look = [&](QQuickItem *i) {
            if (i->property("text").toString() == QLatin1String("Discard my changes") && i->metaObject()->indexOfSignal("clicked()") >= 0)
                button = i;
            for (QQuickItem *ch : i->childItems())
                look(ch);
        };
        look(conflict);
        QVERIFY(button);
        QTest::mouseClick(m_view, Qt::LeftButton, {}, button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
        QCOMPARE(m_editor->brightness(), 50);
        QVERIFY(!m_editor->externalChange());
        QTRY_VERIFY(!conflict->isVisible());
    }
    void cellsShowTheSelectedPagesKeys()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto c = cells();
        QCOMPARE(c[0]->property("label").toString(), QString("Undo"));
        QCOMPARE(c[1]->property("label").toString(), QString("Terminal"));
        QCOMPARE(c[3]->property("label").toString(), QString());
        QCOMPARE(c[0]->property("kind").toString(), QString("keys"));
        QCOMPARE(c[2]->property("kind").toString(), QString("folder"));
        m_editor->selectPage("b");
        QTRY_COMPARE(cells()[0]->property("label").toString(), QString("Prev"));
        QCOMPARE(cells()[1]->property("label").toString(), QString("Play"));
        QCOMPARE(cells()[2]->property("label").toString(), QString());
        shot("page_media");
    }
    void thePagesAreListedAndClickingOneSelectsIt()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QList<QQuickItem *> chips = all("pageChip");
        QCOMPARE(chips.size(), 3);
        std::sort(chips.begin(), chips.end(), [](QQuickItem *a, QQuickItem *b) { return a->mapToScene(QPointF()).x() < b->mapToScene(QPointF()).x(); });
        QCOMPARE(chips[0]->property("text").toString(), QString("Work"));
        QCOMPARE(chips[1]->property("text").toString(), QString("Media"));
        QVERIFY(chips[0]->property("checked").toBool());
        QTest::mouseClick(m_view, Qt::LeftButton, {}, chips[1]->mapToScene(QPointF(chips[1]->width() / 2, chips[1]->height() / 2)).toPoint());
        QCOMPARE(m_editor->selectedPage(), QString("b"));
        QTRY_VERIFY(chips[1]->property("checked").toBool());
    }
    void clickingACellSelectsItAndShowsWhatItDoes()
    {
        m_view = makeView();
        QVERIFY(m_view);
        const auto c = cells();
        QTest::mouseClick(m_view, Qt::LeftButton, {}, c[0]->mapToScene(QPointF(c[0]->width() / 2, c[0]->height() / 2)).toPoint());
        QCOMPARE(m_view->rootObject()->property("selectedKey").toInt(), 0);
        QVERIFY(c[0]->property("selected").toBool());
        QVERIFY(!c[1]->property("selected").toBool());
        auto *summary = qobject_cast<QQuickItem *>(find("keySummary"));
        QVERIFY(summary);
        QVERIFY(summary->property("text").toString().contains("Ctrl+Z"));
        QTest::mouseClick(m_view, Qt::LeftButton, {}, c[13]->mapToScene(QPointF(c[13]->width() / 2, c[13]->height() / 2)).toPoint());
        QCOMPARE(m_view->rootObject()->property("selectedKey").toInt(), 13);
        QVERIFY(summary->property("text").toString().contains("F5"));
        shot("key_selected");
    }
    void theDaemonStateShowsInTheBanners()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto *missing = qobject_cast<QQuickItem *>(find("daemonMissing"));
        QVERIFY(missing->isVisible()); // no daemon in this test
        auto *noDevice = qobject_cast<QQuickItem *>(find("noDevice"));
        QVERIFY(!noDevice->isVisible()); // not shown when the daemon itself is missing: one problem at a time
    }
    void aConflictWithTheDaemonIsOfferedAndCanBeResolved()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto *conflict = qobject_cast<QQuickItem *>(find("externalChange"));
        QVERIFY(conflict);
        QVERIFY(!conflict->isVisible());
        m_editor->setBrightness(10);
        DeckProfile other = demoProfile();
        other.brightness = 50;
        m_editor->setBase(other);
        QTRY_VERIFY(conflict->isVisible());
        QTest::qWait(600); // Kirigami's inline messages slide open
        QTRY_VERIFY(conflict->height() > 20);
        shot("conflict");
    }
    void theWindowDoesNotNeedToBeWiderThanTheDefault()
    {
        m_view = makeView(640, 700);
        QVERIFY(m_view);
        const auto c = cells();
        for (auto *i : c)
            QVERIFY2(i->mapToScene(QPointF(i->width(), 0)).x() <= 640.5, "a cell sticks out of a 640 px window");
    }
    void emptyPagesAndTheLargeCellShowHints()
    {
        m_editor->selectPage("c");
        m_view = makeView();
        QVERIFY(m_view);
        const auto c = cells();
        QCOMPARE(c[0]->property("label").toString(), QString("Back"));
        QVERIFY(!c[5]->property("hasContent").toBool());
        QVERIFY(!c[13]->property("hasContent").toBool());
        shot("page_docs");
    }
};

QTEST_MAIN(TstKcmQml)
#include "tst_kcmqml.moc"
