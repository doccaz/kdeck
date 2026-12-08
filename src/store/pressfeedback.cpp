// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "pressfeedback.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>

namespace PressFeedback {

QByteArray highlighted(const QByteArray &png)
{
    QImage img;
    if (png.isEmpty() || !img.loadFromData(png, "PNG") || img.isNull())
        return {};
    img = img.convertToFormat(QImage::Format_RGB32);
    {
        QPainter p(&img);
        p.setOpacity(0.35);
        p.fillRect(img.rect(), Qt::white); // lighter all over
        p.setOpacity(1.0);
        const int border = qMax(2, qMin(img.width(), img.height()) / 28); // 7 px on a 196 px key
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRect(0, 0, img.width(), border);
        p.drawRect(0, img.height() - border, img.width(), border);
        p.drawRect(0, 0, border, img.height());
        p.drawRect(img.width() - border, 0, border, img.height());
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    return img.save(&buf, "PNG") ? out : QByteArray();
}

} // namespace PressFeedback
