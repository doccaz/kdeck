// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// What a key of the deck can do on the desktop: press a key combination, click, scroll, run a program or play a macro.
#include "action.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>
#include <linux/input-event-codes.h>

namespace {
// The table of what OBS can be asked: the file's name of each, whether it takes a name (a scene, an input, a transition ...), whether it also
// takes the scene its source is in, and whether a key that does it can show OBS's state (a toggle or a choice) or is a momentary action.
struct ObsRow {
    Action::ObsOp op;
    const char *name;
    bool needsName, needsScene, showsState;
};
QList<ObsRow> obsTable()
{
    using A = Action;
    return {{A::ObsRecord, "record", false, false, true},
            {A::ObsStream, "stream", false, false, true},
            {A::ObsVirtualCam, "virtualcam", false, false, true},
            {A::ObsStudioMode, "studiomode", false, false, true},
            {A::ObsScene, "scene", true, false, true},
            {A::ObsMute, "mute", true, false, true},
            {A::ObsReplayBuffer, "replaybuffer", false, false, true},
            {A::ObsSaveReplay, "savereplay", false, false, false},
            {A::ObsTransition, "transition", false, false, false},
            {A::ObsSceneTransition, "scenetransition", true, false, true},
            {A::ObsPreviewScene, "previewscene", true, false, true},
            {A::ObsScreenshot, "screenshot", false, false, false},
            {A::ObsSceneCollection, "scenecollection", true, false, true},
            {A::ObsProfile, "profile", true, false, true},
            {A::ObsSource, "source", true, true, true}};
}
} // namespace

