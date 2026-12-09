// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// A translation made by a test: a catalog compiled with msgfmt from a few msgid/msgstr pairs and put in use, so that a test can see
// the real code say something in another language. The catalog of a language is cached once it has been used, so every test that
// uses one needs a language of its own.
#pragma once

#include <KLocalizedString>

#include <QDir>
#include <QFile>
#include <QList>
#include <QPair>
#include <QProcess>
#include <QStandardPaths>
#include <QString>

namespace TestCatalog {

inline bool available() { return !QStandardPaths::findExecutable(QStringLiteral("msgfmt")).isEmpty(); }

// Returns false and says why in *why when the catalog could not be made.
inline bool use(const QString &dir, const QString &language, const QList<QPair<QString, QString>> &pairs, QString *why)
{
    const QString po = dir + QLatin1Char('/') + language + QStringLiteral(".po");
    QFile f(po);
    if (!f.open(QIODevice::WriteOnly)) {
        *why = QStringLiteral("cannot write ") + po;
        return false;
    }
    f.write("msgid \"\"\nmsgstr \"\"\n\"Content-Type: text/plain; charset=UTF-8\\n\"\n\"Language: " + language.toUtf8()
            + "\\n\"\n\"Plural-Forms: nplurals=2; plural=(n > 1);\\n\"\n\n");
    for (const auto &p : pairs)
        f.write("msgid \"" + p.first.toUtf8() + "\"\nmsgstr \"" + p.second.toUtf8() + "\"\n\n");
    f.close();
    const QString locale = dir + QStringLiteral("/share/locale/") + language + QStringLiteral("/LC_MESSAGES");
    QDir().mkpath(locale);
    QProcess msgfmt;
    msgfmt.setProcessChannelMode(QProcess::MergedChannels);
    msgfmt.start(QStringLiteral("msgfmt"), {QStringLiteral("--check"), QStringLiteral("-o"), locale + QStringLiteral("/kdeck.mo"), po});
    msgfmt.waitForFinished(60000);
    if (msgfmt.exitStatus() != QProcess::NormalExit || msgfmt.exitCode() != 0) {
        *why = QString::fromUtf8(msgfmt.readAll());
        return false;
    }
    KLocalizedString::setApplicationDomain("kdeck");
    KLocalizedString::addDomainLocaleDir("kdeck", dir + QStringLiteral("/share/locale"));
    KLocalizedString::setLanguages({language});
    return true;
}

// Back to English.
inline void reset() { KLocalizedString::setLanguages({QStringLiteral("en_US")}); }

} // namespace TestCatalog
