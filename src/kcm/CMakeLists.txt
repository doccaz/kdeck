# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(Qt6 ${QT_MIN_VERSION} QUIET COMPONENTS Quick QuickControls2)
find_package(KF6 ${KF_MIN_VERSION} QUIET COMPONENTS KCMUtils I18n CoreAddons Kirigami)
if(NOT (Qt6Quick_FOUND AND KF6KCMUtils_FOUND AND KF6Kirigami_FOUND))
    message(STATUS "KCMUtils / Kirigami / Qt Quick not found: the control panel is not built")
    return()
endif()

# The plugin metadata carries the release number (System Settings shows it). The macro below wants the file in the
# source tree, so it is kept by hand; this stops it drifting from the project version.
file(READ kcm_kulanzi.json kcm_metadata)
if(NOT kcm_metadata MATCHES "\"Version\": \"${PROJECT_VERSION}\"")
    message(FATAL_ERROR "src/kcm/kcm_kulanzi.json must say \"Version\": \"${PROJECT_VERSION}\" (the project version)")
endif()
kcmutils_add_qml_kcm(kcm_kulanzi SOURCES kcm.h kcm.cpp)
target_link_libraries(kcm_kulanzi PRIVATE kulanzi_model Qt6::Quick KF6::KCMUtilsQuick KF6::I18n KF6::CoreAddons)
