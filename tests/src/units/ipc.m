#include "../../../src/ipc/ipc.m"
#include "../units.h"

const int unit_message_loop_max_pending = MESSAGE_LOOP_MAX_PENDING;
int *const unit_message_loop_pending = &g_message_loop.pending;
const double unit_pattern_cost_limit = PATTERN_COST_LIMIT;
const int unit_pattern_max_depth = PATTERN_MAX_DEPTH;

UNIT_EXPORT(message_loop_admit)
UNIT_EXPORT(token_prefix)
UNIT_EXPORT(pattern_cost)
