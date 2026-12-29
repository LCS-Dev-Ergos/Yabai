// Compiles the shared helpers that have an implementation of their own.
#include <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mach-o/dyld.h>
#include <mach-o/nlist.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "config_file.h"
#include "corefoundation.h"
#include "files.h"
#include "image_alpha.h"
#include "log.h"
#include "macros.h"
#include "notify.h"
#include "service.h"
#include "text.h"

// The two helpers whose implementation is in their header.
#define HASHTABLE_IMPLEMENTATION
#include "hashtable.h"
#undef HASHTABLE_IMPLEMENTATION
#define MACHO_DLSYM_IMPLEMENTATION
#include "macho_dlsym.h"
#undef MACHO_DLSYM_IMPLEMENTATION

#include "extern.c"
#include "log.c"
#include "ts.c"
#include "memory_pool.c"
#include "notify.m"
#include "config_file.c"
#include "image_alpha.c"
#include "service.c"
