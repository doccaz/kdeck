// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "iconstore.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>

QString IconStore::defaultDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kdeck/icons");
}

IconStore::IconStore(const QString &dir)
    : m_dir(dir)
{
}

QString IconStore::import(const QString &source, QString *error, const QSize &fit) const
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QString();
    };
    if (fit.width() < 1 || fit.height() < 1)
        return fail(QStringLiteral("the stored picture needs a real size"));
    QImage src(source);
    if (src.isNull())
        return fail(QStringLiteral("%1 is not a picture that can be read").arg(source));

    QImage out(fit, QImage::Format_RGB32);
    out.fill(Qt::black);
    const QImage fitted = src.scaled(fit, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    {
        QPainter p(&out);
        p.drawImage((fit.width() - fitted.width()) / 2, (fit.height() - fitted.height()) / 2, fitted); // transparency blends onto the black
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
