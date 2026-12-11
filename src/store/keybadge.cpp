// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "keybadge.h"

#include "d200frame.h"

#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>

namespace {
struct Look {
    QColor colour;
    QString word; // the word on the strip
};
Look lookOf(const QString &badge)
{
    const QColor red(0xe5, 0x48, 0x4d), green(0x30, 0xa4, 0x6c), amber(0xf5, 0xa5, 0x24), blue(0x3d, 0xae, 0xe9);
    if (badge == QLatin1String("rec"))
        return {red, QStringLiteral("REC")};
    if (badge == QLatin1String("live"))
        return {red, QStringLiteral("LIVE")};
    if (badge == QLatin1String("preview"))
        return {green, QStringLiteral("PVW")};
    if (badge == QLatin1String("on"))
        return {blue, QStringLiteral("ON")};
    if (badge == QLatin1String("inuse"))
        return {blue, QStringLiteral("IN USE")};
    if (badge == QLatin1String("muted"))
        return {red, QStringLiteral("MUTED")};
    if (badge == QLatin1String("buffer"))
        return {amber, QStringLiteral("REPLAY")};
    return {};
}
} // namespace

QByteArray paintKeyBadge(const QByteArray &png, const QString &badge)
{
    const Look look = lookOf(badge);
    if (!look.colour.isValid() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        return png;
    QImage cell;
    if (!png.isEmpty())
        cell.loadFromData(png, "PNG");
    if (cell.isNull()) {
        if (!png.isEmpty())
            return png; // a picture we cannot draw on stays as it is
        cell = QImage(D200::KeyPictureSize, D200::KeyPictureSize, QImage::Format_RGB32);
        cell.fill(Qt::black);
    }
    {
        QPainter p(&cell);
        p.setRenderHint(QPainter::Antialiasing);
        const QRect strip(0, 0, cell.width(), BadgeStripHeight);
        p.setPen(Qt::NoPen);
        p.setBrush(look.colour);
        p.drawRect(strip);
        QFont f;
        f.setBold(true);
        f.setPixelSize(22);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(strip, Qt::AlignCenter, look.word);
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    cell.save(&buf, "PNG");
    return out;
}
