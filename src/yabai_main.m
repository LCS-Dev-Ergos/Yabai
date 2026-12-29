// Startup, command-line options and the client. The areas compile in their own
// units, each of which defines the state it owns.
#include <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>
#include <CoreVideo/CoreVideo.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

#include "applications/process_manager.h"
#include "displays/display_manager.h"
#include "events/event_loop.h"
#include "events/event_signal.h"
#include "events/macos_capabilities.h"
#include "events/mission_control.h"
#include "events/mouse_handler.h"
#include "events/workspace.h"
#include "ipc/message.h"
#include "misc/accessibility.h"
#include "misc/config_file.h"
#include "misc/extern.h"
#include "misc/log.h"
#include "misc/macho_dlsym.h"
#include "misc/macros.h"
#include "misc/memory_pool.h"
#include "misc/process.h"
#include "misc/service.h"
#include "misc/text.h"
#include "misc/timer.h"
#include "misc/ts.h"
#include "sa/sa.h"
#include "spaces/space_manager.h"
#include "windows/window.h"
#include "windows/window_manager.h"

#include "yabai.c"
