#include "fixture.h"

int main(void)
{
    // Mission Control on macOS 27 is the lifetime of the Spaces bar's own Space.
    reset();
    create(40);
    assert(post_count == 1 && posted[0] == MISSION_CONTROL_SHOW_ALL_WINDOWS);
    destroy(41);
    assert(post_count == 1);
    destroy(40);
    assert(post_count == 2 && posted[1] == MISSION_CONTROL_EXIT);
    destroy(40);
    assert(post_count == 2 && signal_count == 0);

    // Older releases report it through Dock's accessibility notifications.
    reset();
    goldengate = false;
    create(42);
    destroy(42);
    assert(post_count == 0);

    // The Space of a navigation effect belongs to yabai.
    reset();
    overlay_sid = 43;
    create(43);
    destroy(43);
    assert(post_count == 0);

    // A Desktop is reported as created and enters nothing.
    reset();
    space_type = 0;
    create(44);
    assert(post_count == 0 && signal_count == 1);

    puts("spaces: Mission Control follows its own Space");
    return 0;
}
