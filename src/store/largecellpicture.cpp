// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "largecellpicture.h"

#include "d200frame.h"
#include "themeicon.h"

#include <QBuffer>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

namespace {
constexpr int Margin = 16;

QImage pictureFile(const QString &path)
{
    if (path.isEmpty() || isThemeIcon(path))
        return {};
    return QImage(path); // null when missing or not a picture
}

QImage themeGlyph(const QString &spec, int side)
{
    for (const QString &name : themeIconNames(spec)) {
        const QIcon icon = QIcon::fromTheme(name);
        if (icon.isNull())
            continue;
        const QImage glyph = icon.pixmap(QSize(side, side)).toImage().convertToFormat(QImage::Format_ARGB32);
        if (!glyph.isNull())
            return glyph.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return {};
}

// White text with a dark outline, the largest size that fits `box` (down to a floor, then elided).
void drawCaption(QPainter &p, const QRect &box, const QString &text, Qt::Alignment align)
{
    QFont font = p.font();
    font.setBold(true);
    int size = 64;
    QString shown = text;
    for (; size > 18; size -= 2) {
        font.setPixelSize(size);
        const QFontMetrics fm(font);
        if (fm.horizontalAdvance(text) <= box.width() && fm.height() <= box.height())
            break;
    }
    font.setPixelSize(size);
    const QFontMetrics fm(font);
    shown = fm.elidedText(text, Qt::ElideRight, box.width());
    const int w = fm.horizontalAdvance(shown);
    const int x = align & Qt::AlignRight ? box.right() - w : align & Qt::AlignLeft ? box.left() : box.left() + (box.width() - w) / 2;
    const int y = box.top() + (box.height() - fm.height()) / 2 + fm.ascent();
    QPainterPath path;
    path.addText(x, y, font, shown);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(0, 0, 0, 220), 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawPath(path);
}
} // namespace

QByteArray renderLargeCellPicture(const QString &picture, const QString &text)
{
    if (!qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        return {};
    const int W = D200::LargeCellWidth, H = D200::LargeCellHeight;
    QImage cell(W, H, QImage::Format_RGB32);
    cell.fill(Qt::black);
    const QString caption = text.trimmed();
    {
        QPainter p(&cell);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QImage file = pictureFile(picture);
        QImage glyph;
        if (isThemeIcon(picture))
            glyph = themeGlyph(picture, caption.isEmpty() ? 168 : 140);

        if (!file.isNull()) {
            const QImage fitted = file.scaled(W, H, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            p.drawImage((W - fitted.width()) / 2, (H - fitted.height()) / 2, fitted);
            if (!caption.isEmpty())
                drawCaption(p, QRect(Margin, H - 64, W - 2 * Margin, 52), caption, Qt::AlignHCenter);
        } else if (!glyph.isNull()) {
            if (caption.isEmpty()) {
                p.drawImage((W - glyph.width()) / 2, (H - glyph.height()) / 2, glyph);
            } else {
                p.drawImage(Margin + 8, (H - glyph.height()) / 2, glyph); // the icon on the left, the text beside it
                drawCaption(p, QRect(Margin + 8 + glyph.width() + 16, 40, W - (Margin + 8 + glyph.width() + 16) - Margin, H - 80), caption, Qt::AlignLeft);
            }
        } else if (!caption.isEmpty()) {
            drawCaption(p, QRect(Margin, 40, W - 2 * Margin, H - 80), caption, Qt::AlignHCenter);
        }
    }
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    cell.save(&buf, "PNG");
    return png;
}
