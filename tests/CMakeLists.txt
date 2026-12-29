# Unit tests, registered with CTest, and the libFuzzer targets. Executables land
# in <build>/tests, the fuzz targets in <build>/fuzz. See docs/Testing.md.

# A replacement takes the parameters of what it stands for, used or not. Linked
# after yabai_warnings, whose -Wextra would turn the warning back on.
add_library(yabai_replacements INTERFACE)
target_compile_options(yabai_replacements INTERFACE -Wno-unused-parameter)

# A test executable built from SOURCES with assertions kept in every build
# type, registered under its own name.
function(yabai_test name)
    add_executable(${name} ${ARGN})
    yabai_c11(${name})
    target_compile_options(${name} PRIVATE -UNDEBUG)
    target_link_libraries(${name} PRIVATE yabai_warnings yabai_replacements yabai_sanitize)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

# The daemon's production units as an object library. A file of the same name in
# src/units compiles a unit and exports what the tests reach inside it, see
# src/units.h.
function(yabai_test_units name)
    set(sources "")
    foreach(unit IN LISTS YABAI_DAEMON_UNITS)
        get_filename_component(file ${unit} NAME)
        set(exporter ${CMAKE_CURRENT_SOURCE_DIR}/src/units/${file})
        if(EXISTS ${exporter})
            set(unit ${exporter})
        endif()
        list(APPEND sources ${unit})
    endforeach()
    add_library(${name} OBJECT ${sources})
    yabai_c11(${name})
    target_compile_definitions(${name} PRIVATE YABAI_ALLOW_UNSIGNED_LOCAL=1)
    target_compile_options(${name} PRIVATE -fno-objc-arc)
    target_link_libraries(${name} PRIVATE yabai_warnings yabai_daemon_frameworks)
endfunction()

if(BUILD_TESTING)
    # Unit tests of the daemon, linked with its units.
    yabai_test_units(yabai_tests_units)
    target_link_libraries(yabai_tests_units PRIVATE yabai_sanitize)
    add_executable(yabai_tests src/tests.m)
    yabai_c11(yabai_tests)
    target_compile_options(yabai_tests PRIVATE -fno-objc-arc -UNDEBUG)
    target_link_libraries(yabai_tests PRIVATE yabai_tests_units yabai_warnings yabai_replacements yabai_sanitize yabai_daemon_frameworks)
    add_test(NAME yabai_tests COMMAND yabai_tests)

    # Exercise the actual navigation implementation with isolated OS dependencies.
    yabai_test(navigation_tests navigation/navigation.c)

    yabai_test(navigation_snapshot_tests navigation/snapshot.m)
    target_compile_options(navigation_snapshot_tests PRIVATE -fno-objc-arc)
    target_link_libraries(navigation_snapshot_tests PRIVATE "-framework Cocoa" "-framework QuartzCore" "-weak_framework ScreenCaptureKit")

    yabai_test(navigation_schedule_tests navigation/schedule.c)
    yabai_test(navigation_captured_schedule_tests navigation/captured_schedule.c)

    # Real ingress, command parser and schedule with deterministic host services.
    yabai_test(navigation_ingress_tests navigation/ingress.m)
    target_compile_options(navigation_ingress_tests PRIVATE -fno-objc-arc)
    target_link_options(navigation_ingress_tests PRIVATE -Wl,-dead_strip)
    target_link_libraries(navigation_ingress_tests PRIVATE "-framework Cocoa" "-framework Carbon")

    yabai_test(navigation_queue_tests navigation/queue.c)

    yabai_test(navigation_spaces_tests navigation/spaces.c)
    target_link_libraries(navigation_spaces_tests PRIVATE "-framework CoreFoundation")

    yabai_test(navigation_focus_tests navigation/focus.c)
    yabai_test(focus_tests focus/events.c)
    yabai_test(space_event_tests events/spaces.c)

    yabai_test(mission_control_tests events/mission_control.c)
    target_link_libraries(mission_control_tests PRIVATE "-framework ApplicationServices")

    yabai_test(mission_control_layout_tests events/mission_control_layout.c)

    # Two units, as the daemon has: one sets the macOS capabilities, one reads them.
    yabai_test(macos_capabilities_tests events/macos_capabilities.c events/macos_capabilities_reader.m)
    target_compile_options(macos_capabilities_tests PRIVATE -fno-objc-arc)
    target_link_libraries(macos_capabilities_tests PRIVATE "-framework Cocoa")

    yabai_test(event_queue_tests event_loop/queue.c)

    # yabai-msg exists to start without the daemon's frameworks.
    add_test(NAME yabai_msg_frameworks
        COMMAND sh -c "! otool -L \"$1\" | grep -q framework" sh $<TARGET_FILE:yabai-msg>)

    yabai_test(socket_identity_tests identity/peer.c)
    target_link_libraries(socket_identity_tests PRIVATE "-framework CoreFoundation" yabai_identity_frameworks)
    set_tests_properties(socket_identity_tests PROPERTIES TIMEOUT 30)

    yabai_test(fade_tests fade/timing.c)
    target_link_libraries(fade_tests PRIVATE "-framework CoreFoundation" "-framework CoreGraphics")
    set_tests_properties(fade_tests PROPERTIES TIMEOUT 15)

    # The payload's request handling, compiled outside Dock with SkyLight stubbed.
    yabai_test(payload_tests payload/requests.m)
    target_include_directories(payload_tests PRIVATE ${SRC}/osax)
    target_compile_definitions(payload_tests PRIVATE YABAI_ALLOW_UNSIGNED_LOCAL=1)
    target_compile_options(payload_tests PRIVATE -fno-objc-arc -Wno-deprecated-declarations)
    target_link_libraries(payload_tests PRIVATE
        yabai_payload_frameworks "-framework CoreGraphics" yabai_identity_frameworks)
    set_tests_properties(payload_tests PROPERTIES TIMEOUT 15)

    # Run the real loader against Mach mocks; it never attaches to Dock.
    if(CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "arm64")
        yabai_test(loader_tests loader/loader.m)
        target_compile_options(loader_tests PRIVATE -fno-objc-arc)
        target_link_libraries(loader_tests PRIVATE "-framework Cocoa")
    endif()

    # Window animations with SkyLight, Dock and the display link simulated.
    yabai_test(animation_tests animation/races.c)
    target_compile_options(animation_tests PRIVATE -Wno-deprecated-declarations)
    target_link_libraries(animation_tests PRIVATE "-framework CoreFoundation" "-framework CoreGraphics" "-framework CoreVideo")
    set_tests_properties(animation_tests PROPERTIES TIMEOUT 15)

    # Every daemon area header compiles on its own.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME area_headers
        COMMAND ${CMAKE_COMMAND} -E env CLANG=${CMAKE_OBJC_COMPILER}
            ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/check-area-headers.py)
