// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// Loads the real KCM QML offscreen, as the KCM host would, over a fake module object.
// KDECK_SCREENSHOT_DIR=dir renders PNGs of the main states (use these for visual checks instead of the real screen).
#include "daemonlink.h"
#include "deckdbus.h"
#include "deckworld.h"
#include "fakeobs.h"
#include "iconstore.h"
#include "obsactions.h"
#include "profileeditor.h"
#include "zipbuilder.h"

#include <KLocalizedContext>
#include <KLocalizedString>

#include <QDBusConnection>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickView>
#include <QFile>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTemporaryFile>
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
    QString version() const { return QStringLiteral(KDECK_VERSION); }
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

// A small export from the other program (invented content): two pages, a website key, a type-text key and page keys.
QString writeStudioFile(const QString &dir)
{
    auto key = [](const QString &type, const QJsonObject &param, const QString &text) {
        return QJsonObject{{"Action", QString("com.ulanzi.ulanzideck." + type)}, {"ActionParam", param}, {"ViewParam", QJsonArray{QJsonObject{{"Text", text}}}}};
    };
    auto page = [](const QJsonObject &keys) {
        return QJsonDocument(QJsonObject{{"Controllers", QJsonArray{QJsonObject{{"Type", "Keypad"}, {"Actions", keys}}}}}).toJson();
    };
    const QJsonObject top{{"Device", QJsonObject{{"Model", "D200H"}}}, {"Name", "Imported demo"}, {"Pages", QJsonObject{{"Pages", QJsonArray{"x", "y"}}}}};
    const QByteArray zip = "#Version: 2\n"
        + ZipBuilder::build({{"i.ulanziProfile/manifest.json", QJsonDocument(top).toJson(), 8},
                             {"i.ulanziProfile/Profiles/x/manifest.json",
                              page({{"0_0", key("system.website", {{"Url", "https://example.com/"}}, "Web")},
                                    {"1_0", key("system.text", {{"Text", "hi"}}, "Typed")},
                                    {"2_0", key("page.next", {}, "Next")}}), 8},
                             {"i.ulanziProfile/Profiles/y/manifest.json", page({{"0_0", key("page.prev", {}, "Prev")}}), 8}});
    const QString path = dir + QStringLiteral("/export.ulanziDeckProfile");
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(zip);
    return path;
}

// The daemon part of the program, with a stand-in for OBS Studio: for the tests of the panel's OBS section.
struct Daemon {
    World world;
    QTemporaryDir dir;
    DeckService *svc = nullptr;
    DeckDBus *bus = nullptr;
    ObsActions *obs = nullptr;
    FakeObs *fake = nullptr;
    ~Daemon()
    {
        delete obs;
        if (bus)
            QDBusConnection::sessionBus().unregisterService(QStringLiteral("org.kde.kdeck"));
        delete bus;
        delete svc;
        delete fake;
    }
};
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
    // Popups are children of the window's overlay, not of the root item.
    QList<QQuickItem *> allInWindow(const char *name)
    {
        QList<QQuickItem *> out;
        collect(m_view->contentItem(), QString::fromLatin1(name), out);
        return out;
    }
    QQuickItem *inWindow(const char *name)
    {
        const auto l = allInWindow(name);
        if (l.isEmpty())
            qWarning("no item named %s in the window", name);
        return l.isEmpty() ? nullptr : l.first();
    }
    // A Popup is not an item: it hangs off the page as an object.
    QObject *chooser()
    {
        auto *o = m_view->rootObject()->findChild<QObject *>(QStringLiteral("appChooser"));
        if (!o)
            qWarning("no appChooser object");
        return o;
    }
    // Two applications on this "machine", for choosing from.
    void installTwoApps()
    {
        QDir().mkpath(m_dir.filePath("apps"));
        auto write = [&](const char *file, const char *text) {
            QFile f(m_dir.filePath(QStringLiteral("apps/") + QString::fromLatin1(file)));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
        };
        write("org.kde.dolphin.desktop", "[Desktop Entry]\nType=Application\nName=Dolphin\nIcon=system-file-manager\n");
        write("org.kde.kdenlive.desktop", "[Desktop Entry]\nType=Application\nName=Kdenlive\nIcon=kdenlive\n");
        m_editor->setAppCatalog(AppCatalog({m_dir.filePath("apps")}));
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
    // --- driving the controls like a user -------------------------------------------------------
    QQuickItem *item(const char *name)
    {
        auto *i = qobject_cast<QQuickItem *>(find(name));
        if (!i)
            qWarning("no item named %s", name);
        return i;
    }
    void reveal(QQuickItem *i)
    {
        for (QQuickItem *p = i->parentItem(); p; p = p->parentItem()) {
            if (p->metaObject()->indexOfProperty("contentY") < 0 || p->metaObject()->indexOfProperty("contentHeight") < 0)
                continue;
            auto *content = p->property("contentItem").value<QQuickItem *>();
            if (!content)
                continue;
            const qreal y = i->mapToItem(content, QPointF(0, 0)).y();
            const qreal viewTop = p->property("contentY").toReal();
            const qreal viewH = p->height();
            if (y < viewTop || y + i->height() > viewTop + viewH)
                p->setProperty("contentY", qBound(0.0, y - 8, qMax(0.0, p->property("contentHeight").toReal() - viewH)));
            QCoreApplication::processEvents();
            return;
        }
    }
    // Two clicks on the same spot within the system's double-click interval are delivered as a double click, which most controls
    // ignore, so a second quick click on the same control waits it out. The position is worked out AFTER any wait and after the
    // control has been scrolled into view and has stopped moving: the panel re-lays itself out when a key is applied, and a position
    // taken earlier can by then belong to another control (a click meant for a checkbox once pressed "Add page"; a click on the
    // Enter box that missed because two labels had just appeared above it).
    QElapsedTimer m_lastClick;
    QPoint m_lastClickAt;
    void click(QQuickItem *i)
    {
        QVERIFY(i);
        QVERIFY2(i->isVisible() && i->isEnabled(), qPrintable(i->objectName()));
        auto where = [i] { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
        reveal(i);
        QPoint at = where();
        const int interval = QGuiApplication::styleHints()->mouseDoubleClickInterval() + 40;
        if (m_lastClick.isValid() && (at - m_lastClickAt).manhattanLength() < 20 && m_lastClick.elapsed() < interval)
            QTest::qWait(int(interval - m_lastClick.elapsed()));
        QCoreApplication::processEvents();
        reveal(i);
        QCoreApplication::processEvents();
        // The panel may still be settling after an edit (a label appearing, its text wrapping): wait until the control has stopped
        // moving, three polls in a row, before aiming at it.
        QPoint prev = where();
        for (int stable = 0, tries = 0; stable < 3 && tries < 100; ++tries) {
            QTest::qWait(10);
            reveal(i);
            const QPoint now = where();
            stable = now == prev ? stable + 1 : 0;
            prev = now;
        }
        at = prev;
        QTest::mouseClick(m_view, Qt::LeftButton, {}, at);
        m_lastClick.start();
        m_lastClickAt = at;
    }
    void edit(QQuickItem *field, const QString &text)
    {
        QVERIFY(field);
        field->setProperty("text", text);
        QMetaObject::invokeMethod(field, "editingFinished");
    }
    void pick(QQuickItem *combo, const QString &value)
    {
        QVERIFY(combo);
        int idx = -2;
        QVERIFY(QMetaObject::invokeMethod(combo, "indexOfValue", Q_RETURN_ARG(int, idx), Q_ARG(QVariant, value)));
        QVERIFY2(idx >= 0, qPrintable(value));
        combo->setProperty("currentIndex", idx);
        QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, idx));
    }
    void selectKey(int index)
    {
        click(cells()[index]);
        QCOMPARE(m_view->rootObject()->property("selectedKey").toInt(), index);
    }
    void dragCell(int from, int to)
    {
        auto *a = cells()[from];
        auto *b = cells()[to];
        const QPoint start = a->mapToScene(QPointF(a->width() / 2, a->height() / 2)).toPoint();
        const QPoint end = b->mapToScene(QPointF(b->width() / 2, b->height() / 2)).toPoint();
        QTest::mousePress(m_view, Qt::LeftButton, {}, start);
        for (int s = 1; s <= 8; ++s) {
            QTest::mouseMove(m_view, QPoint(start.x() + (end.x() - start.x()) * s / 8, start.y() + (end.y() - start.y()) * s / 8));
            QCoreApplication::processEvents();
        }
        QTest::mouseRelease(m_view, Qt::LeftButton, {}, end);
        QCoreApplication::processEvents();
    }
    const DeckKeySpec *keyOn(const QString &page, int index)
    {
        const DeckPage *pg = m_editor->profile().page(page);
        if (!pg)
            return nullptr;
        for (const DeckKeySpec &k : pg->keys)
            if (k.index == index)
                return &k;
        return nullptr;
    }

    void shot(const QString &name)
    {
        const QString dir = qEnvironmentVariable("KDECK_SCREENSHOT_DIR");
        if (dir.isEmpty())
            return;
        QDir().mkpath(dir);
        QVERIFY(m_view->grabWindow().save(QStringLiteral("%1/kcm_%2.png").arg(dir, name)));
    }

    void listScript(Daemon &d)
    {
        d.fake->setScript([](const QString &type, const QJsonObject &data) {
            FakeObs::Answer a;
            if (type == "GetSceneList")
                a.data = {{"scenes", QJsonArray{QJsonObject{{"sceneName", "Talk"}, {"sceneIndex", 1}}, QJsonObject{{"sceneName", "Game"}, {"sceneIndex", 0}}}}};
            else if (type == "GetInputList")
                a.data = {{"inputs", QJsonArray{QJsonObject{{"inputName", "Mic/Aux"}}, QJsonObject{{"inputName", "Desktop Audio"}}}}};
            else if (type == "GetSceneItemList")
                a.data = {{"sceneItems", QJsonArray{QJsonObject{{"sourceName", QString(data.value("sceneName").toString() + QStringLiteral(" cam"))}}}}};
            return a;
        });
    }
    void startObsWithLists(Daemon &d)
    {
        listScript(d);
        ObsConnection c;
        c.port = d.fake->port();
        QVERIFY(d.obs->setConnection(c).isEmpty());
        m_link->start();
        QTRY_VERIFY(m_link->running());
        QTRY_COMPARE(m_link->obsStatus(), QString("connected"));
    }
    QStringList choicesOf(const char *box)
    {
        QStringList out;
        QVariant model = item(box)->property("model");
        for (const QVariant &v : model.toList())
            out << v.toMap().value("value").toString();
        return out;
    }
    static std::unique_ptr<Daemon> startDaemon()
    {
        auto d = std::make_unique<Daemon>();
        d->svc = new DeckService(d->world.hooks(), d->dir.filePath("deck.json"));
        d->bus = new DeckDBus(d->svc);
        if (!d->bus->registerOn(QDBusConnection::sessionBus(), QStringLiteral("org.kde.kdeck")))
            return nullptr;
        d->svc->start();
        d->fake = new FakeObs;
        d->obs = new ObsActions(d->svc, d->dir.filePath("obs.json"), nowhere());
        d->obs->client()->setTimings(20, 80, 400, 400);
        d->bus->setObs(d->obs);
        return d;
    }

