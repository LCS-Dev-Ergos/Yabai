// The private symbols that need a definition of our own. Startup fills in the
// connection and the two functions that no framework exports.
#include "extern.h"

const CFStringRef kAXFullscreenAttribute = CFSTR("AXFullScreen");
mach_port_t (* CGSGetConnectionPortById)(int);
int64_t (* SLSPerformAsynchronousBridgedWindowManagementOperation)(void *);
int g_connection;
