// Checks what each macOS version offers against sets written out one by one,
// not derived from the table's ranges. The capabilities are set by one unit and
// read by all the others: this unit stands for yabai.c and workspace.m, and
// macos_capabilities_reader.m for any other unit.

#include <assert.h>
#include <stdio.h>

#include "../../src/events/macos_capabilities.h"

#define HAS(name) (1u << MACOS_##name)

uint32_t g_macos_capabilities;
uint32_t reader_macos_capabilities(void);

static const struct { long major; uint32_t capabilities; } versions[] = {
    { 10, 0 },
    { 11, HAS(DISPLAY_ANIMATION_STATE) },
    { 12, HAS(DISPLAY_ANIMATION_STATE) | HAS(MISSION_CONTROL_AX) | HAS(FULLSCREEN_EXIT_BY_SPACE) },
    { 13, HAS(DISPLAY_ANIMATION_STATE) | HAS(MISSION_CONTROL_AX) | HAS(FULLSCREEN_EXIT_BY_SPACE)
        | HAS(SPACE_LIFETIME_EVENTS) | HAS(WINDOW_LEVEL_QUERY) },
    { 14, HAS(MISSION_CONTROL_AX) | HAS(FULLSCREEN_EXIT_BY_SPACE)
        | HAS(SPACE_LIFETIME_EVENTS) | HAS(WINDOW_LEVEL_QUERY) },
    { 15, HAS(MISSION_CONTROL_AX) | HAS(FULLSCREEN_EXIT_BY_SPACE)
        | HAS(SPACE_LIFETIME_EVENTS) | HAS(WINDOW_LEVEL_QUERY) | HAS(WINDOW_LIFETIME_EVENTS) },
    { 26, HAS(MISSION_CONTROL_AX) | HAS(FULLSCREEN_EXIT_BY_SPACE)
        | HAS(SPACE_LIFETIME_EVENTS) | HAS(WINDOW_LEVEL_QUERY) | HAS(WINDOW_LIFETIME_EVENTS)
        | HAS(WINDOW_SUB_LEVEL_76E3) },
    { 27, HAS(MISSION_CONTROL_AX) | HAS(FULLSCREEN_EXIT_BY_SPACE)
        | HAS(SPACE_LIFETIME_EVENTS) | HAS(WINDOW_LEVEL_QUERY) | HAS(WINDOW_LIFETIME_EVENTS)
        | HAS(WINDOW_SUB_LEVEL_76E3) | HAS(MISSION_CONTROL_WINDOW_MANAGER) },
    { 28, 0 }
};

int main(void)
{
    assert(!reader_macos_capabilities());

    for (size_t i = 0; i < sizeof(versions) / sizeof(*versions); ++i) {
        g_macos_capabilities = macos_capabilities_of(versions[i].major);
        assert(g_macos_capabilities == versions[i].capabilities);
        assert(reader_macos_capabilities() == versions[i].capabilities);
    }

    puts("macos capabilities: every version has its set, and one unit's set is seen by another");
    return 0;
}
