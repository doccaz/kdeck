// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Runs data/kdeck-tracker.js under QJSEngine with a mocked KWin `workspace` and `callDBus`.
#include <QFile>
#include <QJSEngine>
#include <QJSValueIterator>
#include <QTest>

static const char *Prelude = R"JS(
var calls = [];
function callDBus() { calls.push(Array.prototype.slice.call(arguments)); }
function Signal() {
    this.slots = [];
    this.connect = function (f) { this.slots.push(f); };
    this.disconnect = function (f) { var i = this.slots.indexOf(f); if (i >= 0) this.slots.splice(i, 1); };
    this.emit = function () { var a = arguments; this.slots.slice().forEach(function (f) { f.apply(null, a); }); };
}
function makeWindow(desktop, cls, title) {
    return { desktopFileName: desktop, resourceClass: cls, caption: title, captionChanged: new Signal() };
}
var workspace = { windowActivated: new Signal(), activeWindow: null };
)JS";

class TstTrackerScript : public QObject
{
    Q_OBJECT
    QJSEngine engine;
    QString script;

    QJSValue js(const QString &code)
    {
        QJSValue r = engine.evaluate(code);
        if (r.isError()) qWarning("JS error: %s", qPrintable(r.toString()));
        return r;
    }
    int callCount() { return js(QStringLiteral("calls.length")).toInt(); }
    QStringList lastCall()
    {
        const QJSValue c = js(QStringLiteral("calls[calls.length - 1]"));
        QStringList out;
        for (int i = 0; i < c.property(QStringLiteral("length")).toInt(); ++i) out << c.property(i).toString();
        return out;
    }
    void loadScript() { QVERIFY(!js(script).isError()); }

private Q_SLOTS:
    void initTestCase()
    {
        QFile f(QStringLiteral(TRACKER_SCRIPT));
        QVERIFY2(f.open(QIODevice::ReadOnly), "cannot open data/kdeck-tracker.js");
        script = QString::fromUtf8(f.readAll());
    }
    void init()
    {
        engine.evaluate(QStringLiteral("calls = []; "));
        js(QString::fromLatin1(Prelude));
    }

    void reportsTheAlreadyActiveWindowOnLoad()
    {
        js(QStringLiteral("workspace.activeWindow = makeWindow('org.kde.kdenlive', 'kdenlive', 'Kdenlive - Project');"));
        loadScript();
        QCOMPARE(callCount(), 1);
        QCOMPARE(lastCall(), (QStringList{QStringLiteral("org.kde.kdeck"), QStringLiteral("/KDeck"),
                                          QStringLiteral("org.kde.kdeck.Daemon"), QStringLiteral("ActiveWindowChanged"),
                                          QStringLiteral("org.kde.kdenlive"), QStringLiteral("kdenlive"),
                                          QStringLiteral("Kdenlive - Project")}));
    }
    void reportsEachActivation()
    {
        loadScript();
        const int before = callCount();
        js(QStringLiteral("workspace.windowActivated.emit(makeWindow('org.kde.kate', 'kate', 'Part'));"));
        QCOMPARE(callCount(), before + 1);
        QCOMPARE(lastCall().mid(4), (QStringList{QStringLiteral("org.kde.kate"), QStringLiteral("kate"), QStringLiteral("Part")}));
    }
    void reportsTitleChangesOfTheActiveWindow()
    {
        loadScript();
        js(QStringLiteral("var w = makeWindow('firefox', 'firefox', 'Tab A'); workspace.windowActivated.emit(w);"));
        const int before = callCount();
        js(QStringLiteral("w.caption = 'Part Studio - Onshape'; w.captionChanged.emit();"));
        QCOMPARE(callCount(), before + 1);
        QCOMPARE(lastCall().value(6), QStringLiteral("Part Studio - Onshape"));
    }
    void ignoresTitleChangesOfWindowsThatLostFocus()
    {
        loadScript();
        js(QStringLiteral("var a = makeWindow('a', 'a', 'A'); var b = makeWindow('b', 'b', 'B');"
                          "workspace.windowActivated.emit(a); workspace.windowActivated.emit(b);"));
        const int before = callCount();
        js(QStringLiteral("a.caption = 'A2'; a.captionChanged.emit();"));
        QCOMPARE(callCount(), before);
    }
    void reportsEmptyWindowWhenFocusIsLost()
    {
        loadScript();
        js(QStringLiteral("workspace.windowActivated.emit(null);"));
        QCOMPARE(lastCall().mid(4), (QStringList{QString(), QString(), QString()}));
    }
    void missingFieldsBecomeEmptyStrings()
    {
        loadScript();
        js(QStringLiteral("workspace.windowActivated.emit({ captionChanged: new Signal() });"));
        QCOMPARE(lastCall().mid(4), (QStringList{QString(), QString(), QString()}));
    }
    void doesNotStackUpCaptionHandlersOnRepeatedActivation()
    {
        loadScript();
        js(QStringLiteral("var w = makeWindow('x', 'x', 'X');"
                          "workspace.windowActivated.emit(w); workspace.windowActivated.emit(null); workspace.windowActivated.emit(w);"));
        const int before = callCount();
        js(QStringLiteral("w.captionChanged.emit();"));
        QCOMPARE(callCount(), before + 1); // exactly one report, not one per activation
    }
};

QTEST_GUILESS_MAIN(TstTrackerScript)
#include "tst_trackerscript.moc"
