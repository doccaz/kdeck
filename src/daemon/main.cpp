// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "audioactions.h"
#include "deckactions.h"
#include "deckdbus.h"
#include "kwintracker.h"
#include "obsactions.h"
#include "deckservice.h"
#include "errornotifier.h"
#include "presetstore.h"
#include "screenlockwatcher.h"
#include "uinputsender.h"

#include <KAboutData>
#include <KDBusService>
#include <KLocalizedString>
#include <KNotification>
#include <KSignalHandler>
#include <KStatusNotifierItem>

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QStandardPaths>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMenu>
#include <QPalette>
#include <QProcess>
#include <QTemporaryFile>

#include <csignal>

namespace {

// "Work", or "Page 2" for a page without a name (the same wording as the control panel); empty with a single page.
QString currentPageLabel(const DeckService &service)
{
    const DeckProfile &p = service.profile();
    if (p.pages.size() < 2)
        return {};
    for (int i = 0; i < p.pages.size(); ++i)
        if (p.pages[i].id == service.currentPage())
            return p.pages[i].name.isEmpty() ? i18n("Page %1", i + 1) : p.pages[i].name;
    return {};
}

void updateTray(KStatusNotifierItem *tray, QAction *status, DeckService &service)
{
    const bool connected = service.manager()->state() == DeckManager::Connected;
    QString text = connected ? i18n("Ulanzi D200 connected") : i18n("No Ulanzi device");
    const QString page = currentPageLabel(service);
    if (!page.isEmpty())
        text = i18nc("device status, then the page shown on it", "%1 · Page: %2", text, page);
    status->setText(text);
    tray->setToolTip(QStringLiteral("kdeck"), i18n("KDeck"), text);
    tray->setStatus(connected ? KStatusNotifierItem::Active : KStatusNotifierItem::Passive);
}

// The tray icon is a symbolic one Plasma recolours to fit the panel. When it is not installed in
// the icon theme (running from the build tree) use the source file, recoloured with the palette's
// text colour so a dark glyph does not vanish on a dark panel.
void setTrayIcon(KStatusNotifierItem *tray, QTemporaryFile &scratch)
{
    const QString name = QStringLiteral("kdeck-symbolic");
    if (QIcon::hasThemeIcon(name)) {
        tray->setIconByName(name);
        return;
    }
    QFile src(QStringLiteral(KDECK_DEV_ICON));
    if (!src.open(QIODevice::ReadOnly) || !scratch.open())
        return;
    QByteArray svg = src.readAll();
    svg.replace("#232629", QApplication::palette().color(QPalette::WindowText).name().toLatin1());
    scratch.write(svg);
    scratch.flush();
    tray->setIconByPixmap(QIcon(scratch.fileName()));
}

void notify(const QString &event, const QString &title, const QString &text)
{
    auto *n = new KNotification(event);
    n->setComponentName(QStringLiteral("kdeck"));
    n->setTitle(title);
    n->setText(text);
    n->sendEvent();
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    KLocalizedString::setApplicationDomain("kdeck");
    KAboutData about(QStringLiteral("kdeck"), i18n("KDeck"), QStringLiteral(KDECK_VERSION),
                     i18n("Background service for the Ulanzi D200 stream controller"), KAboutLicense::GPL_V3);
    about.setDesktopFileName(QStringLiteral("org.kde.kdeck"));
    about.setOrganizationDomain("kde.org");
    KAboutData::setApplicationData(about);

    QCommandLineParser parser;
    QCommandLineOption configOpt(QStringLiteral("config"), i18n("settings file (default: ~/.config/kdeck/deck.json)"),
                                 QStringLiteral("file"));
    parser.addOption(configOpt);
    QCommandLineOption noDeviceOpt(QStringLiteral("no-device"), i18n("do not look for a device (for tests)"));
    parser.addOption(noDeviceOpt);
    about.setupCommandLine(&parser);
    // setupCommandLine() may already have added it (depends on the platform theme); adding twice logs a warning.
    if (!parser.helpText().contains(QLatin1String("--help")))
        parser.addHelpOption();
    parser.process(app);
    about.processCommandLine(&parser);

    KDBusService dbusService(KDBusService::Unique);

    DeckManager::Hooks hooks = DeckManager::systemHooks();
    if (parser.isSet(noDeviceOpt))
        hooks = {[] { return QStringList(); }, [](const QString &) -> D200Transport * { return nullptr; }};
    DeckService service(hooks,
                        parser.isSet(configOpt) ? parser.value(configOpt) : DeckStore::defaultPath());
    // The very first time (no deck.json yet) the deck shows the ready-made "default" profile, if one is installed.
    // It is only shown: the file is written when the user first changes something.
    if (const auto preset = PresetStore().load(QStringLiteral("default")))
        service.setFirstRunProfile(*preset);
    // What the keys do on the desktop. The virtual input device is only created the first time an action fires.
    UInputSender inputSender;
    DeckActions actions(&service, &inputSender);
    // OBS Studio: connects only while a key controls it or the user has set a connection up. With --config the OBS settings are kept
    // beside that file (a try-out with a temporary profile must not read or change the real connection).
    ObsActions obs(&service, parser.isSet(configOpt) ? QFileInfo(parser.value(configOpt)).absoluteDir().filePath(QStringLiteral("obs.json"))
                                                      : ObsSettings::defaultPath());
    actions.setObsActions(&obs);
    // The system's sound (PipeWire): a key that mutes the microphone or the speakers. It looks at the sound system only while some key uses it.
    WpctlBackend audioBackend;
    AudioActions audio(&service, &audioBackend);
    actions.setAudioActions(&audio);
    DeckDBus dbus(&service);
    dbus.setActions(&actions);
    dbus.setObs(&obs);
    if (!dbus.exportObject(QDBusConnection::sessionBus()))
        qWarning("could not export /KDeck on the session bus");

    KStatusNotifierItem tray(QStringLiteral("kdeck"));
    tray.setCategory(KStatusNotifierItem::Hardware);
    tray.setTitle(i18n("KDeck"));
    QTemporaryFile trayIconFile(QDir::tempPath() + QStringLiteral("/kdeck-tray-XXXXXX.svg"));
    setTrayIcon(&tray, trayIconFile);
    tray.setStandardActionsEnabled(false);
    // Lambdas that touch the tray hang off this, which dies before the tray (see kspacemouse).
    QObject trayScope;

    auto *menu = new QMenu;
    QAction *statusAction = menu->addAction(QString());
    statusAction->setEnabled(false);
    menu->addSeparator();
    QAction *configureAction = menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18n("Configure…"));
    QObject::connect(configureAction, &QAction::triggered, &app, [] {
        QProcess::startDetached(QStringLiteral("kcmshell6"), {QStringLiteral("kcm_kdeck")});
    });
    QMenu *brightnessMenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("brightness-high")), i18n("Brightness"));
    for (int percent : {100, 75, 50, 25}) {
        QAction *a = brightnessMenu->addAction(i18nc("brightness preset", "%1%", percent));
        QObject::connect(a, &QAction::triggered, &service, [&service, percent] { service.setBrightness(percent); });
    }
    QAction *resendAction = menu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), i18n("Send the settings to the device again"));
    QObject::connect(resendAction, &QAction::triggered, service.manager(), &DeckManager::applyNow);
    menu->addSeparator();
    QAction *quitAction = menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), i18n("Quit"));
    QObject::connect(quitAction, &QAction::triggered, &app, &QApplication::quit);
    tray.setContextMenu(menu);

    updateTray(&tray, statusAction, service);
    QObject::connect(&service, &DeckService::stateChanged, &trayScope, [&](DeckManager::State s) {
        updateTray(&tray, statusAction, service);
        if (s == DeckManager::Connected)
            notify(QStringLiteral("deviceconnected"), i18n("Ulanzi D200"), i18n("The device is connected."));
        else
            notify(QStringLiteral("devicedisconnected"), i18n("Ulanzi D200"), i18n("The device was removed."));
    });
    QObject::connect(&service, &DeckService::currentPageChanged, &trayScope, [&] { updateTray(&tray, statusAction, service); });
    QObject::connect(&service, &DeckService::profileChanged, &trayScope, [&] { updateTray(&tray, statusAction, service); });
    // Problems are shown as notifications from the desktop's own service: they must be seen even without a notification file installed.
    ErrorNotifier errors(&service, &actions, i18n("Ulanzi D200"));

    // Per-application pages need to know which window is focused, which only KWin can say. The script that reports it is loaded
    // into KWin while the profile has at least one rule, and unloaded when the last rule goes.
    KWinTracker tracker(QDBusConnection::sessionBus());
    QObject::connect(&tracker, &KWinTracker::failed, &trayScope, [](const QString &message) { qWarning("kdeck: window tracker: %s", qPrintable(message)); });
    auto syncTracker = [&] {
        if (service.profile().apps.isEmpty()) {
            tracker.stop();
            return;
        }
        QString script = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("kdeck/kdeck-tracker.js"));
        if (script.isEmpty() && QFileInfo::exists(QStringLiteral(KDECK_DEV_TRACKER)))
            script = QStringLiteral(KDECK_DEV_TRACKER); // running from the build tree
        if (script.isEmpty())
            qWarning("kdeck: kdeck-tracker.js is not installed, so per-application pages cannot follow the focused window");
        else
            tracker.start(script);
    };
    QObject::connect(&service, &DeckService::profileChanged, &trayScope, syncTracker);

    // Leave the device tidy and the settings file closed when the session ends.
    KSignalHandler::self()->watchSignal(SIGTERM);
    KSignalHandler::self()->watchSignal(SIGINT);
    QObject::connect(KSignalHandler::self(), &KSignalHandler::signalReceived, &app, [&](int) { app.quit(); });
    QObject::connect(&app, &QApplication::aboutToQuit, &service, &DeckService::stop);
    QObject::connect(&app, &QApplication::aboutToQuit, &tracker, &KWinTracker::stop);

    // While the screen is locked the deck goes dark and its keys do nothing.
    ScreenLockWatcher screenLock(QDBusConnection::sessionBus());
    QObject::connect(&screenLock, &ScreenLockWatcher::lockedChanged, service.manager(), &DeckManager::setScreenLocked);

    service.start();
    syncTracker(); // the file was loaded by start()
    updateTray(&tray, statusAction, service);
    return app.exec();
}
