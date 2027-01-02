# Space Navigation

The fork adds one daemon request for keyboard and status-bar navigation:

```sh
yabai -m space --navigate focus next
yabai -m space --navigate focus next crossfade 0.25
yabai -m space --navigate focus next veil 0.25
yabai -m space --navigate focus prev 0.95 0.1
yabai -m space --navigate focus 3 crossfade 0.25
yabai -m space --navigate step next
yabai -m space --navigate move 3 0.95 0.1
```

The arguments are the action (`focus`, `step` or `move`), a Space selector and,
optionally, the effect and its duration in `[0,1]` seconds. The effect is
`crossfade`, a [crossfade of the display](Effects.md#desktop-crossfade), `veil`,
a [veil over the display](Effects.md#desktop-veil), or the starting opacity in
`(0,1]` of the destination's windows. A zero duration disables it. A request
that names neither takes both from the daemon's settings when it is read, so a
key binding can stay the same while they change.

`step` is `focus` for senders without a key, such as scripts and mouse or
trackpad tools. A `focus next` that follows another within 75 ms, with no key
released since, counts as the repeat of a held key, so that a held key stops
with its release; from a script, steps can be lost that way. Every `step next`
counts.

## Effect Settings

| Setting | Values | Default | Applies to |
| --- | --- | --- | --- |
| `navigation_effect` | `on`, `off` | `on` | every step: `off` shows no effect, whatever the request named, and still switches |
| `navigation_effect_type` | `crossfade`, `veil` | `crossfade` | requests that name no effect |
| `navigation_effect_duration` | seconds in `[0,1]` | `0.25` | requests that name no effect |
| `navigation_pressure_fallback` | `veil`, `keep`, `none` | `veil` | crossfade steps while macOS reports memory pressure (see [effects](Effects.md#desktop-crossfade)) |
| `navigation_fade_curve` | `smooth`, `ease_out` | `smooth` | how the crossfade and the veil fade out (see [effects](Effects.md#fade-curve)) |
| `navigation_veil_blur` | `0` to `100` | `0` | blur below the veil, at about 130 ms on the event loop (see [effects](Effects.md#veil-background-blur)) |

Each is read and set with `yabai -m config` and lasts until the daemon exits;
the configuration file sets them at start. `navigation_effect` and
`navigation_pressure_fallback` are read when a step starts, so they also reach
steps already queued. The type and duration are taken when a request is read,
the curve and the blur when an overlay is created.

A key binding can therefore send only the action and selector:

```sh
yabai -m space --navigate focus next
yabai -m config navigation_effect off
yabai -m config navigation_effect_type veil
yabai -m config navigation_fade_curve ease_out
```

## Behavior

`next` and `prev` wrap between the first and last Space; other selectors follow
the ordinary Space selectors. `move` sends the focused window to the destination
and follows it. It does not move or reorder the Desktop itself; `space --move`
and `space --display` do that.

The daemon resolves the selector, optionally moves the window, finds the
frontmost eligible window, sets opacity, switches Space and focuses the window
within the daemon, with no shell, `jq` or child clients. The active display is
read from WindowServer. One `SLSCopyManagedDisplaySpaces` reply per request
answers Desktop order, displays, visibility and type; a Desktop it does not know
is asked about individually.

- Navigation never changes `window_opacity_duration` or per-window overrides.
  Custom opacity is preserved, including windows already dimmer than the fade's
  starting value. Hidden, minimized and sticky windows are excluded.
- Only a hidden destination gets an effect. A destination already visible on
  another display is focused without it, as are fullscreen destinations.
- Moving windows into or out of native fullscreen is rejected.
- Selecting the current Space succeeds and preserves focus.
- A window fade is skipped, never the switch, when the previous navigation was
  less than 180 ms earlier.
- The scripting addition must be loaded. A failed Space focus restores dimmed
  windows at once instead of falling back to a gesture. A successful window move
  is not rolled back if the focus that follows fails.
- The `crossfade` renderer runs in the daemon over the ordinary Space-focus
  operation. It requires macOS 26 or later and existing Screen Recording
  permission; without them, or when capture fails, the switch is ordinary. The
  `veil` needs neither.

## Pacing

Requests can arrive faster than a switch completes: a held key repeats every
30 ms, and a busy browser or editor handles an activation hundreds of
milliseconds after it was sent. An activation handled after the user had moved
on brings its Desktop back into view. Navigation therefore runs as steps of one
Desktop from a bounded queue, in the order requested.

### Rhythm and Activation

- A step runs when at least 100 ms have passed since the previous step
  completed, including synchronous focus work. A crossfade or veil also reserves
  its duration from Dock's acknowledgement, so a blend ends before the next one
  starts. This is a time guard, not proof of frame presentation.
- After a step that activated an application, the next one also waits until
  that application reports the window focused, or 150 ms have passed. A focus
  confirmation schedules the next step after its event handler finishes.
- `next` and `prev` count from the Desktop the previous step switched to. Each
  Desktop number is one step; the same number twice in a row queues once.
- Only the last queued step activates an application. The steps before it switch
  and show their effect. When the last step finds its Desktop current already,
  as after a jump over a whole lap or the number of the Desktop already reached,
  it still gives that Desktop's frontmost window focus, unless something emptied
  the queue in between.
- A step that finds more steps queued when it comes to activate (presses that
  arrived while it captured) leaves the activation to the last of them, unless
  it moved a window. A held key's steps, and the first press of a quick burst,
  therefore neither activate an application nor wait for its focus. If opposite
  presses then empty the queue, the Desktop reached takes focus once 150 ms have
  passed without a request, without a switch; a click or another command in that
  time decides the focus instead.

### Effects under Pacing

- A veil step captures nothing, so the schedule never waits for it: it shows the
  veil, waits three display refreshes for it to reach the screen (about 50 ms at
  60 Hz), switches and activates within one run. It otherwise follows the rules
  of a crossfade step: a burst's quick steps, a visible or fullscreen
  destination and a fullscreen source show no veil, and neither does a
  destination without a window to show.
- A step with more queued behind it, and a step a held key repeats, blend in at
  most 125 ms; the last of separate presses keeps the requested duration. The
  first step of a burst keeps it too: it starts before the next press is known,
  and a running blend is never shortened.

### Quick Bursts and the Queue Bound

- An accepted `focus next`, `focus prev` or numeric `focus` request arriving
  within 400 ms of the previous accepted one starts a quick burst: every switch
  queued from then on, the last included, shows no effect, waits only for the
  100 ms rhythm, and ends the blend of the step before. On two 4K displays a
  crossfade step takes 300–460 ms, more than such presses leave between them.
  The bound comes from recorded key presses: 150 of them came 450–600 ms apart
  when meant to look at each Desktop, and 150–350 ms apart in quick runs.
  Numeric requests keep their absolute destinations and do not join relative
  groups, but share the burst clock. The clock uses ingress times, including the
  shortest gap inside a relative group, so event-loop delays do not hide a
  burst. Invalid and refused requests do not change it. A window `move` keeps
  its effect and resets the clock.
- At most four switches wait, which keeps navigation within about 1.5 s of the
  last press on two 4K displays. No press is dropped for that: `next` and `prev`
  steps beyond the four join a jump at the end of the queue, one switch over
  several Desktops; a Desktop number takes the place of the last switch; `next`
  or `prev` after a Desktop number jump on from it. Only a `move`, or a request
  with another effect, can be refused when the queue is full, with
  `navigation queue is full.`

A click after a request, or any other command except queries, empties the queue.
If a valid focus request arrives after a click while the old capture is pending,
it is accepted first; the old capture and queued work are then retired and only
the new request survives. A refused request cannot retire the capture, and late
callbacks cannot revive it. Mission Control, display animation and window moves
keep their cancellation policy. A failed step drops the rest of the queue.

The client is answered once its request is queued, including one merged into a
jump. A step due at once starts first: a crossfade only requests its capture
before the reply, while a veil, a window fade or a plain switch runs to its end.
The reply reports whether the request was accepted, not how its steps ended:
failures go to the debug log and the signposts. `yabai -m config
space_navigation_pacing off` runs each request to its end instead and
reports a failure in the reply; merged relative requests then move several
Desktops in one switch.

Signposts in subsystem `com.lcs.yabai`, category `navigation`, mark each
request, step, activation and the focus that confirms it. Measured step timings
are in [performance](Performance.md#navigation-latency).

## Relative Navigation

`next` and `prev` count from the Desktop the previous navigation switched to,
for up to one second, while that Desktop is still visible. WindowServer's active
display can briefly follow an application to a window it has on another display:
a Chromium browser activated on one display can make its window on the other key,
and counting from that display wraps `next` to the wrong Desktop. A mouse click
or any command except queries ends the anchor, as does the second: the active
display then decides again, so a Desktop chosen by clicking, Command-Tab or
`window --focus` is where counting starts.

### Focus and Raise

When the destination's application has another window visible on a different
display, navigation activates the application on the destination window and
raises it through Accessibility. The raise completes before the next request
runs, so it cannot pull a Desktop back into view.

- An inactive application gets no synthesized click, unlike with
  `window --focus`: a browser busy with the switch can handle the click hundreds
  of milliseconds late, after navigation has moved on, and the click activates it
  again and brings its Desktop back.
- An application that is already active keeps the raise of `window --focus`,
  click included: activation alone does not move its key window, and keyboard
  focus can stay on its window of the Desktop left behind.
- Other applications get the cheaper focus without a raise.

A tiled window's Desktop is the Space of its view, so only floating and
unmanaged windows need WindowServer: one query lists the application's windows on
the Desktops visible on other displays. The decision is made before the switch,
because afterwards each synchronous call waits for about a frame.

Between two windows of the application already active, upstream leaves 40 ms
between deactivating the old window and activating the new one, because some
applications miss a focus change whose events arrive together
([#2694](https://github.com/asmvik/yabai/pull/2694)). The destination window
shows inactive until the activation lands, which reads as a title-bar flash, so
navigation uses 10 ms, the spacing upstream used before. It does not sleep on the
event loop: the activation runs as a later event, dropped if another navigation
or command comes first, or focus moves to another application. Focus moving to
another window of the same application does not drop it: that is usually an
earlier activation handled late, and without the new one its Desktop would come
back into view.

Navigation records the window it focused, so the activation handler that follows
does not ask the busy application for its focused window. A later focus
notification still replaces it.

## Merging Held Keys

A navigation waits on WindowServer and applications for tens of milliseconds,
while a held key repeats every 30 ms. The daemon's accept thread lets a
`focus next|prev` request join the one already waiting in the event queue and
answers it at once, so each uninterrupted group has one waiting request. A
repeat, arriving less than 75 ms after the previous relative request, keeps the
pending step; a separate key press adds one, and the other direction takes one
back.

Each request reaches the daemon through a hotkey daemon, a shell and the client,
whose start varies with load. With a 50 ms bound, repeats sent 30 ms apart
during a switch counted as presses, and a held key went on for two Desktops
after its release. Presses a person makes in a row are at least about 100 ms
apart, but load compresses those gaps too: two presses 100 ms apart can arrive
70 ms apart. A held key is not released between its repeats, so a request after
a key release, up to 150 ms before the previous request (which may have reached
the daemon late), is a press however soon it came. Requests sent without a key,
as by a script, only have the timing.

A group that a repeat starts is marked, and the pacing queue keeps at most one
such step pending, so a held key moves one Desktop per step and stops within one
step of its release, while three quick presses still move three Desktops. Any
other request closes the group, so requests keep their order; later repeats form
a new group even while the closed one still waits, so queries do not disable
merging. A group whose request is refused or dropped before the event loop takes
it is withdrawn. Absolute selectors and `move` are not merged. A merged client's
success acknowledges queuing, not completed navigation.

## Verification Boundaries

The `navigation_*` [tests](Testing.md#ctest-and-sanitizers) run the production
navigation code with simulated OS calls. None establishes visual quality,
application focus behavior or live Dock behavior.
