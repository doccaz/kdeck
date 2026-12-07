# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

# What a key does on the desktop: the action model and the input sender behind it. Qt Core only.
add_library(kulanzi_actions STATIC
    action.h action.cpp
    actionengine.h actionengine.cpp
    inputsender.h
    uinputsender.h uinputsender.cpp)
target_include_directories(kulanzi_actions PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kulanzi_actions PUBLIC Qt6::Core)
set_target_properties(kulanzi_actions PROPERTIES POSITION_INDEPENDENT_CODE ON)
