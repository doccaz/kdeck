// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The whole way from a string in the source to a translated string on screen: the message template is extracted from the sources,
// a translation is compiled, and KDE's own lookup finds it. Needs xgettext and msgfmt (skipped without them).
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

class TstTranslations : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_pot;

    QString extract(const QString &out, int *exitCode = nullptr)
    {
        return run(QStringLiteral("sh"), {QStringLiteral(SOURCE_DIR "/po/extract-messages.sh"), out}, exitCode);
    }

private Q_SLOTS:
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
        QVERIFY2(messages >= 150, qPrintable(QString::number(messages)));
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
};

QTEST_MAIN(TstTranslations)
#include "tst_translations.moc"
