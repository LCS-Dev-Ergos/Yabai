// Compiles process tracking and AX application observation together.
#include <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/sysctl.h>

#include "application.h"
#include "process_manager.h"
#include "../displays/display.h"
#include "../displays/display_manager.h"
#include "../events/event_loop.h"
#include "../events/workspace.h"
#include "../hooks.h"
#include "../misc/accessibility.h"
#include "../misc/corefoundation.h"
#include "../misc/extern.h"
#include "../misc/hashtable.h"
#include "../misc/log.h"
#include "../misc/macros.h"
#include "../misc/process.h"
#include "../misc/text.h"
#include "../windows/window.h"

#include "process_manager.c"
#include "application.c"
