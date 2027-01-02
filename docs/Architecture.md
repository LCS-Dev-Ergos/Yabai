# Architecture

The daemon, its client and the Dock payload: which components exist, which
thread runs what, how events flow, who owns each piece of state, and the known
limits. The fork's own features are described in [navigation](Navigation.md),
[effects](Effects.md) and [scripting addition](OSAX.md).

## Components and Processes

```mermaid
flowchart LR
  callers["Hotkey daemon, status bar, scripts"]
  client["Client<br/>yabai -m or yabai-msg"]
  daemon["yabai daemon"]
  actions["Signal actions"]
  loader["Loader<br/>sudo yabai --load-sa"]
  subgraph dock["Dock"]
    payload["Payload"]
  end
  apps["Applications"]
  ws["WindowServer"]

  callers --> client
  client -- "daemon.sock" --> daemon
  daemon -- "payload.sock" --> payload
  daemon -- "posix_spawn" --> actions
  daemon -- "Accessibility" --> apps
  daemon -- "SkyLight" --> ws
  payload -- "SkyLight" --> ws
  loader -- "injects" --> payload
```

| Process | Code | Role |
| --- | --- | --- |
| `yabai` daemon | `src/yabai_main.m` and the area units below | Window manager: observes applications, windows, Spaces and displays, tiles, answers commands, runs signals. |
| `yabai -m` client, `yabai-msg` | `src/client/client.c`, shared by `src/yabai.c` and `src/client/yabai_msg.c` | Sends one command over the daemon socket and prints the reply once all of it has arrived. Key bindings start one per key press. `yabai-msg` is the same client alone: it links only libSystem and starts in about 2 ms instead of 6. |
| Dock payload | `src/osax/payload.m` and the files it includes | Injected into Dock by `yabai --load-sa` (root, `src/osax/loader.m`). Runs Dock-private operations: Space focus, create, move; window moves, order, level, opacity and fades. |
| Signal actions | `src/events/event_signal*.c` | Shell commands the daemon starts with `posix_spawn` when a subscribed event occurs. Each answers for its own privacy (TCC) permissions instead of inheriting the daemon's Accessibility and Screen Recording, which any process of the user could otherwise borrow by adding a signal. |

### Daemon Socket

`~/Library/Caches/yabai/daemon.sock`. The directory must be a real directory
owned by the login user with no group or other access; it is created with mode
`0700`. The accept thread checks each peer's audit token for the owner's
effective UID or root, and validates the peer against the daemon's own
designated code-signing requirement before anything is parsed. It remembers the
code-directory hashes that passed, so a new client process of the same build
costs a kernel query instead of a signature check
(`src/osax/socket_identity.h`).

A request is a 4-byte length followed by NUL-separated tokens
(`src/ipc/message_loop.c`, parsed by `src/ipc/message.c`), at most 64 KiB. The
daemon answers on the same connection. The event loop reads the request and
writes the reply, which it builds in memory, within one second each
(`src/events/handlers/messages.c`), so a client that stalls loses its request or
the rest of its reply instead of holding every event.

A client that is not served is told why, because a silent close reads as a
command with no output: a request that cannot be read, a peer that fails the
requirement, a client arriving while 128 connections wait for the event loop,
and a connection the event queue could not take.

The signed client is an ordinary command that any process of the user can run,
so the requirement keeps other programs off the socket but is no boundary
between processes of the same user. Rule and signal patterns whose automaton
would cost more than a literal as long as a request are refused before
`regcomp` runs (`src/ipc/pattern.c`), since matching runs on the event loop.

### Payload Socket

