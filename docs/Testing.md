# Testing

Run from the repository root on macOS with CMake 3.25 or newer, Ninja and
the Xcode command-line tools installed. Builds stay under `build/<preset>`.

```sh
cmake --preset debug
cmake --build --preset debug --parallel
ctest --preset debug
```

The `Makefile` shortens these commands: `make test` does the same, `make test
PRESET=release` uses another preset, `make check` runs the local gates, and
`make help` lists the rest.

`release` uses the same tests with an optimized build. Pass
`-DYABAI_LINK_COMPILE_COMMANDS=OFF` when configuring to avoid changing the
editor's root `compile_commands.json` symlink.

clangd reads that link, so configure once before opening the editor. Sources
that another file includes get an entry with everything that file has before
them; include such a fragment as a `.c` or `.m` file, not as a header. After
moving the checkout, run `cmake --fresh --preset debug`: CMake refuses a build
directory configured elsewhere, and the link would keep naming the old paths.

## Build Layout and Warnings

The top-level `CMakeLists.txt` builds the payload, loader, `yabai` and
`yabai-msg`. Tests and fuzz targets are defined in `tests/CMakeLists.txt` and
land in `build/<preset>/tests` and `build/<preset>/fuzz`; the scripting-addition
tools are defined in `tools/CMakeLists.txt` and land in `build/<preset>/tools`.
`BUILD_TESTING=OFF` skips the tests, `YABAI_BUILD_TOOLS=OFF` the tools. Shared
policy lives in `cmake/YabaiTargets.cmake` as INTERFACE targets that each
target links: warnings, sanitizers and framework lists.

Every target links `yabai_warnings`, which compiles it with `-Wall -Wextra`.
`YABAI_WARNINGS_AS_ERRORS`, on in every preset and in CI, makes the warnings
errors. The tests leave out `-Wunused-parameter`: a replacement takes the
parameters of the function it stands for, used or not.

## CTest and Sanitizers

`ctest --preset <preset>` runs every test below. None runs the daemon or changes
a Desktop.

### Core

