# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

# What the control panel is built on: the editing model and the link to the daemon. No QML, no KDE.
add_library(kulanzi_model STATIC profileeditor.h profileeditor.cpp iconstore.h iconstore.cpp daemonlink.h daemonlink.cpp)
target_include_directories(kulanzi_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kulanzi_model PUBLIC kulanzi_store Qt6::Core Qt6::DBus Qt6::Gui)
set_target_properties(kulanzi_model PROPERTIES POSITION_INDEPENDENT_CODE ON)
