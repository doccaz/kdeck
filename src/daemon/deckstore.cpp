// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "deckstore.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace {

constexpr int FormatVersion = 1;
const QByteArray PngMagic = QByteArray::fromHex("89504e470d0a1a0a");

// Whole JSON number within [lo, hi].
bool asInt(const QJsonValue &v, int lo, int hi, int *out)
{
    if (!v.isDouble())
        return false;
    const double d = v.toDouble();
    if (d != std::floor(d) || d < lo || d > hi)
        return false;
    *out = int(d);
    return true;
}

bool parseStyle(const QJsonObject &o, D200::LabelStyle *s, QString *err)
{
    if (o.contains(QLatin1String("align"))) {
        if (!o[QLatin1String("align")].isString() || o[QLatin1String("align")].toString().isEmpty()) { *err = QStringLiteral("labelStyle.align must be a non-empty string"); return false; }
        s->align = o[QLatin1String("align")].toString();
    }
    if (o.contains(QLatin1String("color")) && !asInt(o[QLatin1String("color")], 0, 0xFFFFFF, &s->color)) { *err = QStringLiteral("labelStyle.color must be an integer 0..16777215"); return false; }
    if (o.contains(QLatin1String("fontName"))) {
        if (!o[QLatin1String("fontName")].isString() || o[QLatin1String("fontName")].toString().isEmpty()) { *err = QStringLiteral("labelStyle.fontName must be a non-empty string"); return false; }
        s->fontName = o[QLatin1String("fontName")].toString();
    }
    if (o.contains(QLatin1String("showTitle"))) {
        if (!o[QLatin1String("showTitle")].isBool()) { *err = QStringLiteral("labelStyle.showTitle must be true or false"); return false; }
        s->showTitle = o[QLatin1String("showTitle")].toBool();
    }
    if (o.contains(QLatin1String("size")) && !asInt(o[QLatin1String("size")], 1, 200, &s->size)) { *err = QStringLiteral("labelStyle.size must be an integer 1..200"); return false; }
    if (o.contains(QLatin1String("weight")) && !asInt(o[QLatin1String("weight")], 1, 1000, &s->weight)) { *err = QStringLiteral("labelStyle.weight must be an integer 1..1000"); return false; }
    return true;
}

} // namespace

QString DeckStore::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/kulanzi/deck.json");
}

DeckStore::LoadResult DeckStore::load(const QString &path)
{
    if (!QFileInfo::exists(path))
        return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {{}, QStringLiteral("%1: %2").arg(path, f.errorString())};
    LoadResult r = parse(f.readAll());
    if (!r.ok())
        r.error = QStringLiteral("%1: %2").arg(path, r.error);
    return r;
}

DeckStore::LoadResult DeckStore::parse(const QByteArray &json)
{
    LoadResult r;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    auto fail = [&](const QString &why) {
        r.settings = {};
        r.error = why;
        return r;
    };
    if (pe.error != QJsonParseError::NoError)
        return fail(pe.errorString());
    if (!doc.isObject())
        return fail(QStringLiteral("expected a JSON object"));
    const QJsonObject o = doc.object();

    int version = 0;
    if (!asInt(o[QLatin1String("version")], 0, 1000000, &version))
        return fail(QStringLiteral("missing or invalid \"version\""));
    if (version != FormatVersion)
        return fail(QStringLiteral("unsupported version %1").arg(version));

    if (o.contains(QLatin1String("brightness")) && !asInt(o[QLatin1String("brightness")], 0, 100, &r.settings.brightness))
        return fail(QStringLiteral("brightness must be an integer 0..100"));

    if (o.contains(QLatin1String("labelStyle"))) {
        if (!o[QLatin1String("labelStyle")].isObject())
            return fail(QStringLiteral("labelStyle must be an object"));
        QString err;
        if (!parseStyle(o[QLatin1String("labelStyle")].toObject(), &r.settings.labelStyle, &err))
            return fail(err);
    }

    if (o.contains(QLatin1String("page"))) {
        if (!o[QLatin1String("page")].isArray())
            return fail(QStringLiteral("page must be an array"));
        QSet<int> seen;
        for (const QJsonValue &v : o[QLatin1String("page")].toArray()) {
            if (!v.isObject())
                return fail(QStringLiteral("page entries must be objects"));
            const QJsonObject k = v.toObject();
            DeckKeySpec spec;
            if (!asInt(k[QLatin1String("index")], 0, MaxKeyIndex, &spec.index))
                return fail(QStringLiteral("page entry needs an integer index 0..%1").arg(MaxKeyIndex));
            if (seen.contains(spec.index))
                return fail(QStringLiteral("key %1 appears twice").arg(spec.index));
            seen.insert(spec.index);
            if (k.contains(QLatin1String("text"))) {
                if (!k[QLatin1String("text")].isString())
                    return fail(QStringLiteral("key %1: text must be a string").arg(spec.index));
                spec.text = k[QLatin1String("text")].toString();
            }
            if (k.contains(QLatin1String("icon"))) {
                if (!k[QLatin1String("icon")].isString())
                    return fail(QStringLiteral("key %1: icon must be a string").arg(spec.index));
                spec.iconPath = k[QLatin1String("icon")].toString();
            }
            if (spec.index == MaxKeyIndex && (!spec.text.isEmpty() || !spec.iconPath.isEmpty()))
                return fail(QStringLiteral("key %1 is the large cell: it cannot show text or an icon yet").arg(spec.index));
            if (k.contains(QLatin1String("action"))) {
                const QJsonValue av = k[QLatin1String("action")];
                const auto action = av.isObject() ? Action::fromJson(av.toObject()) : std::nullopt;
                if (!action)
                    return fail(QStringLiteral("key %1: unusable action").arg(spec.index));
                spec.action = action;
            }
            r.settings.page.append(spec);
        }
    }
    return r;
}

