// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

// The control panel as System Settings loads it: the real plugin, with a translation made by this test. The text of its QML is looked up
// by KCMUtils in a catalogue named after the PLUGIN (kcm_kdeck), not after the program (kdeck): a catalogue installed only under the
// second name never reaches it, and nothing says so. This test makes the catalogue under both names and checks which one is read.
// Needs msgfmt (skipped without it).
#include <KPluginMetaData>
#include <KQuickConfigModule>
#include <KQuickConfigModuleLoader>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <functional>

namespace {
QString settingsTabText(QQuickItem *root, const QString &name)
{
    std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *i) -> QQuickItem * {
        if (i->objectName() == name)
            return i;
        for (QQuickItem *c : i->childItems())
            if (QQuickItem *f = find(c))
                return f;
        return nullptr;
    };
    QQuickItem *i = find(root);
    return i ? i->property("text").toString() : QStringLiteral("(not found)");
}

// A catalogue with one message, compiled into <share>/locale/pt_BR/LC_MESSAGES/<domain>.mo
bool makeCatalogue(const QString &share, const QString &domain)
{
    const QString dir = share + QStringLiteral("/locale/pt_BR/LC_MESSAGES");
    QDir().mkpath(dir);
    const QString po = share + QLatin1Char('/') + domain + QStringLiteral(".po");
    QFile f(po);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write("msgid \"\"\nmsgstr \"\"\n\"Content-Type: text/plain; charset=UTF-8\\n\"\n\"Language: pt_BR\\n\"\n\n"
            "msgid \"Settings\"\nmsgstr \"Configura\xc3\xa7\xc3\xb5""es\"\n");
    f.close();
    return QProcess::execute(QStringLiteral("msgfmt"), {QStringLiteral("-o"), dir + QLatin1Char('/') + domain + QStringLiteral(".mo"), po}) == 0;
}
} // namespace

// One process per case: a catalogue that is looked for and not found is remembered for the rest of the process.
//   tst_kcmdomain <plugin> program   the catalogue is named kdeck (the program): the panel's QML must NOT see it
//   tst_kcmdomain <plugin> plugin    the catalogue is named kcm_kdeck (the plugin): the panel's QML must read it
int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: tst_kcmdomain <plugin> program|plugin\n");
        return 2;
    }
    if (QStandardPaths::findExecutable(QStringLiteral("msgfmt")).isEmpty()) {
        std::printf("SKIP: msgfmt is needed\n");
        return 0;
    }
    const QString mode = QString::fromLocal8Bit(argv[2]);
    if (mode != QLatin1String("program") && mode != QLatin1String("plugin")) {
        std::fprintf(stderr, "the mode is program or plugin\n");
        return 2;
    }
    QTemporaryDir share;
    // Environment first: the application and the catalogue lookup read it once.
    // only the private directory: a KDeck package installed on this machine has its own kcm_kdeck.mo under /usr/share, which would be read too
    qputenv("XDG_DATA_DIRS", share.path().toUtf8());
    qputenv("LANGUAGE", "pt_BR");
    qputenv("LC_ALL", "pt_BR.UTF-8");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    const KPluginMetaData md{QString::fromLocal8Bit(argv[1])};
    if (!md.isValid()) {
        std::printf("FAIL: the plugin's metadata is not valid\n");
        return 1;
    }
    if (!makeCatalogue(share.path(), mode == QLatin1String("program") ? QStringLiteral("kdeck") : QStringLiteral("kcm_kdeck"))) {
        std::printf("FAIL: could not make the catalogue\n");
        return 1;
    }
    auto result = KQuickConfigModuleLoader::loadModule(md, nullptr, {});
    if (!result) {
        std::printf("FAIL: could not load the panel: %s\n", qPrintable(result.errorString));
        return 1;
    }
    QQuickItem *ui = result.plugin->mainUi();
    QQuickWindow window;
    ui->setParentItem(window.contentItem());
    ui->setSize(QSizeF(700, 700));
    QCoreApplication::processEvents();
    const QString got = settingsTabText(window.contentItem(), QStringLiteral("settingsTab"));
    delete result.plugin;
    const QString translated = QString::fromUtf8("Configura\xc3\xa7\xc3\xb5""es");
    const bool expectTranslated = mode == QLatin1String("plugin");
    const bool ok = got == (expectTranslated ? translated : QStringLiteral("Settings"));
    std::printf("%s: with a catalogue named %s the Settings tab reads \"%s\" (%s)\n", ok ? "PASS" : "FAIL",
                mode == QLatin1String("program") ? "kdeck" : "kcm_kdeck", qPrintable(got),
                expectTranslated ? "it must be translated" : "it must not be: that name is not the panel's");
    return ok ? 0 : 1;
}
