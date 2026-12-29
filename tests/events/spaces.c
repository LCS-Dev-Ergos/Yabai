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
    assert(names_copied == 1 && names_released == 1);

    // Any other Space of the same type, or one already gone, is not it.
    reset();
    space_name = "Overlay";
    create(45);
    destroy(45);
    assert(post_count == 0 && names_copied == 1 && names_released == 1);
    space_name = NULL;
    create(46);
    destroy(46);
    assert(post_count == 0);

    // Older releases report it through Dock's accessibility notifications.
    reset();
    g_macos_capabilities = macos_capabilities_of(26);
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

    // A Space change ends the wait of a synthesized switch.
    reset();
    __pending_synthesized_gesture = true;
    EVENT_HANDLER_SPACE_CHANGED(NULL, 0);
    assert(!__pending_synthesized_gesture);
    assert(g_space_manager.current_space_id == 7 && signal_count == 1);

    puts("spaces: Mission Control follows its own Space, a Space change allows the next switch");
    return 0;
}
