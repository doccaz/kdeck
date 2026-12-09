// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "obssettings.h"

#include <KLocalizedString>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <cmath>

namespace ObsSettings {

QString defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/kdeck/obs.json");
}

namespace {
QString hostProblem(const QString &host)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._:\\[\\]-]{1,253}$")); // a name, an IPv4 or an IPv6 address
    return re.match(host).hasMatch() ? QString() : i18n("The host must be a name or an address, with no spaces or slashes");
}
} // namespace

QString problem(const ObsConnection &c)
{
    if (const QString why = hostProblem(c.host); !why.isEmpty())
        return why;
    if (c.port == 0)
        return i18n("The port must be between 1 and 65535");
    if (c.password.size() > MaxPasswordLength)
        return i18n("The password is too long (at most %1 characters)", MaxPasswordLength);
    return {};
}

ObsConnection load(const QString &path, bool *exists, QString *error)
{
    if (exists)
        *exists = false;
    if (error)
        error->clear();
    QFile f(path);
    if (!f.exists())
        return {};
    if (exists)
        *exists = true;
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return ObsConnection();
    };
    if (!f.open(QIODevice::ReadOnly))
        return fail(i18n("Cannot read %1: %2", path, f.errorString()));
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError)
        return fail(i18n("%1 is not valid JSON: %2", path, parse.errorString()));
    if (!doc.isObject())
        return fail(i18n("%1 must hold a JSON object", path));
    const QJsonObject o = doc.object();
    ObsConnection c;
    if (o.contains(QStringLiteral("host"))) {
        if (!o.value(QStringLiteral("host")).isString())
            return fail(i18n("The host in %1 must be text", path));
        c.host = o.value(QStringLiteral("host")).toString();
    }
    if (o.contains(QStringLiteral("port"))) {
        const QJsonValue v = o.value(QStringLiteral("port"));
        const double d = v.toDouble(-1);
        if (!v.isDouble() || d != std::floor(d) || d < 1 || d > 65535)
            return fail(i18n("The port in %1 must be a whole number between 1 and 65535", path));
        c.port = quint16(d);
    }
    if (o.contains(QStringLiteral("password"))) {
        if (!o.value(QStringLiteral("password")).isString())
            return fail(i18n("The password in %1 must be text", path));
        c.password = o.value(QStringLiteral("password")).toString();
    }
    if (const QString why = problem(c); !why.isEmpty())
        return fail(why);
    return c;
}

bool save(const QString &path, const ObsConnection &c, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (const QString why = problem(c); !why.isEmpty())
        return fail(why);
    QJsonObject o{{QStringLiteral("host"), c.host}, {QStringLiteral("port"), int(c.port)}};
    if (!c.password.isEmpty())
        o.insert(QStringLiteral("password"), c.password);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return fail(i18n("Cannot write %1: %2", path, f.errorString()));
    // Before a byte is written: the file is made with these permissions, and replaces one that had others.
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit())
        return fail(i18n("Cannot write %1: %2", path, f.errorString()));
    return true;
}

} // namespace ObsSettings
