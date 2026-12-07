# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

add_library(kulanzi_daemoncore STATIC deckmanager.h deckmanager.cpp deckservice.h deckservice.cpp deckdbus.h deckdbus.cpp deckactions.h deckactions.cpp navigator.h navigator.cpp desktopnotifier.h desktopnotifier.cpp systemstats.h systemstats.cpp)
target_include_directories(kulanzi_daemoncore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kulanzi_daemoncore PUBLIC kulanzi_store kulanzi_core kulanzi_actions Qt6::DBus Qt6::Gui)
set_target_properties(kulanzi_daemoncore PROPERTIES POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Widgets)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS CoreAddons DBusAddons I18n Notifications StatusNotifierItem)

add_executable(kulanzi-daemon main.cpp)
target_compile_definitions(kulanzi-daemon PRIVATE KULANZI_VERSION="${PROJECT_VERSION}"
    KULANZI_DEV_ICON="${CMAKE_SOURCE_DIR}/data/icons/kulanzi-symbolic.svg")
target_link_libraries(kulanzi-daemon PRIVATE kulanzi_daemoncore Qt6::Widgets
    KF6::CoreAddons KF6::DBusAddons KF6::I18n KF6::Notifications KF6::StatusNotifierItem)

install(TARGETS kulanzi-daemon ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES ${CMAKE_SOURCE_DIR}/data/kulanzi.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/org.kde.kulanzi.desktop DESTINATION ${KDE_INSTALL_APPDIR})
configure_file(${CMAKE_SOURCE_DIR}/data/kulanzi-daemon.service.in ${CMAKE_BINARY_DIR}/kulanzi-daemon.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/kulanzi-daemon.service DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR})
install(FILES ${CMAKE_SOURCE_DIR}/data/icons/kulanzi.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
install(FILES ${CMAKE_SOURCE_DIR}/data/icons/kulanzi-symbolic.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/symbolic/apps)
# The control channel is a hidraw node; this lets the person at the machine open it.
set(KULANZI_UDEV_RULES_DIR "${CMAKE_INSTALL_PREFIX}/lib/udev/rules.d" CACHE PATH "Where the udev rule for the D200 is installed")
install(FILES ${CMAKE_SOURCE_DIR}/data/70-ulanzi-d200.rules DESTINATION ${KULANZI_UDEV_RULES_DIR})
# Key actions send input through /dev/uinput.
install(FILES ${CMAKE_SOURCE_DIR}/data/70-kulanzi-uinput.rules DESTINATION ${KULANZI_UDEV_RULES_DIR})
# Ready-made profiles: the daemon shows "default" until the user changes something; the control panel can load any of them.
install(DIRECTORY ${CMAKE_SOURCE_DIR}/data/presets/ DESTINATION ${KDE_INSTALL_DATADIR}/kulanzi/presets FILES_MATCHING PATTERN "*.json")
