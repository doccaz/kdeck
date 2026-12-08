// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "appcatalog.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QMap>
#include <QSet>
#include <QStandardPaths>
#include <QVariantMap>

#include <algorithm>

QStringList AppCatalog::defaultDirs()
{
    return QStandardPaths::locateAll(QStandardPaths::ApplicationsLocation, QString(), QStandardPaths::LocateDirectory);
}

AppCatalog::AppCatalog(const QStringList &dirs)
    : m_dirs(dirs)
{
}

namespace {

struct Entry {
    QString name;
    QString icon;
    bool shown = false;
};

// Only the [Desktop Entry] group matters; the keys of the actions that follow it do not.
Entry readEntry(const QString &path)
{
    Entry e;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return e;
    bool inEntry = false;
    bool application = false;
    bool hidden = false;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inEntry = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        if (!inEntry)
            continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Name"))
            e.name = value;
        else if (key == QLatin1String("Icon"))
            e.icon = value;
        else if (key == QLatin1String("Type"))
            application = value == QLatin1String("Application");
        else if (key == QLatin1String("NoDisplay") || key == QLatin1String("Hidden"))
            hidden = hidden || value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    }
    e.shown = application && !hidden && !e.name.isEmpty();
    return e;
}

} // namespace

QVariantList AppCatalog::list() const
{
    QSet<QString> seen;
    QList<QVariantMap> found;
    for (const QString &dir : m_dirs) {
        const QDir base(dir);
        QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        QStringList files;
        while (it.hasNext())
            files << it.next();
        files.sort(); // the same result every time
        for (const QString &path : files) {
            QString id = base.relativeFilePath(path);
            id.chop(8); // ".desktop"
            id.replace(QLatin1Char('/'), QLatin1Char('-'));
            if (seen.contains(id))
                continue; // an earlier folder (the user's) wins, even when it hides the entry
            seen.insert(id);
            const Entry e = readEntry(path);
            if (!e.shown)
                continue;
            found.append({{QStringLiteral("id"), id}, {QStringLiteral("name"), e.name}, {QStringLiteral("icon"), e.icon}});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a[QStringLiteral("name")].toString().compare(b[QStringLiteral("name")].toString(), Qt::CaseInsensitive) < 0;
    });
    QVariantList out;
    for (const QVariantMap &m : found)
        out.append(m);
    return out;
}
