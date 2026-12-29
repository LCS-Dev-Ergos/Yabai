// Compiles event delivery, signals and mouse input together; handlers.m has
// the handlers.
// The manifest retains the legacy include sequence for tests and fuzzing.
#include "../core_prelude.h"
#include "mission_control.c"
#include "event_queue.c"
#include "event_loop.c"
#include "event_loop_trace.c"
#include "event_signal_process.c"
#include "event_signal.c"
#include "workspace.m"
#include "mouse_handler.c"
