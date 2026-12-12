// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The whole way from a string in the source to a translated string on screen: the message template is extracted from the sources,
// a translation is compiled, and KDE's own lookup finds it. Needs xgettext and msgfmt (skipped without them).
#include "action.h"
#include "actionengine.h"
#include "inputsender.h"
#include "profileeditor.h"
#include "testcatalog.h"

#include <KLocalizedString>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {
bool haveTool(const char *name) { return !QStandardPaths::findExecutable(QString::fromLatin1(name)).isEmpty(); }

QString run(const QString &program, const QStringList &args, int *exitCode = nullptr)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    p.waitForFinished(60000);
    if (exitCode)
        *exitCode = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return QString::fromUtf8(p.readAll());
}
QString readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
} // namespace

// An input device that is never asked for anything: the actions below do not need one.
struct NoSender : InputSender {
    bool available() override { return false; }
    QString error() const override { return QString(); }
    void press(int) override {}
    void release(int) override {}
};

class TstTranslations : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_pot;

    QString extract(const QString &out, int *exitCode = nullptr)
    {
        return run(QStringLiteral("sh"), {QStringLiteral(SOURCE_DIR "/po/extract-messages.sh"), out}, exitCode);
    }

    // The pot must list a message for the translator, so that the work of translating it exists at all.
    QString potOf(const QString &name)
    {
        const QString out = m_dir.filePath(name);
        extract(out);
        return readFile(out);
    }