class TstAction : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void namesMapToPhysicalKeys_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("code");
        QTest::newRow("ctrl") << "ctrl" << int(KEY_LEFTCTRL);
        QTest::newRow("shift") << "shift" << int(KEY_LEFTSHIFT);
        QTest::newRow("alt") << "alt" << int(KEY_LEFTALT);
        QTest::newRow("meta") << "meta" << int(KEY_LEFTMETA);
        QTest::newRow("a") << "a" << int(KEY_A);
        QTest::newRow("z") << "z" << int(KEY_Z);
        QTest::newRow("0") << "0" << int(KEY_0);
        QTest::newRow("9") << "9" << int(KEY_9);
        QTest::newRow("f1") << "f1" << int(KEY_F1);
        QTest::newRow("f12") << "f12" << int(KEY_F12);
        QTest::newRow("f24") << "f24" << int(KEY_F24);
        QTest::newRow("enter") << "enter" << int(KEY_ENTER);
        QTest::newRow("esc") << "esc" << int(KEY_ESC);
        QTest::newRow("tab") << "tab" << int(KEY_TAB);
        QTest::newRow("space") << "space" << int(KEY_SPACE);
        QTest::newRow("backspace") << "backspace" << int(KEY_BACKSPACE);
        QTest::newRow("delete") << "delete" << int(KEY_DELETE);
        QTest::newRow("home") << "home" << int(KEY_HOME);
        QTest::newRow("pageup") << "pageup" << int(KEY_PAGEUP);
        QTest::newRow("pagedown") << "pagedown" << int(KEY_PAGEDOWN);
        QTest::newRow("up") << "up" << int(KEY_UP);
        QTest::newRow("right") << "right" << int(KEY_RIGHT);
        QTest::newRow("minus") << "minus" << int(KEY_MINUS);
        QTest::newRow("equal") << "equal" << int(KEY_EQUAL);
        QTest::newRow("slash") << "slash" << int(KEY_SLASH);
        QTest::newRow("grave") << "grave" << int(KEY_GRAVE);
    }
    void namesMapToPhysicalKeys()
    {
        QFETCH(QString, name);
        QFETCH(int, code);
        QCOMPARE(KeyNames::codeFor(name), code);
        QCOMPARE(KeyNames::nameFor(code), name); // and back
    }

    void unknownNamesAreRefusedAndCaseDoesNotMatter()
    {
        QCOMPARE(KeyNames::codeFor(QStringLiteral("Ctrl")), int(KEY_LEFTCTRL));
        QCOMPARE(KeyNames::codeFor(QStringLiteral(" Z ")), int(KEY_Z));
        QCOMPARE(KeyNames::codeFor(QStringLiteral("banana")), 0);
        QCOMPARE(KeyNames::codeFor(QString()), 0);
        QCOMPARE(KeyNames::codeFor(QStringLiteral("f25")), 0);
        QCOMPARE(KeyNames::nameFor(99999), QString());
    }

    void everyNameInTheTableRoundTripsAndCodesAreUnique()
    {
        QSet<int> codes;
        const QStringList names = KeyNames::allNames();
        QVERIFY(names.size() > 80);
        for (const QString &n : names) {
            const int c = KeyNames::codeFor(n);
            QVERIFY2(c > 0, qPrintable(n));
            QVERIFY2(!codes.contains(c), qPrintable(n));
            codes.insert(c);
            QCOMPARE(KeyNames::nameFor(c), n);
        }
    }

    void mediaAndSystemKeysAreAvailable()
    {
        const QList<std::pair<const char *, int>> keys = {
            {"playpause", KEY_PLAYPAUSE}, {"nextsong", KEY_NEXTSONG}, {"previoussong", KEY_PREVIOUSSONG}, {"stopcd", KEY_STOPCD},
            {"volumeup", KEY_VOLUMEUP}, {"volumedown", KEY_VOLUMEDOWN}, {"mute", KEY_MUTE}, {"micmute", KEY_MICMUTE},
            {"brightnessup", KEY_BRIGHTNESSUP}, {"brightnessdown", KEY_BRIGHTNESSDOWN}, {"print", KEY_SYSRQ}};
        for (const auto &k : keys) {
            QCOMPARE(KeyNames::codeFor(QString::fromLatin1(k.first)), k.second);
            QCOMPARE(KeyNames::nameFor(k.second), QString::fromLatin1(k.first));
            QVERIFY2(!KeyNames::displayFor(k.second).isEmpty(), k.first);
            const auto a = Action::fromKeyText(QString::fromLatin1(k.first), false);
            QVERIFY2(a && a->isValid(), k.first);
        }
        QCOMPARE(KeyNames::displayFor(KEY_PLAYPAUSE), QStringLiteral("Play/Pause"));
        QCOMPARE(KeyNames::displayFor(KEY_SYSRQ), QStringLiteral("Print Screen"));
        QCOMPARE(Action::fromKeyText(QStringLiteral("meta+print"), false)->keyText(), QStringLiteral("meta+print"));
    }

    void aKeyComboParsesFromJson()
    {
        const auto a = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"shift\",\"z\"]}").object());
        QVERIFY(a);
        QCOMPARE(a->type, Action::Keys);
        QCOMPARE(a->keys, (QList<int>{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}));
        QVERIFY(!a->hold);
        const auto h = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"keys\",\"keys\":[\"space\"],\"hold\":true}").object());
        QVERIFY(h && h->hold);
    }

    void aClickParsesFromJson()
    {
        const auto a = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"click\",\"button\":\"middle\"}").object());
        QVERIFY(a);
        QCOMPARE(a->type, Action::Click);
        QCOMPARE(a->mouseButton, int(BTN_MIDDLE));
        QVERIFY(!a->hold);
        QCOMPARE(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"click\",\"button\":\"left\",\"hold\":true}").object())->mouseButton, int(BTN_LEFT));
        QCOMPARE(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"click\",\"button\":\"right\"}").object())->mouseButton, int(BTN_RIGHT));
    }

    void badActionsAreRefused_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("empty") << QByteArray("{}");
        QTest::newRow("unknown type") << QByteArray("{\"type\":\"explode\"}");
        QTest::newRow("type not a string") << QByteArray("{\"type\":5}");
        QTest::newRow("no keys") << QByteArray("{\"type\":\"keys\",\"keys\":[]}");
        QTest::newRow("keys missing") << QByteArray("{\"type\":\"keys\"}");
        QTest::newRow("keys not an array") << QByteArray("{\"type\":\"keys\",\"keys\":\"ctrl\"}");
        QTest::newRow("unknown key") << QByteArray("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"banana\"]}");
        QTest::newRow("a key that is not a string") << QByteArray("{\"type\":\"keys\",\"keys\":[\"ctrl\",7]}");
        QTest::newRow("too many keys") << QByteArray("{\"type\":\"keys\",\"keys\":[\"a\",\"b\",\"c\",\"d\",\"e\",\"f\",\"g\"]}");
        QTest::newRow("the same key twice") << QByteArray("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"ctrl\"]}");
        QTest::newRow("unknown mouse button") << QByteArray("{\"type\":\"click\",\"button\":\"side\"}");
        QTest::newRow("no mouse button") << QByteArray("{\"type\":\"click\"}");
        QTest::newRow("hold is not a bool") << QByteArray("{\"type\":\"keys\",\"keys\":[\"a\"],\"hold\":\"yes\"}");
    }
    void badActionsAreRefused()
    {
        QFETCH(QByteArray, json);
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson(json).object()));
    }

    void anActionRoundTripsThroughJson()
    {
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_LEFTCTRL, KEY_Z};
        a.hold = true;
        const auto back = Action::fromJson(a.toJson());
        QVERIFY(back);
        QVERIFY(*back == a);
        QCOMPARE(a.toJson().value(QStringLiteral("keys")).toArray(), (QJsonArray{QStringLiteral("ctrl"), QStringLiteral("z")}));
        Action c;
        c.type = Action::Click;
        c.mouseButton = BTN_RIGHT;
        QVERIFY(*Action::fromJson(c.toJson()) == c);
        QCOMPARE(c.toJson().value(QStringLiteral("button")).toString(), QStringLiteral("right"));
    }

    void aReadableSummary()
    {
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z};
        QCOMPARE(a.summary(), QStringLiteral("Ctrl+Shift+Z"));
        a.hold = true;
        QCOMPARE(a.summary(), QStringLiteral("Hold Ctrl+Shift+Z"));
        Action c;
        c.type = Action::Click;
        c.mouseButton = BTN_MIDDLE;
        QCOMPARE(c.summary(), QStringLiteral("Middle click"));
    }

    // ---- typing a combination as text ("ctrl+shift+z") ----
    void keyTextParsesToAKeyCombo()
    {
        const auto a = Action::fromKeyText(QStringLiteral("ctrl+shift+z"), false);
        QVERIFY(a);
        QCOMPARE(a->type, Action::Keys);
        QCOMPARE(a->keys, (QList<int>{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_Z}));
        QVERIFY(!a->hold);
        QVERIFY(Action::fromKeyText(QStringLiteral("space"), true)->hold);
        QCOMPARE(Action::fromKeyText(QStringLiteral("  Ctrl + Z "), false)->keys, (QList<int>{KEY_LEFTCTRL, KEY_Z})); // case and spaces do not matter
        QCOMPARE(Action::fromKeyText(QStringLiteral("f5"), false)->keys, QList<int>{KEY_F5});
    }

    void keyTextProblemsAreExplained_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("mention");
        QTest::newRow("empty") << "" << "combination";
        QTest::newRow("only spaces") << "   " << "combination";
        QTest::newRow("unknown key") << "ctrl+banana" << "banana";
        QTest::newRow("empty part") << "ctrl++z" << "joined";
        QTest::newRow("leading plus") << "+z" << "joined";
        QTest::newRow("trailing plus") << "ctrl+" << "joined";
        QTest::newRow("same key twice") << "ctrl+ctrl" << "ctrl";
        QTest::newRow("too many keys") << "a+b+c+d+e+f+g" << "6";
        QTest::newRow("just a plus") << "+" << "joined";
    }
    void keyTextProblemsAreExplained()
    {
        QFETCH(QString, text);
        QFETCH(QString, mention);
        QVERIFY(!Action::fromKeyText(text, false));
        const QString why = Action::keyTextProblem(text);
        QVERIFY2(!why.isEmpty(), "a bad text must come with a reason");
        if (!mention.isEmpty()) QVERIFY2(why.contains(mention, Qt::CaseInsensitive), qPrintable(why));
    }

    void validKeyTextHasNoProblem()
    {
        QVERIFY(Action::keyTextProblem(QStringLiteral("ctrl+shift+z")).isEmpty());
        QVERIFY(Action::keyTextProblem(QStringLiteral("f12")).isEmpty());
    }

    void aKeyComboCanBeShownAsTextAndReadBack()
    {
        const auto a = Action::fromKeyText(QStringLiteral("ctrl+alt+delete"), false);
        QCOMPARE(a->keyText(), QStringLiteral("ctrl+alt+delete"));
        QCOMPARE(Action::fromKeyText(a->keyText(), false)->keys, a->keys);
        Action click;
        click.type = Action::Click;
        click.mouseButton = BTN_LEFT;
        QCOMPARE(click.keyText(), QString()); // only key combos have key text
    }

    // ---- scrolling ----
    void aScrollParsesAndRoundTrips()
    {
        const auto a = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"scroll\",\"direction\":\"down\",\"notches\":3,\"hold\":true}").object());
        QVERIFY(a);
        QCOMPARE(a->type, Action::Scroll);
        QCOMPARE(a->scrollDirection, int(Action::ScrollDown));
        QCOMPARE(a->notches, 3);
        QVERIFY(a->hold);
        QVERIFY(*Action::fromJson(a->toJson()) == *a);
        const auto d = Action::fromJson(QJsonDocument::fromJson("{\"type\":\"scroll\",\"direction\":\"left\"}").object());
        QCOMPARE(d->notches, 1); // one notch unless said otherwise
        QCOMPARE(d->summary(), QStringLiteral("Scroll left"));
        QCOMPARE(a->summary(), QStringLiteral("Hold Scroll down x3"));
    }

    void badScrollsAreRefused_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("no direction") << QByteArray("{\"type\":\"scroll\"}");
        QTest::newRow("unknown direction") << QByteArray("{\"type\":\"scroll\",\"direction\":\"sideways\"}");
        QTest::newRow("zero notches") << QByteArray("{\"type\":\"scroll\",\"direction\":\"up\",\"notches\":0}");
        QTest::newRow("too many notches") << QByteArray("{\"type\":\"scroll\",\"direction\":\"up\",\"notches\":99}");
        QTest::newRow("notches not a number") << QByteArray("{\"type\":\"scroll\",\"direction\":\"up\",\"notches\":\"3\"}");
    }
    void badScrollsAreRefused()
    {
        QFETCH(QByteArray, json);
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson(json).object()));
    }

    // ---- showing a notification ----
    void aNotificationParsesFromTitleAndBodyAndRoundTrips()
    {
        const auto a = Action::fromNotifyText(QStringLiteral("  Build done | All 19 tests passed "));
        QVERIFY(a);
        QCOMPARE(a->type, Action::Notify);
        QCOMPARE(a->title, QStringLiteral("Build done"));
        QCOMPARE(a->message, QStringLiteral("All 19 tests passed"));
        QCOMPARE(a->notifyText(), QStringLiteral("Build done | All 19 tests passed"));
        QCOMPARE(a->summary(), QStringLiteral("Notify: Build done"));
        QVERIFY(a->isValid());
        QVERIFY(*Action::fromJson(a->toJson()) == *a);
        QVERIFY(*Action::fromNotifyText(a->notifyText()) == *a);
    }
    void aTitleAloneIsEnoughAndOnlyTheFirstBarSplits()
    {
        const auto a = Action::fromNotifyText(QStringLiteral("Just a title"));
        QVERIFY(a);
        QCOMPARE(a->title, QStringLiteral("Just a title"));
        QVERIFY(a->message.isEmpty());
        QCOMPARE(a->notifyText(), QStringLiteral("Just a title"));
        const auto b = Action::fromNotifyText(QStringLiteral("A | b | c"));
        QCOMPARE(b->title, QStringLiteral("A"));
        QCOMPARE(b->message, QStringLiteral("b | c"));
        QCOMPARE(b->notifyText(), QStringLiteral("A | b | c"));
        QCOMPARE(Action::fromNotifyText(QStringLiteral("Title |"))->message, QString());
    }
    void aNotificationIsNotRunThroughAnythingAndIsNotHeld()
    {
        Action a = *Action::fromNotifyText(QStringLiteral("x"));
        QVERIFY(a.isValid());
        a.hold = true;
        QVERIFY(!a.isValid()); // there is nothing to hold
        QVERIFY(Action::fromNotifyText(QStringLiteral("x"))->notifyText() == QStringLiteral("x"));
        QCOMPARE(Action().notifyText(), QString()); // only a notification has notify text
        QCOMPARE(Action::fromKeyText(QStringLiteral("a"), false)->notifyText(), QString());
    }
    void aNotificationHasExactLimitsOnTheModelToo()
    {
        Action a;
        a.type = Action::Notify;
        a.title = QString(100, QLatin1Char('t'));
        QVERIFY(a.isValid());
        a.title = QString(101, QLatin1Char('t'));
        QVERIFY(!a.isValid());
        a.title = QStringLiteral("t");
        a.message = QString(500, QLatin1Char('b'));
        QVERIFY(a.isValid());
        a.message = QString(501, QLatin1Char('b'));
        QVERIFY(!a.isValid());
        a.message = QString(QChar(0));
        QVERIFY(!a.isValid());
        a.message.clear();
        a.title = QString(QChar(0));
        QVERIFY(!a.isValid());
        a.title.clear();
        QVERIFY(!a.isValid()); // a title is required
    }
    void badNotificationsAreRefusedWithAReason_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << "";
        QTest::newRow("spaces") << "   ";
        QTest::newRow("no title") << "| only a body";
        QTest::newRow("title too long") << QString(101, QLatin1Char('t'));
        QTest::newRow("body too long") << (QStringLiteral("t | ") + QString(501, QLatin1Char('b')));
        QTest::newRow("nul") << QStringLiteral("a\0b").replace(QLatin1Char('0'), QChar(0));
    }
    void badNotificationsAreRefusedWithAReason()
    {
        QFETCH(QString, text);
        QVERIFY(!Action::fromNotifyText(text));
        QVERIFY(!Action::notifyTextProblem(text).isEmpty());
    }
    void goodNotificationTextHasNoProblem()
    {
        QVERIFY(Action::notifyTextProblem(QStringLiteral("Title | body")).isEmpty());
        QVERIFY(Action::notifyTextProblem(QString(100, QLatin1Char('t'))).isEmpty()); // exactly the limit
        QVERIFY(Action::notifyTextProblem(QStringLiteral("t | ") + QString(500, QLatin1Char('b'))).isEmpty());
    }
    void notificationJsonIsStrict()
    {
        auto obj = [](const char *json) { return QJsonDocument::fromJson(json).object(); };
        QVERIFY(Action::fromJson(obj("{\"type\":\"notify\",\"title\":\"Hi\"}")));
        QVERIFY(Action::fromJson(obj("{\"type\":\"notify\",\"title\":\"Hi\",\"text\":\"there\"}")));
        QVERIFY(!Action::fromJson(obj("{\"type\":\"notify\"}")));
        QVERIFY(!Action::fromJson(obj("{\"type\":\"notify\",\"title\":\"\"}")));
        QVERIFY(!Action::fromJson(obj("{\"type\":\"notify\",\"title\":5}")));
        QVERIFY(!Action::fromJson(obj("{\"type\":\"notify\",\"title\":\"Hi\",\"text\":5}")));
        QVERIFY(!Action::fromJson(obj("{\"type\":\"notify\",\"text\":\"no title\"}")));
        QVERIFY(!Action::fromJson(obj("{\"type\":\"notify\",\"title\":\"Hi\",\"hold\":true}")));
        const QJsonObject j = Action::fromNotifyText(QStringLiteral("Hi"))->toJson();
        QCOMPARE(j.value(QStringLiteral("type")).toString(), QStringLiteral("notify"));
        QCOMPARE(j.value(QStringLiteral("title")).toString(), QStringLiteral("Hi"));
        QVERIFY(!j.contains(QStringLiteral("text"))); // nothing to say, nothing written
    }
    void notificationsDifferByTitleAndBody()
    {
        const auto a = *Action::fromNotifyText(QStringLiteral("A | x"));
        QVERIFY(!(a == *Action::fromNotifyText(QStringLiteral("B | x"))));
        QVERIFY(!(a == *Action::fromNotifyText(QStringLiteral("A | y"))));
        QVERIFY(a == *Action::fromNotifyText(QStringLiteral("A | x")));
    }

    // ---- running a command ----
    void aCommandParsesFromTextWithQuotesAndRoundTrips()
    {
        const auto a = Action::fromCommandText(QStringLiteral("/usr/bin/notify-send \"Hello there\" body"));
        QVERIFY(a);
        QCOMPARE(a->type, Action::Run);
        QCOMPARE(a->program, QStringLiteral("/usr/bin/notify-send"));
        QCOMPARE(a->args, (QStringList{QStringLiteral("Hello there"), QStringLiteral("body")}));
        QCOMPARE(a->commandText(), QStringLiteral("/usr/bin/notify-send \"Hello there\" body"));
        QVERIFY(*Action::fromJson(a->toJson()) == *a);
        QCOMPARE(a->summary(), QStringLiteral("Run /usr/bin/notify-send"));
        // a command is never run through a shell, so shell syntax is just text for the program
        const auto b = Action::fromCommandText(QStringLiteral("echo a | b; rm -rf x"));
        QCOMPARE(b->program, QStringLiteral("echo"));
        QCOMPARE(b->args.size(), 6);
    }

    void badCommandsAreRefusedWithAReason_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << "";
        QTest::newRow("spaces") << "   ";
        QTest::newRow("unterminated quote") << "foo \"bar";
        QTest::newRow("too long") << QString(2000, QLatin1Char('x'));
        QTest::newRow("too many arguments") << QString(QStringLiteral("a ")).repeated(40);
    }
    void badCommandsAreRefusedWithAReason()
    {
        QFETCH(QString, text);
        QVERIFY(!Action::fromCommandText(text));
        QVERIFY(!Action::commandTextProblem(text).isEmpty());
    }

    void validCommandsHaveNoProblem()
    {
        QVERIFY(Action::commandTextProblem(QStringLiteral("firefox --new-window")).isEmpty());
    }

    void commandJsonIsValidated()
    {
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"run\"}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"run\",\"program\":\"\"}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"run\",\"program\":\"x\",\"args\":\"y\"}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"run\",\"program\":\"x\",\"args\":[1]}").object()));
        QJsonArray many;
        for (int i = 0; i < 40; ++i) many.append(QStringLiteral("a"));
        QVERIFY(!Action::fromJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("run")}, {QStringLiteral("program"), QStringLiteral("x")}, {QStringLiteral("args"), many}}));
        QVERIFY(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"run\",\"program\":\"x\"}").object())); // no args is fine
        QVERIFY(!Action::fromJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("run")}, {QStringLiteral("program"), QStringLiteral("x")},
                                              {QStringLiteral("args"), QJsonArray{QString(1001, QLatin1Char('z'))}}})); // an absurdly long argument
        QVERIFY(!Action::fromJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("run")}, {QStringLiteral("program"), QString(501, QLatin1Char('p'))}}));
    }

    // ---- macros: a short sequence ----
    void aMacroParsesFromText()
    {
        const auto a = Action::fromMacroText(QStringLiteral("ctrl+a; wait 100; click left; scroll down 2; f5"));
        QVERIFY(a);
        QCOMPARE(a->type, Action::Macro);
        QCOMPARE(a->steps.size(), 5);
        QCOMPARE(a->steps.at(0).kind, MacroStep::KeyCombo);
        QCOMPARE(a->steps.at(0).keys, (QList<int>{KEY_LEFTCTRL, KEY_A}));
        QCOMPARE(a->steps.at(1).kind, MacroStep::Wait);
        QCOMPARE(a->steps.at(1).ms, 100);
        QCOMPARE(a->steps.at(2).kind, MacroStep::ClickStep);
        QCOMPARE(a->steps.at(2).mouseButton, int(BTN_LEFT));
        QCOMPARE(a->steps.at(3).kind, MacroStep::ScrollStep);
        QCOMPARE(a->steps.at(3).scrollDirection, int(Action::ScrollDown));
        QCOMPARE(a->steps.at(3).notches, 2);
        QCOMPARE(a->steps.at(4).keys, QList<int>{KEY_F5});
        QCOMPARE(a->macroText(), QStringLiteral("ctrl+a; wait 100; click left; scroll down 2; f5"));
        QVERIFY(*Action::fromJson(a->toJson()) == *a);
        QCOMPARE(a->summary(), QStringLiteral("Macro: ctrl+a; wait 100; click left; scroll down 2; f5"));
    }

    void macroTextToleratesSpacingAndCase()
    {
        const auto a = Action::fromMacroText(QStringLiteral("  CTRL+A ;WAIT   50;  Click   Right  "));
        QVERIFY(a);
        QCOMPARE(a->steps.size(), 3);
        QCOMPARE(a->steps.at(1).ms, 50);
        QCOMPARE(a->steps.at(2).mouseButton, int(BTN_RIGHT));
    }

    void badMacroTextComesWithAReason_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("mention");
        QTest::newRow("empty") << "" << "macro";
        QTest::newRow("empty step") << "ctrl+a;;f5" << "empty";
        QTest::newRow("unknown key") << "ctrl+a; ctrl+banana" << "banana";
        QTest::newRow("wait without a number") << "wait" << "wait";
        QTest::newRow("wait not a number") << "wait soon" << "wait";
        QTest::newRow("wait zero") << "wait 0" << "wait";
        QTest::newRow("wait too long") << "wait 99999" << "wait";
        QTest::newRow("unknown mouse button") << "click side" << "side";
        QTest::newRow("unknown scroll direction") << "scroll sideways" << "sideways";
        QTest::newRow("scroll without a direction") << "scroll" << "direction";
        QTest::newRow("scroll with too many words") << "scroll up 2 3" << "direction";
        QTest::newRow("too many notches") << "scroll up 99" << "99";
        QTest::newRow("too many steps") << QString(QStringLiteral("a; ")).repeated(40) << "32";
        QTest::newRow("too much waiting") << "wait 5000; wait 5000; wait 5000; wait 5000" << "long";
    }
    void badMacroTextComesWithAReason()
    {
        QFETCH(QString, text);
        QFETCH(QString, mention);
        QVERIFY(!Action::fromMacroText(text));
        const QString why = Action::macroTextProblem(text);
        QVERIFY2(!why.isEmpty(), "a bad macro must come with a reason");
        QVERIFY2(why.contains(mention, Qt::CaseInsensitive), qPrintable(why));
    }

    void aMacroCannotBeHeld()
    {
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"hold\":true,\"steps\":[{\"keys\":[\"a\"]}]}").object()));
        QVERIFY(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"keys\":[\"a\"]}]}").object()));
    }

    void macroJsonIsValidated()
    {
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\"}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[5]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"nope\":1}]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"wait\":0}]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"keys\":[\"banana\"]}]}").object()));
        // the same limits as the typed form, for macros that come from a file
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"scroll\":\"up\",\"notches\":99}]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"scroll\":\"up\",\"notches\":0}]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"wait\":99999}]}").object()));
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"wait\":5001}]}").object())); // one wait over its own limit, though the total is fine
        QVERIFY(!Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"wait\":5000},{\"wait\":5000},{\"wait\":5000},{\"wait\":5000}]}").object()));
        QVERIFY(Action::fromJson(QJsonDocument::fromJson("{\"type\":\"macro\",\"steps\":[{\"wait\":5000},{\"wait\":5000},{\"wait\":5000}]}").object())); // 15 s is the most
        QJsonArray many;
        for (int i = 0; i < 40; ++i) many.append(QJsonObject{{QStringLiteral("keys"), QJsonArray{QStringLiteral("a")}}});
        QVERIFY(!Action::fromJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("macro")}, {QStringLiteral("steps"), many}}));
    }

    // ---- which action each key runs ----
    void actionsAreKeptPerButtonAndValidated()
    {
        ActionBindings b;
        QVERIFY(b.isEmpty());
        Action undo;
        undo.type = Action::Keys;
        undo.keys = {KEY_LEFTCTRL, KEY_Z};
        QVERIFY(b.set(1, undo));
        QVERIFY(!b.set(1, undo));                    // same again: no change
        QVERIFY(b.get(1) && *b.get(1) == undo);
        QVERIFY(!b.get(0));
        QVERIFY(!b.set(-1, undo));
        QVERIFY(!b.set(ActionBindings::maxButtons(), undo));
        Action empty; // a key action without keys is not an action
        empty.type = Action::Keys;
        QVERIFY(!b.set(2, empty));
        QVERIFY(b.clear(1));
        QVERIFY(!b.clear(1));
        QVERIFY(b.isEmpty());
    }

    void bindingsRoundTripAndTolerateJunk()
    {
        ActionBindings b;
        Action a;
        a.type = Action::Keys;
        a.keys = {KEY_F5};
        b.set(0, a);
        Action c;
        c.type = Action::Click;
        c.mouseButton = BTN_LEFT;
        c.hold = true;
        b.set(3, c);
        QVERIFY(ActionBindings::fromJson(b.toJson()) == b);
        const auto messy = QJsonDocument::fromJson("{\"0\":{\"type\":\"keys\",\"keys\":[\"f5\"]},\"x\":{\"type\":\"keys\",\"keys\":[\"a\"]},"
                                                   "\"1\":5,\"2\":{\"type\":\"nope\"},\"-1\":{\"type\":\"keys\",\"keys\":[\"a\"]},\"99999\":{\"type\":\"keys\",\"keys\":[\"a\"]}}").object();
        const ActionBindings got = ActionBindings::fromJson(messy);
        QVERIFY(got.get(0));
        QVERIFY(!got.get(1) && !got.get(2));
        QCOMPARE(got.toJson().keys(), QStringList{QStringLiteral("0")});
    }

    // ---- typed text ----------------------------------------------------------------------------
    void typedTextBecomesATextActionWithTheDefaultPasteShortcut()
    {
        const auto a = Action::fromTypedText(QStringLiteral("Thanks, received!"), false);
        QVERIFY(a);
        QCOMPARE(a->type, Action::Text);
        QCOMPARE(a->typed, QStringLiteral("Thanks, received!"));
        QVERIFY(!a->pressEnter);
        QCOMPARE(a->pasteKeyText(), QStringLiteral("ctrl+v"));
        QCOMPARE(a->keys, Action::defaultPasteKeys());
        QVERIFY(a->isValid());
        QVERIFY(!a->hold);
        const auto b = Action::fromTypedText(QStringLiteral("x"), true, QStringLiteral(" Ctrl + Shift + V "));
        QVERIFY(b);
        QVERIFY(b->pressEnter);
        QCOMPARE(b->pasteKeyText(), QStringLiteral("ctrl+shift+v"));
    }
    void typedTextKeepsEveryRealCharacterIncludingJoinedEmoji()
    {
        const QString odd = QStringLiteral("café 你好 \U0001F468‍\U0001F469‍\U0001F467 ❤️ \U0001F1E7\U0001F1F7 \U0001F44D\U0001F3FD مرحبا\n\tend");
        const auto a = Action::fromTypedText(odd, false);
        QVERIFY(a);
        QCOMPARE(a->typed, odd); // not one character was dropped or changed
        QVERIFY(*Action::fromJson(a->toJson()) == *a);
        QCOMPARE(Action::fromJson(a->toJson())->typed, odd);
    }
    void lineBreaksAreMadeOneKind()
    {
        QCOMPARE(Action::fromTypedText(QStringLiteral("a\r\nb\rc\nd"), false)->typed, QStringLiteral("a\nb\nc\nd"));
    }
    void typedTextThatCannotBeTypedIsRefusedWithAReason_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << QString();
        QTest::newRow("nul") << QString(QStringLiteral("a") + QChar(0) + QStringLiteral("b"));
        QTest::newRow("escape") << QString(QStringLiteral("a") + QChar(0x1b) + QStringLiteral("[2J"));
        QTest::newRow("bell") << QString(QStringLiteral("a") + QChar(7));
        QTest::newRow("backspace") << QString(QStringLiteral("a") + QChar(8));
        QTest::newRow("delete") << QString(QStringLiteral("a") + QChar(0x7f));
        QTest::newRow("c1 control") << QString(QStringLiteral("a") + QChar(0x85));
        QTest::newRow("lone high surrogate") << QString(QStringLiteral("a") + QChar(0xD83D));
        QTest::newRow("lone low surrogate") << QString(QStringLiteral("a") + QChar(0xDC4D));
        QTest::newRow("high surrogate then letter") << QString(QString(QChar(0xD83D)) + QStringLiteral("a"));
        QTest::newRow("right to left override") << QString(QStringLiteral("a") + QChar(0x202e) + QStringLiteral("b"));
        QTest::newRow("left to right embedding") << QString(QStringLiteral("a") + QChar(0x202a));
        QTest::newRow("isolate") << QString(QStringLiteral("a") + QChar(0x2066));
        QTest::newRow("pop isolate") << QString(QStringLiteral("a") + QChar(0x2069));
        QTest::newRow("too long") << QString(Action::maxTextLength() + 1, QLatin1Char('x'));
    }
    void typedTextThatCannotBeTypedIsRefusedWithAReason()
    {
        QFETCH(QString, text);
        QVERIFY(!Action::fromTypedText(text, false));
        QVERIFY(!Action::typedTextProblem(text).isEmpty());
    }
    void typedTextAtTheLimitsIsAccepted()
    {
        QVERIFY(Action::typedTextProblem(QString(Action::maxTextLength(), QLatin1Char('x'))).isEmpty());
        QVERIFY(Action::typedTextProblem(QStringLiteral("x")).isEmpty());
        QVERIFY(Action::typedTextProblem(QStringLiteral("a\nb\tc")).isEmpty());
        QVERIFY(Action::typedTextProblem(QString(QChar(0xA0))).isEmpty()); // a no-break space is a real character
        QVERIFY(Action::typedTextProblem(QStringLiteral("​‌‍⁠️")).isEmpty()); // joiners and selectors are kept
    }
    void aBadPasteShortcutIsRefused()
    {
        QVERIFY(!Action::fromTypedText(QStringLiteral("x"), false, QStringLiteral("ctrl+")));
        QVERIFY(!Action::fromTypedText(QStringLiteral("x"), false, QStringLiteral("ctrl+nokey")));
        QVERIFY(!Action::fromTypedText(QStringLiteral("x"), false, QStringLiteral("a+a")));
        QVERIFY(Action::fromTypedText(QStringLiteral("x"), false, QStringLiteral("shift+insert")));
    }
    void aTextActionRoundTripsThroughJson()
    {
        const auto a = *Action::fromTypedText(QStringLiteral("Hi \U0001F600"), true, QStringLiteral("ctrl+shift+v"));
        const QJsonObject j = a.toJson();
        QCOMPARE(j.value(QStringLiteral("type")).toString(), QStringLiteral("text"));
        QCOMPARE(j.value(QStringLiteral("text")).toString(), QStringLiteral("Hi \U0001F600"));
        QVERIFY(j.value(QStringLiteral("enter")).toBool());
        QVERIFY(j.contains(QStringLiteral("paste")));
        const auto back = Action::fromJson(j);
        QVERIFY(back);
        QVERIFY(*back == a);
        // the defaults are not written
        const QJsonObject plain = Action::fromTypedText(QStringLiteral("x"), false)->toJson();
        QVERIFY(!plain.contains(QStringLiteral("enter")));
        QVERIFY(!plain.contains(QStringLiteral("paste")));
        QVERIFY(Action::fromJson(plain)->keys == Action::defaultPasteKeys());
        QVERIFY(!Action::fromJson(plain)->pressEnter);
    }
    void aTextActionInAFileThatIsWrongIsRefused()
    {
        auto parse = [](const QJsonObject &o) { return Action::fromJson(o).has_value(); };
        const QJsonObject ok{{"type", "text"}, {"text", "hi"}};
        QVERIFY(parse(ok));
        QVERIFY(!parse(QJsonObject{{"type", "text"}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", 5}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", ""}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", "hi"}, {"enter", "yes"}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", "hi"}, {"paste", "ctrl+v"}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", "hi"}, {"paste", QJsonArray{"ctrl", "nokey"}}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", "hi"}, {"paste", QJsonArray{}}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", "hi"}, {"paste", QJsonArray{5}}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", "hi"}, {"hold", true}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", QString(QStringLiteral("a") + QChar(0x1b))}}));
        QVERIFY(!parse(QJsonObject{{"type", "text"}, {"text", QString(Action::maxTextLength() + 1, QLatin1Char('x'))}}));
    }
    void textActionsDifferByTextEnterAndShortcut()
    {
        const auto a = *Action::fromTypedText(QStringLiteral("a"), false);
        QVERIFY(a == *Action::fromTypedText(QStringLiteral("a"), false));
        QVERIFY(!(a == *Action::fromTypedText(QStringLiteral("b"), false)));
        QVERIFY(!(a == *Action::fromTypedText(QStringLiteral("a"), true)));
        QVERIFY(!(a == *Action::fromTypedText(QStringLiteral("a"), false, QStringLiteral("shift+insert"))));
    }
    void aTextActionCannotBeHeld()
    {
        Action a = *Action::fromTypedText(QStringLiteral("a"), false);
        a.hold = true;
        QVERIFY(!a.isValid());
    }
    void aTextActionSummaryShowsTheStartOfTheText()
    {
        QCOMPARE(Action::fromTypedText(QStringLiteral("Hello"), false)->summary(), QStringLiteral("Type: Hello"));
        QCOMPARE(Action::fromTypedText(QStringLiteral("Hello"), true)->summary(), QStringLiteral("Type: Hello + Enter"));
        QCOMPARE(Action::fromTypedText(QStringLiteral("a\n  b\tc"), false)->summary(), QStringLiteral("Type: a b c"));
        const QString shown = Action::fromTypedText(QString(100, QLatin1Char('x')), false)->summary();
        QVERIFY(shown.size() < 45);
        QVERIFY(shown.endsWith(QChar(0x2026)));
        QCOMPARE(Action().pasteKeyText(), QString()); // only a text action has one
    }
    void textActionsCanBeBoundToKeys()
    {
        ActionBindings b;
        QVERIFY(b.set(3, *Action::fromTypedText(QStringLiteral("hi"), false)));
        QVERIFY(b.get(3)->type == Action::Text);
        Action bad;
        bad.type = Action::Text;
        QVERIFY(!b.set(4, bad)); // no text: not a valid action
    }

    // ---- open a web address or a file --------------------------------------------------------------
    void openAcceptsWebAddressesAndPathsAndNothingElse_data()
    {
        QTest::addColumn<QString>("target");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("https") << "https://example.com/" << true;
        QTest::newRow("http") << "http://example.com" << true;
        QTest::newRow("mailto") << "mailto:someone@example.com" << true;
        QTest::newRow("upper case scheme") << "HTTPS://EXAMPLE.COM/X" << true;
        QTest::newRow("query") << "https://example.com/a?b=1&c=2#top" << true;
        QTest::newRow("shell characters stay data") << "https://example.com/a;b|c$(d)`e`&f>g" << true;
        QTest::newRow("path") << "/home/user/Documents/report.pdf" << true;
        QTest::newRow("path with spaces") << "/home/user/My Documents/a b.pdf" << true;
        QTest::newRow("home path") << "~/Documents/a b.pdf" << true;
        QTest::newRow("home itself") << "~" << true;
        QTest::newRow("root") << "/" << true;
        QTest::newRow("surrounding spaces trimmed") << "  https://example.com/  " << true;
        QTest::newRow("nine hundred") << (QString("https://example.com/") + QString(880, 'a')) << true;
        QTest::newRow("nine hundred and one") << (QString("https://example.com/") + QString(881, 'a')) << false;
        QTest::newRow("a path of nine hundred") << (QString("/") + QString(899, 'a')) << true;
        QTest::newRow("a path of nine hundred and one") << (QString("/") + QString(900, 'a')) << false;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("blank") << "   " << false;
        QTest::newRow("bare word") << "example.com" << false;
        QTest::newRow("an option") << "--help" << false;
        QTest::newRow("an option with a value") << "-oProxyCommand=evil" << false;
        QTest::newRow("an option then an address") << "-x https://example.com/" << false;
        QTest::newRow("relative path") << "docs/report.pdf" << false;
        QTest::newRow("dot path") << "./report.pdf" << false;
        QTest::newRow("parent path") << "../report.pdf" << false;
        QTest::newRow("another user's home") << "~root/x" << false;
        QTest::newRow("javascript") << "javascript:alert(1)" << false;
        QTest::newRow("file link") << "file:///etc/passwd" << false;
        QTest::newRow("ftp") << "ftp://example.com/" << false;
        QTest::newRow("data") << "data:text/html,<script>1</script>" << false;
        QTest::newRow("ssh") << "ssh://example.com/" << false;
        QTest::newRow("address with a space") << "https://example.com/a b" << false;
        QTest::newRow("address with a quote") << "https://example.com/\"" << false;
        QTest::newRow("address with a backslash") << "https://example.com/\\x" << false;
        QTest::newRow("address with a newline") << "https://example.com/\nx" << false;
        QTest::newRow("scheme only") << "https://" << false;
        QTest::newRow("no host") << "https:///path" << false;
        QTest::newRow("path with a newline") << "/home/user/a\nb" << false;
        QTest::newRow("path with a control character") << QString(QStringLiteral("/home/user/a") + QChar(0x1b)) << false;
        QTest::newRow("path with nul") << QString(QStringLiteral("/home/user/a") + QChar(0) + QStringLiteral("b")) << false;
    }
    void openAcceptsWebAddressesAndPathsAndNothingElse()
    {
        QFETCH(QString, target);
        QFETCH(bool, accepted);
        const auto a = Action::fromOpenTarget(target);
        QCOMPARE(a.has_value(), accepted);
        QCOMPARE(Action::openTargetProblem(target).isEmpty(), accepted);
        if (accepted) {
            QCOMPARE(a->type, Action::Open);
            QCOMPARE(a->target, target.trimmed());
            QVERIFY(!a->target.startsWith(QLatin1Char('-'))); // can never be taken for an option
            QVERIFY(a->isValid());
            QVERIFY(*Action::fromJson(a->toJson()) == *a);
        }
    }
    void otherKindsOfLinkAreRefusedWithAMessageThatSaysWhichAreAllowed()
    {
        for (const char *link : {"javascript:alert(1)", "file:///etc/passwd", "ftp://example.com/", "ssh://host/", "data:text/plain,x"})
            QVERIFY2(Action::openTargetProblem(link).contains("Only http, https and mailto"), link);
        QVERIFY(!Action::openTargetProblem("relative/path").contains("Only http, https and mailto")); // another message
    }
    void theWebAddressRuleIsAvailableOnItsOwn()
    {
        QVERIFY(Action::isWebAddress(QStringLiteral("https://example.com/x")));
        QVERIFY(!Action::isWebAddress(QStringLiteral("/home/user/x")));
        QVERIFY(!Action::isWebAddress(QStringLiteral("file:///etc/passwd")));
    }
    void anOpenActionRoundTripsAndDiffersByTarget()
    {
        const auto a = *Action::fromOpenTarget(QStringLiteral("https://example.com/"));
        const QJsonObject j = a.toJson();
        QCOMPARE(j.value(QStringLiteral("type")).toString(), QStringLiteral("open"));
        QCOMPARE(j.value(QStringLiteral("target")).toString(), QStringLiteral("https://example.com/"));
        QVERIFY(*Action::fromJson(j) == a);
        QVERIFY(!(a == *Action::fromOpenTarget(QStringLiteral("https://example.org/"))));
        QCOMPARE(a.summary(), QStringLiteral("Open https://example.com/"));
        Action held = a;
        held.hold = true;
        QVERIFY(!held.isValid());
    }
    void anOpenActionInAFileThatIsWrongIsRefused()
    {
        auto parse = [](const QJsonObject &o) { return Action::fromJson(o).has_value(); };
        QVERIFY(parse(QJsonObject{{"type", "open"}, {"target", "https://example.com/"}}));
        QVERIFY(!parse(QJsonObject{{"type", "open"}}));
        QVERIFY(!parse(QJsonObject{{"type", "open"}, {"target", 5}}));
        QVERIFY(!parse(QJsonObject{{"type", "open"}, {"target", "-x"}}));
        QVERIFY(!parse(QJsonObject{{"type", "open"}, {"target", "relative/path"}}));
        QVERIFY(!parse(QJsonObject{{"type", "open"}, {"target", "https://example.com/"}, {"hold", true}}));
    }

    // ---- start an application --------------------------------------------------------------------
    void launchAcceptsPlainDesktopIdsOnly_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("normalized"); // empty: refused
        QTest::newRow("simple") << "firefox" << "firefox";
        QTest::newRow("reverse dns") << "org.kde.kcalc" << "org.kde.kcalc";
        QTest::newRow("dashes") << "google-chrome" << "google-chrome";
        QTest::newRow("underscore and digits") << "app_2.0" << "app_2.0";
        QTest::newRow("a subfolder id") << "kde-tool" << "kde-tool";
        QTest::newRow("with the suffix") << "firefox.desktop" << "firefox";
        QTest::newRow("padded") << "  firefox  " << "firefox";
        QTest::newRow("two hundred") << QString(200, 'a') << QString(200, 'a');
        QTest::newRow("two hundred and one") << QString(201, 'a') << "";
        QTest::newRow("empty") << "" << "";
        QTest::newRow("only the suffix") << ".desktop" << "";
        QTest::newRow("starts with a dash") << "-evil" << "";
        QTest::newRow("an option") << "--help" << "";
        QTest::newRow("starts with a dot") << ".hidden" << "";
        QTest::newRow("a slash") << "a/b" << "";
        QTest::newRow("a path") << "/usr/share/applications/firefox.desktop" << "";
        QTest::newRow("parent") << "../x" << "";
        QTest::newRow("a space") << "a b" << "";
        QTest::newRow("a semicolon") << "a;b" << "";
        QTest::newRow("a quote") << "a\"b" << "";
        QTest::newRow("a newline") << "a\nb" << "";
        QTest::newRow("unicode") << QString::fromUtf8("café") << "";
    }
    void launchAcceptsPlainDesktopIdsOnly()
    {
        QFETCH(QString, id);
        QFETCH(QString, normalized);
        const auto a = Action::fromLaunchId(id);
        QCOMPARE(a.has_value(), !normalized.isEmpty());
        QCOMPARE(Action::launchIdProblem(id).isEmpty(), !normalized.isEmpty());
        if (a) {
            QCOMPARE(a->type, Action::Launch);
            QCOMPARE(a->target, normalized);
            QVERIFY(!a->target.startsWith(QLatin1Char('-')));
            QVERIFY(*Action::fromJson(a->toJson()) == *a);
        }
    }
    void aLaunchActionRoundTripsAndIsRefusedWhenWrong()
    {
        const auto a = *Action::fromLaunchId(QStringLiteral("org.kde.kcalc"));
        const QJsonObject j = a.toJson();
        QCOMPARE(j.value(QStringLiteral("type")).toString(), QStringLiteral("launch"));
        QCOMPARE(j.value(QStringLiteral("app")).toString(), QStringLiteral("org.kde.kcalc"));
        QCOMPARE(a.summary(), QStringLiteral("Start org.kde.kcalc"));
        auto parse = [](const QJsonObject &o) { return Action::fromJson(o).has_value(); };
        QVERIFY(parse(j));
        QVERIFY(!parse(QJsonObject{{"type", "launch"}}));
        QVERIFY(!parse(QJsonObject{{"type", "launch"}, {"app", 5}}));
        QVERIFY(!parse(QJsonObject{{"type", "launch"}, {"app", "-evil"}}));
        QVERIFY(!parse(QJsonObject{{"type", "launch"}, {"app", "a/b"}}));
        QVERIFY(!parse(QJsonObject{{"type", "launch"}, {"app", "firefox"}, {"hold", true}}));
        QVERIFY(!(a == *Action::fromLaunchId(QStringLiteral("firefox"))));
        QVERIFY(!(*Action::fromLaunchId(QStringLiteral("x")) == *Action::fromOpenTarget(QStringLiteral("/x")))); // same text, other kind
    }

    // --- OBS Studio ---------------------------------------------------------------------------------------------------
    void obsOperationsHaveFixedNamesAndTheNamesRoundTrip()
    {
        QSet<QString> seen;
        for (const ObsRow &r : obsTable()) {
            QCOMPARE(Action::obsOpName(r.op), QString(r.name));
            QVERIFY(Action::obsOpFromName(r.name).has_value());
            QCOMPARE(*Action::obsOpFromName(r.name), r.op);
            QVERIFY2(!seen.contains(r.name), r.name); // every op has a name of its own
            seen.insert(r.name);
            QCOMPARE(Action::obsNeedsName(r.op), r.needsName);
            QCOMPARE(Action::obsNeedsScene(r.op), r.needsScene);
            QCOMPARE(Action::obsShowsState(r.op), r.showsState);
        }
        QVERIFY(!Action::obsOpFromName("").has_value());
        QVERIFY(!Action::obsOpFromName("Record").has_value()); // exact: the file is written by this program
        QVERIFY(!Action::obsOpFromName("replay").has_value());
        QVERIFY(!Action::obsOpFromName("sourcevisibility").has_value());
    }
    void obsOpsThatTakeNoNameTakeNoneAndDropOne()
    {
        for (const ObsRow &r : obsTable()) {
            if (r.needsName)
                continue;
            const auto a = Action::fromObs(r.op, {});
            QVERIFY2(a.has_value(), r.name);
            QCOMPARE(a->type, Action::Obs);
            QVERIFY(a->target.isEmpty() && a->obsScene.isEmpty());
            QVERIFY(a->isValid());
            QVERIFY(Action::obsProblem(r.op, {}).isEmpty());
            const auto b = Action::fromObs(r.op, "left over from another kind", "and a scene"); // the editor may hand them over
            QVERIFY(b.has_value());
            QVERIFY(b->target.isEmpty() && b->obsScene.isEmpty());
            QVERIFY(*a == *b);
        }
    }
    void aSceneAndAnInputNeedANameOfSensibleSize()
    {
        for (const ObsRow &row : obsTable()) {
            if (!row.needsName)
                continue;
            const Action::ObsOp op = row.op;
            const QString scene = row.needsScene ? QStringLiteral("Game") : QString();
            QVERIFY(!Action::fromObs(op, {}, scene));
            QVERIFY(!Action::fromObs(op, "   ", scene));
            QVERIFY(!Action::obsProblem(op, {}, scene).isEmpty());
            QVERIFY(!Action::obsProblem(op, "  ", scene).isEmpty());
            const auto a = Action::fromObs(op, "  Game \xc3\xa7\xc3\xa3o  ", scene);
            QVERIFY(a.has_value());
            QCOMPARE(a->target, QString::fromUtf8("Game \xc3\xa7\xc3\xa3o")); // typed text is trimmed, the rest is kept as typed
            QVERIFY(Action::fromObs(op, QString(Action::maxObsNameLength(), QLatin1Char('x')), scene));
            QVERIFY(!Action::fromObs(op, QString(Action::maxObsNameLength() + 1, QLatin1Char('x')), scene));
            QVERIFY(Action::obsProblem(op, QString(Action::maxObsNameLength() + 1, QLatin1Char('x')), scene).contains(QString::number(Action::maxObsNameLength())));
            QVERIFY(!Action::fromObs(op, QString("a") + QChar(0) + "b", scene));
            QVERIFY(!Action::fromObs(op, "a\nb", scene));
            QVERIFY(!Action::fromObs(op, QString("a") + QChar(0x7f), scene));
        }
    }
    void eachNamedObsOpSaysWhatItNeedsInItsOwnWords()
    {
        struct Case {
            Action::ObsOp op;
            const char *mentions;
        };
        for (const Case &c : {Case{Action::ObsScene, "scene"}, Case{Action::ObsMute, "input"}, Case{Action::ObsSceneTransition, "transition"},
                              Case{Action::ObsPreviewScene, "scene"}, Case{Action::ObsSceneCollection, "collection"}, Case{Action::ObsProfile, "profile"},
                              Case{Action::ObsSource, "source"}}) {
            const QString why = Action::obsProblem(c.op, {}, "Game");
            QVERIFY2(why.contains(c.mentions, Qt::CaseInsensitive), qPrintable(QString("%1: %2").arg(Action::obsOpName(c.op), why)));
        }
    }
    void aSourceIsNamedWithTheSceneItIsIn()
    {
        const auto a = Action::fromObs(Action::ObsSource, "  Webcam ", "  Game  ");
        QVERIFY(a.has_value());
        QCOMPARE(a->target, QString("Webcam"));
        QCOMPARE(a->obsScene, QString("Game")); // both trimmed
        QVERIFY(a->isValid());
        QVERIFY(!Action::fromObs(Action::ObsSource, "Webcam", {}));
        QVERIFY(!Action::fromObs(Action::ObsSource, "Webcam", "   "));
        QVERIFY(!Action::fromObs(Action::ObsSource, {}, "Game"));
        QVERIFY(Action::obsProblem(Action::ObsSource, "Webcam", {}).contains("scene", Qt::CaseInsensitive)); // the scene is the problem
        QVERIFY(!Action::fromObs(Action::ObsSource, "Webcam", QString(Action::maxObsNameLength() + 1, QLatin1Char('x'))));
        QVERIFY(!Action::fromObs(Action::ObsSource, "Webcam", "a\nb"));
        // another op never keeps a scene: a scene key is not "in" a scene
        const auto s = Action::fromObs(Action::ObsScene, "Game", "Other");
        QVERIFY(s.has_value());
        QVERIFY(s->obsScene.isEmpty());
        // two sources of the same name in two scenes are two different keys
        QVERIFY(!(*Action::fromObs(Action::ObsSource, "Webcam", "A") == *Action::fromObs(Action::ObsSource, "Webcam", "B")));
        QVERIFY(!(*Action::fromObs(Action::ObsSource, "Webcam", "A") == *Action::fromObs(Action::ObsSource, "Webcam2", "A")));
        Action noScene = *a;
        noScene.obsScene.clear();
        QVERIFY2(!noScene.isValid(), "a source with no scene is not a valid action");
        Action sceneOnToggle = *Action::fromObs(Action::ObsRecord, {});
        sceneOnToggle.obsScene = "x";
        QVERIFY2(!sceneOnToggle.isValid(), "only a source has a scene");
    }
    void theNewObsOpsRoundTripThroughTheFile()
    {
        for (const ObsRow &r : obsTable()) {
            const QString name = r.needsName ? QStringLiteral("Some name") : QString();
            const QString scene = r.needsScene ? QStringLiteral("A scene") : QString();
            const auto a = Action::fromObs(r.op, name, scene);
            QVERIFY2(a.has_value(), r.name);
            const QJsonObject j = a->toJson();
            QCOMPARE(j.value("op").toString(), QString(r.name));
            QCOMPARE(j.contains("name"), r.needsName);
            QCOMPARE(j.contains("scene"), r.needsScene);
            const auto back = Action::fromJson(j);
            QVERIFY2(back.has_value() && *back == *a, r.name);
        }
        QJsonObject src{{"type", "obs"}, {"op", "source"}, {"name", "Webcam"}, {"scene", "Game"}};
        QVERIFY(Action::fromJson(src).has_value());
        src.remove("scene");
        QVERIFY(!Action::fromJson(src).has_value());
        src["scene"] = 5;
        QVERIFY(!Action::fromJson(src).has_value());
        src["scene"] = "Game";
        src["hold"] = true;
        QVERIFY(!Action::fromJson(src).has_value());
        // a scene on an op that has none is a hand-edited file: dropped
        const auto s = Action::fromJson(QJsonObject{{"type", "obs"}, {"op", "scene"}, {"name", "Game"}, {"scene", "ignored"}});
        QVERIFY(s.has_value() && s->obsScene.isEmpty());
    }
    void theNewObsOpsSayWhatTheyDo()
    {
        QCOMPARE(Action::fromObs(Action::ObsReplayBuffer, {})->summary(), QString("OBS: replay buffer"));
        QCOMPARE(Action::fromObs(Action::ObsSaveReplay, {})->summary(), QString("OBS: save the replay"));
        QCOMPARE(Action::fromObs(Action::ObsTransition, {})->summary(), QString("OBS: transition (Studio Mode)"));
        QCOMPARE(Action::fromObs(Action::ObsSceneTransition, "Fade")->summary(), QString("OBS: use the Fade transition"));
        QCOMPARE(Action::fromObs(Action::ObsPreviewScene, "Game")->summary(), QString("OBS: preview scene Game"));
        QCOMPARE(Action::fromObs(Action::ObsScreenshot, {})->summary(), QString("OBS: screenshot"));
        QCOMPARE(Action::fromObs(Action::ObsSceneCollection, "Streaming")->summary(), QString("OBS: scene collection Streaming"));
        QCOMPARE(Action::fromObs(Action::ObsProfile, "Main")->summary(), QString("OBS: profile Main"));
        QCOMPARE(Action::fromObs(Action::ObsSource, "Webcam", "Game")->summary(), QString("OBS: show or hide Webcam in Game"));
    }
    void anObsActionRoundTripsAndIsRefusedWhenWrong()
    {
        const auto scene = *Action::fromObs(Action::ObsScene, "Game");
        const QJsonObject j = scene.toJson();
        QCOMPARE(j.value("type").toString(), QString("obs"));
        QCOMPARE(j.value("op").toString(), QString("scene"));
        QCOMPARE(j.value("name").toString(), QString("Game"));
        QVERIFY(!j.contains("hold"));
        QVERIFY(*Action::fromJson(j) == scene);
        const QJsonObject rec = Action::fromObs(Action::ObsRecord, {})->toJson();
        QVERIFY2(!rec.contains("name"), "a toggle has no name in the file");
        QCOMPARE(rec.value("op").toString(), QString("record"));
        QVERIFY(Action::fromJson(rec).has_value());
        auto parse = [](const QJsonObject &o) { return Action::fromJson(o).has_value(); };
        QVERIFY(!parse(QJsonObject{{"type", "obs"}}));                                          // no op
        QVERIFY(!parse(QJsonObject{{"type", "obs"}, {"op", 5}}));                              // not a string
        QVERIFY(!parse(QJsonObject{{"type", "obs"}, {"op", "replay"}}));                       // not one of ours
        QVERIFY(!parse(QJsonObject{{"type", "obs"}, {"op", "scene"}}));                        // needs a name
        QVERIFY(!parse(QJsonObject{{"type", "obs"}, {"op", "scene"}, {"name", 5}}));
        QVERIFY(!parse(QJsonObject{{"type", "obs"}, {"op", "mute"}, {"name", ""}}));
        QVERIFY(!parse(QJsonObject{{"type", "obs"}, {"op", "record"}, {"hold", true}}));       // an OBS action is never held
        QVERIFY(parse(QJsonObject{{"type", "obs"}, {"op", "record"}, {"hold", false}}));
        QVERIFY(parse(QJsonObject{{"type", "obs"}, {"op", "record"}, {"name", "ignored"}}));   // a hand-edited file: dropped
        QVERIFY(Action::fromJson(QJsonObject{{"type", "obs"}, {"op", "record"}, {"name", "ignored"}})->target.isEmpty());
        // different things are different
        QVERIFY(!(scene == *Action::fromObs(Action::ObsScene, "Other")));
        QVERIFY(!(scene == *Action::fromObs(Action::ObsMute, "Game")));
        QVERIFY(!(*Action::fromObs(Action::ObsRecord, {}) == *Action::fromObs(Action::ObsStream, {})));
        QVERIFY(!(*Action::fromObs(Action::ObsMute, "x") == *Action::fromOpenTarget("/x")));
        Action held = scene;
        held.hold = true;
        QVERIFY(!held.isValid());
        Action named = *Action::fromObs(Action::ObsRecord, {});
        named.target = "x";
        QVERIFY2(!named.isValid(), "a toggle with a name is not a valid action");
    }
    // --- the system's audio: mute the microphone or the speakers ------------------------------------------------------------------------
    void anAudioActionHasFixedNamesAndRoundTripsThroughTheFile()
    {
        for (const auto &c : {std::pair{Action::AudioMicMute, "micmute"}, std::pair{Action::AudioSpeakerMute, "speakermute"}}) {
            QCOMPARE(Action::audioOpName(c.first), QString(c.second));
            QCOMPARE(*Action::audioOpFromName(QString(c.second)), c.first);
            const auto a = Action::fromAudio(c.first);
            QVERIFY(a && a->isValid());
            QCOMPARE(a->type, Action::Audio);
            const QJsonObject j = a->toJson();
            QCOMPARE(j.value("type").toString(), QString("audio"));
            QCOMPARE(j.value("op").toString(), QString(c.second));
            QCOMPARE(j.size(), 2); // nothing else: no name, no hold
            QVERIFY(*Action::fromJson(j) == *a);
        }
        QVERIFY(!Action::audioOpFromName("volume"));
        QVERIFY(!Action::audioOpFromName(""));
        QVERIFY(!(*Action::fromAudio(Action::AudioMicMute) == *Action::fromAudio(Action::AudioSpeakerMute)));
        QVERIFY(!(*Action::fromAudio(Action::AudioMicMute) == *Action::fromObs(Action::ObsRecord, {})));
    }
    void anAudioActionInAFileMustBeRight()
    {
        auto parse = [](const QJsonObject &o) { return Action::fromJson(o).has_value(); };
        QVERIFY(parse(QJsonObject{{"type", "audio"}, {"op", "micmute"}}));
        QVERIFY(!parse(QJsonObject{{"type", "audio"}}));                                 // no op
        QVERIFY(!parse(QJsonObject{{"type", "audio"}, {"op", 3}}));                      // not a string
        QVERIFY(!parse(QJsonObject{{"type", "audio"}, {"op", "mute"}}));                 // not one of ours
        QVERIFY(!parse(QJsonObject{{"type", "audio"}, {"op", "micmute"}, {"hold", true}})); // a toggle is never held
        QVERIFY(parse(QJsonObject{{"type", "audio"}, {"op", "micmute"}, {"hold", false}}));
        Action held = *Action::fromAudio(Action::AudioMicMute);
        held.hold = true;
        QVERIFY(!held.isValid());
    }
    void anAudioActionSaysWhatItDoesAndShowsState()
    {
        QCOMPARE(Action::fromAudio(Action::AudioMicMute)->summary(), QString("Microphone: mute or unmute"));
        QCOMPARE(Action::fromAudio(Action::AudioSpeakerMute)->summary(), QString("Speakers: mute or unmute"));
        // both follow what the system is doing; a key that does one cannot also cycle through its looks
        QVERIFY(Action::fromAudio(Action::AudioMicMute)->showsState());
        QVERIFY(Action::fromAudio(Action::AudioSpeakerMute)->showsState());
        QVERIFY(Action::fromObs(Action::ObsRecord, {})->showsState());
        QVERIFY(!Action::fromObs(Action::ObsScreenshot, {})->showsState());
        QVERIFY(!Action::fromOpenTarget("https://kde.org")->showsState());
    }
    void obsActionsSayWhatTheyDo()
    {
        QCOMPARE(Action::fromObs(Action::ObsRecord, {})->summary(), QString("OBS: record"));
        QCOMPARE(Action::fromObs(Action::ObsStream, {})->summary(), QString("OBS: stream"));
        QCOMPARE(Action::fromObs(Action::ObsVirtualCam, {})->summary(), QString("OBS: virtual camera"));
        QCOMPARE(Action::fromObs(Action::ObsStudioMode, {})->summary(), QString("OBS: Studio Mode"));
        QCOMPARE(Action::fromObs(Action::ObsScene, "Game")->summary(), QString("OBS: scene Game"));
        QCOMPARE(Action::fromObs(Action::ObsMute, "Mic")->summary(), QString("OBS: toggle mute of Mic"));
    }

};

QTEST_GUILESS_MAIN(TstAction)
#include "tst_action.moc"
