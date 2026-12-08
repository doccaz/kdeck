// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "desktopapps.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

namespace DesktopApps {

QStringList defaultDirs()
{
    return QStandardPaths::locateAll(QStandardPaths::ApplicationsLocation, QString(), QStandardPaths::LocateDirectory);
}

QString idForRelativePath(QString relativePath)
{
    if (relativePath.endsWith(QLatin1String(".desktop")))
        relativePath.chop(8);
    relativePath.replace(QLatin1Char('/'), QLatin1Char('-'));
    return relativePath;
}

QString fileForId(const QString &id, const QStringList &dirs)
{
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,199}$"));
    if (!plain.match(id).hasMatch())
        return {};
    for (const QString &dir : dirs) {
        const QString direct = QDir(dir).filePath(id + QStringLiteral(".desktop"));
        if (QFileInfo(direct).isFile())
            return direct;
        // An id with a dash may also be a file in a subfolder: kde-tool is kde/tool.desktop.
        if (!id.contains(QLatin1Char('-')))
            continue;
        const QDir base(dir);
        QDirIterator it(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        QStringList files;
        while (it.hasNext())
            files << it.next();
        files.sort();
        for (const QString &path : std::as_const(files))
            if (idForRelativePath(base.relativeFilePath(path)) == id)
                return path;
    }
    return {};
}

} // namespace DesktopApps
