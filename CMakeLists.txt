# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.20)
project(kdeck VERSION 0.6.0 LANGUAGES CXX)

set(QT_MIN_VERSION 6.6)
set(KF_MIN_VERSION 6.0)
find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

# Position-independent executables (a standard hardening that distributions expect from a daemon that runs all session).
include(CheckPIESupported)
check_pie_supported()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core DBus Gui Test)

# Every i18n() call of the program, in the daemon and in the control panel, looks in one catalog: po/<language>/kdeck.po
# (compiled and installed from src/daemon, which is where KF6::I18n is found; see docs/translating.md).
add_definitions(-DTRANSLATION_DOMAIN=\"kdeck\")

enable_testing()
add_subdirectory(src)
add_subdirectory(tests)
