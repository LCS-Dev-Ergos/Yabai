#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>
#include <mach/mach_time.h>
#include <CoreServices/CoreServices.h>

// The monotonic clock, in nanoseconds.

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static inline uint64_t read_os_timer(void)
{
    uint64_t result = mach_absolute_time();
    Nanoseconds nano = AbsoluteToNanoseconds(*(AbsoluteTime *) &result);
    return *(uint64_t *) &nano;
}
#pragma clang diagnostic pop

static inline uint64_t read_os_freq(void)
{
    return 1000000000;
}

#endif
