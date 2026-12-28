# Performance

The figures that support current design decisions, with their conditions. They
are observations of particular workloads, not benchmarks: system load differed
between runs, and command completion is not frame presentation.

Conditions common to the runs: Apple Silicon (where recorded, an M1 Pro with
16 GB). macOS 27.2 is the version recorded for this period; it was not recorded
run by run. Versions below are yabai's.

## How to Measure

Measure client completion, daemon CPU and WindowServer CPU separately. Client
completion includes time in the event queue and waiting for end of reply; it
does not say when a frame reaches the display. CPU percentages are relative to
one core. Keep the same Desktop pair and workload across a comparison, and take a
matched idle control. A request merged into a waiting one is answered at once, so
the median of merged replies is not switch latency.

Signposts, live navigation tools, presented-frame capture and transition timing
are described in [testing](TESTING.md#signposts).

## Signal Dispatch

7.1.25-lcs.5. 16 navigation requests 150 ms apart on one Desktop pair, with one
focus signal (a status-bar hook) enabled and temporarily removed:

| Focus signal | Median completion | Maximum | Daemon CPU seconds |
| --- | ---: | ---: | ---: |
| Enabled | 392 ms | 541 ms | 0.49 |
| Temporarily disabled | 41 ms | 67 ms | 0.03 |
| Restored | 200 ms | 557 ms | 0.44 |

All requests succeeded. This isolates the hook's combined dispatch and action
cost, not the cost of `fork` alone.

That dispatcher forked a copy of the daemon and waited on the action; accepted
client sockets lacked close-on-exec, so an action could keep other pending
requests open after the daemon had answered them. Signals are therefore started
with `posix_spawn` without waiting. `POSIX_SPAWN_CLOEXEC_DEFAULT` closes daemon
descriptors in the child, standard streams are inherited explicitly, and event
variables go through `/usr/bin/env sh -c` without touching the daemon's
environment ([spawn flag documentation](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/man/man3/posix_spawnattr_setflags.3)).

## Focus Events

7.1.25-lcs.7, five-second sample during 24 switches. Event-loop waiting was in the
activation handler's AX focused-window lookup (1,145 of 4,095 samples), the
space-change handler (453) and the explicit 40 ms focus delay (366); signal
dispatch accounted for 32. Sample counts describe this workload, not independent
timings.

Hence: a pending AX focus notification is reused when it names a valid, visible,
non-minimized window of the activated application (otherwise AX is asked); stale
activations deliver their signals but do not query or apply a background
application's focus; space-change events read the active Space from WindowServer
rather than from the foreground application; and navigation
[defers the second half of a same-application focus](NAVIGATION.md#focus-and-raise)
instead of sleeping. The effect of these on live latency was not isolated.

## Navigation Latency

### Why Navigation Runs in the Daemon

Sixteen switches 150 ms apart, measured before the daemon command existed: a
shell script that queried and drove the client took 310 ms median (926 ms
maximum, one failed request) against 25–48 ms median for direct Space-focus
commands, with about 0.95 s of child CPU against 0.19–0.20 s.

### Held Keys and Interleaved Queries

7.1.25-lcs.10, requests sent straight to the daemon socket: 40 relative requests
30 ms apart drained in 238 ms. With four `query --spaces --space` requests
interleaved the same took 7.18 seconds, because a query closed the one group that
merging tracked. Merging therefore tracks ordered groups, so later repeats merge
behind a query without moving across it. The improvement was not measured again
under the same conditions.

### Process Priority

Without a `ProcessType`, launchd throttles an agent's CPU and I/O: every yabai
thread ran at priority 20, against 37 for a hotkey daemon and a status bar. Run
the agent with `ProcessType = Interactive`, as yabai's own service file does.
On the same build (7.1.25-lcs.13), a focus opacity duration of 0 or 0.1 s made
no measurable difference to switch latency or WindowServer CPU.

### Displays and Application Load

7.1.25-lcs.14, with only a terminal and an editor open. GPU is IOAccelerator
utilization sampled every 150 ms:

| Setup | Idle WindowServer / GPU | Isolated median | Burst drain | 40 × 30 ms drain | Burst GPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| Laptop display (120 Hz, 4112×2658) | 5% / 1% | 70 ms | 75 ms | 31 ms | 37% |
| One 4K display, landscape (6016×3384, 60 Hz) | 19% / 26% | 64 ms | 74 ms | 44 ms | 57% |
| One 4K display, rotated (3780×6720, 60 Hz) | 19% / 22% | 64 ms | 99 ms | 18 ms | 58% |
| Both 4K displays | 7% / 1% | 89 ms | 72 ms | 119 ms | 47% |

No setup built a queue. With three more applications open (a browser, a chat
client and a media player) on both displays, burst drain was 153 ms (maximum
304 ms), 40 × 30 ms drain 323 ms and WindowServer 76% of a core during the
burst, while the editor used 147% and the chat client 120%. Two displays alone
did not reproduce the slowdown; applications repainting large backing surfaces
did. Lower-resolution modes were not compared.

### Activation and Focus

7.1.25-lcs.14, with those applications open, the cross-display raise check was a
large share of the request (218 samples, 151 classifying windows); it now
answers from one `SLSCopyManagedDisplaySpaces` reply per request and one window
query, and only for floating and unmanaged windows.

Presses 120 ms apart showed why only the last queued step activates
(7.1.25-lcs.20): an intermediate step activated a browser, later steps ran, and
about 200 ms later Dock switched back to the browser's window on a Desktop no
longer visible.

### Paced Crossfade Steps

7.1.25-lcs.29, M1 Pro with 16 GB and two 4K displays (3008×1692 points,
6016×3384 pixels), `crossfade 0.25`, keyboard and pointer idle:

| Workload | Switches | Result |
| --- | --- | --- |
| 5 presses 100 ms apart | 5, 286–868 ms apart | right Desktop and focus, the last 2.9 s after the last press |
| key held 1.5 s | 5, 199–803 ms apart | last switch 1.0 s after the release |
| 3 `next`, then 3 `prev`, 100 ms apart | 2 | back on the start Desktop, focus right |
| 14 presses 100 ms apart | 12 (a jump at the end) | right Desktop and focus, the last 3.7 s after the last press |
| `focus_reverse.py` | 10 runs | 10/10 on the start Desktop with its window focused |
| 6 `next`, then 4 `prev` | 3 | one Desktop too far: two `prev` sent 70 ms apart counted as a key repeat |

Caveats: that build let ten switches wait, where the current bound is four, and
lacked the rule that a key release makes the next request a press, which
addresses the last row.

Over 78 crossfade steps, the median step took 226 ms from start to Dock's reply
and activation: planning 4 ms, capture 51 ms (p75 66, max 142), waiting for the
event loop 0.1 ms, preparing the image 58 ms (p75 90, max 551), switch and
activation 97 ms (p75 169, max 499). Steps started 234 ms (median) after the
previous one ended, mostly the blend of the step before. A 1 ms daemon sample over
two bursts found the event loop busy 6.2 s of 34: drawing the snapshot 0.86 s (a
memory copy of 20 million pixels), creating its window 0.17 s, the one-frame wait
0.24 s, waiting for Dock 0.97 s, activating applications 0.47 s and reading the
Desktop list for every request 0.46 s. The daemon's footprint was 176 MB,
490 MB at peak.

## Crossfades

The effect is bounded by its capture and draw. Measured on the displays above
(7.1.25-lcs.29):

- A smaller capture does not help: `captureImageInRect` took 48–125 ms for
  6016×3384, and a filtered capture at the nominal 3008×1692 took 92–210 ms. The
  daemon has since moved to `captureScreenshotWithRect`, which this comparison
  did not cover.
- Reusing the overlay window does not help much: drawing into a new window took
  15–46 ms, into a reused one 17–33 ms. The source's pages dominate.
- Drawing in the capture's colour space is what matters, see
  [effects](EFFECTS.md#overlay).

The veil avoids the capture altogether; its timings against the crossfade are in
[effects](EFFECTS.md#desktop-veil).

## Memory

8.0.1, M1 Pro with 16 GB, two 4K displays at 2560×1440 points (5120×2880
pixels), swap holding about 6 GB and the compressor 5–6 GB. Five Desktops held
one window each (two terminals, a chat client, two editor windows). Each run made
30 switches 0.3 or 0.6 s apart; figures are page faults from `top`, 16 KB each:

| Run | All processes | WindowServer | yabai |
| --- | --- | --- | --- |
| Idle, 11 s | 0.6–1.5 GB | 80–210 MB | 0 |
| `space --focus`, Dock's switch without the navigation schedule | 11.9–12.9 GB | 630–660 MB | 7–10 MB |
| `space --navigate`, effects off | 10.4–13.1 GB | 640–830 MB | 6–20 MB |
| Veil | 19.6 GB | 1.1 GB | 0.6 GB |
| Crossfade 0.25 s, pressure fallback `keep` | 24.6 GB | 1.2 GB | 3.8 GB |

Without an effect the daemon faults well under 1 MB per switch, and
`space --navigate` costs what Dock's switch costs. The rest is the applications
that draw their windows again as they come into view: the chat client's and the
editor's renderers 0.6–2 GB each per run, and a menu-bar utility with no window
on those Desktops 1–3 GB. The veil adds its window's backing, one byte per point
and channel, about 20 MB per switch; the crossfade adds the capture and its copy,
about 130 MB per switch in the daemon and 15 MB in WindowServer. Hence the
crossfade becomes the veil under memory pressure by default.

Colour-space conversion also costs memory that is not released: after two hours
with window animations on, an 8.0.1 daemon held 34 blocks of 23–78 MB in
CoreGraphics' colour-converter cache (1.8 GB of address space, 110 MB in swap),
because each animation proxy drew its capture into a window in another colour
space. A probe of the same calls on a 5072×2760 window took 64–73 ms per draw and
kept 54 MB after the image was released; in the capture's colour space, 10–16 ms
and 0.3 MB. Animation proxies and crossfade overlays take the capture's colour
space.

## Client Start-Up

Against an idle 8.0.0-lcs.3 daemon, `yabai -m config debug_output` took 10.6 ms
end to end: about 3.3 ms loading frameworks the client never uses and 2.6 ms of
the daemon checking the new process's signature. `yabai-msg` links no framework
and the daemon caches trusted code. Over 200 interleaved runs, `yabai --version`
started in 6.1 ms (median), `yabai-msg` in 2.1 ms and `/usr/bin/true` in 1.5 ms.
A process whose code already passed is trusted in about 3 microseconds. End-to-end
time against an installed daemon with both changes has not been measured.

## Payload Requests

Every scripting-addition request is a new connection, and the daemon waits for
the payload. A full signature check of the daemon took a median of 0.45 and
0.52 ms in two runs of 200 checks (p90 0.54 and 0.80 ms, up to 12 ms; 8.0.0-lcs.4
daemon). The Space focus of every navigation step, a fade's opacity batches and
every mouse move of a modifier drag would pay it, so the payload caches trusted
code by code-directory hash, a kernel query of about a microsecond. The gain on a
live request has not been measured.

## Open Work

- **First visit to a Space.** A 30-second, 1 ms sample of a 7.1.25-lcs.13 daemon
  covered the first visit to Desktops 2–11 after a service restart. The command
  for Desktop 2 took 323 ms, the next ones 15–111 ms (Desktop 3 72 ms); these are
  command times, not handler or frame times. A `SPACE_CHANGED` window validation
  spent 215 samples waiting for animation proxy threads, with AX frame queries
  and WindowServer calls on the same path, and startup configuration spent 213 in
  window validation and frame setting. An earlier 0.9-second first-visit stall
  did not recur. Isolate each first visit with signposts before batching or
  moving validation, without changing window ordering or tiling.
- **WindowServer CPU peaks.** Intermittent peaks near 90% of a core were reported
  and no measurement establishes that they are gone.
- **Focus delay.** The 40 ms same-application delay is kept upstream for
  compatibility; navigation does not block on it. Check focus correctness, event
  delivery and multi-display behavior when changing focus events.
- **Interpolation.** WindowServer-side opacity interpolation is unproven (see
  [effects](EFFECTS.md#native-compositor-interpolation)). No frame latency or
  rendering quality comparable with a compositor-integrated window manager has
  been established.
