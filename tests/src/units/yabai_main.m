// The tests have a main of their own.
#define main yabai_main
#include "../../../src/yabai_main.m"
#undef main
#include "../units.h"

UNIT_EXPORT(client_request)
UNIT_EXPORT(client_exchange)