private Q_SLOTS:
    void initTestCase() { KLocalizedString::setApplicationDomain("kcm_kdeck"); }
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
    void theGridIsCappedSoTheEditorStaysNearby()
    {
        m_view = makeView(1200, 800); // a wide window
        QVERIFY(m_view);
        const auto c = cells();
        const qreal gridWidth = c[0]->parentItem()->width();
        QVERIFY(gridWidth < 600);
        QVERIFY(gridWidth > 300);
        const qreal left = c[0]->parentItem()->mapToScene(QPointF()).x();
        QVERIFY(left > 100); // centred, not stuck to the left
    }
    void theWindowDoesNotNeedToBeWiderThanTheDefault()
    {
        m_view = makeView(640, 700);
        QVERIFY(m_view);
        const auto c = cells();
        for (auto *i : c)
            QVERIFY2(i->mapToScene(QPointF(i->width(), 0)).x() <= 640.5, "a cell sticks out of a 640 px window");
    }

    // --- the key editor ------------------------------------------------------------------------------
    void theKeyEditorAppearsWhenAKeyIsSelected()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto *ed = item("keyEditor");
        QVERIFY(ed);
        QVERIFY(!ed->isVisible());
        QVERIFY(item("keyHint")->isVisible());
        selectKey(3);
        QVERIFY(ed->isVisible());
        QVERIFY(!item("keyHint")->isVisible()); // the hint is for when nothing is selected
        QCOMPARE(item("keyEditorTitle")->property("text").toString().contains("4"), true);
        m_editor->selectPage("b");
        QTRY_VERIFY(!ed->isVisible()); // a page change forgets the selection
    }
    void theLabelIsEditedInPlace()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QCOMPARE(item("labelField")->property("text").toString(), QString());
        edit(item("labelField"), "Hello");
        QCOMPARE(keyOn("a", 3)->text, QString("Hello"));
        QCOMPARE(cells()[3]->property("label").toString(), QString("Hello"));
        selectKey(0);
        QCOMPARE(item("labelField")->property("text").toString(), QString("Undo")); // the field follows the selection
        edit(item("labelField"), "");
        QVERIFY(keyOn("a", 0)->action.has_value()); // clearing the label keeps the action
        QVERIFY(keyOn("a", 0)->text.isEmpty());
    }
    void theLargeCellTakesALabelAndAPicture()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QVERIFY(item("labelField")->isEnabled());
        QVERIFY(item("iconButton")->isEnabled());
        QVERIFY(item("themeIconButton")->isEnabled());
        QVERIFY(item("largeCellNote")->isVisible());
        QVERIFY(item("largeCellBox")->isVisible());
        QCOMPARE(cells()[13]->property("largeMode").toString(), QString("clock"));
        QVERIFY(cells()[13]->property("showsClockFace").toBool());
        edit(item("labelField"), "Next >");
        QCOMPARE(keyOn("a", 13)->text, QString("Next >"));
        QCOMPARE(cells()[13]->property("label").toString(), QString("Next >"));
        m_editor->setLargeCellPicture("theme:firefox");
        QCOMPARE(cells()[13]->property("iconPath").toString(), QString("theme:firefox"));
        QVERIFY(cells()[13]->property("hasThemeIcon").toBool());
        click(item("removeIconButton"));
        QVERIFY(m_editor->largeCellPicture().isEmpty());
        QCOMPARE(cells()[13]->property("iconPath").toString(), QString());
        m_editor->setFontSize(22);
        m_editor->setFontColor(0xFF2040);
        QCOMPARE(cells()[0]->property("labelSize").toInt(), 22);          // the keys follow the key size
        QCOMPARE(cells()[13]->property("labelSize").toInt(), 32);         // the large cell has its own, and 32 is the default
        m_editor->setLargeCellLabelSize(40);
        QCOMPARE(cells()[13]->property("labelSize").toInt(), 40);
        QCOMPARE(cells()[0]->property("labelSize").toInt(), 22);
        // The large cell's size is pixels on its 196-tall picture, so the preview scales it to the cell.
        const int cellH = qRound(cells()[13]->height());
        QVERIFY(cellH > 0);
        QCOMPARE(cells()[13]->property("shownLabelSize").toInt(), qRound(40.0 * cellH / 196.0));
        QVERIFY(cells()[13]->property("shownLabelSize").toInt() < cells()[13]->property("labelSize").toInt());
        QCOMPARE(cells()[0]->property("shownLabelSize").toInt(), 22);
        QCOMPARE(cells()[13]->property("labelColor").toInt(), 0xFF2040);
        selectKey(3);
        QVERIFY(item("labelField")->isEnabled());
        QVERIFY(item("iconButton")->isEnabled());
        QVERIFY(!item("largeCellNote")->isVisible());
        QVERIFY(!item("largeCellBox")->isVisible());
    }
    void aKeyComboIsTypedAndValidated()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "keys");
        QVERIFY(!keyOn("a", 3)); // nothing yet: there is no combination to apply
        QVERIFY(item("keysField")->isVisible());
        edit(item("keysField"), "ctrl+shift+z");
        QVERIFY(keyOn("a", 3) && keyOn("a", 3)->action);
        QCOMPARE(keyOn("a", 3)->action->keyText(), QString("ctrl+shift+z"));
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
        edit(item("keysField"), "ctrl+nonsense");
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        QVERIFY(item("actionError")->isVisible());
        QCOMPARE(keyOn("a", 3)->action->keyText(), QString("ctrl+shift+z")); // the bad text changed nothing
        edit(item("keysField"), "space");
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
    }
    void aBlankKeyComboIsExplainedNotIgnored()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "keys");
        QVERIFY(item("actionError")->property("text").toString().isEmpty()); // nothing was asked of the user yet
        edit(item("keysField"), "");
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        QVERIFY(!keyOn("a", 3));
    }
    void anErrorIsForgottenWhenAnotherKeyIsSelected()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "keys");
        edit(item("keysField"), "ctrl+nonsense");
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        selectKey(4);
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
    }
    void theHoldBoxShowsAndIsSetFromTheKey()
    {
        m_editor->selectPage("a");
        QVERIFY(m_editor->setKeyAction(6, "keys", "f9", true, 1).isEmpty());
        QVERIFY(m_editor->setKeyAction(8, "keys", "f8", false, 1).isEmpty());
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(6);
        QVERIFY(item("holdBox")->property("checked").toBool());
        selectKey(8);
        QVERIFY(!item("holdBox")->property("checked").toBool());
        selectKey(3);
        pick(item("kindBox"), "click");
        QVERIFY(item("holdBox")->isVisible());
        pick(item("kindBox"), "scroll");
        QVERIFY(item("holdBox")->isVisible());
        pick(item("kindBox"), "run");
        QVERIFY(!item("holdBox")->isVisible());
    }
    // --- three ways of pressing one key ----------------------------------------------------------------------------
    int slotOf() { return item("slotBar")->property("currentIndex").toInt(); }
    void aKeyIsEditedForEachWayOfPressingIt()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QCOMPARE(slotOf(), 0); // the normal press first, as before
        QVERIFY(item("slotTab0")->isVisible() && item("slotTab1")->isVisible() && item("slotTab2")->isVisible());
        pick(item("kindBox"), "keys");
        edit(item("keysField"), "f5");
        click(item("slotTab1")); // held
        QCOMPARE(slotOf(), 1);
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("none")); // nothing set for it yet
        pick(item("kindBox"), "run");
        edit(item("runField"), "echo held");
        QVERIFY(keyOn("a", 3)->longPress.action && keyOn("a", 3)->longPress.action->type == Action::Run);
        QCOMPARE(keyOn("a", 3)->action->keyText(), QString("f5")); // the normal press is still what it was
        click(item("slotTab2")); // twice
        QCOMPARE(slotOf(), 2);
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("none")); // its own, not the long press's
        pick(item("kindBox"), "scroll");
        pick(item("directionBox"), "down");
        QVERIFY(keyOn("a", 3)->doublePress.action && keyOn("a", 3)->doublePress.action->type == Action::Scroll);
        QCOMPARE(keyOn("a", 3)->doublePress.action->scrollDirection, int(Action::ScrollDown));
        QCOMPARE(keyOn("a", 3)->longPress.action->type, Action::Run); // and the long press was not touched
        // back to each, which shows its own values
        click(item("slotTab0"));
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("keys"));
        QCOMPARE(item("keysField")->property("text").toString(), QString("f5"));
        click(item("slotTab1"));
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("run"));
        QCOMPARE(item("runField")->property("text").toString(), QString("echo held"));
        QVERIFY(!item("keysField")->isVisible());
    }
    void theLabelNamesTheWayOfPressing()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        auto labelOf = [&] { return item("keyEditor")->property("kindLabel").toString(); };
        QCOMPARE(labelOf(), QString("When pressed:"));
        click(item("slotTab1"));
        QCOMPARE(labelOf(), QString("When held:"));
        click(item("slotTab2"));
        QCOMPARE(labelOf(), QString("When pressed twice:"));
    }
    void theTabsShowWhichWaysAKeyHas()
    {
        QVERIFY(m_editor->setKeyAction(3, "keys", "f1", false, 1).isEmpty());
        QVERIFY(m_editor->setKeyAction(3, "keys", "f2", false, 1, 2).isEmpty());
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(!item("slotTab1")->property("text").toString().contains(QString::fromUtf8("•"))); // no long press
        QVERIFY(item("slotTab2")->property("text").toString().contains(QString::fromUtf8("•")));  // a double press
        QVERIFY(item("keyGestureSummary")->isVisible());
        QVERIFY(item("keyGestureSummary")->property("text").toString().contains("Twice"));
        selectKey(4); // another key has none
        QVERIFY(!item("keyGestureSummary")->isVisible());
        QVERIFY(!item("slotTab2")->property("text").toString().contains(QString::fromUtf8("•")));
        // and each tab has its own dot: a key with only a long press marks the held tab and not the other
        QVERIFY(m_editor->setKeyAction(5, "keys", "f3", false, 1, 1).isEmpty());
        selectKey(5);
        QVERIFY(item("slotTab1")->property("text").toString().contains(QString::fromUtf8("•")));
        QVERIFY(!item("slotTab2")->property("text").toString().contains(QString::fromUtf8("•")));
        QVERIFY(item("keyGestureSummary")->property("text").toString().contains("Held"));
    }
    void aPageMoveCanBeTheLongPress()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        click(item("slotTab1"));
        pick(item("kindBox"), "goto");
        QVERIFY(item("pageBox")->isVisible());
        pick(item("pageBox"), "b");
        QVERIFY(keyOn("a", 3)->longPress.nav && keyOn("a", 3)->longPress.nav->op == NavAction::Goto);
        QCOMPARE(keyOn("a", 3)->longPress.nav->page, QString("b"));
        QVERIFY(!keyOn("a", 3)->action && !keyOn("a", 3)->nav); // the normal press is untouched
    }
    void typedTextWorksForTheDoublePressToo()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        click(item("slotTab2"));
        pick(item("kindBox"), "text");
        typeInto("hello"); // applied when the box loses the focus, which tests do by hand
        QVERIFY(keyOn("a", 3));
        QVERIFY(keyOn("a", 3)->doublePress.action && keyOn("a", 3)->doublePress.action->type == Action::Text);
        click(item("typeEnterBox"));
        QVERIFY(keyOn("a", 3)->doublePress.action->pressEnter);
        QVERIFY(!keyOn("a", 3)->action);
        selectKey(4);
        selectKey(3); // coming back shows the same
        QCOMPARE(item("typeField")->property("text").toString(), QString("hello"));
        QVERIFY(item("typeEnterBox")->property("checked").toBool());
    }
    void holdIsOnlyForTheNormalPressAndNotForAKeyThatHasTheOthers()
    {
        QVERIFY(m_editor->setKeyAction(6, "keys", "f9", false, 1).isEmpty());
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(6);
        QVERIFY(item("holdBox")->isVisible());
        QVERIFY(item("holdBox")->isEnabled());
        QVERIFY(!item("holdNote")->isVisible());
        click(item("slotTab1")); // a long press is never held
        pick(item("kindBox"), "keys");
        QVERIFY(!item("holdBox")->isVisible());
        edit(item("keysField"), "f10");
        QVERIFY(keyOn("a", 6)->longPress.action);
        click(item("slotTab0")); // and now that the key has one, its normal press cannot be held either
        QVERIFY(item("holdBox")->isVisible());
        QVERIFY(!item("holdBox")->isEnabled());
        QVERIFY(item("holdNote")->isVisible());
        QVERIFY(item("holdNote")->property("text").toString().contains("long or double"));
        // taking the long press away gives the hold back
        click(item("slotTab1"));
        pick(item("kindBox"), "none");
        click(item("slotTab0"));
        QVERIFY(item("holdBox")->isEnabled());
        QVERIFY(!item("holdNote")->isVisible());
    }
    void aKeyThatIsHeldCannotGetAGestureAndTheReasonIsShown()
    {
        QVERIFY(m_editor->setKeyAction(6, "keys", "f9", true, 1).isEmpty());
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(6);
        click(item("slotTab1"));
        pick(item("kindBox"), "keys");
        edit(item("keysField"), "f10");
        QVERIFY(item("actionError")->property("text").toString().contains("Hold")); // the editor's reason, shown
        QVERIFY(keyOn("a", 6)->longPress.isEmpty());
        QVERIFY(keyOn("a", 6)->action->hold); // and nothing changed
    }
    void theLargeCellHasOnlyTheNormalPress()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QVERIFY(item("slotTab0")->isEnabled());
        QVERIFY(!item("slotTab1")->isEnabled());
        QVERIFY(!item("slotTab2")->isEnabled());
        selectKey(3);
        click(item("slotTab2"));
        selectKey(13); // moving to the large cell while a gesture tab is open puts the editor back on the normal press
        QCOMPARE(slotOf(), 0);
    }
    void aSwitchOfTabForgetsAnErrorAndADraft()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "keys");
        edit(item("keysField"), "ctrl+nonsense");
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        click(item("slotTab1"));
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("none")); // the draft of the other tab is gone
        QVERIFY(!item("keysField")->isVisible());
    }

    void theCaptionFieldIsForTheLargeCellThatShowsNothingElse()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(!item("captionField")->isVisible()); // an ordinary key has no caption
        QVERIFY(!item("captionNote")->isVisible());
        selectKey(13);
        m_editor->setLargeCell("clock");
        QTRY_VERIFY(!item("captionField")->isVisible()); // the clock or the load is drawn over the picture: no room for words
        QVERIFY(!item("captionNote")->isVisible()); // and the note goes with the field
        m_editor->setLargeCell("background"); // "Nothing"
        QTRY_VERIFY(item("captionField")->isVisible());
        QVERIFY(item("captionNote")->isVisible());
        selectKey(3); // an ordinary key still has none, whatever the large cell shows
        QVERIFY(!item("captionField")->isVisible());
        QVERIFY(!item("captionNote")->isVisible());
        selectKey(13);
        QVERIFY(item("captionField")->isVisible());
        edit(item("captionField"), "Hello KDeck");
        QCOMPARE(m_editor->largeCellText(), QString("Hello KDeck"));
        QVERIFY(m_editor->dirty());
        QCOMPARE(item("captionField")->property("maximumLength").toInt(), 80);
        // it shows what is set, whoever set it
        m_editor->setLargeCellText("From elsewhere");
        QTRY_COMPARE(item("captionField")->property("text").toString(), QString("From elsewhere"));
        selectKey(3);
        selectKey(13); // coming back shows the same
        QCOMPARE(item("captionField")->property("text").toString(), QString("From elsewhere"));
        edit(item("captionField"), ""); // clearing it removes the caption
        QVERIFY(m_editor->largeCellText().isEmpty());
        // a change of mode through the box shows or hides it too
        pick(item("largeCellBox"), "stats");
        QTRY_VERIFY(!item("captionField")->isVisible());
        pick(item("largeCellBox"), "background");
        QTRY_VERIFY(item("captionField")->isVisible());
    }

    void theCaptionFieldStartsWithTheCaptionThatIsAlreadySet()
    {
        m_editor->setLargeCell("background");
        m_editor->setLargeCellText("Set before the panel opened");
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QTRY_VERIFY(item("captionField")->isVisible());
        QCOMPARE(item("captionField")->property("text").toString(), QString("Set before the panel opened"));
    }

    // --- several looks on one key ----------------------------------------------------------------------------------
    QList<QQuickItem *> lookTabs() { return all("lookTab"); }
    int lookOf() { return item("lookBar")->property("currentIndex").toInt(); }
    void aKeyHasLookOneAndAButtonToAddMore()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(item("lookBar")->isVisible());
        QCOMPARE(lookTabs().size(), 1);
        QCOMPARE(lookTabs()[0]->property("text").toString(), QString("Look 1"));
        QVERIFY(!item("removeLookButton")->isVisible()); // one look: nothing to remove
        QVERIFY(!item("cycleBox")->isVisible());         // and nothing to move on to
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        QCOMPARE(keyOn("a", 3)->looks.size(), 1);
        QCOMPARE(lookOf(), 1); // the new look is the one that is being edited
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 3);
        QCOMPARE(lookOf(), 2);
        QVERIFY(item("removeLookButton")->isVisible());
        QVERIFY(item("cycleBox")->isVisible());
        for (int i = 3; i < 8; ++i) {
            QVERIFY(item("addLookButton")->isEnabled());
            click(item("addLookButton"));
        }
        QTRY_COMPARE(lookTabs().size(), 8);
        QVERIFY(!item("addLookButton")->isEnabled()); // eight at most
    }
    void theLargeCellHasNoLooks()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QVERIFY(!item("lookBar")->isVisible());
        QVERIFY(!item("addLookButton")->isVisible());
    }
    void aLookCanBeGivenABadgeThatFlashes()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Rec");
        QVERIFY(!item("badgeBox")->isVisible()); // the key's own look has no badge
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        QTRY_VERIFY(item("badgeBox")->isVisible());
        QVERIFY(!item("flashBox")->isEnabled());   // nothing to flash yet
        QVERIFY(!item("badgeChip")->isVisible());
        QVERIFY(!item("badgeHint")->isVisible());
        auto *box = item("badgeBox");
        box->setProperty("currentIndex", 1); // REC
        QMetaObject::invokeMethod(box, "activated", Q_ARG(int, 1));
        QCOMPARE(keyOn("a", 3)->looks[0].badge, QString("rec"));
        QVERIFY(!keyOn("a", 3)->looks[0].blink);
        QVERIFY(item("flashBox")->isEnabled());
        QVERIFY(item("badgeChip")->isVisible());
        QVERIFY(item("badgeHint")->isVisible()); // no words and no picture of its own: the key's, with the badge
        click(item("flashBox"));
        QVERIFY(keyOn("a", 3)->looks[0].blink);
        QCOMPARE(keyOn("a", 3)->text, QString("Rec")); // the key itself is untouched
        edit(item("labelField"), "Live now");
        QVERIFY(!item("badgeHint")->isVisible());
        // another look has its own badge, and the chooser follows the look that is chosen
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 3);
        QCOMPARE(item("badgeBox")->property("currentIndex").toInt(), 0);
        QVERIFY(!item("flashBox")->property("checked").toBool());
        click(lookTabs()[1]);
        QTRY_COMPARE(item("badgeBox")->property("currentIndex").toInt(), 1);
        QVERIFY(item("flashBox")->property("checked").toBool());
        // choosing None takes the badge and the flashing away
        box->setProperty("currentIndex", 0);
        QMetaObject::invokeMethod(box, "activated", Q_ARG(int, 0));
        QVERIFY(keyOn("a", 3)->looks[0].badge.isEmpty() && !keyOn("a", 3)->looks[0].blink);
        QVERIFY(!item("flashBox")->isEnabled());
    }
    // --- an icon can be typed by its name (the chooser may not list every icon, e.g. KDeck's own kdeck.home) -----------------------------------------
    void anIconCanBeTypedByItsNameAndTheFieldFollowsTheKeyAndTheLook()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Home");
        QVERIFY(item("iconNameField")->isEnabled());
        QVERIFY(item("iconNameField")->property("text").toString().isEmpty());
        edit(item("iconNameField"), "  kdeck.home  "); // blanks around it do not count
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:kdeck.home"));
        QCOMPARE(item("iconNameField")->property("text").toString(), QString("kdeck.home"));
        QVERIFY(item("iconError")->property("text").toString().isEmpty());
        edit(item("iconNameField"), "kdeck.home|go-home"); // a chain: the first the theme has
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:kdeck.home|go-home"));
        // what is not a name is refused with the reason, and nothing changes
        edit(item("iconNameField"), "../../etc/passwd");
        QVERIFY(!item("iconError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:kdeck.home|go-home"));
        // an empty field is not "remove the icon" (the Remove button is): it shows what the key has again
        edit(item("iconNameField"), "");
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:kdeck.home|go-home"));
        QTRY_COMPARE(item("iconNameField")->property("text").toString(), QString("kdeck.home|go-home"));
        // the field follows the key that is selected...
        selectKey(4);
        QTRY_VERIFY(item("iconNameField")->property("text").toString().isEmpty());
        selectKey(3);
        QTRY_COMPARE(item("iconNameField")->property("text").toString(), QString("kdeck.home|go-home"));
        // ...an icon chosen in the chooser (it calls useThemeIcon)...
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useThemeIcon", Q_ARG(QVariant, QString("audio-volume-high"))));
        QTRY_COMPARE(item("iconNameField")->property("text").toString(), QString("audio-volume-high"));
        // ...and the look that is being edited: another look has its own picture
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        click(lookTabs()[1]);
        QTRY_VERIFY(item("iconNameField")->property("text").toString().isEmpty());
        edit(item("iconNameField"), "kdeck.mic");
        QCOMPARE(keyOn("a", 3)->looks[0].iconPath, QString("theme:kdeck.mic"));
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:audio-volume-high")); // the first look is untouched
        click(lookTabs()[0]);
        QTRY_COMPARE(item("iconNameField")->property("text").toString(), QString("audio-volume-high"));
        // removing the picture empties the field
        click(item("removeIconButton"));
        QTRY_VERIFY(item("iconNameField")->property("text").toString().isEmpty());
        QVERIFY(keyOn("a", 3)->iconPath.isEmpty());
        // a picture from a file is not a theme icon: there is no name to show
        QVERIFY(m_editor->setKeyIcon(3, "/tmp/some.png").isEmpty());
        QTRY_VERIFY(item("iconNameField")->property("text").toString().isEmpty());
    }
    // What is typed in the field is not taken away while it is being typed, by a change that arrives meanwhile (a settings change, another control)
    void whatIsBeingTypedInTheIconNameFieldIsNotOverwrittenByAChangeMeanwhile()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("iconNameField"), "kdeck.home");
        auto *field = item("iconNameField");
        QVERIFY(QMetaObject::invokeMethod(field, "forceActiveFocus"));
        if (!field->property("activeFocus").toBool())
            QSKIP("this platform gives no focus to the field, so typing in it cannot be simulated");
        field->setProperty("text", "kdeck.ho"); // half typed, not accepted yet
        edit(item("labelField"), "Home"); // something else changes the key meanwhile
        QCOMPARE(field->property("text").toString(), QString("kdeck.ho"));
        m_editor->setProperty("brightness", 40); // and a setting of the whole profile (it announces settingsChanged, which the field listens to)
        QCOMPARE(field->property("text").toString(), QString("kdeck.ho"));
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:kdeck.home")); // and nothing was applied
    }
    void theLargeCellTakesATypedIconNameToo()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        edit(item("iconNameField"), "kdeck.obs_folder");
        QCOMPARE(m_editor->largeCellPicture(), QString("theme:kdeck.obs_folder"));
        QCOMPARE(item("iconNameField")->property("text").toString(), QString("kdeck.obs_folder"));
        edit(item("iconNameField"), "bad name");
        QVERIFY(!item("iconError")->property("text").toString().isEmpty());
        QCOMPARE(m_editor->largeCellPicture(), QString("theme:kdeck.obs_folder"));
        selectKey(3); // a key shows its own, not the cell's
        QTRY_VERIFY(item("iconNameField")->property("text").toString().isEmpty());
    }
    void theLabelAndPictureControlsEditTheChosenLook()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Mic on");
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        click(lookTabs()[1]);
        QCOMPARE(lookOf(), 1);
        QCOMPARE(item("labelField")->property("text").toString(), QString()); // its own, still empty: not look 1's
        edit(item("labelField"), "Mic off");
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useThemeIcon", Q_ARG(QVariant, QString("microphone-sensitivity-muted"))));
        QCOMPARE(keyOn("a", 3)->text, QString("Mic on"));
        QCOMPARE(keyOn("a", 3)->looks[0].text, QString("Mic off"));
        QCOMPARE(keyOn("a", 3)->looks[0].iconPath, QString("theme:microphone-sensitivity-muted"));
        QVERIFY(keyOn("a", 3)->iconPath.isEmpty());
        // the picture's Remove button is for this look
        QTRY_VERIFY(item("removeIconButton")->isEnabled());
        click(item("removeIconButton"));
        QVERIFY(keyOn("a", 3)->looks[0].iconPath.isEmpty());
        // back on look 1 its own words show
        click(lookTabs()[0]);
        QCOMPARE(item("labelField")->property("text").toString(), QString("Mic on"));
        QVERIFY(!item("removeIconButton")->isEnabled()); // look 1 has no picture
    }
    void aPickedPictureGoesToTheChosenLook()
    {
        QTemporaryDir src, store;
        QImage img(120, 60, QImage::Format_RGB32);
        img.fill(Qt::cyan);
        QVERIFY(img.save(src.filePath("p.png")));
        m_editor->setIconStore(IconStore(store.path()));
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "x");
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        click(lookTabs()[1]);
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useIcon", Q_ARG(QVariant, QUrl::fromLocalFile(src.filePath("p.png")))));
        QVERIFY(keyOn("a", 3)->iconPath.isEmpty());
        QVERIFY(keyOn("a", 3)->looks[0].iconPath.startsWith(store.path()));
    }
    void aLookIsRemovedFromItsTab()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "one");
        click(item("addLookButton"));
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 3);
        click(lookTabs()[1]);
        edit(item("labelField"), "two");
        click(lookTabs()[2]);
        edit(item("labelField"), "three");
        QCOMPARE(lookOf(), 2);
        click(item("removeLookButton")); // the one that is chosen, "three"
        QTRY_COMPARE(lookTabs().size(), 2);
        QVERIFY2(lookOf() < 2, "the chosen tab must still exist");
        QCOMPARE(keyOn("a", 3)->looks.size(), 1);
        QCOMPARE(keyOn("a", 3)->looks[0].text, QString("two"));
        QCOMPARE(item("labelField")->property("text").toString(), lookOf() == 0 ? QString("one") : QString("two"));
        click(lookTabs()[0]);
        click(item("removeLookButton")); // the first one: the next takes its place
        QTRY_COMPARE(lookTabs().size(), 1);
        QCOMPARE(keyOn("a", 3)->text, QString("two"));
        QVERIFY(keyOn("a", 3)->looks.isEmpty());
        QVERIFY(!item("removeLookButton")->isVisible());
    }
    void thePressCanMoveOnToTheNextLook()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "x"); // a key with nothing on it at all is not kept
        click(item("addLookButton"));
        QTRY_VERIFY(item("cycleBox")->isVisible());
        QVERIFY(!item("cycleBox")->property("checked").toBool());
        click(item("cycleBox"));
        QVERIFY(keyOn("a", 3)->cycle);
        click(item("cycleBox"));
        QVERIFY(!keyOn("a", 3)->cycle);
        click(item("cycleBox"));
        QTRY_VERIFY(keyOn("a", 3)->cycle);
        // taking the last extra look away turns it off, and the box goes with the second look
        click(item("removeLookButton"));
        QTRY_VERIFY(!item("cycleBox")->isVisible());
        QVERIFY(!keyOn("a", 3)->cycle);
        // a key that cycles shows the state when it is selected again
        click(item("addLookButton"));
        QTRY_VERIFY(item("cycleBox")->isVisible());
        QVERIFY(!item("cycleBox")->property("checked").toBool());
        click(item("cycleBox"));
        selectKey(4);
        QTRY_VERIFY(!item("cycleBox")->isVisible());
        selectKey(3);
        QTRY_VERIFY(item("cycleBox")->property("checked").toBool());
    }
    void anotherKeyStartsOnItsFirstLook()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        click(lookTabs()[1]);
        QCOMPARE(lookOf(), 1);
        selectKey(4);
        QCOMPARE(lookOf(), 0);
        QCOMPARE(lookTabs().size(), 1);
        // a key that has looks of its own starts on its first too, not on the number the last key was left on
        selectKey(5);
        edit(item("labelField"), "five");
        click(item("addLookButton"));
        QTRY_COMPARE(lookTabs().size(), 2);
        click(lookTabs()[1]);
        QCOMPARE(lookOf(), 1);
        selectKey(3); // the same number of looks: only a reset can put the tab back on the first
        QTRY_COMPARE(lookTabs().size(), 2);
        QCOMPARE(lookOf(), 0);
        selectKey(4);
        selectKey(3); // and back: the tabs are as they were, on the first look
        QCOMPARE(lookTabs().size(), 2);
        QCOMPARE(lookOf(), 0);
    }

    // --- OBS ----------------------------------------------------------------------------------------------------------
    void theObsKindsAreInTheKeyEditorAndTheNameFieldComesOnlyWhereANameIsNeeded()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Rec");
        QVERIFY(!item("obsNameField")->isVisible());
        QVERIFY(!item("obsHint")->isVisible());
        for (const char *kind : {"obs-record", "obs-stream", "obs-virtualcam", "obs-studiomode"}) {
            pick(item("kindBox"), kind); // these need nothing typed: they apply at once
            QCOMPARE(keyOn("a", 3)->action->type, Action::Obs);
            QCOMPARE(QString("obs-") + Action::obsOpName(keyOn("a", 3)->action->obsOp), QString(kind));
            QVERIFY(!item("obsNameField")->isVisible());
            QVERIFY(item("obsHint")->isVisible());
        }
        pick(item("kindBox"), "obs-scene");
        QVERIFY(item("obsNameField")->isVisible());
        QVERIFY(item("obsNameField")->property("placeholderText").toString().contains("scene", Qt::CaseInsensitive));
        edit(item("obsNameField"), "Game");
        QCOMPARE(keyOn("a", 3)->action->obsOp, Action::ObsScene);
        QCOMPARE(keyOn("a", 3)->action->target, QString("Game"));
        pick(item("kindBox"), "obs-mute");
        QVERIFY(item("obsNameField")->property("placeholderText").toString().contains("input", Qt::CaseInsensitive));
        edit(item("obsNameField"), "Mic");
        QCOMPARE(keyOn("a", 3)->action->obsOp, Action::ObsMute);
        QCOMPARE(keyOn("a", 3)->action->target, QString("Mic"));
        // another key starts clean, and coming back shows the name again
        selectKey(0);
        QVERIFY(!item("obsNameField")->isVisible());
        selectKey(3);
        QVERIFY(item("obsNameField")->isVisible());
        QCOMPARE(item("obsNameField")->property("text").toString(), QString("Mic"));
        QVERIFY(item("kindBox")->property("currentValue").toString() == "obs-mute");
        // two keys that name different things: each shows its own name, not the last one typed
        selectKey(5);
        edit(item("labelField"), "Talk");
        pick(item("kindBox"), "obs-scene");
        edit(item("obsNameField"), "Talk scene");
        selectKey(3);
        QTRY_COMPARE(item("obsNameField")->property("text").toString(), QString("Mic"));
        selectKey(5);
        QTRY_COMPARE(item("obsNameField")->property("text").toString(), QString("Talk scene"));
    }
    void aMissingSceneNameIsRefusedWithTheReasonAndNothingIsStored()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Scene");
        pick(item("kindBox"), "obs-scene");
        edit(item("obsNameField"), "");
        QVERIFY(item("actionError")->isVisible());
        QVERIFY2(item("actionError")->property("text").toString().contains("scene", Qt::CaseInsensitive), qPrintable(item("actionError")->property("text").toString()));
        QVERIFY(!keyOn("a", 3)->action || keyOn("a", 3)->action->type != Action::Obs);
    }
    void theHintSaysWhatAnObsKeyCanShowOnlyWhereItCanShowIt()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Rec");
        pick(item("kindBox"), "obs-record");
        QVERIFY(item("obsHint")->property("text").toString().contains("second look")); // the normal press shows state
        click(item("slotTab1"));
        QVERIFY(!item("obsHint")->property("text").toString().contains("second look")); // the held press does not
        QVERIFY(item("obsHint")->property("text").toString().contains("WebSocket"));
    }
    // --- the system's sound ---------------------------------------------------------------------------------------------------------
    void theAudioKindsAreInTheEditorApplyAtOnceAndTheHintSaysHowToShowTheState()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Mic");
        QVERIFY(!item("audioHint")->isVisible()); // only for the audio kinds
        pick(item("kindBox"), "audio-micmute"); // nothing to type: it applies at once
        QVERIFY(keyOn("a", 3)->action && keyOn("a", 3)->action->type == Action::Audio);
        QCOMPARE(keyOn("a", 3)->action->audioOp, Action::AudioMicMute);
        QVERIFY(item("audioHint")->isVisible());
        QVERIFY(!item("obsNameField")->isVisible());
        QVERIFY(!item("obsHint")->isVisible()); // it is not OBS
        QVERIFY(item("audioHint")->property("text").toString().contains("second look")); // the normal press shows state
        click(item("slotTab1"));
        QVERIFY(!item("audioHint")->property("text").toString().contains("second look")); // the held press does not
        click(item("slotTab0"));
        pick(item("kindBox"), "audio-speakermute");
        QCOMPARE(keyOn("a", 3)->action->audioOp, Action::AudioSpeakerMute);
        pick(item("kindBox"), "none");
        QVERIFY(!keyOn("a", 3)->action);
        QVERIFY(!item("audioHint")->isVisible());
    }
    void theNewObsKindsAreInTheEditorAndTheOnesThatNeedNothingApplyAtOnce()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Go");
        const QList<QPair<const char *, Action::ObsOp>> alone{{"obs-replaybuffer", Action::ObsReplayBuffer}, {"obs-savereplay", Action::ObsSaveReplay},
                                                               {"obs-transition", Action::ObsTransition}, {"obs-screenshot", Action::ObsScreenshot}};
        for (const auto &k : alone) {
            pick(item("kindBox"), k.first);
            QVERIFY2(keyOn("a", 3)->action && keyOn("a", 3)->action->type == Action::Obs, k.first);
            QCOMPARE(keyOn("a", 3)->action->obsOp, k.second);
            QVERIFY(!item("obsNameField")->isVisible());
            QVERIFY(!item("obsSceneField")->isVisible());
        }
        struct Named {
            const char *kind, *word;
            Action::ObsOp op;
        };
        for (const Named &n : {Named{"obs-previewscene", "scene", Action::ObsPreviewScene}, Named{"obs-scenetransition", "transition", Action::ObsSceneTransition},
                               Named{"obs-scenecollection", "collection", Action::ObsSceneCollection}, Named{"obs-profile", "profile", Action::ObsProfile}}) {
            pick(item("kindBox"), n.kind);
            QVERIFY2(item("obsNameField")->isVisible(), n.kind);
            QVERIFY2(!item("obsSceneField")->isVisible(), n.kind); // only a source is in a scene
            QVERIFY2(item("obsNameField")->property("placeholderText").toString().contains(n.word, Qt::CaseInsensitive), n.kind);
            QVERIFY2(item("obsNameLabel")->property("text").toString().contains(n.word, Qt::CaseInsensitive), n.kind);
            edit(item("obsNameField"), QString("Name of ") + n.word);
            QVERIFY2(keyOn("a", 3)->action && keyOn("a", 3)->action->obsOp == n.op, n.kind);
            QCOMPARE(keyOn("a", 3)->action->target, QString("Name of ") + n.word);
            QVERIFY(!item("actionError")->isVisible());
        }
    }
    void aSourceNeedsASceneAndAShownAgainWithBoth()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Cam");
        pick(item("kindBox"), "obs-source");
        QVERIFY(item("obsNameField")->isVisible());
        QVERIFY(item("obsSceneField")->isVisible());
        QVERIFY(item("obsNameField")->property("placeholderText").toString().contains("source", Qt::CaseInsensitive));
        edit(item("obsNameField"), "Webcam"); // no scene yet: refused, with the reason, and nothing stored
        QVERIFY(item("actionError")->isVisible());
        QVERIFY2(item("actionError")->property("text").toString().contains("scene", Qt::CaseInsensitive), qPrintable(item("actionError")->property("text").toString()));
        QVERIFY(!keyOn("a", 3)->action || keyOn("a", 3)->action->type != Action::Obs);
        edit(item("obsSceneField"), "Talk");
        QVERIFY(!item("actionError")->isVisible());
        QCOMPARE(keyOn("a", 3)->action->obsOp, Action::ObsSource);
        QCOMPARE(keyOn("a", 3)->action->target, QString("Webcam"));
        QCOMPARE(keyOn("a", 3)->action->obsScene, QString("Talk"));
        // typing the scene while the source is still empty is not an error: the person is not done
        selectKey(5);
        edit(item("labelField"), "Other");
        pick(item("kindBox"), "obs-source");
        edit(item("obsSceneField"), "Game");
        QVERIFY(!item("actionError")->isVisible());
        QVERIFY(!keyOn("a", 5)->action || keyOn("a", 5)->action->type != Action::Obs);
        // each key shows its own scene and source
        selectKey(3);
        QTRY_COMPARE(item("obsNameField")->property("text").toString(), QString("Webcam"));
        QCOMPARE(item("obsSceneField")->property("text").toString(), QString("Talk"));
        selectKey(0);
        QVERIFY(!item("obsSceneField")->isVisible());
        QCOMPARE(item("obsSceneField")->property("text").toString(), QString());
        // and the held press has a scene of its own: it is not the normal press's
        selectKey(3);
        click(item("slotTab1"));
        pick(item("kindBox"), "obs-source");
        edit(item("obsSceneField"), "Game");
        edit(item("obsNameField"), "Overlay");
        QCOMPARE(keyOn("a", 3)->longPress.action->obsScene, QString("Game"));
        QCOMPARE(keyOn("a", 3)->action->obsScene, QString("Talk"));
        click(item("slotTab0"));
        QTRY_COMPARE(item("obsSceneField")->property("text").toString(), QString("Talk"));
    }
    void theHintOfAKeyThatShowsNoStateDoesNotPromiseOne()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Clip");
        pick(item("kindBox"), "obs-replaybuffer");
        QVERIFY(item("obsHint")->property("text").toString().contains("second look"));
        for (const char *kind : {"obs-savereplay", "obs-transition", "obs-screenshot"}) {
            pick(item("kindBox"), kind);
            QVERIFY2(!item("obsHint")->property("text").toString().contains("second look"), kind);
            QVERIFY2(item("obsHint")->property("text").toString().contains("WebSocket"), kind);
        }
        QVERIFY(item("obsHint")->property("text").toString().contains("Pictures")); // where the screenshot goes (the last one picked)
    }

    // --- choosing from what OBS has -----------------------------------------------------------------------------------------------
    void whatOBSHasCanBeChosenInsteadOfTyped()
    {
        auto d = startDaemon();
        QVERIFY(d);
        startObsWithLists(*d);
        m_view = makeView(673, 1100); // tall, so the picture of it shows the whole form
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Go");
        pick(item("kindBox"), "obs-scene");
        QTRY_VERIFY(item("obsChoiceBox")->isVisible());
        QCOMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Game", "Talk"})); // in OBS's order, after the first entry that says "choose"
        pick(item("obsChoiceBox"), "Talk");
        QCOMPARE(item("obsNameField")->property("text").toString(), QString("Talk"));
        QCOMPARE(keyOn("a", 3)->action->obsOp, Action::ObsScene);
        QCOMPARE(keyOn("a", 3)->action->target, QString("Talk"));
        QCOMPARE(item("obsChoiceBox")->property("currentIndex").toInt(), 0); // back on "choose": it is not a second place that shows the name
        // another kind asks for another list
        pick(item("kindBox"), "obs-mute");
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Mic/Aux", "Desktop Audio"}));
        shot("obs_choosers");
        pick(item("obsChoiceBox"), "Desktop Audio");
        QCOMPARE(keyOn("a", 3)->action->obsOp, Action::ObsMute);
        QCOMPARE(keyOn("a", 3)->action->target, QString("Desktop Audio"));
        // a name OBS does not have can still be typed (the key may be for another collection)
        edit(item("obsNameField"), "Not in the list");
        QCOMPARE(keyOn("a", 3)->action->target, QString("Not in the list"));
        // kinds with no name have no chooser
        pick(item("kindBox"), "obs-record");
        QVERIFY(!item("obsChoiceBox")->isVisible());
    }
    void aSourceIsChosenInASceneThatIsChosenToo()
    {
        auto d = startDaemon();
        QVERIFY(d);
        startObsWithLists(*d);
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Cam");
        pick(item("kindBox"), "obs-source");
        QTRY_COMPARE(choicesOf("obsSceneChoiceBox"), (QStringList{"", "Game", "Talk"}));
        QVERIFY(!item("obsChoiceBox")->isVisible()); // sources of which scene? not known yet
        pick(item("obsSceneChoiceBox"), "Talk");
        QCOMPARE(item("obsSceneField")->property("text").toString(), QString("Talk"));
        QVERIFY2(!item("actionError")->isVisible(), "the source is not typed yet: that is not an error");
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Talk cam"})); // the sources of THAT scene
        pick(item("obsChoiceBox"), "Talk cam");
        QCOMPARE(keyOn("a", 3)->action->obsOp, Action::ObsSource);
        QCOMPARE(keyOn("a", 3)->action->target, QString("Talk cam"));
        QCOMPARE(keyOn("a", 3)->action->obsScene, QString("Talk"));
        // another scene, another list
        edit(item("obsSceneField"), "Game");
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Game cam"}));
    }
    void anAnswerForWhatIsNoLongerAskedIsIgnored()
    {
        auto d = startDaemon();
        QVERIFY(d);
        startObsWithLists(*d);
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Go");
        pick(item("kindBox"), "obs-scene");
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Game", "Talk"}));
        pick(item("kindBox"), "obs-mute");
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Mic/Aux", "Desktop Audio"}));
        // the scenes arrive late, after the person moved on to inputs
        Q_EMIT m_link->obsListReady("scenes", QString(), true, QStringList{"Late scene"}, QString());
        QCOMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Mic/Aux", "Desktop Audio"}));
        // and the sources of a scene that is no longer the one typed
        pick(item("kindBox"), "obs-source");
        edit(item("obsSceneField"), "Game");
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Game cam"}));
        Q_EMIT m_link->obsListReady("sources", "Talk", true, QStringList{"Wrong"}, QString());
        QCOMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Game cam"}));
    }
    void aSourceWhoseSceneIsNotTypedYetAsksNothingAndSaysNothing()
    {
        auto d = startDaemon();
        QVERIFY(d);
        startObsWithLists(*d);
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Cam");
        pick(item("kindBox"), "obs-source");
        QTRY_COMPARE(choicesOf("obsSceneChoiceBox"), (QStringList{"", "Game", "Talk"}));
        QTest::qWait(300); // time for a request that should not have been made to come back with its refusal
        QVERIFY2(!item("obsChoiceNote")->isVisible(), qPrintable(item("obsChoiceNote")->property("text").toString()));
        QVERIFY(!item("obsChoiceBox")->isVisible());
    }
    void whenOBSBecomesReachableWhileTheEditorIsOpenTheListsAppear()
    {
        auto d = startDaemon();
        QVERIFY(d);
        listScript(*d);
        m_link->start();
        QTRY_VERIFY(m_link->running());
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Go");
        pick(item("kindBox"), "obs-scene");
        QTRY_VERIFY(item("obsChoiceNote")->isVisible()); // OBS is not connected: type the name
        QVERIFY(!item("obsChoiceBox")->isVisible());
        ObsConnection c;
        c.port = d->fake->port();
        QVERIFY(d->obs->setConnection(c).isEmpty());
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Game", "Talk"})); // nothing was clicked: it asked by itself
        QVERIFY(!item("obsChoiceNote")->isVisible());
    }
    void withoutOBSThereIsNoChooserAndTheNoteSaysWhyAndTypingStillWorks()
    {
        m_view = makeView(); // no daemon at all
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Go");
        pick(item("kindBox"), "obs-scene");
        QVERIFY(!item("obsChoiceBox")->isVisible());
        QVERIFY(item("obsChoiceNote")->isVisible());
        QVERIFY2(item("obsChoiceNote")->property("text").toString().contains("Settings"), qPrintable(item("obsChoiceNote")->property("text").toString()));
        edit(item("obsNameField"), "Typed");
        QCOMPARE(keyOn("a", 3)->action->target, QString("Typed"));
    }
    void aListThatCouldNotBeMadeSaysWhyAndCanBeAskedForAgain()
    {
        auto d = startDaemon();
        QVERIFY(d);
        startObsWithLists(*d);
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Go");
        pick(item("kindBox"), "obs-scene");
        QTRY_VERIFY(item("obsChoiceBox")->isVisible());
        d->fake->setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            if (type == "GetSceneList")
                a.code = 600, a.comment = "OBS cannot do that right now";
            return a;
        });
        click(item("obsRefreshButton"));
        QTRY_VERIFY(!item("obsChoiceBox")->isVisible());
        QTRY_VERIFY2(item("obsChoiceNote")->property("text").toString().contains("cannot do that"), qPrintable(item("obsChoiceNote")->property("text").toString()));
        edit(item("obsNameField"), "Typed anyway");
        QCOMPARE(keyOn("a", 3)->action->target, QString("Typed anyway"));
        d->fake->setScript([](const QString &type, const QJsonObject &) {
            FakeObs::Answer a;
            if (type == "GetSceneList")
                a.data = {{"scenes", QJsonArray{QJsonObject{{"sceneName", "Back again"}, {"sceneIndex", 0}}}}};
            return a;
        });
        click(item("obsRefreshButton"));
        QTRY_COMPARE(choicesOf("obsChoiceBox"), (QStringList{"", "Back again"}));
    }

    void aKeyThatControlsObsAndAKeyThatCyclesAreRefusedTogetherWithTheReason()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        edit(item("labelField"), "Rec");
        click(item("addLookButton"));
        QTRY_VERIFY(item("cycleBox")->isVisible());
        click(item("cycleBox"));
        QVERIFY(keyOn("a", 3)->cycle);
        pick(item("kindBox"), "obs-record");
        QVERIFY(item("actionError")->isVisible());
        QVERIFY2(item("actionError")->property("text").toString().contains("OBS"), qPrintable(item("actionError")->property("text").toString()));
        QVERIFY(!keyOn("a", 3)->action || keyOn("a", 3)->action->type != Action::Obs);
    }

    void withoutADaemonTheObsSectionSaysNothingIsConnectedAndCannotSave()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QVERIFY(item("obsStatus")->isVisible());
        QVERIFY2(item("obsStatus")->property("text").toString().contains("Not connected"), qPrintable(item("obsStatus")->property("text").toString()));
        QVERIFY(!item("obsSaveButton")->isEnabled()); // nobody to tell
        QCOMPARE(item("obsHostField")->property("text").toString(), QString("127.0.0.1"));
        QCOMPARE(item("obsPortBox")->property("value").toInt(), 4455);
        QVERIFY(!item("obsForgetPasswordButton")->isVisible());
    }
    void savingAConnectionConnectsAndTheStatusAndTheSavedPasswordAreShown()
    {
        auto d = startDaemon();
        QVERIFY(d);
        m_link->start();
        QTRY_VERIFY(m_link->running());
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QTRY_VERIFY(item("obsSaveButton")->isEnabled());
        QCOMPARE(item("obsPasswordField")->property("echoMode").toInt(), 2); // TextInput.Password: the dots, never the text
        item("obsHostField")->setProperty("text", "127.0.0.1");
        item("obsPortBox")->setProperty("value", int(d->fake->port()));
        item("obsPasswordField")->setProperty("text", "hunter2");
        d->fake->requirePassword("salt", "challenge", ObsClient::authenticationString("hunter2", "salt", "challenge"));
        click(item("obsSaveButton"));
        QTRY_COMPARE(item("obsStatus")->property("text").toString(), QString("Connected to OBS"));
        QTRY_VERIFY(item("obsForgetPasswordButton")->isVisible());
        QCOMPARE(item("obsPasswordField")->property("text").toString(), QString()); // never shown again
        QVERIFY(item("obsPasswordField")->property("placeholderText").toString().contains("saved"));
        QCOMPARE(item("obsPortBox")->property("value").toInt(), int(d->fake->port()));
        // only the address changes: an empty password field keeps the saved one, and it still gets in
        item("obsHostField")->setProperty("text", "localhost");
        click(item("obsSaveButton"));
        QTRY_COMPARE(d->obs->host(), QString("localhost"));
        QTRY_COMPARE(item("obsStatus")->property("text").toString(), QString("Connected to OBS"));
        QVERIFY(d->obs->hasPassword());
        // and the saved password can be removed (OBS then refuses us: it wants one)
        click(item("obsForgetPasswordButton"));
        QTRY_VERIFY(!d->obs->hasPassword());
        QTRY_VERIFY(item("obsStatus")->property("text").toString().contains("password", Qt::CaseInsensitive));
        QVERIFY(!item("obsForgetPasswordButton")->isVisible());
        shot("obs_settings");
    }
    // The status flips on every retry while OBS cannot be reached, and a window that has lost the focus (to read OBS's port) has no field
    // with the focus: what is being typed must survive both.
    void whatIsTypedInTheObsFieldsSurvivesTheStatusChanging()
    {
        auto d = startDaemon();
        QVERIFY(d);
        ObsConnection c;
        c.port = d->fake->port();
        QVERIFY(d->obs->setConnection(c).isEmpty());
        m_link->start();
        QTRY_VERIFY(m_link->running());
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QTRY_COMPARE(item("obsStatus")->property("text").toString(), QString("Connected to OBS"));
        item("obsHostField")->setProperty("text", "typed-host");
        item("obsPortBox")->setProperty("value", 4466);
        item("obsPasswordField")->setProperty("text", "typed-secret");
        QStringList statuses;
        QMetaObject::Connection conn = connect(m_link.get(), &DaemonLink::obsChanged, this, [&] { statuses << m_link->obsStatus(); });
        d->fake->closeAll(QWebSocketProtocol::CloseCodeGoingAway); // OBS goes away and the daemon retries every 20-80 ms
        QTRY_VERIFY(statuses.size() >= 2);
        QTRY_COMPARE(item("obsStatus")->property("text").toString(), QString("Connected to OBS"));
        QTest::qWait(150);
        QObject::disconnect(conn);
        QCOMPARE(item("obsHostField")->property("text").toString(), QString("typed-host"));
        QCOMPARE(item("obsPortBox")->property("value").toInt(), 4466);
        QCOMPARE(item("obsPasswordField")->property("text").toString(), QString("typed-secret"));
        // but a change of the connection itself (here, by another program over the bus) is shown
        ObsConnection other;
        other.host = "localhost";
        other.port = d->fake->port();
        QVERIFY(d->obs->setConnection(other).isEmpty());
        QTRY_COMPARE(item("obsHostField")->property("text").toString(), QString("localhost"));
        QCOMPARE(item("obsPasswordField")->property("text").toString(), QString());
        // each of the three on its own is enough
        item("obsPasswordField")->setProperty("text", "typed-again");
        other.password = "now-there"; // only the saved password's presence changes
        QVERIFY(d->obs->setConnection(other).isEmpty());
        QTRY_VERIFY(m_link->obsHasPassword());
        QTRY_COMPARE(item("obsPasswordField")->property("text").toString(), QString());
        item("obsHostField")->setProperty("text", "typed-again");
        other.port = quint16(d->fake->port() == 4470 ? 4471 : 4470); // only the port changes
        QVERIFY(d->obs->setConnection(other).isEmpty());
        QTRY_COMPARE(item("obsPortBox")->property("value").toInt(), int(other.port));
        QCOMPARE(item("obsHostField")->property("text").toString(), QString("localhost"));
    }
    void aConnectionThatCannotBeUsedIsExplainedUnderTheButton()
    {
        auto d = startDaemon();
        QVERIFY(d);
        m_link->start();
        QTRY_VERIFY(m_link->running());
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QTRY_VERIFY(item("obsSaveButton")->isEnabled());
        QVERIFY(!item("obsResult")->isVisible());
        item("obsHostField")->setProperty("text", "bad host");
        click(item("obsSaveButton"));
        QTRY_VERIFY(item("obsResult")->isVisible());
        QVERIFY2(item("obsResult")->property("text").toString().contains("host", Qt::CaseInsensitive), qPrintable(item("obsResult")->property("text").toString()));
        // fixing it clears the message
        item("obsHostField")->setProperty("text", "127.0.0.1");
        item("obsPortBox")->setProperty("value", int(d->fake->port()));
        click(item("obsSaveButton"));
        QTRY_VERIFY(!item("obsResult")->isVisible());
        QTRY_COMPARE(item("obsStatus")->property("text").toString(), QString("Connected to OBS"));
    }
    void aWrongPasswordAndAnOBSThatIsNotThereAreSaidInTheStatus()
    {
        auto d = startDaemon();
        QVERIFY(d);
        m_link->start();
        QTRY_VERIFY(m_link->running());
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QTRY_VERIFY(item("obsSaveButton")->isEnabled());
        d->fake->requirePassword("salt", "challenge", "not what the client computes");
        item("obsPortBox")->setProperty("value", int(d->fake->port()));
        item("obsPasswordField")->setProperty("text", "wrong");
        click(item("obsSaveButton"));
        QTRY_VERIFY(item("obsStatus")->property("text").toString().contains("password", Qt::CaseInsensitive));
        // OBS closed: nothing listens on that port any more
        const int port = int(d->fake->port());
        delete d->fake;
        d->fake = nullptr;
        item("obsPortBox")->setProperty("value", port);
        item("obsPasswordField")->setProperty("text", "x");
        click(item("obsSaveButton"));
        QTRY_VERIFY2(item("obsStatus")->property("text").toString().contains("reach", Qt::CaseInsensitive), qPrintable(item("obsStatus")->property("text").toString() + " / " + d->obs->status() + " / " + d->obs->statusError()));
    }
    void thePageChoiceShowsForGotoAndFolder()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(!item("pageBox")->isVisible());
        pick(item("kindBox"), "folder");
        QVERIFY(item("pageBox")->isVisible());
        pick(item("kindBox"), "goto");
        QVERIFY(item("pageBox")->isVisible());
        pick(item("kindBox"), "next");
        QVERIFY(!item("pageBox")->isVisible());
    }
    void holdIsAChoiceForKeysClicksAndScrolls()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "keys");
        edit(item("keysField"), "f9");
        QVERIFY(item("holdBox")->isVisible());
        QVERIFY(!keyOn("a", 3)->action->hold);
        click(item("holdBox"));
        QVERIFY(keyOn("a", 3)->action->hold);
        pick(item("kindBox"), "next");
        QVERIFY(!item("holdBox")->isVisible());
    }
    void clickAndScrollHaveTheirOwnFields()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "click");
        QVERIFY(keyOn("a", 3) && keyOn("a", 3)->action && keyOn("a", 3)->action->type == Action::Click); // applied with a default
        QVERIFY(item("buttonBox")->isVisible());
        pick(item("buttonBox"), "right");
        QCOMPARE(keyOn("a", 3)->action->mouseButton, 273);
        pick(item("kindBox"), "scroll");
        QVERIFY(item("directionBox")->isVisible());
        QVERIFY(item("notchesBox")->isVisible());
        pick(item("directionBox"), "down");
        QCOMPARE(keyOn("a", 3)->action->scrollDirection, int(Action::ScrollDown));
        item("notchesBox")->setProperty("value", 4);
        QMetaObject::invokeMethod(item("notchesBox"), "valueModified");
        QCOMPARE(keyOn("a", 3)->action->notches, 4);
    }
    void aCommandAndAMacroAreTyped()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "run");
        edit(item("runField"), "firefox --new-window \"a b\"");
        QCOMPARE(keyOn("a", 3)->action->program, QString("firefox"));
        edit(item("runField"), "   ");
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->action->program, QString("firefox"));
        pick(item("kindBox"), "macro");
        edit(item("macroField"), "ctrl+a; wait 100; click left");
        QCOMPARE(keyOn("a", 3)->action->steps.size(), 3);
    }
    void aNotificationIsTypedAsTitleAndText()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "notify");
        QVERIFY(item("notifyField")->isVisible());
        QVERIFY(!item("holdBox")->isVisible()); // there is nothing to hold
        QVERIFY(!keyOn("a", 3)); // nothing yet: no title to apply
        edit(item("notifyField"), "Build done | All tests passed");
        QVERIFY(keyOn("a", 3) && keyOn("a", 3)->action);
        QCOMPARE(keyOn("a", 3)->action->type, Action::Notify);
        QCOMPARE(keyOn("a", 3)->action->title, QString("Build done"));
        QCOMPARE(keyOn("a", 3)->action->message, QString("All tests passed"));
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
        edit(item("notifyField"), "| no title");
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->action->title, QString("Build done")); // the bad text changed nothing
        // and the editor shows what a key already does
        selectKey(4);
        selectKey(3);
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("notify"));
        QCOMPARE(item("notifyField")->property("text").toString(), QString("Build done | All tests passed"));
        QVERIFY(item("notifyField")->isVisible());
    }
    void pageActionsChooseATargetPage()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "next");
        QVERIFY(keyOn("a", 3)->nav && !keyOn("a", 3)->action);
        QCOMPARE(keyOn("a", 3)->nav->op, NavAction::Next);
        pick(item("kindBox"), "goto");
        QVERIFY(item("pageBox")->isVisible());
        QVERIFY(keyOn("a", 3)->nav);
        QCOMPARE(keyOn("a", 3)->nav->op, NavAction::Goto);
        pick(item("pageBox"), "c");
        QCOMPARE(keyOn("a", 3)->nav->page, QString("c"));
        pick(item("kindBox"), "folder");
        QCOMPARE(keyOn("a", 3)->nav->op, NavAction::Folder);
        QCOMPARE(keyOn("a", 3)->nav->page, QString("c")); // keeps the chosen page
        pick(item("kindBox"), "none");
        QVERIFY(!keyOn("a", 3));
    }
    void theEditorShowsWhatTheKeyAlreadyDoes()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(0); // Undo = ctrl+z
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("keys"));
        QCOMPARE(item("keysField")->property("text").toString(), QString("ctrl+z"));
        selectKey(1); // Terminal = run konsole
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("run"));
        QCOMPARE(item("runField")->property("text").toString(), QString("konsole"));
        selectKey(2); // Docs = folder -> page c
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("folder"));
        QCOMPARE(item("pageBox")->property("currentValue").toString(), QString("c"));
        selectKey(5); // nothing
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("none"));
        shot("key_editor");
    }
    void theLargeCellTakesAnActionAndNavigation()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("keys")); // F5 in the demo
        pick(item("kindBox"), "next");
        QVERIFY(keyOn("a", 13)->nav);
        shot("large_cell_selected");
    }
    void draggingAKeyOntoAnotherSwapsThem()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(0);
        dragCell(0, 1);
        QCOMPARE(cells()[1]->property("label").toString(), QString("Undo"));
        QCOMPARE(cells()[0]->property("label").toString(), QString("Terminal"));
        QCOMPARE(keyOn("a", 1)->text, QString("Undo"));
        QVERIFY(keyOn("a", 1)->action);
        QCOMPARE(keyOn("a", 0)->text, QString("Terminal"));
        QCOMPARE(m_view->rootObject()->property("selectedKey").toInt(), 1); // the editor follows the key that moved
        QCOMPARE(item("keysField")->property("text").toString(), QString("ctrl+z"));
    }
    void clearingAKeyRemovesItsLabelPictureAndAction()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(1);
        click(item("clearKeyButton"));
        QVERIFY(!keyOn("a", 1)); // the selected key, not just the first one
        QVERIFY(keyOn("a", 0));
        QCOMPARE(cells()[1]->property("label").toString(), QString());
    }
    void aPickedPictureGoesThroughTheIconStore()
    {
        QTemporaryDir src, store;
        QImage img(120, 60, QImage::Format_RGB32);
        img.fill(Qt::magenta);
        QVERIFY(img.save(src.filePath("p.png")));
        m_editor->setIconStore(IconStore(store.path()));
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useIcon", Q_ARG(QVariant, QUrl::fromLocalFile(src.filePath("p.png")))));
        QVERIFY(keyOn("a", 3));
        QVERIFY(keyOn("a", 3)->iconPath.startsWith(store.path()));
        QTRY_VERIFY(!cells()[3]->property("iconPath").toString().isEmpty());
        QVERIFY(item("removeIconButton")->isEnabled());
        selectKey(4);
        QVERIFY(!item("removeIconButton")->isEnabled()); // nothing to remove on a key without a picture
        selectKey(3);
        click(item("removeIconButton"));
        QVERIFY(!keyOn("a", 3));
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useIcon", Q_ARG(QVariant, QUrl::fromLocalFile(src.filePath("missing.png")))));
        QVERIFY(!item("iconError")->property("text").toString().isEmpty());
        QVERIFY(!keyOn("a", 3));
    }

    // --- pages ------------------------------------------------------------------------------------
    void aPageCanBeAddedAndRenamed()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QCOMPARE(all("pageChip").size(), 3);
        click(item("addPageButton"));
        QCOMPARE(all("pageChip").size(), 4);
        QCOMPARE(m_editor->profile().pages.size(), 4);
        const QString id = m_editor->selectedPage();
        QCOMPARE(item("pageNameField")->property("text").toString(), m_editor->profile().page(id)->name);
        edit(item("pageNameField"), "Games");
        QCOMPARE(m_editor->profile().page(id)->name, QString("Games"));
        QTRY_VERIFY(std::any_of(all("pageChip").cbegin(), all("pageChip").cend(), [](QQuickItem *i) { return i->property("text").toString() == "Games"; }));
    }
    void pageButtonsSizeThemselvesToTheirTextExactly()
    {
        // The label is a Qt Quick item, so the button is exactly as wide as the text plus its padding: nothing to clip.
        m_view = makeView();
        QVERIFY(m_view);
        QList<QQuickItem *> buttons = all("pageChip");
        buttons << item("addPageButton");
        for (QQuickItem *b : buttons) {
            QCOMPARE(b->width(), b->implicitWidth());
            QVERIFY2(b->implicitWidth() > b->property("leftPadding").toDouble() + b->property("rightPadding").toDouble(), qPrintable(b->objectName()));
        }
        // a longer name makes a wider button
        const qreal before = all("pageChip")[0]->width();
        m_editor->renamePage("a", "A much longer page name");
        QTRY_VERIFY(all("pageChip")[0]->width() > before + 50);
    }
    void aPageWithoutANameIsShownByNumberNeverByItsId()
    {
        DeckProfile p = demoProfile();
        p.pages[1].name.clear();
        m_editor->setBase(p);
        m_view = makeView();
        QVERIFY(m_view);
        QList<QQuickItem *> chips = all("pageChip");
        std::sort(chips.begin(), chips.end(), [](QQuickItem *a, QQuickItem *b) { return a->mapToScene(QPointF()).x() < b->mapToScene(QPointF()).x(); });
        QCOMPARE(chips[0]->property("text").toString(), QString("Work"));
        QCOMPARE(chips[1]->property("text").toString(), QString("Page 2"));
        QVERIFY(!chips[1]->property("text").toString().contains("b"));
    }
    void aNewPageIsNamedByNumberUntilRenamed()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("addPageButton"));
        QCOMPARE(item("pageNameField")->property("text").toString(), QString("Page 4"));
    }
    void deletingAskedForEitherReason()
    {
        // b has keys but nothing points at it; a spare page is empty but a key points at it
        m_editor->selectPage("b");
        m_view = makeView();
        QVERIFY(m_view);
        QCOMPARE(m_editor->pageReferences("b"), 0);
        click(item("deletePageButton"));
        auto *dialog = m_view->rootObject()->findChild<QObject *>(QStringLiteral("deleteDialog"));
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(m_editor->profile().pages.size(), 3);
        QMetaObject::invokeMethod(dialog, "reject");
        QCOMPARE(m_editor->profile().pages.size(), 3); // cancelling keeps it
        QTRY_VERIFY(!dialog->property("visible").toBool()); // wait for it to close, or the next check proves nothing
        const QString spare = m_editor->addPage("Spare");
        m_editor->selectPage("a");
        QVERIFY(m_editor->setKeyAction(9, "goto", spare, false, 1).isEmpty());
        m_editor->selectPage(spare);
        QCOMPARE(m_editor->pageKeyCount(spare), 0);
        QCOMPARE(m_editor->pageReferences(spare), 1);
        click(item("deletePageButton"));
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(m_editor->profile().pages.size(), 4);
    }
    void thePageNameFieldFollowsThePageSelection()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QCOMPARE(item("pageNameField")->property("text").toString(), QString("Work"));
        m_editor->selectPage("b");
        QTRY_COMPARE(item("pageNameField")->property("text").toString(), QString("Media"));
    }
    void theStartPageCanBeChosen()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(item("startBox")->property("checked").toBool());
        QVERIFY(!item("startBox")->isEnabled()); // it is already the start page: pick another one to change it
        m_editor->selectPage("b");
        QTRY_VERIFY(!item("startBox")->property("checked").toBool());
        QVERIFY(item("startBox")->isEnabled());
        click(item("startBox"));
        QCOMPARE(m_editor->profile().start, QString("b"));
    }
    void theFolderBoxMarksTheSelectedPageAndItsButtonShowsIt()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!item("folderBox")->property("checked").toBool());
        m_editor->selectPage("b");
        QTRY_VERIFY(!item("folderBox")->property("checked").toBool());
        click(item("folderBox"));
        QVERIFY(m_editor->pageIsFolder("b"));
        QVERIFY(!m_editor->pageIsFolder("a"));
        QVERIFY(m_editor->dirty());
        // the page's own button shows a folder, the others do not
        auto iconOf = [&](int row) { return QQmlProperty(all("pageChip")[row], "icon.name").read().toString(); };
        QTRY_COMPARE(iconOf(1), QString("folder"));
        QCOMPARE(iconOf(2), QString());
        // selecting another page shows that page's own state, and ticking again undoes it
        m_editor->selectPage("a");
        QTRY_VERIFY(!item("folderBox")->property("checked").toBool());
        m_editor->selectPage("b");
        QTRY_VERIFY(item("folderBox")->property("checked").toBool());
        click(item("folderBox"));
        QVERIFY(!m_editor->pageIsFolder("b"));
        QVERIFY(!m_editor->dirty());
        // an edit made elsewhere (a revert, a reload) is shown too
        m_editor->setPageFolder("b", true);
        QTRY_VERIFY(item("folderBox")->property("checked").toBool());
        m_editor->revert();
        QTRY_VERIFY(!item("folderBox")->property("checked").toBool());
    }
    void pagesCanBeMovedAlongTheRow()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!item("pageLeftButton")->isEnabled()); // first page
        m_editor->selectPage("b");
        QTRY_VERIFY(item("pageLeftButton")->isEnabled());
        click(item("pageLeftButton"));
        QCOMPARE(m_editor->profile().pages[0].id, QString("b"));
        QTRY_VERIFY(!item("pageLeftButton")->isEnabled());
        click(item("pageRightButton"));
        QCOMPARE(m_editor->profile().pages[0].id, QString("a"));
        m_editor->selectPage("c");
        QTRY_VERIFY(!item("pageRightButton")->isEnabled()); // last page
    }
    void deletingAnEmptyUnreferencedPageIsImmediate()
    {
        m_editor->addPage("Spare");
        m_view = makeView();
        QVERIFY(m_view);
        const int before = int(m_editor->profile().pages.size());
        click(item("deletePageButton"));
        QCOMPARE(int(m_editor->profile().pages.size()), before - 1);
    }
    void deletingAPageWithKeysOrLinksAsksFirst()
    {
        m_editor->selectPage("c"); // "Docs": has a Back key, and key 2 on page a opens it
        m_view = makeView();
        QVERIFY(m_view);
        click(item("deletePageButton"));
        QCOMPARE(m_editor->profile().pages.size(), 3); // not yet
        auto *dialog = m_view->rootObject()->findChild<QObject *>(QStringLiteral("deleteDialog")); // a popup, not an item
        QVERIFY(dialog);
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY(dialog->property("subtitle").toString().contains("1")); // the one key that opens it
        QMetaObject::invokeMethod(dialog, "accept");
        QCOMPARE(m_editor->profile().pages.size(), 2);
        QVERIFY(!keyOn("a", 2) || !keyOn("a", 2)->nav); // the folder key lost its target
    }
    void theLastPageCannotBeDeleted()
    {
        m_editor->setBase(DeckStore::defaultProfile());
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!item("deletePageButton")->isEnabled());
    }

    // --- settings ---------------------------------------------------------------------------------
    // A wrapping note with no width of its own makes the form as wide as its one long line, and what stretches goes off the edge.
    void nothingOnTheSettingsTabReachesPastThePage()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QTest::qWait(500); // the form lays itself out again once the tab is shown
        auto *page = item("settingsPage");
        QVERIFY(page);
        const auto right = [](QQuickItem *i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())).right(); };
        for (const char *name : {"brightnessSlider", "brightnessValue", "fontBox", "fontNote"}) {
            auto *i = item(name);
            QVERIFY2(i, name);
            QTRY_VERIFY2(right(i) <= right(page), qPrintable(QStringLiteral("%1 ends at %2, the page at %3").arg(name).arg(right(i)).arg(right(page))));
        }
    }
    void brightnessIsASliderThatEditsTheProfile()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        auto *slider = item("brightnessSlider");
        QVERIFY(slider);
        QCOMPARE(slider->property("value").toInt(), 86);
        slider->setProperty("value", 30);
        QMetaObject::invokeMethod(slider, "moved");
        QCOMPARE(m_editor->brightness(), 30);
        m_editor->setBrightness(70); // and it follows changes made elsewhere
        QTRY_COMPARE(slider->property("value").toInt(), 70);
    }
    void theWrapBoxStartsAsTheProfileHasIt()
    {
        m_editor->setWrap(true);
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QVERIFY(item("wrapBox")->property("checked").toBool());
    }
    void theLargeCellModeIsChosenOnItsPanel()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        auto *box = item("largeCellBox");
        QVERIFY(box);
        QCOMPARE(box->property("count").toInt(), 7);
        QCOMPARE(box->property("currentValue").toString(), QString("clock")); // the analog clock is the default
        QVERIFY(!item("twelveHourBox")->isVisible());
        pick(box, "digital");
        QCOMPARE(m_editor->largeCell(), QString("digital"));
        QVERIFY(item("twelveHourBox")->isVisible());
        QTest::qWait(50); // the form finishes laying the new row out before a click can land on it
        click(item("twelveHourBox"));
        QVERIFY(m_editor->largeCellTwelveHour());
        QCOMPARE(cells()[13]->property("largeMode").toString(), QString("digital"));
        QVERIFY(cells()[13]->property("twelveHour").toBool());
        QVERIFY(cells()[13]->property("showsDigital").toBool());
        QVERIFY(cells()[13]->property("clockText").toString().contains(":"));
        click(item("twelveHourBox")); // back to 24-hour, so returning to the analog clock is not an edit
        pick(box, "background");
        QCOMPARE(m_editor->largeCell(), QString("background"));
        QVERIFY(m_editor->dirty());
        pick(box, "stats");
        QCOMPARE(m_editor->largeCell(), QString("stats"));
        pick(box, "clock");
        QCOMPARE(m_editor->largeCell(), QString("clock"));
        QVERIFY(!m_editor->dirty());
        QVERIFY(item("largeCellModeNote")->isVisible());
        selectKey(0);
        QVERIFY(!item("largeCellBox")->isVisible());
        QVERIFY(!item("twelveHourBox")->isVisible());
        shot("deck_large_cell");
    }
    void theLargeCellChoiceFollowsTheProfile()
    {
        m_editor->setLargeCell("stats");
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QCOMPARE(item("largeCellBox")->property("currentValue").toString(), QString("stats"));
        m_editor->setLargeCell("background");
        QTRY_COMPARE(item("largeCellBox")->property("currentValue").toString(), QString("background"));
    }
    void theLargeCellChoicesAreNamedForWhatTheyShow()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        const QVariantList model = item("largeCellBox")->property("model").toList();
        QStringList texts;
        for (const QVariant &v : model)
            texts << v.toMap().value("text").toString();
        QCOMPARE(texts, (QStringList{"Nothing", "Analog clock", "Digital time", "Digital time and weekday", "Digital time and date",
                                      "Digital date, time and weekday", "CPU, memory and GPU load"}));
        QVERIFY(!item("largeCellModeNote")->property("text").toString().contains("logo, which can make"));
    }
    void wrapAndTitlesAreCheckBoxes()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QVERIFY(!m_editor->wrap());
        click(item("wrapBox"));
        QVERIFY(m_editor->wrap());
        QVERIFY(m_editor->showTitle());
        click(item("showTitleBox"));
        QVERIFY(!m_editor->showTitle());
    }
    void fontSizeAndWeightAreSpinBoxes()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        auto *size = item("fontSizeBox");
        QCOMPARE(size->property("value").toInt(), m_editor->fontSize());
        size->setProperty("value", 14);
        QMetaObject::invokeMethod(size, "valueModified");
        QCOMPARE(m_editor->fontSize(), 14);
        auto *cellSize = item("largeCellSizeBox");
        QCOMPARE(cellSize->property("value").toInt(), 32);
        cellSize->setProperty("value", 40);
        QMetaObject::invokeMethod(cellSize, "valueModified");
        QCOMPARE(m_editor->largeCellLabelSize(), 40);
        QCOMPARE(m_editor->fontSize(), 14);
        auto *weight = item("fontWeightBox");
        weight->setProperty("value", 60);
        QMetaObject::invokeMethod(weight, "valueModified");
        QCOMPARE(m_editor->profile().labelStyle.weight, 60);
        auto *inset = item("labelInsetBox");
        QCOMPARE(inset->property("value").toInt(), 16);
        inset->setProperty("value", 24);
        QMetaObject::invokeMethod(inset, "valueModified");
        QCOMPARE(m_editor->labelInset(), 24);
        const int h = qRound(cells()[0]->height());
        QVERIFY(h > 0);
        QCOMPARE(cells()[0]->property("labelInset").toInt(), 24);
        QCOMPARE(cells()[0]->property("labelBottomMargin").toInt(), qMax(1, qRound(24.0 * h / 196.0)));
    }
    void theFeedbackSettingsAreOnTheSettingsTabAndWriteToTheEditor()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        auto *press = item("pressHighlightBox");
        auto *wipe = item("pageWipeBox");
        auto *step = item("transitionMsBox");
        QVERIFY(press && wipe && step);
        QCOMPARE(press->property("checked").toBool(), true); // on by default
        QCOMPARE(wipe->property("checked").toBool(), true);
        QCOMPARE(step->property("value").toInt(), 100);
        QCOMPARE(step->property("enabled").toBool(), true);
        click(press);
        QVERIFY(!m_editor->pressHighlight());
        click(wipe);
        QVERIFY(!m_editor->pageWipe());
        QCOMPARE(step->property("enabled").toBool(), false); // the step time means nothing without the wipe
        click(wipe);
        QVERIFY(m_editor->pageWipe());
        step->setProperty("value", 200);
        QMetaObject::invokeMethod(step, "valueModified");
        QCOMPARE(m_editor->transitionMs(), 200);
        m_editor->setTransitionMs(60); // and the other way round
        QCOMPARE(step->property("value").toInt(), 60);
    }
    void theLockSwitchIsOnTheSettingsTabAndWritesToTheEditor()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        auto *box = item("blankOnLockBox");
        QVERIFY(box);
        QCOMPARE(box->property("checked").toBool(), true);
        click(box);
        QVERIFY(!m_editor->blankOnLock());
        m_editor->setBlankOnLock(true); // and the other way round
        QCOMPARE(box->property("checked").toBool(), true);
    }
    void theFontIsChosenFromTheDecksOwnFonts()
    {
        // The names are the ones Studio sends. This deck's firmware still draws a single face.
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        auto *box = item("fontBox");
        QVERIFY(box);
        QCOMPARE(box->property("currentValue").toString(), m_editor->fontName());
        const QVariantList model = box->property("model").toList();
        QStringList names;
        for (const QVariant &v : model)
            names << v.toMap().value(QStringLiteral("value")).toString();
        QCOMPARE(names, (QStringList{QStringLiteral("Source Han Sans SC"), QStringLiteral("FZShuSong-Z01"), QStringLiteral("DejaVu Sans"),
                                      QStringLiteral("Bareona"), QStringLiteral("Crimson Text"), QStringLiteral("Magiera"), QStringLiteral("Syke")}));
        pick(box, "DejaVu Sans");
        QCOMPARE(m_editor->fontName(), QString("DejaVu Sans"));
        QCOMPARE(box->property("currentValue").toString(), QString("DejaVu Sans"));
        QVERIFY(item("fontNote")->isVisible());
        m_editor->setFontName("Other"); // a name already saved stays shown, and is not dropped from the profile
        QTRY_COMPARE(box->property("currentValue").toString(), QString("Other"));
        shot("settings");
    }
    // --- icons --------------------------------------------------------------------------------------
    void aThemeIconIsDrawnByNameAndAFileIconFromItsFile()
    {
        QTemporaryDir d;
        QImage img(20, 20, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(d.filePath("pic.png")));
        QVERIFY(m_editor->setKeyThemeIcon(5, "edit-copy").isEmpty());
        QVERIFY(m_editor->setKeyThemeIcon(6, "chromium|internet-web-browser").isEmpty());
        QVERIFY(m_editor->setKeyIcon(7, d.filePath("pic.png")).isEmpty());
        m_view = makeView();
        QVERIFY(m_view);
        auto c = cells();
        auto child = [&](int cell, const char *name) {
            QList<QQuickItem *> found;
            collect(c[cell], QString::fromLatin1(name), found);
            return found.isEmpty() ? nullptr : found.first();
        };
        QVERIFY(c[5]->property("hasThemeIcon").toBool());
        QCOMPARE(c[5]->property("themeIconName").toString(), QString("edit-copy"));
        QCOMPARE(c[5]->property("themeIconFallback").toString(), QString());
        QVERIFY(child(5, "themeIcon")->isVisible());
        QCOMPARE(child(5, "themeIcon")->property("source").toString(), QString("edit-copy"));
        QVERIFY(!child(5, "fileIcon")->isVisible());
        QCOMPARE(c[6]->property("themeIconName").toString(), QString("chromium"));
        QCOMPARE(c[6]->property("themeIconFallback").toString(), QString("internet-web-browser"));
        QCOMPARE(child(6, "themeIcon")->property("fallback").toString(), QString("internet-web-browser"));
        QVERIFY(!c[7]->property("hasThemeIcon").toBool());
        QVERIFY(child(7, "fileIcon")->isVisible());
        QVERIFY(!child(7, "themeIcon")->isVisible());
        QVERIFY(!c[8]->property("hasThemeIcon").toBool()); // a key with no icon at all
        QVERIFY(!child(8, "themeIcon")->isVisible() && !child(8, "fileIcon")->isVisible());
        shot("theme_icons");
    }
    void withALabelTheIconSitsHigherAndSmallerThanWithout()
    {
        QVERIFY(m_editor->setKeyThemeIcon(5, "edit-copy").isEmpty());   // no label
        QVERIFY(m_editor->setKeyText(6, "Label").isEmpty());
        QVERIFY(m_editor->setKeyThemeIcon(6, "edit-copy").isEmpty());   // with a label
        m_view = makeView();
        QVERIFY(m_view);
        auto c = cells();
        auto icon = [&](int cell) {
            QList<QQuickItem *> found;
            collect(c[cell], "themeIcon", found);
            return found.first();
        };
        QVERIFY(icon(6)->height() < icon(5)->height());   // the label needs room, like on the deck
        QVERIFY(icon(6)->y() < icon(5)->y());
        QVERIFY(icon(5)->y() + icon(5)->height() <= c[5]->height()); // inside the cell
        QVERIFY(icon(6)->y() + icon(6)->height() < c[6]->height() * 0.75);
    }
    void anIconIsChosenByNameForTheSelectedKey()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(item("themeIconButton")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useThemeIcon", Q_ARG(QVariant, QString("edit-copy"))));
        QCOMPARE(keyOn("a", 3)->iconPath, QString("theme:edit-copy"));
        QVERIFY(item("iconError")->property("text").toString().isEmpty());
        QTRY_VERIFY(cells()[3]->property("hasThemeIcon").toBool());
        QVERIFY(item("removeIconButton")->isEnabled()); // a theme icon can be removed like a picture
        click(item("removeIconButton"));
        QVERIFY(!keyOn("a", 3));
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "useThemeIcon", Q_ARG(QVariant, QString("Not An Icon"))));
        QVERIFY(!item("iconError")->property("text").toString().isEmpty());
        QVERIFY(!keyOn("a", 3));
    }
    // KDE's icon dialog only sets its (read-only) iconName itself, so a test cannot make it choose; the one line that passes
    // its choice to useThemeIcon is checked by hand on a real screen. This guards that the dialog is there at all.
    void theKeyEditorHasKDEsIconDialog()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto *dialog = m_view->rootObject()->findChild<QObject *>(QStringLiteral("iconDialog"));
        QVERIFY(dialog);
        QVERIFY(dialog->metaObject()->indexOfProperty("iconName") >= 0);
        QVERIFY(dialog->metaObject()->indexOfMethod("open()") >= 0);
    }
    void aFilePathThatMerelyContainsThemeIsStillAFile()
    {
        QTemporaryDir d;
        QVERIFY(QDir().mkpath(d.filePath("theme:dir")));
        QImage img(10, 10, QImage::Format_RGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(d.filePath("theme:dir/pic.png")));
        QVERIFY(m_editor->setKeyIcon(9, d.filePath("theme:dir/pic.png")).isEmpty());
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!cells()[9]->property("hasThemeIcon").toBool());
        QCOMPARE(cells()[9]->property("themeIconName").toString(), QString());
    }
    void theLargeCellPictureButtonsAreEnabled()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(13);
        QVERIFY(item("themeIconButton")->isEnabled());
        QVERIFY(item("iconButton")->isEnabled());
        selectKey(3);
        QVERIFY(item("themeIconButton")->isEnabled());
    }

    // --- presets ----------------------------------------------------------------------------------
    void writePreset(const QString &dir, const QString &id, const QByteArray &json)
    {
        QVERIFY(QDir().mkpath(dir));
        QFile f(dir + "/" + id + ".json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(json);
    }
    void presetsAreOnTheFirstTabNotInTheSettings()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","pages":[{"id":"x"}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(item("deckPage")->isVisible()); // the Deck tab is the first one and the one shown
        QVERIFY(item("presetPicker")->isVisible());
        QVERIFY(item("presetBox")->isVisible());
        QList<QQuickItem *> inSettings;
        collect(item("settingsPage"), "presetBox", inSettings);
        QVERIFY(inSettings.isEmpty()); // and no longer in the settings
        collect(item("settingsPage"), "loadPresetButton", inSettings);
        QVERIFY(inSettings.isEmpty());
        QVERIFY(item("presetPicker")->y() < item("deckGrid")->y()); // above the deck, where it is seen first
        shot("presets_first_tab");
    }
    void presetsAreOfferedAndShowTheirDescription()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","description":"The first preset","pages":[{"id":"x","keys":[{"index":0,"text":"A1"}]}]})");
        writePreset(d.path(), "beta", R"({"version":2,"name":"Beta","description":"The second preset","pages":[{"id":"y","keys":[{"index":0,"text":"B1"}]}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        auto *box = item("presetBox");
        QVERIFY(box);
        QCOMPARE(box->property("count").toInt(), 2);
        QCOMPARE(box->property("currentValue").toString(), QString("alpha"));
        QCOMPARE(item("presetDescription")->property("text").toString(), QString("The first preset"));
        pick(box, "beta");
        QCOMPARE(item("presetDescription")->property("text").toString(), QString("The second preset"));
        QVERIFY(item("loadPresetButton")->isEnabled());
    }
    void loadingAPresetReplacesThePagesAsAnUnsavedEdit()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","description":"The first preset","pages":[{"id":"x","name":"Ex","keys":[{"index":0,"text":"A1"}]}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!m_editor->dirty());
        click(item("loadPresetButton"));
        QCOMPARE(m_editor->profile().pages.size(), 1);
        QCOMPARE(m_editor->profile().pages[0].id, QString("x"));
        QVERIFY(m_editor->dirty()); // nothing is sent until Apply
        QVERIFY(item("presetError")->property("text").toString().isEmpty());
        QTRY_COMPARE(all("pageChip").size(), 1); // the page buttons show it at once
        m_editor->revert();
        QCOMPARE(m_editor->profile().pages.size(), 3);
    }
    void aPresetCanBeAddedAsMorePagesInsteadOfReplacingThem()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","pages":[{"id":"x","name":"Ex","keys":[{"index":0,"text":"A1"}]},{"id":"y","name":"Why"}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(item("addPresetButton")->isVisible());
        QVERIFY(item("addPresetButton")->isEnabled());
        QVERIFY(item("addPresetButton")->property("text").toString().contains("Add", Qt::CaseInsensitive));
        QTRY_COMPARE(all("pageChip").size(), 3); // the pages of the demo profile
        click(item("addPresetButton"));
        QCOMPARE(m_editor->profile().pages.size(), 5); // the three that were there, and the two of the profile after them
        QCOMPARE(m_editor->profile().pages[0].id, QString("a")); // nothing of the person's was replaced
        QCOMPARE(m_editor->profile().pages[3].id, QString("x"));
        QCOMPARE(m_editor->selectedPage(), QString("x"));
        QVERIFY(m_editor->dirty()); // nothing is sent until Apply
        QVERIFY(item("presetError")->property("text").toString().isEmpty());
        QTRY_COMPARE(all("pageChip").size(), 5);
        m_editor->revert();
        QCOMPARE(m_editor->profile().pages.size(), 3);
    }
    void theOptionPutsAFolderKeyForTheAddedPagesOnThePageShownFirst()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","pages":[{"id":"x","name":"Ex","keys":[{"index":0,"text":"A1"}]}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(item("addPresetKeyBox")->isVisible());
        QVERIFY(!item("addPresetKeyBox")->property("checked").toBool()); // off unless asked: adding pages alone changes no page of the person's
        click(item("addPresetKeyBox"));
        QVERIFY(item("addPresetKeyBox")->property("checked").toBool());
        click(item("addPresetButton"));
        const DeckProfile p = m_editor->profile();
        QCOMPARE(p.pages.size(), 4);
        QVERIFY(p.pages[3].folder);
        bool keyFound = false;
        for (const DeckKeySpec &k : p.pages[0].keys) // "a" is the page shown first
            keyFound = keyFound || (k.nav && k.nav->op == NavAction::Folder && k.nav->page == QLatin1String("x"));
        QVERIFY(keyFound);
        QVERIFY(item("presetError")->property("text").toString().isEmpty());
        m_editor->revert();
        QCOMPARE(m_editor->profile().pages.size(), 3);
    }
    void addingAPresetThatVanishedIsExplainedAndChangesNothing()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","pages":[{"id":"x"}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(QFile::remove(d.filePath("alpha.json"))); // gone since the list was made
        click(item("addPresetButton"));
        QVERIFY(!item("presetError")->property("text").toString().isEmpty());
        QCOMPARE(m_editor->profile().pages.size(), 3);
        QVERIFY(!m_editor->dirty());
    }
    void aPresetThatVanishedIsExplainedAndChangesNothing()
    {
        QTemporaryDir d;
        writePreset(d.path(), "alpha", R"({"version":2,"name":"Alpha","pages":[{"id":"x"}]})");
        m_editor->setPresetStore(PresetStore({d.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(QFile::remove(d.filePath("alpha.json"))); // gone after the list was made
        click(item("loadPresetButton"));
        QVERIFY(!item("presetError")->property("text").toString().isEmpty());
        QVERIFY(item("presetError")->isVisible());
        QCOMPARE(m_editor->profile().pages.size(), 3); // nothing changed
        QVERIFY(!m_editor->dirty());
    }
    void withoutPresetsTheChooserIsNotShownAtAll()
    {
        QTemporaryDir empty;
        m_editor->setPresetStore(PresetStore({empty.path()}));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!item("presetPicker")->isVisible()); // nothing to offer: no clutter on the main tab
        QVERIFY(!item("presetBox")->isVisible());
        QVERIFY(!item("loadPresetButton")->isVisible());
    }
    void aChosenColourBecomesTheLabelColour()
    {
        m_view = makeView();
        QVERIFY(m_view);
        click(item("settingsTab"));
        QVERIFY(QMetaObject::invokeMethod(item("settingsPage"), "useColor", Q_ARG(QVariant, QColor(0x12, 0x34, 0x56))));
        QCOMPARE(m_editor->fontColor(), 0x123456);
        QVERIFY(QMetaObject::invokeMethod(item("settingsPage"), "useColor", Q_ARG(QVariant, QColor(255, 255, 255))));
        QCOMPARE(m_editor->fontColor(), 0xFFFFFF);
    }
    void theTabsSwitchBetweenTheDeckAndTheSettings()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(item("deckPage")->isVisible());
        QVERIFY(!item("settingsPage")->isVisible());
        click(item("settingsTab"));
        QVERIFY(item("settingsPage")->isVisible());
        QVERIFY(!item("deckPage")->isVisible());
        click(item("deckTab"));
        QVERIFY(item("deckPage")->isVisible());
    }

    // --- per-application pages ----------------------------------------------------------------------
    void theApplicationsTabListsTheRulesAndSaysWhenThereAreNone()
    {
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(!item("appsPage")->isVisible());
        click(item("appsTab"));
        QVERIFY(item("appsPage")->isVisible());
        QVERIFY(!item("deckPage")->isVisible());
        QVERIFY(item("noRules")->isVisible());
        QCOMPARE(all("ruleRow").size(), 0);
        m_editor->addRule("org.kde.kdenlive", "", "b");
        m_editor->addRule("firefox", "Jira", "a");
        QTRY_COMPARE(all("ruleRow").size(), 2);
        QVERIFY(!item("noRules")->isVisible());
        auto apps = all("ruleApp");
        auto titles = all("ruleTitle");
        auto pages = all("rulePage");
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps[0]->property("text").toString(), QString("org.kde.kdenlive"));
        QCOMPARE(titles[1]->property("text").toString(), QString("Jira"));
        QCOMPARE(pages[0]->property("currentValue").toString(), QString("b"));
        QCOMPARE(pages[0]->property("currentText").toString(), QString("Media"));
        QCOMPARE(pages[1]->property("currentValue").toString(), QString("a"));
        shot("apps_tab");
    }
    void addingARuleFromTheListOfInstalledApplications()
    {
        installTwoApps();
        m_editor->selectPage("b");
        m_view = makeView();
        QVERIFY(m_view);
        click(item("appsTab"));
        click(item("addRuleButton"));
        QTRY_VERIFY(chooser()->property("opened").toBool());
        QTRY_COMPARE(allInWindow("appItem").size(), 2);
        QCOMPARE(allInWindow("appItem")[0]->property("text").toString(), QString("Dolphin")); // by name
        shot("apps_chooser");
        click(allInWindow("appItem")[1]); // Kdenlive
        QTRY_VERIFY(!chooser()->property("opened").toBool());
        QCOMPARE(m_editor->profile().apps.size(), 1);
        QCOMPARE(m_editor->profile().apps[0].app, QString("org.kde.kdenlive"));
        QCOMPARE(m_editor->profile().apps[0].page, QString("b")); // the page being edited
        QTRY_COMPARE(all("ruleRow").size(), 1);
        QVERIFY(m_editor->dirty());
    }
    void theChooserCanBeSearchedAndAnIdCanBeTyped()
    {
        installTwoApps();
        m_view = makeView();
        QVERIFY(m_view);
        click(item("appsTab"));
        click(item("addRuleButton"));
        QTRY_COMPARE(allInWindow("appItem").size(), 2);
        QVERIFY(!inWindow("useTypedId")->isVisible()); // nothing typed yet
        inWindow("appSearch")->setProperty("text", "KDEN");
        QTRY_COMPARE(allInWindow("appItem").size(), 1);
        QCOMPARE(allInWindow("appItem")[0]->property("text").toString(), QString("Kdenlive"));
        inWindow("appSearch")->setProperty("text", "ORG.kde.dolph"); // also by id, which the name does not contain
        QTRY_COMPARE(allInWindow("appItem").size(), 1);
        QCOMPARE(allInWindow("appItem")[0]->property("text").toString(), QString("Dolphin"));
        inWindow("appSearch")->setProperty("text", "com.example.mine");
        QTRY_COMPARE(allInWindow("appItem").size(), 0);
        QVERIFY(inWindow("useTypedId")->isVisible());
        QVERIFY(inWindow("useTypedId")->property("text").toString().contains("com.example.mine"));
        click(inWindow("useTypedId"));
        QCOMPARE(m_editor->profile().apps.size(), 1);
        QCOMPARE(m_editor->profile().apps[0].app, QString("com.example.mine"));
        QTRY_VERIFY(!chooser()->property("opened").toBool());
    }
    void chooseOnARowChangesOnlyItsApplication()
    {
        installTwoApps();
        m_editor->addRule("kate", "Notes", "b");
        m_view = makeView();
        QVERIFY(m_view);
        click(item("appsTab"));
        click(all("ruleChoose")[0]);
        QTRY_COMPARE(allInWindow("appItem").size(), 2);
        click(allInWindow("appItem")[0]); // Dolphin
        QCOMPARE(m_editor->profile().apps.size(), 1);
        QCOMPARE(m_editor->profile().apps[0].app, QString("org.kde.dolphin"));
        QCOMPARE(m_editor->profile().apps[0].title, QString("Notes"));
        QCOMPARE(m_editor->profile().apps[0].page, QString("b"));
        // and the row shows the application's name as a tooltip source and its icon
        QTRY_COMPARE(all("ruleApp")[0]->property("text").toString(), QString("org.kde.dolphin"));
    }
    void editingARowChangesTheRuleAndAnInvalidEditIsExplainedAndUndone()
    {
        m_editor->addRule("kate", "", "a");
        m_view = makeView();
        QVERIFY(m_view);
        click(item("appsTab"));
        edit(all("ruleTitle")[0], "Notes");
        QCOMPARE(m_editor->profile().apps[0].title, QString("Notes"));
        pick(all("rulePage")[0], "c");
        QCOMPARE(m_editor->profile().apps[0].page, QString("c"));
        QVERIFY(!item("ruleError")->isVisible());
        edit(all("ruleTitle")[0], ""); // still has its application
        QCOMPARE(m_editor->profile().apps[0].title, QString());
        edit(all("ruleApp")[0], ""); // now neither: refused
        QVERIFY(item("ruleError")->isVisible());
        QCOMPARE(m_editor->profile().apps[0].app, QString("kate"));
        QCOMPARE(all("ruleApp")[0]->property("text").toString(), QString("kate")); // the field shows what the rule says
        edit(all("ruleApp")[0], "konsole");
        QVERIFY(!item("ruleError")->isVisible());
        QCOMPARE(m_editor->profile().apps[0].app, QString("konsole"));
    }
    void rulesAreReorderedAndRemovedFromTheirRows()
    {
        for (const char *a : {"one", "two", "three"})
            m_editor->addRule(a, "", "a");
        m_view = makeView();
        QVERIFY(m_view);
        click(item("appsTab"));
        QVERIFY(!all("ruleUp")[0]->isEnabled());
        QVERIFY(all("ruleUp")[1]->isEnabled());
        QVERIFY(!all("ruleDown")[2]->isEnabled());
        click(all("ruleDown")[0]);
        QCOMPARE(m_editor->profile().apps[0].app, QString("two"));
        QCOMPARE(m_editor->profile().apps[1].app, QString("one"));
        QTRY_COMPARE(all("ruleApp")[0]->property("text").toString(), QString("two"));
        click(all("ruleUp")[2]);
        QCOMPARE(m_editor->profile().apps[1].app, QString("three"));
        click(all("ruleRemove")[0]);
        QCOMPARE(m_editor->profile().apps.size(), 2);
        QTRY_COMPARE(all("ruleRow").size(), 2);
        QCOMPARE(all("ruleApp")[0]->property("text").toString(), QString("three"));
        click(all("ruleRemove")[0]);
        click(all("ruleRemove")[0]);
        QTRY_VERIFY(item("noRules")->isVisible());
    }
    void aRuleFollowsItsPagesNameAndGoesWithTheDeletedPage()
    {
        m_editor->addRule("kate", "", "b");
        m_view = makeView();
        QVERIFY(m_view);
        click(item("appsTab"));
        QCOMPARE(all("rulePage")[0]->property("currentText").toString(), QString("Media"));
        m_editor->renamePage("b", "Videos");
        QTRY_COMPARE(all("rulePage")[0]->property("currentText").toString(), QString("Videos"));
        m_editor->removePage("b");
        QTRY_COMPARE(all("ruleRow").size(), 0);
    }

    // --- importing from Ulanzi Studio ---------------------------------------------------------------------
    void theImportButtonIsOnTheDeckTab()
    {
        m_view = makeView();
        QVERIFY(m_view);
        auto *b = item("importStudioButton");
        QVERIFY(b);
        QVERIFY(b->isVisible() && b->isEnabled());
        QVERIFY(b->property("text").toString().contains("Studio"));
        QVERIFY(!item("importResult")->isVisible()); // nothing said before anything was imported
        shot("studio_import");
    }
    void importingAFileReplacesThePagesAndSaysWhatWasLeftOut()
    {
        m_editor->setIconStore(IconStore(m_dir.filePath("icons")));
        m_view = makeView();
        QVERIFY(m_view);
        QVERIFY(QMetaObject::invokeMethod(item("studioImportBar"), "importFile", Q_ARG(QVariant, QUrl::fromLocalFile(writeStudioFile(m_dir.path())))));
        auto *msg = item("importResult");
        QVERIFY(msg->isVisible());
        const QString text = msg->property("text").toString();
        QVERIFY2(text.contains("Imported demo"), qPrintable(text));
        QVERIFY2(text.contains("2 pages with 4 keys"), qPrintable(text));
        QVERIFY2(text.contains("through the clipboard"), qPrintable(text)); // what the text key does is said
        QVERIFY2(text.contains("Apply"), qPrintable(text));
        QCOMPARE(m_editor->profile().pages.size(), 2);
        QVERIFY(m_editor->dirty());
        // the deck shows the imported keys
        QTRY_COMPARE(cells()[0]->property("label").toString(), QString("Web"));
        QCOMPARE(cells()[1]->property("label").toString(), QString("Typed"));
        QCOMPARE(cells()[2]->property("label").toString(), QString("Next"));
        QTest::qWait(700); // the message slides in
        shot("studio_imported");
    }
    void aFileThatCannotBeImportedIsExplainedAndNothingChanges()
    {
        m_view = makeView();
        QVERIFY(m_view);
        const DeckProfile before = m_editor->profile();
        QTemporaryFile junk;
        QVERIFY(junk.open());
        junk.write("not a zip");
        junk.flush();
        QVERIFY(QMetaObject::invokeMethod(item("studioImportBar"), "importFile", Q_ARG(QVariant, QUrl::fromLocalFile(junk.fileName()))));
        auto *msg = item("importResult");
        QVERIFY(msg->isVisible());
        QVERIFY2(msg->property("text").toString().contains("not a Studio profile"), qPrintable(msg->property("text").toString()));
        QVERIFY(m_editor->profile() == before);
        QVERIFY(!m_editor->dirty());
        const int errorType = msg->property("type").toInt();
        // a success has another type than a failure
        m_editor->setIconStore(IconStore(m_dir.filePath("icons")));
        QVERIFY(QMetaObject::invokeMethod(item("studioImportBar"), "importFile", Q_ARG(QVariant, QUrl::fromLocalFile(writeStudioFile(m_dir.path())))));
        QVERIFY(msg->property("type").toInt() != errorType);
    }
    void theMessageCanBeClosedAndComesBackForTheNextImport()
    {
        m_editor->setIconStore(IconStore(m_dir.filePath("icons")));
        m_view = makeView();
        QVERIFY(m_view);
        const QUrl file = QUrl::fromLocalFile(writeStudioFile(m_dir.path()));
        QVERIFY(QMetaObject::invokeMethod(item("studioImportBar"), "importFile", Q_ARG(QVariant, file)));
        auto *msg = item("importResult");
        QVERIFY(msg->isVisible());
        msg->setProperty("visible", false); // what the close button does
        QVERIFY(!msg->isVisible());
        m_editor->revert();
        QVERIFY(QMetaObject::invokeMethod(item("studioImportBar"), "importFile", Q_ARG(QVariant, file)));
        QVERIFY(msg->isVisible()); // a binding broken by the close button would leave it hidden
    }

    // --- typed text -------------------------------------------------------------------------------------
    // The text box applies when it loses the focus; tests do what that does.
    void typeInto(const QString &text)
    {
        item("typeField")->setProperty("text", text);
        QVERIFY(QMetaObject::invokeMethod(item("keyEditor"), "apply"));
    }
    void typingTextIsAKindWithItsOwnControls()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(!item("typeField")->isVisible()); // only for this kind
        QVERIFY(!item("typeEnterBox")->isVisible());
        pick(item("kindBox"), "text");
        QVERIFY(item("typeField")->isVisible());
        QVERIFY(item("typeEnterBox")->isVisible());
        QVERIFY(item("pasteBox")->isVisible());
        QVERIFY(item("typeNote")->isVisible());
        QVERIFY(item("typeNote")->property("text").toString().contains("clipboard"));
        QVERIFY(!item("holdBox")->isVisible()); // a text is not held
        QVERIFY(!keyOn("a", 3)); // nothing yet: no text to apply
        typeInto(QStringLiteral("Thanks, received! \U0001F44D"));
        QVERIFY(keyOn("a", 3) && keyOn("a", 3)->action);
        QCOMPARE(keyOn("a", 3)->action->type, Action::Text);
        QCOMPARE(keyOn("a", 3)->action->typed, QStringLiteral("Thanks, received! \U0001F44D"));
        QVERIFY(!keyOn("a", 3)->action->pressEnter);
        QCOMPARE(keyOn("a", 3)->action->pasteKeyText(), QString("ctrl+v"));
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
    }
    void theEnterBoxAndThePasteShortcutAreApplied()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "text");
        typeInto("ls");
        click(item("typeEnterBox"));
        QVERIFY(keyOn("a", 3)->action->pressEnter);
        pick(item("pasteBox"), "ctrl+shift+v");
        QCOMPARE(keyOn("a", 3)->action->pasteKeyText(), QString("ctrl+shift+v"));
        QVERIFY(keyOn("a", 3)->action->pressEnter); // still on
        click(item("typeEnterBox"));
        QVERIFY(!keyOn("a", 3)->action->pressEnter);
    }
    void textThatCannotBeTypedIsExplainedAndChangesNothing()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "text");
        typeInto("first");
        typeInto(QString(QStringLiteral("a") + QChar(0x1b)));
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->action->typed, QString("first"));
        typeInto("second");
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->action->typed, QString("second"));
    }
    void theEditorShowsWhatATextKeyAlreadyDoes()
    {
        m_editor->setKeyTypeAction(3, QStringLiteral("Hello \U0001F600"), true, QStringLiteral("shift+insert"));
        m_editor->setKeyTypeAction(4, QStringLiteral("Other"), false, QString());
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QCOMPARE(item("kindBox")->property("currentValue").toString(), QString("text"));
        QCOMPARE(item("typeField")->property("text").toString(), QStringLiteral("Hello \U0001F600"));
        QVERIFY(item("typeEnterBox")->property("checked").toBool());
        QCOMPARE(item("pasteBox")->property("currentValue").toString(), QString("shift+insert"));
        selectKey(4);
        QCOMPARE(item("typeField")->property("text").toString(), QString("Other"));
        QVERIFY(!item("typeEnterBox")->property("checked").toBool());
        QCOMPARE(item("pasteBox")->property("currentValue").toString(), QString("ctrl+v"));
    }
    void aPasteShortcutFromAHandEditedFileIsKeptNotReplaced()
    {
        m_editor->setKeyTypeAction(3, "hi", false, QStringLiteral("ctrl+alt+v"));
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QCOMPARE(item("pasteBox")->property("currentValue").toString(), QString("ctrl+alt+v")); // shown as an extra entry
        QCOMPARE(item("pasteBox")->property("count").toInt(), 4);
        click(item("typeEnterBox")); // any edit applies the whole key again
        QCOMPARE(keyOn("a", 3)->action->pasteKeyText(), QString("ctrl+alt+v"));
        selectKey(4);
        QCOMPARE(item("pasteBox")->property("count").toInt(), 3); // and the extra entry goes away with that key
    }
    void aTextKeyShowsItsBadgeAndSummaryOnTheDeck()
    {
        m_editor->setKeyTypeAction(3, "Hello", false, QString());
        m_view = makeView();
        QVERIFY(m_view);
        QCOMPARE(cells()[3]->property("kind").toString(), QString("text"));
        QVERIFY(cells()[3]->property("summary").toString().startsWith("Type: Hello"));
    }

    // --- open and launch ------------------------------------------------------------------------------
    void openingAWebAddressOrAFileIsAKindWithItsOwnField()
    {
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QVERIFY(!item("openField")->isVisible());
        pick(item("kindBox"), "open");
        QVERIFY(item("openField")->isVisible());
        QVERIFY(item("openFileButton")->isVisible());
        QVERIFY(item("openNote")->isVisible());
        QVERIFY(!keyOn("a", 3)); // nothing yet
        edit(item("openField"), "https://example.com/start");
        QVERIFY(keyOn("a", 3) && keyOn("a", 3)->action);
        QCOMPARE(keyOn("a", 3)->action->type, Action::Open);
        QCOMPARE(keyOn("a", 3)->action->target, QString("https://example.com/start"));
        edit(item("openField"), "example.com"); // not an address
        QVERIFY(!item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->action->target, QString("https://example.com/start")); // unchanged
        edit(item("openField"), "~/Documents/a b.pdf");
        QVERIFY(item("actionError")->property("text").toString().isEmpty());
        QCOMPARE(keyOn("a", 3)->action->target, QString("~/Documents/a b.pdf"));
        selectKey(4);
        selectKey(3);
        QCOMPARE(item("openField")->property("text").toString(), QString("~/Documents/a b.pdf"));
    }
    void startingAnApplicationIsChosenFromTheInstalledOnes()
    {
        installTwoApps();
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        pick(item("kindBox"), "launch");
        QVERIFY(item("launchBox")->isVisible());
        QTRY_COMPARE(item("launchBox")->property("count").toInt(), 3); // "choose", Dolphin, Kdenlive
        QCOMPARE(item("launchBox")->property("currentText").toString(), QString("Choose an application…"));
        QVERIFY(!keyOn("a", 3)); // nothing until one is chosen
        pick(item("launchBox"), "org.kde.kdenlive");
        QVERIFY(keyOn("a", 3) && keyOn("a", 3)->action);
        QCOMPARE(keyOn("a", 3)->action->type, Action::Launch);
        QCOMPARE(keyOn("a", 3)->action->target, QString("org.kde.kdenlive"));
        selectKey(4);
        selectKey(3);
        QCOMPARE(item("launchBox")->property("currentValue").toString(), QString("org.kde.kdenlive"));
        QCOMPARE(item("launchBox")->property("currentText").toString(), QString("Kdenlive"));
    }
    void anApplicationThatIsNotInstalledIsKeptNotReplaced()
    {
        installTwoApps();
        m_editor->setKeyAction(3, "launch", "org.example.gone", false, 1);
        m_view = makeView();
        QVERIFY(m_view);
        selectKey(3);
        QTRY_COMPARE(item("launchBox")->property("count").toInt(), 4); // the three and the one that is not installed
        QCOMPARE(item("launchBox")->property("currentValue").toString(), QString("org.example.gone"));
        QVERIFY(item("launchBox")->property("currentText").toString().contains("not installed"));
        click(item("clearKeyButton")); // and the extra entry does not outlive the key's application
        selectKey(4);
        selectKey(3);
        pick(item("kindBox"), "launch");
        QTRY_COMPARE(item("launchBox")->property("count").toInt(), 3);
    }
    void openAndLaunchKeysShowTheirBadgesAndSummaries()
    {
        m_editor->setKeyAction(3, "open", "https://example.com/", false, 1);
        m_editor->setKeyAction(4, "launch", "firefox", false, 1);
        m_view = makeView();
        QVERIFY(m_view);
        QCOMPARE(cells()[3]->property("kind").toString(), QString("open"));
        QCOMPARE(cells()[3]->property("summary").toString(), QString("Open https://example.com/"));
        QCOMPARE(cells()[4]->property("kind").toString(), QString("launch"));
        QCOMPARE(cells()[4]->property("summary").toString(), QString("Start firefox"));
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