- `yabai_tests` runs the core's unit tests, linked with the daemon's units (see
  [Production Units in the Tests](#production-units-in-the-tests)). A single case
  runs with `build/debug/tests/yabai_tests <test-name>`; CTest runs all of them.
  They cover:
  - synthetic views: BSP insertion and removal, geometry, rotation, mirroring,
    balancing, equalizing, traversal and directional lookup; the Space layout
    commands with fixed display geometry; window rules and managed-window
    relations;
  - NUL-separated requests: dispatch and replies in all seven command domains,
    state changes in the mutating ones, navigation arguments;
  - the daemon socket: bounds on reading a request and writing its reply against
    a client that sends nothing, trickles, hangs up or never reads; the reply
    that says why a request was refused, including past 128 waiting connections
    and when the event queue is full; and the client code shared by `yabai -m`
    and `yabai-msg` against a fake daemon;
  - the payload side: opacity-policy protocol, request size, handshake parsing,
    refusal of an unauthenticated listener, the overall handshake deadline, a
    failing install signer, a malformed `SUDO_UID` and a console without a user;
  - signals: dispatch, storage bounds, socket lifetime, isolated event
    variables, retained standard output and error, and that an action answers
    for its own privacy permissions (the tests run harmless local shell
    actions);
  - values and names: decimal settings, refusal of negative or non-finite
    durations, ratios, positions, sizes and grids, JSON escaping of labels and
    scratchpad names, release of a repeated rule or signal key (memory measured
    only without sanitizers), a configuration path with spaces and shell
    characters;
  - pattern cost estimates, a private event-loop semaphore, application and
    window observation.

### Navigation and Effects

- `navigation_tests` checks the fork's [space navigation](Navigation.md)
  implementation with simulated OS calls, including rapid repeats, failure
  restoration, the starting Desktop of relative navigation, the raise for
  applications with windows on two displays, the focus a burst's last step
  gives a Desktop it finds current, and a queued crossfade that switches when
  its capture's event comes: with or without the image, stopped by a
  cancellation, a click, Mission Control or a display animation, abandoned by
  another command, or with its window gone. It also runs steps with
  `navigation_effect` off, a crossfade under memory pressure with each
  `navigation_pressure_fallback`, and a veil over a Desktop without windows;
  numeric arguments are also covered by `yabai_tests`.
- `navigation_spaces_tests` reads a constructed Desktop snapshot: mission-control
  order across displays, visibility, fullscreen type, the Desktops visible on
  other displays, the fallback to WindowServer for unknown or unreadable data and
  the window numbers the cross-display raise check reads.
- `navigation_focus_tests` checks the deferred focus between two windows of one
  application: the event sequence and its 10 ms spacing, and cancellation by a
  newer navigation, another command or a focus change; and both raise paths.
- `navigation_schedule_tests` runs the pacing queue on a simulated clock: the
  rhythm, the burst and held-key blend durations, the wait for an activation
  and its confirmation, key repeats, reversals, Desktop numbers, the four-switch
  limit with its jumps and replacement (every press reaching the destination),
  which step settles a Desktop, refused requests, clicks, other commands,
  failed steps, early wakes, and a step that waits for its capture: nothing
  else starts meanwhile, and a late report after a cancellation changes
  nothing.
- `navigation_captured_schedule_tests` connects the asynchronous step to the
  schedule: clicks, superseded captures, late callbacks, destination and focus
  decisions.
- `navigation_ingress_tests` uses the real socket admission, token and selector
  parser, command and schedule with simulated host services: numeric and mixed
  bursts, wrapping, duplicate targets, invalid input, rejected queues,
  cancellation, the `veil` effect, and a request without an effect taking the
  settings in force when it was read.
- `navigation_snapshot_tests` checks the crossfade and veil, see
  [snapshot tests](#snapshot-tests).
- `navigation_queue_tests` checks how relative requests are recognized and
  merged while one waits: repeats, separate presses, directions, interleaved
  queries, allocation failure and concurrent admission/consumption.
- `focus_tests` exercises production focus-event handling with simulated OS
  calls: reuse of pending observations, stale activations, invalid/hidden or
  minimized windows, and the normal AX fallback, including no focused window.
- `fade_tests` checks the production [opacity engine](Effects.md) with simulated
  SkyLight calls, including timing, focus ownership, shared navigation epochs,
  display cadence/cancellation, failure restoration and concurrent requests.

### Events and Window Animations

- `event_queue_tests` checks the event loop's queue: order when events wrap
  around the ring's end, growth, merged mouse moves, allocation failure and
  concurrent producers.
- `mission_control_tests` checks Mission Control detection on macOS 27 by the
  window WindowManager keeps on screen, and how its end is noticed;
  `mission_control_layout_tests` checks the layout correction that follows, on
  visible and hidden Spaces.
- `space_event_tests` checks the Space notification handlers, including Mission
  Control detection on macOS 27.
- `macos_capabilities_tests` checks the capabilities of every macOS version
  (`src/events/macos_capabilities.h`), of an unsupported one, and that the set
  one translation unit writes is read by the others.
- `animation_tests` runs window animations with SkyLight, Dock, JankyBorders and
  the display link simulated: no request to Dock or JankyBorders holds the
  animation lock, a JankyBorders that stops reading delays an animation by a
  bounded time and leaks nothing, a replaced animation races with nothing (run
  under `thread-sanitize`), and a failed setup moves the windows directly.

### Sockets, Payload and Loader

- `socket_identity_tests` runs the daemon's peer check against real
  processes: `nc` connected to a socket of the test passes `anchor apple` in
  full once, and a second `nc` passes from the cache of trusted code; another
  user, another requirement and the test itself, which fails the requirement,
  are refused and never cached. It prints the time of a full and a cached
  check.
- `payload_tests` compiles the payload with SkyLight stubbed and checks what
  a request can do to it: a reply to a daemon that has already closed raises
  no `SIGPIPE`, a slow request and a fragmented header obey the one-second
  whole-request deadline, the pattern search reads nothing past its bound,
  the window scale handler refuses non-finite and unrepresentable bounds,
  and a truncated proxy swap never begins a transaction.
- `loader_tests` runs the production loader against mocked Mach operations.
  It covers a missing sentinel, success, an early write failure and arm64
  thread-conversion cleanup without opening a Dock task port.

### Repository Checks

- `area_headers` compiles each daemon area header alone
  (`tools/check-area-headers.py`) to catch a header that relies on what its
  includer happened to include first.
- `yabai_msg_frameworks` checks that `yabai-msg` links no framework.
- `osax_patterns` checks the payload's lookups against the local Dock binary
  on Apple Silicon when `YABAI_BUILD_TOOLS=ON` (the default). It inspects the
  binary without loading a payload; see [Scripting addition](OSAX.md).

### Sanitizers

The `sanitize` preset instruments yabai and its unit tests with ASan and UBSan;
`thread-sanitize` uses TSan and UBSan instead. Run them separately.

```sh
cmake --preset sanitize
cmake --build --preset sanitize --parallel
ctest --preset sanitize
```

The sanitizer presets do not instrument the payload or loader injected into
Dock. The standalone fade and payload tests, which compile its sources, are
instrumented; run the fade test's race check with
`cmake --build --preset thread-sanitize --target fade_tests` and
`ctest --preset thread-sanitize -R fade_tests` after configuring that preset.
Passing these checks does not verify live space or window operations.

CI runs the `sanitize` preset in full, and under ThreadSanitizer
`event_queue_tests`, `fade_tests`, `navigation_queue_tests`,
`navigation_schedule_tests`, `navigation_snapshot_tests` and `animation_tests`.

The optional display-link probe uses real AppKit callbacks with simulated
alpha writes; it creates no windows and does not touch the running daemon:

```sh
clang -fsanitize=thread -g tests/fade/display.m \
  -framework AppKit -framework QuartzCore -o build/fade-display-probe
build/fade-display-probe
```

Run it from an active desktop session on macOS 14+. It checks callback delivery,
idle link disposal and recovery with its main run loop stalled. It does not
measure rendered frames or validate execution inside Dock.

## Production Units in the Tests

`yabai_tests` and `fuzz_daemon_message` link the units of `YABAI_DAEMON_UNITS`,
the list `yabai` itself is built from. No production source has a branch for the
tests. Each file in `tests/src/units/` compiles one unit and exports the static
functions and state the tests reach, declared in `tests/src/units.h` under a
`unit_` prefix; a unit without such a file is linked as it is.

What a test must not reach is replaced when the test executable is linked, for
the whole executable:

- a system function by defining it in the tests, since the linker prefers the
  executable's own definition to a library's; `TEST_SYSTEM(name)` calls the
  system's one for any other caller;
- a function of the daemon by marking it `#pragma weak` in the unit's file under
  `tests/src/units/` and defining it in the tests. Inside its own unit too, calls
  then go to the test's definition.

## Signposts

The daemon and the payload emit signposts in subsystem `com.lcs.yabai`:
category `navigation` for requests, steps (with how late each ran after it
could), activations and the focus that confirms them; category `events` for
every daemon event handled in more than 10 ms, which delays everything queued
behind it; category `focus` for every focused window yabai could not find, with
the reason: the front application or its window is not tracked, Accessibility
returned an error (its code is the value), or the window has no id; category
`effects` for the daemon's snapshots (capture and preparation time, or why none
was used), and every fade frame the payload writes.
Record them with Instruments' os_signpost instrument, for example by adding it
to the Animation Hitches template, to see them against WindowServer's frames.
The unified log keeps them as well, for a few minutes depending on how much
else it records, so they can be read shortly afterwards:

```sh
/usr/bin/log show --last 5m --signpost --style compact \
    --predicate 'subsystem == "com.lcs.yabai"'
```

In zsh, a bare `log` is a builtin, hence the full path.

## Live Navigation Tests

`tools/live` drives the installed daemon through its socket, as skhd does, so
it changes the Desktop and focus on screen. Each tool
waits for five seconds without keys or clicks, stops at the next one, and
restores the Desktop and window it started from. Its helpers `space_poll` and
`ax_focused` are built with the other tools into `build/<preset>/tools`
(`YABAI_TOOLS` overrides the directory).
They use the daemon's private socket, or the upstream `/tmp` socket when that
does not exist.
For a signed daemon that enforces its designated requirement, set
`YABAI_LIVE_CLIENT=binary` so the harness sends requests through the signed
`/opt/yabai/bin/yabai -m` client. `YABAI_LIVE_BINARY` overrides that path.
Launching a process per request adds client overhead to timing measurements.

An unsigned local daemon/payload pair can be compiled explicitly with
`cmake --preset debug -DYABAI_ALLOW_UNSIGNED_LOCAL=ON`. The default build rejects
unsigned socket peers.
Never use the local option for a release; it applies to both socket servers.
Installing a build or running `sudo yabai --load-sa` can restart Dock (see
[scripting addition](OSAX.md)); it is a manual step, never automated. Restore
the installed signed payload and daemon after a local smoke run.

```sh
python3 tools/live/burst.py 2 0.25 taps 5 100 -- held 1500 -- reverse 3 100 -- back 4 2 100
python3 tools/live/focus_reverse.py 10 100 2
```

`burst.py` prints one JSON line per scenario: when each request was sent,
every change of the active Space, where navigation ended against where it
should have, and whether the focused window belongs there. `next` and `prev`
cycle through the Desktops of every display. A scenario whose start Desktop
never became active reports `setup_ok: false`: an application that makes its
window on another display key, as Chromium does, can keep that display active.
`back` overshoots and takes steps back while they are still queued, which
leaves the Desktop reached to take focus once the presses stop. Presses under
400 ms apart make a quick burst, which switches without effects; `taps 5 450`
measures crossfade steps.
`focus_reverse.py` repeats three `next` and three `prev` and checks the Desktop
and focus they end on.

## Presented Bar Frames

The opt-in probe records the display's presented frames with existing Screen
Recording permission. Build it locally:

```sh
xcrun clang -fobjc-arc -O2 tools/effects/frame_capture.m \
  -framework Foundation -framework ScreenCaptureKit -framework CoreMedia \
  -framework CoreVideo -framework CoreGraphics -framework ImageIO \
  -o build/tools/effects-frame-capture
```

The check switches Desktops on screen. Choose two existing ordinary Desktops on
the same display (here 9 and 10); `--yabai PATH` selects the client:

```sh
python3 tools/effects/check_bar.py 9 10 \
  --capture build/tools/effects-frame-capture \
  --output build/bar-regression --effects crossfade none
```

The tool waits for five seconds without keys or clicks, aborts on new input,
and restores and verifies the starting Desktop and focused window after a
normal run. On new input it leaves the user's new focus in place. Exit 0
means all bar checks passed, 1 means a luminance excursion exceeded 3/255,
and 2 means the run or restoration failed. It saves frame measurements and
JSON results locally. `--images` also saves PNGs for inspection and adds
capture work; do not use that mode to benchmark frame timing.

The check looks at the top 40 logical points, the height of the status bar it
was written for. Its endpoint-based luminance check catches a bar that disappears
during the transition, but cannot establish Finder icon visibility, focus
correctness throughout a burst, smooth motion or CPU/GPU performance.
Notifications and changing bar content can affect the score; inspect images when
the result is ambiguous.

### Desktop Icons and the Isolated Renderer

For empty Desktops with identical wallpaper and icons, add `--images
--static-desktop` (requires Pillow). The check uses a fixed mask of bright
baseline pixels below the bar and rejects a loss over 5/255, or a full-Desktop
luminance excursion over 3/255. It catches disappearance and alignment errors;
it is not a perceptual quality score and must not be applied to changing content.

To exercise the production snapshot renderer without installing a daemon:

```sh
xcrun clang -fno-objc-arc -O2 tools/effects/snapshot_probe.m \
  -framework Cocoa -framework Carbon -framework CoreGraphics \
  -framework ScreenCaptureKit -framework QuartzCore \
  -F/System/Library/PrivateFrameworks -framework SkyLight \
  -o build/tools/snapshot-crossfade
python3 tools/effects/check_bar.py 2 1 \
  --capture build/tools/effects-frame-capture \
  --snapshot-probe build/tools/snapshot-crossfade --effects snapshot \
  --output build/snapshot-check --images --static-desktop
```

Choose indexes from the current topology. `--snapshot-warm` adds three
prepare/cancel samples before the measured switch. A probe exits unsuccessfully
if it only fell back without animating. Its capture permission and process
lifecycle differ from the signed daemon, so passing this probe does not certify
installed integration, rapid queued navigation or keyboard focus.

Bar visibility alone does **not** validate a crossfade: it passes while the
destination appears, the outgoing image returns and the transition then
finishes. For a static occupied-to-empty pair with distinct central content,
record without PNG encoding and use the separate progression check:

```sh
python3 tools/effects/check_bar.py 4 1 \
  --capture build/tools/effects-frame-capture --effects crossfade \
  --output build/blend-check --blend
```

Add `--snapshot-probe build/tools/snapshot-crossfade --effects snapshot` to test
the isolated helper. `--snapshot-warm` also exposes prepare/cancel flashes.
`tools/effects/check_blend.py CAPTURE_DIRECTORY` can analyze saved `frames.txt`
and `result.json`. It projects central RGB along the static source-to-target
change, rejecting backward progress or overshoot above 0.08 and fewer than four
intermediate frames. It is a bounded regression check, not an FPS benchmark or
a proof of perceptual smoothness. Changing content and nearly identical endpoints
invalidate this check; empty-to-empty icon visibility needs the separate
`--images --static-desktop` check. PNG capture can hide timing defects by slowing
the recorder, so it must not be used for progression acceptance.

## Snapshot Tests

`navigation_snapshot_tests` runs the real renderer with mocked capture and window
calls and real timers. Debug, ASan/UBSan and TSan cover it; presented frames
still require the live probe and a check of the installed release.

- **Crossfade.** Release at the endpoint, cancellation, failures to create the
  window, its context or the auxiliary Space, a single capture in flight, a
  capture whose callback never comes (and then comes late), the window's colour
  space before drawing, the auxiliary Spaces the daemon recognises as its own,
  and the watchdog.
- **Asynchronous capture.** Callback and deadline reports, tokens, late and
  denied captures, a late request call, cancellation, and retirement by a
  synchronous preparation.
- **Veil.** It needs no capture, so it also runs on macOS before 26:
  - the window has resolution 1.0, is filled with solid black, ordered in at
    alpha 0 and raised to the veil's opacity a refresh later, with no capture
    call;
  - the fade never rises and stays within that opacity;
  - it is released at the endpoint, on a failed switch, on cancellation and when
    the display leaves the target, and no window or Space is left after a failure
    to create, attach or order it;
  - a new veil retires the one showing, and any veil retires a pending capture
    request, whose late callback then does nothing.
- **Blurred veil** (`navigation_veil_blur`), with the blur call and the Reduce
  Transparency query mocked:
  - radius 0 is exactly the plain veil, without a blur call;
  - a radius above 0 asks for that radius, style 1, before the window is ordered
    in at alpha 0, fills at a tint of 0.25, then writes non-decreasing alphas
    ending at exactly 1.0 over at least 100 ms plus the two refreshes; the fade
    after the switch stays within [0, 1];
  - Reduce Transparency gives the plain veil; a refused blur, a failed alpha write
    and a cancellation during the fade-in return false and leave no window or
    Space.
- **Fade curves** (`navigation_fade_curve`). Endpoints, monotony and the point
  where 5% of the change becomes visible, and that an overlay keeps the curve
  configured when it was created.

The settings are covered elsewhere. `yabai_tests` checks get, set and refusal of
`navigation_effect`, `navigation_effect_type`, `navigation_effect_duration`
(`[0,1]`, finite), `navigation_pressure_fallback`, `navigation_fade_curve` and
`navigation_veil_blur` (0 to 100; 101, negatives, fractions, hexadecimal and words
are refused). The ingress tests check that a request without an effect takes the
type and duration in force when it was read, and the queue tests that it merges
like one that names them. `navigation_tests` and the schedule and ingress tests
cover the veil step and the `veil` request.

## Transition Timing

Two tools separate where the time of a transition goes. The headless one never
changes a Desktop: it runs the production capture request and the production
draw into an overlay window that is never ordered in, at several output scales,
interleaved:

```sh
xcrun clang -fno-objc-arc -O2 tools/effects/capture_scale_bench.m \
  -framework Cocoa -framework Carbon -framework CoreGraphics \
  -framework ScreenCaptureKit -framework QuartzCore \
  -F/System/Library/PrivateFrameworks -framework SkyLight \
  -o build/tools/capture-scale-bench
build/tools/capture-scale-bench DISPLAY_ID 10 1 0.75 0.5
```

`tools/effects/transition_timing.py` is live: it switches between two Desktops
of one display whose central content differs and stays static, and measures,
from the request, the first presented frame that visibly changed (5% of the
source-to-destination colour distance) and the frame from which the
destination stays settled. Variants run interleaved and rotate each round:
the installed daemon without effect and with its crossfade, snapshot probes
compiled with the other curve or without the pre-switch wait
(`-DSNAPSHOT_PROBE_CURVE=1 -DSPACE_SNAPSHOT_PRESWITCH_WAIT=0` added to the probe
build above; the probe takes the curve from that macro, since it has no daemon
configuration), and the capture-free veil probe (`tools/effects/veil_probe.m`).
The script's docstring lists the variant syntax. It shares the five-second idle
guard and restoration of the other live tools; announce the run. Probe and
client launches add process start-up to every variant alike, so compare
variants with each other rather than with the daemon's own internal phases.

## Static Analysis

```sh
tools/analyze.sh
python3 tools/check-area-headers.py
```

The script uses Apple clang by default (`CLANG` overrides it). Payload and
loader warnings fail the check on both arm64 and x86_64. The daemon's units are
compared on arm64 with `tools/analyzer-baseline.txt`: paths are normalized, and
a new finding or an increased count fails the check. A finding in a header-only
helper counts once per unit that includes it.

The baseline is empty with Apple clang. Fix a new warning, or state the reason
in the code when the analyzer is wrong: an ownership annotation on the
declaration, or an explicit check. Do not add it to the baseline to pass the
check.

## Fuzzing

The `fuzz` preset requires a clang distribution with libFuzzer, such as
Homebrew LLVM or the Nix clang toolchain; Apple clang does not ship it.
Select both C and Objective-C compilers on the first configure:

```sh
brew install llvm
CC="$(brew --prefix llvm)/bin/clang" \
OBJC="$(brew --prefix llvm)/bin/clang" \
  cmake --preset fuzz -DYABAI_FUZZ_SECONDS=60 \
    -DCMAKE_OSX_SYSROOT="$(xcrun --sdk macosx --show-sdk-path)"
cmake --build --preset fuzz --parallel
ctest --preset fuzz
```

The explicit SDK path also supplies framework headers for the universal
payload and loader when using Homebrew clang. CMake caches the compiler: use
a fresh build directory when switching toolchains. Both targets use
libFuzzer, ASan and UBSan:

- `fuzz_daemon_message`: socket framing, the accept thread's navigation
  request check, tokenization and value parsing, and the `rule` and `signal`
  handlers with their patterns, which only parse and keep their entries.
  Handlers that manipulate the running window manager are excluded, as are
  rules naming a display or Space, which WindowServer resolves.
- `fuzz_payload_message`: request framing and reachable handler parsing with
  SkyLight calls stubbed (`tests/payload/skylight.c`, shared with
  `payload_tests`) and the payload constructor disabled. Dock-dependent
  space handlers return early. Opacity parsing, including focus/batch requests,
  runs with worker/main-queue scheduling disabled and pending fades freed after
  each input. Real threaded/display-link behavior belongs to the fade tests.

Each target runs for `YABAI_FUZZ_SECONDS` (default 30), with a 10-second limit
per input so blocked handlers produce timeout artifacts. CTest's `fuzz` preset
selects only these two tests. Checked-in seeds and regression cases live in
`tests/fuzz/corpus/`; generated inputs go to `build/fuzz/fuzz/corpus/`.
Failure inputs are written under `build/fuzz/fuzz/`. Replay one with its
matching executable, for example:

```sh
build/fuzz/fuzz/fuzz_payload_message build/fuzz/fuzz/crash-<hash>
```

Branch and pull-request CI runs each target for 60 seconds, enforces a
120-second outer limit per test, and uploads failure inputs and the CTest log
on failure. A clean run is a bounded parser check,
not validation of Dock integration, authentication or animation behavior.

## Live Release Checks

Installing a build or loading the payload changes the running system and is done
by hand. After switching to a signed release, verify the `--load-sa` result and
run the checks in step 6 of
[updating for a new macOS release](OSAX.md#updating-for-a-new-macos-release).
On macOS 27 the payload handshake reports attribute bits `0x5D`.