private Q_SLOTS:
    void cleanup() { TestCatalog::reset(); }

    void initTestCase()
    {
        if (!haveTool("xgettext") || !haveTool("msgfmt"))
            QSKIP("xgettext and msgfmt are needed");
        QVERIFY(m_dir.isValid());
    }

    // Every string of the program is looked up in one catalog, named after the program.
    void everyPartOfTheProgramUsesTheKdeckCatalog()
    {
        QCOMPARE(QString::fromLatin1(TRANSLATION_DOMAIN), QString("kdeck"));
    }

    void theTemplateIsExtractedFromTheCppAndQmlSources()
    {
        m_pot = m_dir.filePath("kdeck.pot");
        int code = -1;
        const QString output = extract(m_pot, &code);
        QVERIFY2(code == 0, qPrintable(output));
        const QString pot = readFile(m_pot);
        QVERIFY(!pot.isEmpty());
        QVERIFY(pot.contains("charset=UTF-8"));
        // a string of the panel (QML), of the daemon (C++), and one that carries a context for the translator
        QVERIFY2(pot.contains("msgid \"Large cell shows:\""), "QML");
        QVERIFY2(pot.contains("msgid \"Ulanzi D200 connected\""), "C++");
        QVERIFY2(pot.contains("msgctxt \"device status, then the page shown on it\""), "context");
        QVERIFY2(pot.contains("msgid \"%1 · Page: %2\""), "context text");
        // where each one comes from, for the translator
        QVERIFY(pot.contains("#: src/kcm/ui/KeyEditor.qml"));
        QVERIFY(pot.contains("#: src/daemon/main.cpp"));
        // and a template that is not nearly empty: a missing keyword or a missed file shows up here
        const int messages = pot.count(QRegularExpression("^msgid \"", QRegularExpression::MultilineOption));
        QVERIFY2(messages >= 280, qPrintable(QString::number(messages)));
        // tests and the build directory are not part of it
        QVERIFY(!pot.contains("#: tests/"));
        QVERIFY(!pot.contains("#: build/"));
    }

    void runningTheScriptAgainGivesTheSameTemplateExceptForItsDate()
    {
        const QString again = m_dir.filePath("again.pot");
        int code = -1;
        QVERIFY2(extract(again, &code).isEmpty() || code == 0, "second run");
        auto body = [](QString s) { return s.remove(QRegularExpression("\"POT-Creation-Date:[^\n]*\n")); };
        QCOMPARE(body(readFile(again)), body(readFile(m_pot)));
    }

    // A translator's file, compiled and installed the way ki18n_install does it, is found and used; what it does not cover stays
    // in English.
    void aTranslationIsFoundAndUsed()
    {
        if (const QString why = TestCatalog::cannotRun(); !why.isEmpty())
            QSKIP(qPrintable(why));
        const QString po = m_dir.filePath("pt_BR.po");
        QFile f(po);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("msgid \"\"\nmsgstr \"\"\n\"Content-Type: text/plain; charset=UTF-8\\n\"\n\"Language: pt_BR\\n\"\n"
                "\"Plural-Forms: nplurals=2; plural=(n > 1);\\n\"\n\n"
                "msgid \"Large cell shows:\"\nmsgstr \"A c\xc3\xa9lula grande mostra:\"\n\n"
                "msgctxt \"device status, then the page shown on it\"\nmsgid \"%1 \xc2\xb7 Page: %2\"\n"
                "msgstr \"%1 \xc2\xb7 P\xc3\xa1gina: %2\"\n");
        f.close();
        const QString locale = m_dir.filePath("share/locale/pt_BR/LC_MESSAGES");
        QVERIFY(QDir().mkpath(locale));
        int code = -1;
        const QString out = run(QStringLiteral("msgfmt"), {QStringLiteral("--check"), QStringLiteral("-o"), locale + "/kdeck.mo", po}, &code);
        QVERIFY2(code == 0, qPrintable(out));

        KLocalizedString::setApplicationDomain("kdeck");
        KLocalizedString::addDomainLocaleDir("kdeck", m_dir.filePath("share/locale"));
        KLocalizedString::setLanguages({QStringLiteral("pt_BR")});
        QCOMPARE(i18n("Large cell shows:"), QString::fromUtf8("A c\xc3\xa9lula grande mostra:"));
        QCOMPARE(i18nc("device status, then the page shown on it", "%1 · Page: %2", QStringLiteral("Connected"), QStringLiteral("Main")),
                 QString::fromUtf8("Connected \xc2\xb7 P\xc3\xa1gina: Main")); // the arguments are filled in after translating
        QCOMPARE(i18n("Ulanzi D200 connected"), QString("Ulanzi D200 connected")); // not in that file: English
        KLocalizedString::setLanguages({QStringLiteral("en_US")});
        QCOMPARE(i18n("Large cell shows:"), QString("Large cell shows:")); // and another language is untouched
    }

    // (a language of its own: the catalog of a language is cached once it has been used)
    // The texts the editing model hands to the panel: why an edit was refused and what a key does, in the user's language.
    void theEditorsReasonsAndSummariesAreTranslated()
    {
        if (const QString why = TestCatalog::cannotRun(); !why.isEmpty())
            QSKIP(qPrintable(why));
        QString why;
        QVERIFY2(TestCatalog::use(m_dir.path(), "es",
                            {{"There is no key %1", "No existe la tecla %1"},
                             {"Choose an icon", "Elija un \xc3\xadcono"},
                             {"Next page", "P\xc3\xa1gina siguiente"},
                             {"Go to %1", "Ir a %1"},
                             {"Held: %1", "Mantenida: %1"}},
                            &why),
                 qPrintable(why));
        ProfileEditor e;
        e.setBase(DeckStore::defaultProfile());
        QCOMPARE(e.setKeyText(99, "x"), QString::fromUtf8("No existe la tecla 99")); // the number is filled in after translating
        QCOMPARE(e.setKeyThemeIcon(3, ""), QString::fromUtf8("Elija un \xc3\xadcono"));
        QVERIFY(e.setKeyAction(3, "next", {}, false, 1).isEmpty());
        const auto summary = [&](int key, const char *role) {
            const QHash<int, QByteArray> names = e.keys()->roleNames();
            for (auto it = names.begin(); it != names.end(); ++it)
                if (it.value() == role)
                    return e.keys()->index(key, 0).data(it.key()).toString();
            return QString();
        };
        QCOMPARE(summary(3, "summary"), QString::fromUtf8("P\xc3\xa1gina siguiente"));
        // one that is not in the catalog stays in English
        QCOMPARE(e.setKeyIcon(13, "/x.png"), QString("The large cell's picture is set on the cell itself"));
        KLocalizedString::setLanguages({QStringLiteral("en_US")});
        QCOMPARE(e.setKeyText(99, "x"), QString("There is no key 99"));
    }
    // What an action says about itself: why it is not valid, what it does (as shown on the key in the panel), and what went wrong
    // when it ran. The library is plain Qt plus KI18n, and these three kinds all reach the user's catalog.
    void theActionsTextsAreTranslated()
    {
        if (const QString why = TestCatalog::cannotRun(); !why.isEmpty())
            QSKIP(qPrintable(why));
        QString why;
        QVERIFY2(TestCatalog::use(m_dir.path(), "de",
                                  {{"A quote is not closed", "Ein Anf\xc3\xbchrungszeichen ist nicht geschlossen"},
                                   {"At most %1 steps", "H\xc3\xb6""chstens %1 Schritte"},
                                   {"Run %1", "Starte %1"},
                                   {"Hold %1", "Halten %1"},
                                   {"Type: %1 + Enter", "Tippe: %1 + Enter"},
                                   {"Could not run %1", "%1 konnte nicht gestartet werden"}},
                                  &why),
                 qPrintable(why));
        QCOMPARE(Action::commandTextProblem("firefox \"x"), QString::fromUtf8("Ein Anf\xc3\xbchrungszeichen ist nicht geschlossen"));
        const QString steps = Action::macroTextProblem(QString("a; ").repeated(Action::maxSteps() + 1));
        QCOMPARE(steps, QString::fromUtf8("H\xc3\xb6""chstens 32 Schritte")); // the limit is filled in after translating
        auto run = Action::fromCommandText("firefox");
        QVERIFY(run);
        QCOMPARE(run->summary(), QString("Starte firefox"));
        run->hold = true;
        QCOMPARE(run->summary(), QString("Halten Starte firefox")); // the pieces are translated one by one and combined
        auto typed = Action::fromTypedText("hi", true);
        QVERIFY(typed);
        QCOMPARE(typed->summary(), QString("Tippe: hi + Enter"));
        // the engine's own errors, when the program could not be started
        NoSender sender;
        ActionEngine engine(&sender);
        engine.setLauncher([](const QString &, const QStringList &) { return false; });
        engine.trigger(*Action::fromCommandText("nosuchprogram"));
        QCOMPARE(engine.error(), QString("nosuchprogram konnte nicht gestartet werden"));
        TestCatalog::reset();
        QCOMPARE(Action::commandTextProblem("firefox \"x"), QString("A quote is not closed"));
        QCOMPARE(run->summary(), QString("Hold Run firefox"));
    }
    void theActionsTextsAreInTheTemplate()
    {
        const QString pot = potOf("actions.pot");
        for (const char *id : {"A quote is not closed", "At most %1 steps", "Run %1", "Hold %1", "Could not run %1", "Cannot send input: %1",
                               "The clipboard service did not answer"})
            QVERIFY2(pot.contains(QString("msgid \"%1\"").arg(QLatin1String(id))), id);
        QVERIFY(pot.contains("#: src/actions/action.cpp"));
        QVERIFY(pot.contains("#: src/actions/actionengine.cpp"));
    }
    // The files that are not compiled from the sources carry their Brazilian Portuguese inline (a [pt_BR] key, or xml:lang in AppStream). Each text
    // that a person can read must have one, so that a new entry cannot go in without it.
    static QByteArray sourceFile(const QString &relative)
    {
        QFile f(QStringLiteral(SOURCE_DIR "/") + relative);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    void theDesktopEntryAndTheNotificationNamesAreTranslated()
    {
        const QStringList lines = QString::fromUtf8(sourceFile(QStringLiteral("data/org.kde.kdeck.desktop"))).split(QLatin1Char('\n'));
        for (const QString &key : {QStringLiteral("GenericName"), QStringLiteral("Comment")}) {
            QVERIFY2(lines.filter(QRegularExpression(QStringLiteral("^%1=").arg(key))).size() == 1, qPrintable(key));
            QVERIFY2(lines.filter(QRegularExpression(QStringLiteral("^%1\\[pt_BR\\]=.+").arg(key))).size() == 1, qPrintable(key + " has no pt_BR"));
        }
        // every Name= and Comment= of the notification file has its pt_BR line
        const QStringList rc = QString::fromUtf8(sourceFile(QStringLiteral("data/kdeck.notifyrc"))).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &key : {QStringLiteral("Name"), QStringLiteral("Comment")}) {
            const int plain = rc.filter(QRegularExpression(QStringLiteral("^%1=").arg(key))).size();
            QVERIFY(plain >= 3);
            // (the application's own Name=KDeck is a name: it has no translation, and every event's has)
            QCOMPARE(rc.filter(QRegularExpression(QStringLiteral("^%1\\[pt_BR\\]=.+").arg(key))).size(), key == QLatin1String("Name") ? plain - 1 : plain);
        }
    }
    void thePanelsPluginAndTheAppStreamMetadataAreTranslated()
    {
        const QByteArray json = sourceFile(QStringLiteral("src/kcm/kcm_kdeck.json"));
        QVERIFY(json.contains("\"Description[pt_BR]\""));
        QVERIFY(json.contains("\"X-KDE-Keywords[pt_BR]\""));
        const QString xml = QString::fromUtf8(sourceFile(QStringLiteral("data/org.kde.kdeck.metainfo.xml")));
        for (const QString &tag : {QStringLiteral("summary"), QStringLiteral("p"), QStringLiteral("li")}) {
            const int plain = QRegularExpression(QStringLiteral("<%1>").arg(tag)).globalMatch(xml).isValid() ? int(xml.count(QStringLiteral("<%1>").arg(tag))) : 0;
            QVERIFY2(plain >= 1, qPrintable(tag));
            QCOMPARE(int(xml.count(QStringLiteral("<%1 xml:lang=\"pt_BR\">").arg(tag))), plain); // each text has its translation next to it
        }
    }
    void theEditorsTextsAreInTheTemplate()
    {
        const QString pot = potOf("editor.pot");
        for (const char *id : {"There is no key %1", "Choose an icon", "Next page", "Go to %1", "Held: %1", "This key has no look %1"})
            QVERIFY2(pot.contains(QString("msgid \"%1\"").arg(QLatin1String(id))), id);
        QVERIFY(pot.contains("#: src/model/profileeditor.cpp"));
    }
};

QTEST_MAIN(TstTranslations)
#include "tst_translations.moc"
