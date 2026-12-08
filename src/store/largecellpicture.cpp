// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "largecellpicture.h"

#include "d200frame.h"
#include "themeicon.h"

#include <QBuffer>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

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

// A label in the settings' size and colour. `bottomInset` is the clear pixels under the words (16 keeps them off the
// edge). The sides stay at Margin, so a bottom-right label does not move sideways when only the spacing changes.
void drawStyledCaption(QPainter &p, const QSize &cell, const QString &text, int pixelSize, int rgb, int bottomInset, Qt::Alignment hAlign)
{
    const int bottom = std::clamp(bottomInset, 0, std::max(0, cell.height() - 1));
    const QRect box(Margin, Margin, std::max(1, cell.width() - 2 * Margin), std::max(1, cell.height() - Margin - bottom));
    QFont font = p.font();
    int size = std::clamp(pixelSize, 1, std::max(1, box.height()));
    font.setPixelSize(size);
    QFontMetrics fm(font);
    while (size > 1 && (fm.horizontalAdvance(text) > box.width() || fm.height() > box.height())) {
        font.setPixelSize(--size);
        fm = QFontMetrics(font);
    }
    const QString shown = fm.elidedText(text, Qt::ElideRight, box.width());
    const int w = fm.horizontalAdvance(shown);
    const int x = hAlign & Qt::AlignRight ? box.right() - w
                 : hAlign & Qt::AlignLeft  ? box.left()
                                            : box.left() + (box.width() - w) / 2;
    const int y = box.bottom() - fm.descent();
    QPainterPath path;
    path.addText(x, y, font, shown);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor::fromRgb((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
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

QByteArray paintLargeCellLabel(const QByteArray &png, const QString &text, int size, int rgb, int inset)
{
    const QString caption = text.trimmed();
    if (caption.isEmpty() || png.isEmpty() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        return png;
    QImage cell;
    if (!cell.loadFromData(png, "PNG") || cell.isNull())
        return png;
    {
        QPainter p(&cell);
        drawStyledCaption(p, cell.size(), caption, size, rgb, inset, Qt::AlignRight);
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    cell.save(&buf, "PNG");
    return out;
}

QByteArray paintKeyLabel(const QByteArray &png, const QString &text, int size, int rgb, int inset)
{
    const QString caption = text.trimmed();
    if (caption.isEmpty() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        return png;
    QImage cell;
    if (!png.isEmpty())
        cell.loadFromData(png, "PNG");
    if (cell.isNull()) {
        if (!png.isEmpty())
            return png; // a picture we cannot draw on keeps the firmware label
        cell = QImage(D200::KeyPictureSize, D200::KeyPictureSize, QImage::Format_RGB32);
        cell.fill(Qt::black);
    }
    {
        QPainter p(&cell);
        drawStyledCaption(p, cell.size(), caption, size, rgb, inset, Qt::AlignHCenter);
    }
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    cell.save(&buf, "PNG");
    return out;
}