QByteArray DeckStore::serialize(const DeckSettings &s)
{
    // The file uses lower camel case; LabelStyle::toJson() has the device's own key names.
    QJsonObject st;
    st.insert(QStringLiteral("align"), s.labelStyle.align);
    st.insert(QStringLiteral("color"), s.labelStyle.color);
    st.insert(QStringLiteral("fontName"), s.labelStyle.fontName);
    st.insert(QStringLiteral("showTitle"), s.labelStyle.showTitle);
    st.insert(QStringLiteral("size"), s.labelStyle.size);
    st.insert(QStringLiteral("weight"), s.labelStyle.weight);

    QJsonArray page;
    for (const DeckKeySpec &k : s.page) {
        QJsonObject o;
        o.insert(QStringLiteral("index"), k.index);
        if (!k.text.isEmpty())
            o.insert(QStringLiteral("text"), k.text);
        if (!k.iconPath.isEmpty())
            o.insert(QStringLiteral("icon"), k.iconPath);
        if (k.action)
            o.insert(QStringLiteral("action"), k.action->toJson());
        page.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), FormatVersion);
    root.insert(QStringLiteral("brightness"), s.brightness);
    root.insert(QStringLiteral("labelStyle"), st);
    root.insert(QStringLiteral("page"), page);

    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool DeckStore::save(const QString &path, const DeckSettings &s, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(QStringLiteral("cannot create the directory for %1").arg(path));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    f.write(serialize(s));
    if (!f.commit())
        return fail(QStringLiteral("%1: %2").arg(path, f.errorString()));
    return true;
}

ActionBindings DeckStore::bindingsFrom(const DeckSettings &s)
{
    ActionBindings b;
    for (const DeckKeySpec &k : s.page)
        if (k.action)
            b.set(k.index, *k.action);
    return b;
}

namespace {
// What the display of a key shows, in page order; keys that show nothing do not appear.
QList<QStringList> visual(const DeckSettings &s)
{
    QList<QStringList> v;
    for (const DeckKeySpec &k : s.page)
        if (k.index < D200::ButtonCount && (!k.text.isEmpty() || !k.iconPath.isEmpty()))
            v.append({QString::number(k.index), k.text, k.iconPath});
    return v;
}
} // namespace

bool DeckStore::samePageContent(const DeckSettings &a, const DeckSettings &b)
{
    return visual(a) == visual(b);
}

namespace {
bool showsSomething(const DeckKeySpec &k)
{
    return k.index < D200::ButtonCount && (!k.text.isEmpty() || !k.iconPath.isEmpty());
}

QString contentName(const QByteArray &png)
{
    return QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex().left(16)) + QStringLiteral(".png");
}

// Solid black, the size of a key; built once.
const QByteArray &blankIcon()
{
    static const QByteArray png = [] {
        QImage img(196, 196, QImage::Format_RGB32);
        img.fill(Qt::black);
        QByteArray data;
        QBuffer buf(&data);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        return data;
    }();
    return png;
}
} // namespace

bool DeckStore::hasVisibleContent(const DeckSettings &s)
{
    return std::any_of(s.page.cbegin(), s.page.cend(), showsSomething);
}

DeckStore::PageResult DeckStore::toPageKeys(const DeckSettings &s)
{
    PageResult r;
    QList<const DeckKeySpec *> byIndex(D200::ButtonCount, nullptr);
    for (const DeckKeySpec &k : s.page)
        if (showsSomething(k))
            byIndex[k.index] = &k;
    for (int i = 0; i < D200::ButtonCount; ++i) {
        D200::PageKey key;
        key.index = i;
        const DeckKeySpec *k = byIndex[i];
        if (!k) {
            key.iconData = blankIcon();
            key.iconName = contentName(key.iconData);
        } else {
            key.text = k->text;
            if (!k->iconPath.isEmpty()) {
                QFile f(k->iconPath);
                if (!f.open(QIODevice::ReadOnly))
                    return {{}, QStringLiteral("cannot read icon %1: %2").arg(k->iconPath, f.errorString())};
                const QByteArray data = f.readAll();
                if (!data.startsWith(PngMagic))
                    return {{}, QStringLiteral("icon %1 is not a PNG file").arg(k->iconPath)};
                key.iconData = data;
                key.iconName = contentName(data);
            }
        }
        r.keys.append(key);
    }
    return r;
}
