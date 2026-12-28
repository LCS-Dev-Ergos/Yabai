# Tools that keep the scripting addition working across macOS releases, see
# docs/OSAX.md. They inspect the running system, so they build for the host and
# land in <build>/tools.

if(NOT CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "arm64")
    return()
endif()

add_executable(pattern_check osax/pattern_check.m)
target_include_directories(pattern_check PRIVATE ${SRC}/osax)
target_link_libraries(pattern_check PRIVATE "-framework Foundation")

add_executable(sa_client osax/sa_client.c)
target_include_directories(sa_client PRIVATE ${SRC}/osax)
target_link_libraries(sa_client PRIVATE "-framework CoreFoundation" "-framework SkyLight" "-lbsm.0")

add_executable(window_sub_level skylight/window_sub_level.c)
target_link_libraries(window_sub_level PRIVATE "-framework CoreFoundation" "-framework CoreGraphics" "-framework SkyLight")

# Helpers of the live navigation tests in tools/live.
add_executable(space_poll live/space_poll.c)
target_link_libraries(space_poll PRIVATE "-framework CoreFoundation" "-framework SkyLight")

add_executable(ax_focused live/ax_focused.c)
target_link_libraries(ax_focused PRIVATE "-framework ApplicationServices")

foreach(tool pattern_check sa_client window_sub_level space_poll ax_focused)
    set_target_properties(${tool} PROPERTIES OSX_ARCHITECTURES arm64)
    target_compile_options(${tool} PRIVATE -fno-objc-arc)
    target_link_libraries(${tool} PRIVATE yabai_warnings yabai_private_frameworks)
endforeach()

# Resolves every payload lookup in the Dock of the machine running the test.
if(BUILD_TESTING)
    add_test(NAME osax_patterns COMMAND pattern_check)
endif()
