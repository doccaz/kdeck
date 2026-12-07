# SPDX-FileCopyrightText: 2026 Kulanzi contributors
# SPDX-License-Identifier: BSD-3-Clause

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)
find_package(ZLIB REQUIRED)

function(kulanzi_test name)
    add_executable(${name} ${name}.cpp fakeD200.h)
    target_link_libraries(${name} PRIVATE kulanzi_daemoncore kulanzi_actions kulanzi_core Qt6::Test)
    # tests use plain string literals for brevity; production code keeps the strict KDE settings
    target_compile_options(${name} PRIVATE -UQT_NO_CAST_FROM_ASCII -UQT_NO_CAST_TO_ASCII)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

kulanzi_test(tst_d200frame)
kulanzi_test(tst_pagezip)
kulanzi_test(tst_hidrawtransport)
kulanzi_test(tst_d200client)
kulanzi_test(tst_deckstore)
kulanzi_test(tst_deckprofile)
kulanzi_test(tst_navigator)
kulanzi_test(tst_action)
kulanzi_test(tst_actionengine)
kulanzi_test(tst_deckmanager)
kulanzi_test(tst_deckservice)
kulanzi_test(tst_deckactions)
# The D-Bus test owns a bus name, so it only ever runs on a private session bus.
add_executable(tst_deckdbus tst_deckdbus.cpp fakeD200.h)
target_link_libraries(tst_deckdbus PRIVATE kulanzi_daemoncore kulanzi_core Qt6::Test Qt6::DBus)
target_compile_options(tst_deckdbus PRIVATE -UQT_NO_CAST_FROM_ASCII -UQT_NO_CAST_TO_ASCII)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME tst_deckdbus COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:tst_deckdbus>)
    set_tests_properties(tst_deckdbus PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_NO_XDG_DESKTOP_PORTAL=1;QT_QPA_PLATFORM=offscreen")
endif()

# The real executable, without a device, on a private session bus.
if(DBUS_RUN_SESSION)
    add_test(NAME daemon_smoke COMMAND ${DBUS_RUN_SESSION} -- ${CMAKE_CURRENT_SOURCE_DIR}/daemon_smoke.sh $<TARGET_FILE:kulanzi-daemon>)
    set_tests_properties(daemon_smoke PROPERTIES TIMEOUT 90)
endif()
