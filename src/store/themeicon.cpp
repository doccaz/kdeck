// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "themeicon.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>

namespace {
constexpr int KeySize = 196;
const QString Prefix = QStringLiteral("theme:");

// True for a glyph that is dark and has no colour of its own (what a light theme draws): those vanish on black.
bool isDarkMonochrome(const QImage &argb)
{
    double sumL = 0;
    int n = 0;
    for (int y = 0; y < argb.height(); ++y)
        for (int x = 0; x < argb.width(); ++x) {
            const QColor c = argb.pixelColor(x, y);
            if (c.alpha() < 128)
                continue;
            if (c.saturationF() > 0.2)
                return false; // it has colour: leave it alone
            sumL += c.lightnessF();
            ++n;
        }
    return n > 0 && sumL / n < 0.45;
}
} // namespace

bool isThemeIcon(const QString &spec)
{
    return spec.startsWith(Prefix);
}

QStringList themeIconNames(const QString &spec)
{
    if (!isThemeIcon(spec))
        return {};
    QStringList names;
    for (const QString &n : spec.mid(Prefix.size()).split(QLatin1Char('|')))
        if (!n.trimmed().isEmpty())
            names << n.trimmed();
    return names;
}

QByteArray renderThemeIcon(const QString &spec, bool hasLabel)
{
    if (!qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        return {};
    QIcon icon;
    bool ours = false; // one of the icons KDeck ships (kdeck.<name>, data/icons): drawn for the black key, so never lightened
    for (const QString &name : themeIconNames(spec)) {
        const QIcon candidate = QIcon::fromTheme(name);
        if (!candidate.isNull()) {
            icon = candidate;
            ours = name.startsWith(QLatin1String("kdeck."));
            break;
        }
    }
    if (icon.isNull())
        return {};

    const int side = hasLabel ? 124 : 148;
    QImage glyph = icon.pixmap(QSize(side, side)).toImage().convertToFormat(QImage::Format_ARGB32);
    if (glyph.isNull())
        return {};
    glyph = glyph.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!ours && isDarkMonochrome(glyph)) {
        for (int y = 0; y < glyph.height(); ++y)
            for (int x = 0; x < glyph.width(); ++x) {
                QColor c = glyph.pixelColor(x, y);
                c.setRgb(255 - c.red(), 255 - c.green(), 255 - c.blue(), c.alpha());
                glyph.setPixelColor(x, y, c);
            }
    }
    QImage key(KeySize, KeySize, QImage::Format_RGB32);
    key.fill(Qt::black);
    {
        QPainter p(&key);
        const int x = (KeySize - glyph.width()) / 2;
        const int y = hasLabel ? 14 : (KeySize - glyph.height()) / 2;
        p.drawImage(x, y, glyph);
    }
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    key.save(&buf, "PNG");
    return png;
}
