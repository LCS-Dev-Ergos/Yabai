# Build policy shared by every target, as INTERFACE libraries. A target links
# the ones it needs instead of repeating flags or framework lists.

set(YABAI_PRIVATE_FRAMEWORKS /System/Library/PrivateFrameworks)

# -Wall -Wextra everywhere. YABAI_WARNINGS_AS_ERRORS turns them into errors on
# the targets that link yabai_warnings; a target that still has warnings links
# yabai_warnings_pending until its area fixes them, and keeps reporting them.
add_library(yabai_warnings_pending INTERFACE)
target_compile_options(yabai_warnings_pending INTERFACE -Wall -Wextra)

add_library(yabai_warnings INTERFACE)
target_link_libraries(yabai_warnings INTERFACE yabai_warnings_pending)
target_compile_options(yabai_warnings INTERFACE $<$<BOOL:${YABAI_WARNINGS_AS_ERRORS}>:-Werror>)

# Sanitizers of YABAI_SANITIZE, for the daemon, the client and the tests. The
# payload and loader run inside or next to Dock and are never instrumented.
add_library(yabai_sanitize INTERFACE)
if(YABAI_SANITIZE STREQUAL "address")
    set(sanitize_flags -fsanitize=address,undefined)
elseif(YABAI_SANITIZE STREQUAL "thread")
    set(sanitize_flags -fsanitize=thread,undefined)
elseif(NOT YABAI_SANITIZE STREQUAL "")
    message(FATAL_ERROR "YABAI_SANITIZE must be empty, address or thread")
endif()
target_compile_options(yabai_sanitize INTERFACE ${sanitize_flags})
target_link_options(yabai_sanitize INTERFACE ${sanitize_flags})

# Lets the linker find SkyLight and the other private frameworks.
add_library(yabai_private_frameworks INTERFACE)
target_link_options(yabai_private_frameworks INTERFACE -F${YABAI_PRIVATE_FRAMEWORKS})

# Everything the daemon links, also used by the tests that include its units.
add_library(yabai_daemon_frameworks INTERFACE)
target_link_libraries(yabai_daemon_frameworks INTERFACE
    yabai_private_frameworks
    "-framework Carbon" "-framework Cocoa" "-framework CoreServices" "-framework CoreVideo" "-framework SkyLight"
    "-weak_framework ScreenCaptureKit" "-framework QuartzCore" "-framework Security" "-lbsm.0")

# What the payload links besides SkyLight, which its tests replace with stubs.
add_library(yabai_payload_frameworks INTERFACE)
target_link_libraries(yabai_payload_frameworks INTERFACE
    "-framework AppKit" "-framework QuartzCore" "-framework Carbon")

# The socket identity checks of the payload and the daemon.
add_library(yabai_identity_frameworks INTERFACE)
target_link_libraries(yabai_identity_frameworks INTERFACE "-framework Security" "-lbsm.0")

# C11 without extensions, for C and Objective-C sources alike.
function(yabai_c11 target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
        OBJC_STANDARD 11 OBJC_STANDARD_REQUIRED ON OBJC_EXTENSIONS OFF)
endfunction()
