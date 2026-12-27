// A unit that only reads the version flags, see version_flags.c.

#include "../../src/events/workspace.h"

bool reader_is_macos_goldengate(void)
{
    return workspace_is_macos_goldengate();
}
