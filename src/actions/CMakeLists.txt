# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause

# What a key does on the desktop: the action model and the input sender behind it. Qt Core, and KF6::I18n for the texts it reports
# (why an action is not valid, what a key does, what went wrong); the daemon needs it too, so it is always found.
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS I18n)
add_library(kdeck_actions STATIC
    action.h action.cpp
    actionengine.h actionengine.cpp
    desktopapps.h desktopapps.cpp
    inputsender.h
    keygestures.h keygestures.cpp
    uinputsender.h uinputsender.cpp)
target_include_directories(kdeck_actions PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kdeck_actions PUBLIC Qt6::Core KF6::I18n)
set_target_properties(kdeck_actions PROPERTIES POSITION_INDEPENDENT_CODE ON)
