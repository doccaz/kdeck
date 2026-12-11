# SPDX-FileCopyrightText: 2026 KDeck contributors
# SPDX-License-Identifier: BSD-3-Clause

# deck.json: the profile model (pages, keys, navigation), parsing, validation and the page upload data.
# Shared by the daemon and the control panel, so both validate exactly the same way. No device, no D-Bus.
add_library(kdeck_store STATIC deckstore.h deckstore.cpp presetstore.h presetstore.cpp themeicon.h themeicon.cpp largecellpicture.h largecellpicture.cpp keybadge.h keybadge.cpp pressfeedback.h pressfeedback.cpp)
target_include_directories(kdeck_store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(kdeck_store PUBLIC kdeck_core kdeck_actions Qt6::Core Qt6::Gui)
set_target_properties(kdeck_store PROPERTIES POSITION_INDEPENDENT_CODE ON)
