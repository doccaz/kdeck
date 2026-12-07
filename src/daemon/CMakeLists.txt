# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

add_library(kulanzi_daemoncore STATIC deckstore.h deckstore.cpp deckmanager.h deckmanager.cpp deckservice.h deckservice.cpp)
target_include_directories(kulanzi_daemoncore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kulanzi_daemoncore PUBLIC kulanzi_core)
set_target_properties(kulanzi_daemoncore PROPERTIES POSITION_INDEPENDENT_CODE ON)
