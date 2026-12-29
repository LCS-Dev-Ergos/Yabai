#ifndef MACOS_CAPABILITIES_H
#define MACOS_CAPABILITIES_H

#include <stdbool.h>
#include <stdint.h>

// Area: what the daemon relies on that differs between macOS versions.
// Thread: any; the set is written once, at startup.
// State: g_macos_capabilities, set by workspace_event_handler_begin.
// Callers: every area. Ask for a capability by name, never for a version.

// The newest major version supported. A newer one has no capability at all, so
// supporting it means raising this and checking every row that ends here.
#define MACOS_NEWEST 27

// MACOS_CAPABILITY(name, first, last): major versions, both included.
//
// DISPLAY_ANIMATION_STATE     SLSManagedDisplayIsAnimating is asked; its result is
//                             wrong on later versions.
// MISSION_CONTROL_AX          Dock reports Mission Control through accessibility.
// FULLSCREEN_EXIT_BY_SPACE    leaving native fullscreen shows as a change of the
//                             active Space, no longer as a display animation.
// SPACE_LIFETIME_EVENTS       SkyLight posts 1327 and 1328, Space created and destroyed.
// WINDOW_LEVEL_QUERY          window queries return the level.
// WINDOW_LIFETIME_EVENTS      SkyLight posts 804, window destroyed, for the windows
//                             named in SLSRequestNotificationsForWindows.
// WINDOW_SUB_LEVEL_76E3       the sub-level request has id 0x76E3 instead of 0x73C3.
// MISSION_CONTROL_WINDOW_MANAGER  WindowManager draws Mission Control, not Dock,
//                             whose accessibility notifications stopped.
#define MACOS_CAPABILITY_LIST \
    MACOS_CAPABILITY(DISPLAY_ANIMATION_STATE,        11, 13) \
    MACOS_CAPABILITY(MISSION_CONTROL_AX,             12, MACOS_NEWEST) \
    MACOS_CAPABILITY(FULLSCREEN_EXIT_BY_SPACE,       12, MACOS_NEWEST) \
    MACOS_CAPABILITY(SPACE_LIFETIME_EVENTS,          13, MACOS_NEWEST) \
    MACOS_CAPABILITY(WINDOW_LEVEL_QUERY,             13, MACOS_NEWEST) \
    MACOS_CAPABILITY(WINDOW_LIFETIME_EVENTS,         15, MACOS_NEWEST) \
    MACOS_CAPABILITY(WINDOW_SUB_LEVEL_76E3,          26, MACOS_NEWEST) \
    MACOS_CAPABILITY(MISSION_CONTROL_WINDOW_MANAGER, 27, MACOS_NEWEST)

enum macos_capability
{
#define MACOS_CAPABILITY(name, first, last) MACOS_##name,
    MACOS_CAPABILITY_LIST
#undef MACOS_CAPABILITY
    MACOS_CAPABILITY_COUNT
};

// Set at startup by workspace.m, which defines it.
extern uint32_t g_macos_capabilities;

static inline uint32_t macos_capabilities_of(long major)
{
    uint32_t capabilities = 0;
#define MACOS_CAPABILITY(name, first, last) \
    if (major >= (first) && major <= (last)) capabilities |= 1u << MACOS_##name;
    MACOS_CAPABILITY_LIST
#undef MACOS_CAPABILITY
    return capabilities;
}

static inline bool macos_has(enum macos_capability capability)
{
    return g_macos_capabilities & (1u << capability);
}

#endif
