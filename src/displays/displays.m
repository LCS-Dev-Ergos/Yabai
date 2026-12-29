// Compiles display queries and display-manager state as one daemon unit.
#include <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>
#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../applications/application.h"
#include "display.h"
#include "display_manager.h"
#include "../events/event_loop.h"
#include "../events/macos_capabilities.h"
#include "../events/mission_control.h"
#include "../events/workspace.h"
#include "../misc/accessibility.h"
#include "../misc/corefoundation.h"
#include "../misc/extern.h"
#include "../misc/macros.h"
#include "../misc/sbuffer.h"
#include "../misc/text.h"
#include "../misc/timer.h"
#include "../misc/ts.h"
#include "../sa/sa.h"
#include "../spaces/space.h"
#include "../spaces/space_manager.h"
#include "../spaces/space_op_error.h"
#include "../spaces/view.h"
#include "../windows/window.h"
#include "../windows/window_manager.h"

#include "display.c"
#include "display_manager.c"
