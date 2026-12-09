# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause

# What the control panel is built on: the editing model and the link to the daemon. No QML. KF6::I18n only, for the texts it hands to
# the panel (reasons an edit is refused, summaries of a key); the daemon needs it too, so it is always found.
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS I18n)
add_library(kdeck_model STATIC profileeditor.h profileeditor.cpp iconstore.h iconstore.cpp daemonlink.h daemonlink.cpp appcatalog.h appcatalog.cpp studioimport.h studioimport.cpp)
target_include_directories(kdeck_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kdeck_model PUBLIC kdeck_store Qt6::Core Qt6::DBus Qt6::Gui KF6::I18n)
set_target_properties(kdeck_model PROPERTIES POSITION_INDEPENDENT_CODE ON)
