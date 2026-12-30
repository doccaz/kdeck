# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause

# OBS Studio's WebSocket server (obs-websocket v5, built into OBS 28+) is reached with Qt's own WebSocket client.
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS WebSockets)

add_library(kdeck_daemoncore STATIC obsclient.h obsclient.cpp obssettings.h obssettings.cpp obsactions.h obsactions.cpp audioactions.h audioactions.cpp deckmanager.h deckmanager.cpp deckservice.h deckservice.cpp deckdbus.h deckdbus.cpp deckactions.h deckactions.cpp navigator.h navigator.cpp desktopnotifier.h desktopnotifier.cpp systemstats.h systemstats.cpp kwintracker.h kwintracker.cpp klipperclipboard.h klipperclipboard.cpp errornotifier.h errornotifier.cpp screenlockwatcher.h screenlockwatcher.cpp)
target_include_directories(kdeck_daemoncore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kdeck_daemoncore PUBLIC kdeck_store kdeck_core kdeck_actions Qt6::DBus Qt6::Gui Qt6::WebSockets)
set_target_properties(kdeck_daemoncore PROPERTIES POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Widgets)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS CoreAddons DBusAddons I18n Notifications StatusNotifierItem)
# Compiles and installs every po/<language>/kdeck.po (nothing happens until a translation is added). See docs/translating.md.
ki18n_install(${CMAKE_SOURCE_DIR}/po)
# The QML text of the control panel is looked up by KCMUtils in a catalogue named after the plugin (kcm_kdeck), not after the program
# (kdeck, which the daemon and the C++ text use). There is one template, so every compiled catalogue is installed a second time under
# that name. (A new language is noticed when CMake runs again.) Checked by tst_kcmdomain and by the install_layout test.
file(GLOB KDECK_LANGUAGE_CATALOGUES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/po/*/kdeck.po)
foreach(po ${KDECK_LANGUAGE_CATALOGUES})
    get_filename_component(language_dir ${po} DIRECTORY)
    get_filename_component(language ${language_dir} NAME)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/locale/${language}/LC_MESSAGES/kdeck.mo
            DESTINATION ${KDE_INSTALL_LOCALEDIR}/${language}/LC_MESSAGES RENAME kcm_kdeck.mo)
endforeach()

add_executable(kdeck-daemon main.cpp)
target_compile_definitions(kdeck-daemon PRIVATE KDECK_VERSION="${PROJECT_VERSION}"
    KDECK_DEV_ICON="${CMAKE_SOURCE_DIR}/data/icons/kdeck-symbolic.svg"
    KDECK_DEV_TRACKER="${CMAKE_SOURCE_DIR}/data/kdeck-tracker.js")
target_link_libraries(kdeck-daemon PRIVATE kdeck_daemoncore Qt6::Widgets
    KF6::CoreAddons KF6::DBusAddons KF6::I18n KF6::Notifications KF6::StatusNotifierItem)

install(TARGETS kdeck-daemon ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
# The script KDeck loads into KWin to learn which window is focused (only when the profile has per-application pages).
install(FILES ${CMAKE_SOURCE_DIR}/data/kdeck-tracker.js DESTINATION ${KDE_INSTALL_DATADIR}/kdeck)
install(FILES ${CMAKE_SOURCE_DIR}/data/kdeck.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/org.kde.kdeck.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/org.kde.kdeck.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
configure_file(${CMAKE_SOURCE_DIR}/data/kdeck-daemon.service.in ${CMAKE_BINARY_DIR}/kdeck-daemon.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/kdeck-daemon.service DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/icons/kdeck.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
install(FILES ${CMAKE_SOURCE_DIR}/data/icons/kdeck-symbolic.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/symbolic/apps)
# The icons the ready-made profiles use for their keys, as theme icons named kdeck.<name>: glyphs (data/icons/keys) and the marks of programs
# (data/icons/logos: trademarks of their owners, see LICENSES/LicenseRef-Trademark-Logo.txt).
# The names are kdeck.<name> with no dash in them (kdeck.obs_studio): the desktop's icon loader falls back from a name with a dash to the part before it
# (kdeck-obs-studio -> kdeck-obs -> kdeck, which is KDeck's own icon), so a missing icon would show the application's icon instead of the next name of a chain.
foreach(name mic speakers camera hand leave headset home)
    install(FILES ${CMAKE_SOURCE_DIR}/data/icons/keys/${name}.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/actions RENAME kdeck.${name}.svg)
endforeach()
foreach(name obs-studio obs-folder google-meet microsoft-teams slack)
    string(REPLACE "-" "_" id ${name})
    install(FILES ${CMAKE_SOURCE_DIR}/data/icons/logos/${name}.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps RENAME kdeck.${id}.svg)
endforeach()
# The control channel is a hidraw node; this lets the person at the machine open it.
set(KDECK_UDEV_RULES_DIR "${CMAKE_INSTALL_PREFIX}/lib/udev/rules.d" CACHE PATH "Where the udev rule for the D200 is installed")
install(FILES ${CMAKE_SOURCE_DIR}/data/70-ulanzi-d200.rules DESTINATION ${KDECK_UDEV_RULES_DIR})
# Key actions send input through /dev/uinput.
install(FILES ${CMAKE_SOURCE_DIR}/data/70-kdeck-uinput.rules DESTINATION ${KDECK_UDEV_RULES_DIR})
# Ready-made profiles: the daemon shows "default" until the user changes something; the control panel can load any of them.
install(DIRECTORY ${CMAKE_SOURCE_DIR}/data/presets/ DESTINATION ${KDE_INSTALL_DATADIR}/kdeck/presets FILES_MATCHING PATTERN "*.json")
