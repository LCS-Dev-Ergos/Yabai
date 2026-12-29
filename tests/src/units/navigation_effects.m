#include "../../../src/navigation/navigation_effects.m"
#include "../units.h"

UNIT_EXPORT(space_navigation_number)
UNIT_EXPORT(space_navigation_request_direction)

bool unit_space_navigation_queue_is_empty(void)
{
    return !g_space_navigation_queue.first;
}

void unit_space_navigation_queue_clear(void)
{
    while (g_space_navigation_queue.first) space_navigation_queue_claim(g_space_navigation_queue.first->owner);
}
