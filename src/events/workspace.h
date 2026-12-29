#ifndef WORKSPACE_H
#define WORKSPACE_H

#include "../core_types.h"
#include "macos_capabilities.h"

// Area: workspace.m observes NSWorkspace, Dock and display notifications.
// Thread: the main run loop receives callbacks and posts daemon events.
// State: g_workspace_context and g_macos_capabilities, set at startup.
// Callers: startup, process management and application observation.
// Calls: NSWorkspace, process helpers and event_loop_post.

@interface workspace_context : NSObject {
}
- (id)init;
@end

struct process;
void *workspace_application_create_running_ns_application(struct process *process);
void workspace_application_destroy_running_ns_application(void *context, struct process *process);
void workspace_application_unobserve(void *context, struct process *process);
bool workspace_application_is_observable(struct process *process);
bool workspace_application_is_finished_launching(struct process *process);
void workspace_application_observe_finished_launching(void *context, struct process *process);
void workspace_application_observe_activation_policy(void *context, struct process *process);
int workspace_display_notch_height(uint32_t did);
pid_t workspace_get_dock_pid(void);
bool workspace_event_handler_begin(void **context);
bool workspace_use_macos_space_workaround(void);

extern void *g_workspace_context;

#endif