endif()

# libFuzzer targets for the two socket protocols, see docs/Testing.md. They need
# a clang that ships libFuzzer, which Apple's does not. Each also runs as a
# short CTest test, writing new inputs to the build directory.
if(YABAI_FUZZ)
    set(fuzz_flags -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined)

    add_executable(fuzz_daemon_message fuzz/daemon_message.m)
    yabai_test_units(fuzz_daemon_units)
    target_compile_options(fuzz_daemon_units PRIVATE -g -Wno-deprecated-declarations ${fuzz_flags})
    target_link_libraries(fuzz_daemon_message PRIVATE fuzz_daemon_units yabai_daemon_frameworks)

    add_executable(fuzz_payload_message fuzz/payload_message.m)
    target_include_directories(fuzz_payload_message PRIVATE ${SRC}/osax)
    target_compile_definitions(fuzz_payload_message PRIVATE YABAI_ALLOW_UNSIGNED_LOCAL=1)
    target_link_libraries(fuzz_payload_message PRIVATE
        yabai_private_frameworks yabai_payload_frameworks "-framework CoreGraphics" yabai_identity_frameworks)

    foreach(target daemon_message payload_message)
        yabai_c11(fuzz_${target})
        set_target_properties(fuzz_${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fuzz)
        target_compile_options(fuzz_${target} PRIVATE -fno-objc-arc -g -Wno-deprecated-declarations ${fuzz_flags})
        target_link_options(fuzz_${target} PRIVATE ${fuzz_flags})
        target_link_libraries(fuzz_${target} PRIVATE yabai_warnings yabai_replacements)

        set(corpus ${CMAKE_BINARY_DIR}/fuzz/corpus/${target})
        file(MAKE_DIRECTORY ${corpus})
        add_test(NAME fuzz_${target}
            COMMAND fuzz_${target} -max_total_time=${YABAI_FUZZ_SECONDS} -timeout=10 -print_final_stats=1
                -artifact_prefix=${CMAKE_BINARY_DIR}/fuzz/
                ${corpus} ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/${target})
    endforeach()
endif()

# Language-server entries for the sources that tests include, and for the fuzz
# targets, which most presets leave out. Never built.
add_library(yabai_test_unity OBJECT EXCLUDE_FROM_ALL fuzz/daemon_message.m fuzz/payload_message.m)
yabai_c11(yabai_test_unity)
target_include_directories(yabai_test_unity PRIVATE ${SRC}/osax)
target_compile_definitions(yabai_test_unity PRIVATE YABAI_ALLOW_UNSIGNED_LOCAL=1)
target_compile_options(yabai_test_unity PRIVATE -fno-objc-arc)
set(yabai_test_prelude "")
foreach(unit src/tests.m fade/timing.c navigation/navigation.c navigation/fixture.h navigation/queue.c payload/requests.m)
    yabai_unity_sources(${CMAKE_CURRENT_SOURCE_DIR}/${unit} yabai_test_unity yabai_test_prelude 0)
endforeach()
