# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)
find_package(ZLIB REQUIRED)

function(kulanzi_test name)
    add_executable(${name} ${name}.cpp fakeD200.h)
    target_link_libraries(${name} PRIVATE kulanzi_daemoncore kulanzi_core Qt6::Test)
    # tests use plain string literals for brevity; production code keeps the strict KDE settings
    target_compile_options(${name} PRIVATE -UQT_NO_CAST_FROM_ASCII -UQT_NO_CAST_TO_ASCII)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

kulanzi_test(tst_d200frame)
kulanzi_test(tst_pagezip)
kulanzi_test(tst_hidrawtransport)
kulanzi_test(tst_d200client)
kulanzi_test(tst_deckstore)
kulanzi_test(tst_deckmanager)
kulanzi_test(tst_deckservice)
target_link_libraries(tst_pagezip PRIVATE ZLIB::ZLIB)
