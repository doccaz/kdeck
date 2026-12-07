# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(ZLIB REQUIRED)
add_library(kulanzi_core STATIC d200frame.cpp pagezip.cpp hidrawtransport.cpp d200client.cpp d200transport.h d200client.h)
target_link_libraries(kulanzi_core PUBLIC Qt6::Core PRIVATE ZLIB::ZLIB)
target_include_directories(kulanzi_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(kulanzi_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
