// Compiles the scripting-addition client as one daemon translation unit.
#include <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>

#include "../misc/extern.h"
#include "../misc/log.h"
#include "../misc/macros.h"
#include "../misc/notify.h"
#include "../misc/process.h"
#include "../misc/text.h"
#include "../misc/transport.h"
#include "sa.h"
#include "../spaces/view.h"

#include "sa_install.m"
#include "sa_load.m"
#include "sa_request.c"
