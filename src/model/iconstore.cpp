// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "iconstore.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
constexpr int Side = 196;
}

QString IconStore::defaultDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kulanzi/icons");
}

IconStore::IconStore(const QString &dir)
    : m_dir(dir)
{
}

QString IconStore::import(const QString &source, QString *error) const
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QString();
    };
    QImage src(source);
    if (src.isNull())
        return fail(QStringLiteral("%1 is not a picture that can be read").arg(source));

    QImage out(Side, Side, QImage::Format_RGB32);
    out.fill(Qt::black);
    const QImage fitted = src.scaled(Side, Side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    {
        QPainter p(&out);
        p.drawImage((Side - fitted.width()) / 2, (Side - fitted.height()) / 2, fitted); // transparency blends onto the black
    }
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    if (!out.save(&buf, "PNG"))
        return fail(QStringLiteral("could not encode %1").arg(source));

    if (!QDir().mkpath(m_dir))
        return fail(QStringLiteral("cannot create %1").arg(m_dir));
    const QString name = QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(16)) + QStringLiteral(".png");
    const QString path = QDir(m_dir).absoluteFilePath(name);
    if (QFile::exists(path))
        return path;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    f.write(png);
    if (!f.commit())
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    return path;
}
