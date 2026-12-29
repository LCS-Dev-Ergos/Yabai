cmake_minimum_required(VERSION 3.25)

# Builds the same artifacts as the makefile: the scripting-addition payload and
# loader, embedded into the yabai binary, and the yabai-msg client. Tests live in
# tests/, the scripting-addition tools in tools/, shared build policy in cmake/.

# Must precede project() so the compiler checks already use it. Without FORCE,
# a build type given on the command line or by a preset wins.
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")
set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type of single-configuration generators")

project(yabai LANGUAGES C OBJC)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(YABAI_ARCHITECTURES "x86_64;arm64" CACHE STRING "Architectures of the yabai binary")
set(YABAI_OSAX_ARCHITECTURES "x86_64;arm64e" CACHE STRING "Architectures of the scripting-addition payload and loader")
set(YABAI_SANITIZE "" CACHE STRING "Sanitizers for the yabai binary: empty, address or thread")
set(YABAI_CODESIGN_IDENTITY "" CACHE STRING "Code signing identity applied to the yabai binary after linking")
option(YABAI_ALLOW_UNSIGNED_LOCAL "Allow same-UID unsigned socket clients in an explicit local development build" OFF)
option(YABAI_LINK_COMPILE_COMMANDS "Point compile_commands.json in the source tree at this build directory" ON)
option(YABAI_WARNINGS_AS_ERRORS "Treat warnings as errors on the targets that are free of them" OFF)
option(YABAI_BUILD_TOOLS "Build the scripting-addition tools and their test" ON)
option(YABAI_FUZZ "Build the libFuzzer targets and run them as tests" OFF)
set(YABAI_FUZZ_SECONDS 30 CACHE STRING "Seconds each fuzz target runs as a test")

find_program(XXD_EXECUTABLE xxd REQUIRED)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(YabaiTargets)
include(YabaiUnity)

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(OSAX_OUT ${CMAKE_BINARY_DIR}/src/osax)

# Scripting-addition payload, injected into Dock.app. Always optimised, like the makefile.
add_library(payload SHARED ${SRC}/osax/payload.m)
set_target_properties(payload PROPERTIES
    PREFIX "" SUFFIX "" OUTPUT_NAME payload
    LIBRARY_OUTPUT_DIRECTORY ${OSAX_OUT}
    OSX_ARCHITECTURES "${YABAI_OSAX_ARCHITECTURES}")
# getsegbyname is deprecated from macOS 13, which only the fuzz preset targets.
target_compile_options(payload PRIVATE -O3 -Wno-error=deprecated-declarations)
target_compile_definitions(payload PRIVATE YABAI_ALLOW_UNSIGNED_LOCAL=$<BOOL:${YABAI_ALLOW_UNSIGNED_LOCAL}>)
target_link_libraries(payload PRIVATE
    yabai_warnings yabai_private_frameworks
    "-framework SkyLight" yabai_payload_frameworks yabai_identity_frameworks)

add_executable(loader ${SRC}/osax/loader.m)
set_target_properties(loader PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${OSAX_OUT}
    OSX_ARCHITECTURES "${YABAI_OSAX_ARCHITECTURES}")
target_compile_options(loader PRIVATE -O3)
target_link_libraries(loader PRIVATE yabai_warnings "-framework Cocoa")

# Embed both as C arrays. xxd derives the symbol names from the path, so it runs
# from the build directory with the same relative paths as the makefile.
foreach(name payload loader)
    add_custom_command(
        OUTPUT ${OSAX_OUT}/${name}_bin.c
        COMMAND ${XXD_EXECUTABLE} -i -a ./src/osax/${name} ./src/osax/${name}_bin.c
        DEPENDS ${name}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        VERBATIM)
endforeach()

add_executable(yabai
    ${SRC}/yabai_main.m
    ${SRC}/misc/misc.m
    ${SRC}/navigation/navigation_effects.m
    ${SRC}/sa/sa_unity.m
    ${SRC}/displays/displays.m
    ${SRC}/applications/applications.m
    ${SRC}/spaces/layout_unity.m
    ${SRC}/events/events.m
    ${SRC}/events/handlers.m
    ${SRC}/ipc/ipc.m
    ${OSAX_OUT}/payload_bin.c
    ${OSAX_OUT}/loader_bin.c)
yabai_c11(yabai)
set_target_properties(yabai PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    OSX_ARCHITECTURES "${YABAI_ARCHITECTURES}"
    LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/Info.plist)
target_compile_options(yabai PRIVATE -fvisibility=hidden -fno-objc-arc $<$<CONFIG:Debug>:-O0>)
target_compile_definitions(yabai PRIVATE YABAI_ALLOW_UNSIGNED_LOCAL=$<BOOL:${YABAI_ALLOW_UNSIGNED_LOCAL}>)
target_link_options(yabai PRIVATE
    LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/assets/Info.plist)
target_link_libraries(yabai PRIVATE yabai_warnings yabai_sanitize yabai_daemon_frameworks)

# The client on its own, see src/client/yabai_msg.c. It embeds yabai's
# Info.plist, so it signs with yabai's identifier and the daemon accepts it.
add_executable(yabai-msg ${SRC}/client/yabai_msg.c)
yabai_c11(yabai-msg)
set_target_properties(yabai-msg PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    OSX_ARCHITECTURES "${YABAI_ARCHITECTURES}"
    LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/Info.plist)
target_compile_options(yabai-msg PRIVATE -fvisibility=hidden $<$<CONFIG:Debug>:-O0>)
target_link_options(yabai-msg PRIVATE
    LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/assets/Info.plist)
target_link_libraries(yabai-msg PRIVATE yabai_warnings yabai_sanitize)

if(YABAI_CODESIGN_IDENTITY)
    foreach(target yabai yabai-msg)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND codesign -fs ${YABAI_CODESIGN_IDENTITY} $<TARGET_FILE:${target}>
            VERBATIM)
    endforeach()
endif()

option(BUILD_TESTING "Build the tests and register them with CTest" ON)
if(BUILD_TESTING OR YABAI_FUZZ)
    enable_testing()
    add_subdirectory(tests)
endif()

if(YABAI_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

# Editors that only look for compile_commands.json in the workspace root follow
# the most recently configured build directory.
if(YABAI_LINK_COMPILE_COMMANDS AND NOT CMAKE_BINARY_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    file(CREATE_LINK ${CMAKE_BINARY_DIR}/compile_commands.json
        ${CMAKE_CURRENT_SOURCE_DIR}/compile_commands.json SYMBOLIC)
endif()

# A source compiled alone sees the static prototypes of functions defined in
# later sources, which the unity build defines.
add_library(yabai_unity OBJECT EXCLUDE_FROM_ALL)
yabai_c11(yabai_unity)
target_include_directories(yabai_unity PRIVATE ${SRC} ${OSAX_OUT})
target_compile_options(yabai_unity PRIVATE -fno-objc-arc -Wno-undefined-internal)
set(yabai_unity_prelude "")
yabai_unity_sources(${SRC}/yabai_main.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/misc/misc.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/navigation/navigation_effects.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/sa/sa_unity.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/displays/displays.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/applications/applications.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/spaces/layout_unity.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/events/events.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/events/handlers.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/ipc/ipc.m yabai_unity yabai_unity_prelude 0)
yabai_unity_sources(${SRC}/osax/payload.m yabai_unity yabai_unity_prelude 0)
set_property(SOURCE ${SRC}/osax/x64_payload.m APPEND PROPERTY COMPILE_OPTIONS -arch x86_64)