`~/Library/Caches/yabai/payload.sock`, served by the payload in Dock under the
same directory and audit-token checks. See
[scripting addition](OSAX.md#protocol) for the protocol.

Each request opens its own connection (`scripting_addition_exchange`) and
builds its message in a stack buffer of `SA_SOCKET_BUFF_LEN` (4 KiB), refusing
one that does not fit, such as a window list of about a thousand windows. The
daemon waits up to one second for the payload to confirm that it carried the
request out.

An explicit local development build (`YABAI_ALLOW_UNSIGNED_LOCAL`) accepts
unsigned peers on both sockets; the default requires the signed daemon
identity.

## Build Structure

The daemon is built from separate Objective-C translation units. Each includes
the headers it uses, which makes its dependencies on other areas visible, then
its own sources. `core_types.h` supplies platform types to area headers. Every
header compiles on its own and in any order (`tools/check-area-headers.py`).

```
src/yabai_main.m                  startup, options and the client
src/misc/misc.m                   shared helpers: private symbols, temporary
                                  storage, tables, notifications, configuration
                                  file, image alpha and the launchd service
src/navigation/navigation_effects.m
                                  navigation and display/window effects
src/sa/sa_unity.m                 scripting-addition client
src/displays/displays.m           display facts and manager
src/applications/applications.m   process table and AX applications
src/spaces/spaces.m               Spaces, BSP views and the Space manager
src/windows/windows.m             windows, rules and the window manager
src/events/events.m               event loop, signals and mouse input
src/events/handlers.m             event handlers
src/ipc/ipc.m                     message parser, seven domains and dispatch
```

`navigation/` and `effects/` share one unit because their callbacks and schedule
state interact closely. Calls between files use declarations in the owning
headers, also within a unit, and are checked by the compiler. Only the parts of
`effects/snapshot.m`, which includes them, depend on its order.

Rules for new modules: each header states the thread it runs on and the state it
owns; callers in older files go through `hooks.h` instead of adding forward
declarations; the daemon's private SkyLight and AX declarations live in
`misc/extern.h` (the payload keeps its own in `osax/payload.m`); behaviour that
differs between macOS versions is a row of `events/macos_capabilities.h`, asked
for with `macos_has()` instead of comparing versions.

`yabai_tests` and the daemon-message fuzzer link the same units, compiled
through `tests/src/units/`, which only adds what the tests reach inside them.
`yabai_unity_sources()` in `cmake/YabaiUnity.cmake` derives language-server compile
commands from the production units, the Dock payload and the tests that include
other files. The makefile builds the same daemon units as CMake.

Shared helpers with external state or an implementation have one definition,
compiled by `misc/misc.m`. The other headers in `misc/` hold inline functions of
one topic each. A global variable is defined by the module that owns it and
declared in that module's header, see
[State and Ownership](#state-and-ownership).

The Dock payload is built separately (`src/osax/x64_payload.m` and
`arm64_payload.m` hold the per-architecture lookups) and embedded in the daemon
with the loader. Focused tests may include a source directly with stubs: a
successful compile or unit test does not establish live Dock behavior.

## Threads

```mermaid
flowchart LR
  subgraph daemon["yabai daemon"]
    main["Main thread<br/>NSApp run loop"]
    accept["Message loop<br/>accept thread"]
    gq["Global dispatch queues"]
    loop["Event loop thread"]
    anim["Animation threads<br/>proxy builders, CVDisplayLink"]
  end
  subgraph dock["Dock"]
    dconn["Payload connection thread"]
    dmain["Main thread<br/>CADisplayLink per display"]
    dworker["Fade worker thread"]
  end
  signals["Signal processes"]

  main -- "system events" --> loop
  accept -- "DAEMON_MESSAGE" --> loop
  gq -- "timers, capture callbacks" --> loop
  loop -. "delayed retries" .-> main
  loop -- "starts" --> anim
  loop -- "posix_spawn" --> signals
  loop -- "requests" --> dconn
  anim -- "swap proxies out" --> dconn
  dconn -- "Space create, destroy, move" --> dmain
  dconn -- "wakes" --> dworker
  dmain -- "frame wake-ups" --> dworker
```

Every solid arrow into the event loop is an event posted to its queue.

### Daemon

| Thread | Started by | Runs | Writes |
| --- | --- | --- | --- |
| Main | `main` → `[NSApp run]` | Carbon process events (`process_handler`), NSWorkspace and distributed notifications and KVO (`workspace.m`), AX observers per application and for Dock (`application.c`, `mission_control.c`), the mouse event tap (`mouse_handler.c`), display reconfiguration (`display.c`), SkyLight connection notifications (`mission_control.c` `connection_handler`), retries dispatched to the main queue. | The process table (`g_process_manager`), `mouse_state` click flags, and the atomic flags listed below. |
| Event loop | `event_loop_begin` | Every event handler and daemon command, one at a time (`event_loop_run`). Signals are spawned at the end of each event (`event_signal_flush`). | All window, Space, display, view and rule state; all navigation state; the SA requests of commands and navigation. |
| Message loop | `message_loop_begin` | `accept` on the daemon socket; grouping of `space --navigate focus next/prev` requests (`space_navigation_accept`). | `g_space_navigation_queue` (mutex). |
| Global queues | `dispatch_after`, `dispatch_source` | Navigation wake-ups, deferred focus and capture deadlines (which post events), the snapshot overlay's alpha timer and its cancel handler, ScreenCaptureKit completion. | Snapshot state under `space_snapshot_lock`; capture bookkeeping under its own mutex. |
| Animation | `window_manager_animate_window_list` | Window animations: proxy windows built on short-lived threads, frames on a CVDisplayLink thread, which also asks Dock to swap proxies back. | Animation contexts and `window_animations_table` under `window_animations_lock`. |

Startup order (`src/yabai.c`): event loop thread, then the workspace, process,
display and mouse managers, the SkyLight notifications, the window and Space
managers, the message loop, and finally the configuration file and the main run
loop. Main-thread callbacks cannot fire before `[NSApp run]`, so the managers
are complete before the first event; the first commands can arrive as soon as
the message loop starts.

Main-thread callbacks post events and otherwise write only:

- the process table and each process's activation policy;
- the mouse tap's click flags;
- atomic values the event loop reads: the process `terminated` flag, the window
  focus last observed, the trackpad gesture in progress and when the last one
  ended, and the time of the last Command-Tab.

In the other direction, the tap reads the mouse modifier atomically, and every
thread reads `g_verbose` that way. This rests on a source audit and on a live
run under ThreadSanitizer, with window animations, Desktop changes, Mission
Control and two displays. It reported no race here, and one between window
animations, since fixed.

`window_animations_lock` guards what animation threads share with the event
loop: the animation table, each animation's `skip` and the proxy of an animation
still in the table. It is never held across a request to Dock, which can take up
to a second, or to JankyBorders, which is given up after 100 ms for each message
its full queue does not accept. When an animation cannot be set up, its windows
go straight to their frames.

### Dock Payload

| Thread | Runs |
| --- | --- |
| Payload connection thread | Accepts one daemon connection at a time and handles its message (`handle_connection` in `payload.m`). |
| Fade worker | One sleeping worker that writes window-fade frames and watches their deadlines (`window_fade_worker.c`). |
| Dock main thread | Display links, one per display, created on Dock's main queue; they wake the worker (`window_fade_display.m`). |

Fade state is guarded by `window_fade_lock`; display callbacks only try the
lock, so Dock's main thread never waits for the worker.

The event loop and the animation threads both send requests, so two connections
can reach Dock in either order, but the payload handles one complete request at
a time and no handler uses state left by another. Memory safety therefore needs
no cross-thread ordering. What a proxy swap racing a Space switch looks like on
screen has not been checked.

## Events

Producers post with `event_loop_post`, which copies the event into a ring under
a mutex (`event_queue.c`) and wakes the consumer with a dispatch semaphore
private to the process: a named semaphore lives in a namespace every local
account shares. A full ring doubles, with a warning, so an event loop that falls
behind costs memory rather than events. Reusing slots would overwrite unread
events, and dropping one would leak what it carries or leave a client waiting.
Only when the ring cannot grow is an event dropped; what it carries is then
released and a daemon client is answered. A mouse move replaces the move queued
right before it and adds no wake-up.

The 43 event types (`src/events/event_loop.h`) come from:

| Producer | Events |
| --- | --- |
| Carbon process events (main) | `APPLICATION_LAUNCHED`, `APPLICATION_TERMINATED`, `APPLICATION_FRONT_SWITCHED` |
| NSWorkspace, KVO and distributed notifications (main) | `APPLICATION_LAUNCHED` (once launch finishes), `APPLICATION_VISIBLE/HIDDEN`, `SPACE_CHANGED`, `DISPLAY_CHANGED`, `SYSTEM_WOKE`, `DOCK_DID_RESTART`, `DOCK_DID_CHANGE_PREF`, `MENU_BAR_HIDDEN_CHANGED` |
| AX observers of applications (main) | `WINDOW_CREATED/DESTROYED/FOCUSED/MOVED/RESIZED/MINIMIZED/DEMINIMIZED/TITLE_CHANGED`, `MENU_OPENED/CLOSED` |
| AX observer of Dock (main) | `MISSION_CONTROL_SHOW_ALL_WINDOWS/SHOW_FRONT_WINDOWS/SHOW_DESKTOP`, `MISSION_CONTROL_EXIT` |
| SkyLight notifications (main) | `SLS_WINDOW_ORDERED/DESTROYED`, `SLS_SPACE_CREATED/DESTROYED`, `MISSION_CONTROL_ENTER` (on macOS 11 at once; on macOS 27 at 100, 200 and 400 ms after the last notification, which Space changes send too, so the handler first looks for Mission Control's window) |
| Display reconfiguration (main) | `DISPLAY_ADDED/REMOVED/MOVED/RESIZED` |
| Mouse tap (main) | `MOUSE_DOWN/UP/DRAGGED/MOVED` (moves only with `focus_follows_mouse`) |
| Message loop | `DAEMON_MESSAGE` |
| Navigation timers (global queues) | `SPACE_NAVIGATION_FOCUS`, `SPACE_NAVIGATION_DISPATCH`, and `SPACE_NAVIGATION_CAPTURED` at a capture's deadline |
| ScreenCaptureKit completion | `SPACE_NAVIGATION_CAPTURED` |
| Handlers themselves | Directly: `APPLICATION_FRONT_SWITCHED` and `WINDOW_FOCUSED` that arrived before their application or window was known, and on macOS 27, where Mission Control has a Space of its own, `MISSION_CONTROL_SHOW_ALL_WINDOWS` and `MISSION_CONTROL_EXIT` as that Space comes and goes. Through the main queue: `APPLICATION_LAUNCHED` retries (after 100 ms, doubling up to 6.4 s when Accessibility keeps failing), `MISSION_CONTROL_CHECK_FOR_EXIT` every 100 ms while Mission Control is open, then `MISSION_CONTROL_EXIT`. |

Ordering is FIFO; a merged mouse move keeps the place of the one it replaced.
Object lifetimes follow two rules:

- Events about a window carry its window id, never the `struct window`: AX
  observers are registered with the id, and each handler looks the window up and
  ignores an id that is gone. The event loop can free a window while a callback
  for it is running.
- The main thread posts `APPLICATION_TERMINATED` after every earlier event about
  that process, and only that handler drops it. Its memory is freed on the main
  thread, where a KVO notification about it may still be running.

Handlers taking more than 10 ms emit a signpost (category `events`,
`event_loop_trace.c`).

## State and Ownership

| State | Defined in | Thread that owns it | Other access |
| --- | --- | --- | --- |
| `g_window_manager` (windows, applications, focus, opacity, animation settings) | `windows/window_manager/tables.c` | Startup initializes; event loop writes | Animation threads read their own contexts; `window_animations_table` is locked. |
| `g_space_manager`, views and their BSP trees | `spaces/space_manager/state.c` | Startup initializes; event loop writes | None. |
| `g_display_manager` | `displays/display_manager.c` | Startup initializes; event loop writes | The display reconfiguration callback only posts. |
| `g_process_manager.process` (table) | `applications/process_manager.c` | Main thread | The event loop receives `struct process *` through events; main-queue retries look processes up on the main thread. |
| `g_process_manager` frontmost-process and switch fields | `applications/process_manager.c` | Event loop | Main-thread process callbacks use the process table, not these fields. |
| `g_mouse_state` | `events/mouse_handler.c` | Settings: event loop; click flags: main-thread tap | The tap reads the configured `modifier` atomically. Drag and focus state belongs to the event loop. |
| `g_event_loop` and its queue | `events/event_loop.c` | Startup initializes; event loop consumes | Main, message and global-queue producers add events under the queue mutex. |
| `g_signal_event`, `g_signal_storage` | `events/event_signal.c` | Event loop | Subscriptions, pending actions and their memory. A signal that does not fit is dropped with a warning. |
| `g_workspace_context` | `events/workspace.m` | Main-thread startup | Event handlers and process management use it to observe or unobserve applications. |
| `g_mission_control_mode` | `events/mission_control.c` | Event loop | Main-thread callbacks only post Mission Control events. |
| `g_cv_host_clock_frequency` | `windows/window_manager/animation.c` | Startup | Animation threads and event-loop window operations read it. |
| `g_layer_*_window_level` | `windows/window/identity.c` | Startup | Read only. |
| `g_bs_port` | `windows/window_manager/animation.c` | Startup | Read only. |
| `g_connection` and the SkyLight functions looked up by name | `misc/extern.c` | Startup | Read only. |
| `g_macos_capabilities` | `events/workspace.m` | Startup | Read only, through `macos_has`. |
| `g_temp_storage` | `misc/ts.c` | Event loop, reset after each event | Allocation is atomic. |
| `g_event_bytes` | `windows/window_manager/focus.c` | Startup allocates; event loop writes | Window-focus operations reuse this buffer. |
| `g_sa_socket_file` | `sa/sa_request.c` | Startup and scripting-addition load | Event-loop commands and animation threads read it. |
| `g_socket_file`, `g_config_file`, `g_lock_file` | `yabai.c`, private | Startup/client option parsing | Used during initialization and command acceptance. |
| `g_verbose` | `misc/log.c` | Option parsing and the config command | Other threads load it atomically. |
| `g_space_navigation_queue` | `navigation/admission.c`, private | Message loop and event loop | Mutex. |
| `g_space_navigation_schedule`, `_focus`, `_spaces`, `space_navigation_anchor` | `navigation/schedule.c`, `activation.c`, `topology.c`, `step.c`, private | Event loop | Timers only post events. |
| Snapshot (`space_snapshot_active`, recent Spaces) | `effects/snapshot.m`, private | Event loop creates and cancels | Alpha timer on a global queue, under `space_snapshot_lock`; the timer's cancel handler frees the snapshot without the lock. |
| Capture bookkeeping (`space_snapshot_captures`) | `effects/snapshot_capture.m`, private | Event loop begins | ScreenCaptureKit completion ends it; own mutex, reference-counted capture. |
| Capture a step waits for (`space_snapshot_pending`, `space_navigation_flight`) | `effects/snapshot.m`, `navigation/step.c`, private | Event loop | ScreenCaptureKit completion and the deadline timer only post `SPACE_NAVIGATION_CAPTURED`; the image is handed over through the capture's semaphore. |
| Observed focus (`__pending_window_focus`, `__pending_window_focus_id`) | `events/event_loop.c` | Main-thread AX callback and navigation write; event loop consumes | Atomic. |
| Gesture and Command-Tab state (`__pending_gesture`, `__last_gesture_time`, `__last_cmd_tab_time`) | `events/event_loop.c` | Main thread | The event loop reads them atomically. |

## Upstream Subsystems

- **Processes and applications** (`applications/process_manager.c`,
  `applications/application.c`, `events/workspace.m`): which applications exist,
  their AX observers and launch state.
- **Windows** (`windows/window/` for observation, Space membership,
  serialization, attributes, properties, identity and lifecycle;
  `windows/rule.c`; `windows/window_manager/` by concern): the window and
  application tables, queries, rules, frames, animations with their
  JankyBorders notifications, opacity and layers, lookups, focus, window
  commands, the scratchpad, and keeping views in step with Space and display
  changes (`spaces.c`).
- **Spaces and views** (`spaces/space.c`, `spaces/space_manager/` for views,
  labels, layout, selectors, window moves, operations and state; `spaces/view/`
  for feedback, geometry, nodes, directional lookup, operations and lifecycle):
  Desktop queries through SkyLight, one view (layout and BSP tree) per Space,
  Space commands through the payload.
- **Displays** (`displays/display.c`, `displays/display_manager.c`).
- **Commands** (`ipc/`): the parser (`message.c`), one file per domain in
  `commands/`, and the socket's accept thread and dispatch (`message_loop.c`).
- **Events** (`events/`): the event loop and its queue, handlers in `handlers/`,
  signals (`event_signal.c`), the mouse (`mouse_handler.c`: modifier drags,
  drops and focus follows mouse), Mission Control (`mission_control.c`) and
  NSWorkspace notifications (`workspace.m`).
- **Scripting addition** (`sa/`, `osax/`): install, load, and one request
  function per Dock operation.

## Fork Subsystems

A paced crossfade step, from the request to the fade:

```mermaid
sequenceDiagram
  participant C as Client
  participant A as Accept thread
  participant L as Event loop
  participant S as ScreenCaptureKit
  participant D as Dock payload

  C->>A: space --navigate focus next
  alt joins a request already waiting
    A-->>C: success, nothing posted
  else
    A->>L: DAEMON_MESSAGE
    L->>L: parse, queue, plan the step
    L->>S: request the capture
    L-->>C: reply
    Note over L,S: other events run, no other step starts
    S-->>L: SPACE_NAVIGATION_CAPTURED, or the 150 ms deadline
    L->>L: draw and show the overlay, two refreshes
    L->>D: focus the Space
    D-->>L: connection closed
    L->>L: start the fade, activate the window
  end
```

A veil, a window fade or a plain switch captures nothing: when due at once, the
step runs to its end before the reply. Only the last queued step activates.

The modules, in the order a request travels:

1. **Admission** (`navigation/admission.c`, message loop): recognizes
   `focus next|prev` from the raw bytes, groups requests that arrive while one
   waits, tells repeats (under 75 ms) from presses, answers joined requests at
   once.
2. **Command** (`navigation/command.c`, event loop): parses the request, takes
   one snapshot of the Desktops, claims the group's steps and queues.
3. **Schedule** (`navigation/schedule.c`, event loop, pure logic with injected
   clock and executor): bounded queue, rhythm, effect and activation waits,
   overflow jumps, which step activates or settles.
4. **Step** (`navigation/step.c`, event loop): plans (destination, window,
   raise), prepares the effect, asks Dock to switch, starts the effect,
   activates. A queued crossfade step returns after requesting its capture;
   `SPACE_NAVIGATION_CAPTURED`, from the capture's callback or its 150 ms
   deadline, switches and activates, and the schedule starts nothing else
   meanwhile. The split exists so the event loop does not wait for
   ScreenCaptureKit.
5. **Activation** (`navigation/activation.c`, `events/window_focus_events.c`):
   focus without the upstream 40 ms sleep, raise for applications with windows
   on other displays, the observed focus that spares an AX query.
6. **Topology** (`navigation/topology.c`): one WindowServer snapshot per request
   answers order, display, visibility and type.

Effects:

- **Snapshot crossfade and veil** (`effects/snapshot*.m`): the capture
  (`snapshot_capture.m`), the owned overlay window in an auxiliary Space
  (`snapshot_surface.m`), its alpha timer and cancellation (`snapshot.m`).
- **Window fade** (`effects/window_fade.c`, `sa/sa_request.c`, payload
  `window_fade*.c`): the per-window fade and the opacity policy.
- **Display facts** (`effects/display.m`): refresh interval, Reduce Motion,
  Reduce Transparency and memory pressure.

Diagnostics: signposts in subsystem `com.lcs.yabai`, categories `navigation`,
`events` and `effects`.

## Allocation Failures

The daemon stops with a message when its tables or buffers cannot grow, or a
view or a split node cannot be allocated: no caller can recover from a
half-updated container or tree. Objects outside these structures (processes,
applications, windows) report the failure to their caller, which skips the
object.

## Known Limits

- **One event loop.** Everything runs on one thread, and some calls wait for
  other processes: on a Space change the daemon revalidates windows and sets
  frames over AX, activation waits for WindowServer, Dock may take up to one
  second. A paced crossfade does not wait for its capture, but drawing the image
  and two refreshes remain, with the switch and the activation; with pacing off
  it also waits for the capture (up to 150 ms). A veil waits for three
  refreshes, and for about 130 ms when it is blurred.
- **Revalidation on a Space change** (`window_manager/spaces.c`) lists the
  Space's windows, reconciles the BSP view and flushes visible frames with AX.
  Deferring or batching it can change tiling order and focus timing, so it
  should not move off this path until signposts show, per first visit, which
  work can safely move; see [performance](Performance.md#open-work).
- **Privacy permissions follow the binary.** Grants of a bare executable follow
  its path: a build run from a new path is asked again and has no crossfade
  until restart. Install at a stable, signed path.
- **Animations and navigation** both send Dock requests; visible ordering during
  an overlap is unverified.

## Upstream Integration

`master` mirrors [asmvik/yabai](https://github.com/asmvik/yabai). Its changes
are not merged wholesale: commits by yabai's author are reviewed and ported when
they add something the fork lacks, which leaves the fork free to reorganize
upstream files. Every Monday the `sync-upstream` workflow fast-forwards `master`
and lists the author's new commits, oldest first, in the open issue labelled
`upstream` (creating it when none is open); close the issue once every commit is
handled. Commits by other contributors are not reported.
