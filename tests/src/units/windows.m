// Weak, so that a definition in the tests takes their place, see tests.m.
#pragma weak window_manager_focused_window
#pragma weak window_manager_make_window_floating
#pragma weak window_manager_make_window_sticky
#pragma weak window_space_list

#include "../../../src/windows/windows.m"
#include "../units.h"

UNIT_EXPORT(hash_wm)
UNIT_EXPORT(compare_wm)
UNIT_EXPORT(window_manager_notify_jankyborders)
