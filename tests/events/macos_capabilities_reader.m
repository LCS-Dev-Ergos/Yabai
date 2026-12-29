// A unit that only reads the capabilities, see macos_capabilities.c.

#include "../../src/events/workspace.h"

uint32_t reader_macos_capabilities(void)
{
    uint32_t capabilities = 0;
    for (int i = 0; i < MACOS_CAPABILITY_COUNT; ++i) {
        if (macos_has(i)) capabilities |= 1u << i;
    }
    return capabilities;
}
