#ifndef PROCESS_H
#define PROCESS_H

#include <stdbool.h>
#include <unistd.h>
#include <ApplicationServices/ApplicationServices.h>

// Facts about processes.

static inline bool is_root(void)
{
    return getuid() == 0 || geteuid() == 0;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static inline bool psn_equals(ProcessSerialNumber *a, ProcessSerialNumber *b)
{
    Boolean result;
    SameProcess(a, b, &result);
    return result == 1;
}
#pragma clang diagnostic pop

#endif
