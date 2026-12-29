# Navigation Effects

What `space --navigate` can show while the Desktop changes. The effects are
temporary and separate from ordinary focus opacity; requests and settings are in
[navigation](Navigation.md).

| | [Window fade](#window-fade) | [Crossfade](#desktop-crossfade) | [Veil](#desktop-veil) |
| --- | --- | --- | --- |
| Shows | the destination's windows, fading in | the outgoing display, fading out | black at 0.4 opacity, fading out |
| Drawn by | the Dock payload, on the windows | a window of the daemon | a window of the daemon |
| Needs, besides the scripting addition | nothing | macOS 26, Screen Recording permission | nothing |
| Before Dock switches | one request to Dock | capture, drawing and two refreshes | three refreshes |
| With Reduce Motion | suppressed | kept | kept |

None appears in a [quick burst](Navigation.md#quick-bursts-and-the-queue-bound)
or for a destination already visible or fullscreen. The crossfade and the veil
also skip a fullscreen source, and the veil a destination without windows.

## Window Fade

The daemon sends two bounded window lists: preparation before switching Space,
then recovery right after the switch, before application activation or AXRaise.
Recovery has one monotonic start time and duration for the whole list, and reuses
the alpha applied during preparation, avoiding a synchronous `SLSGetWindowAlpha`
round trip per window. Custom opacity below the preparation alpha is preserved.
More than 400 affected windows (`SA_OPACITY_BATCH_MAX`) disables the whole effect
instead of animating part of a Desktop.

The focus-policy opcode leaves a navigation effect intact when its target is
unchanged; a different target continues from the last written alpha and keeps the
original completion time. Explicit opacity commands cancel an effect at once.
The last written alpha is not claimed to be the last presented frame.

Every navigation cancels obsolete effects on its destination display, including
rapid repeats and empty destinations. Cancellation restores the latest target;
effects on other displays continue. Only navigation starts display effects, so
the daemon records when each may still run (its duration plus 100 ms of slack),
and a preparation with nothing to dim skips its synchronous Dock round trip once
the display's last effect has ended.

A batch is validated completely before any change: finite values, bounded length,
nonzero window and display IDs, unique window IDs. Replies report success or
failure, and a preparation or start failure restores at once. Transport loss or a
failed WindowServer write can still prevent restoration: the protocol is not a
compositor transaction. The Space-focus acknowledgement does not establish that
the destination application has rendered a frame.

Reduce Motion suppresses window fades, as do rapid repeats, visible destinations
and fullscreen Spaces; navigation itself stays immediate. Resolution and scaling
are neither changed nor used to choose the curve.

### Curve and Pacing

Navigation uses smoothstep `3t² - 2t³`, without overshoot and with zero endpoint
slopes. A real target change restarts the curve from the current value; velocity
is not preserved. Other fades use cubic ease-out `1 - (1 - t)^3`. Neither is
claimed to be Apple's curve or Desktop duration (see
[desktop motion research](research/Desktop-Motion.md)).

On macOS 14 and later, one `NSScreen` display link per active target display
wakes a shared worker. Callbacks take no lock: they set their display's bit in an
atomic mask and signal a counting semaphore, so a frame that arrives while the
worker or a request holds the lock is kept. Only disposing of an idle link tries
the lock. Callbacks never call SkyLight, and multiple callbacks cannot queue
stale frames. Interpolation uses `CLOCK_MONOTONIC` at worker execution, never
Core Animation timestamps.

Before callbacks arrive, or on older macOS, the fallback uses the display mode's
refresh rate (60 Hz if unspecified, capped at 240 Hz). Once callbacks have
started, the worker writes a frame itself when a callback is half a frame late,
then one per interval while callbacks stay late, and the original deadline still
ends the effect. Dock's main thread delivers the callbacks and is busy right
after a Space switch. Two simpler rules failed: a fixed 50 ms watchdog let fades
stand still for about 54 ms just after they started, and waiting half a frame
before every late frame ran some fades at about 39 frames a second throughout.

A stalled run loop, sleep or disconnect cannot leave an effect active. Idle links
are invalidated on the main run loop; the worker sleeps when its list is empty
and runs at user-interactive QoS instead of inheriting Dock's. Late frames skip
ahead. Display callbacks are opportunities, not presentation fences.

Each window gets its own write per frame, which reports its own error: a window
that closed ends its fade. Putting a frame's windows in one SkyLight transaction
does not work: `SLSTransactionCommit` returns no status (on macOS 27.2 its value
is a pointer, never 0), so a refusal cannot be told from success.

### Verification and Limits

`fade_tests` covers redundant focus, retargeting, cancellation, shared epochs,
display isolation, fallback cadence, missed callbacks, allocation and system-call
failure, concurrent requests and idle behavior. The opt-in
[display probe](../tests/fade/display.m) uses real AppKit callbacks with simulated
alpha writes and creates no windows. On two 4K 60 Hz displays it recorded 9–10
writes per window for a 150 ms recovery, then no retained links, and it recovered
from a stalled main run loop. A timer-only worker with two simulated windows
recorded 33–34 total writes in each of five trials, against 18–20 with display
links. These are call counts, not rendered frames or CPU/GPU measurements.
Display-link behavior inside Dock, rendered frames, reversals, held keys, empty
Desktops and monitor sleep or reconfiguration have not been accepted visually.

## Desktop Crossfade

`crossfade` captures one composed frame of the outgoing display, shows it in a
noninteractive window owned by yabai, switches Desktop normally and fades the
image out over the destination. It blends the whole Desktop without changing
Space alpha or levels, or the alpha of Finder, wallpaper, status bar or
application windows. A path that animated the Spaces themselves made Finder
icons disappear and produced a black transition into Desktop 1.

### Capture

Capture uses `captureScreenshotWithRect` (macOS 26 and later), SDR output in the
display's colour space and explicit physical pixel dimensions. It requests the
cursor; whether that matches the on-screen cursor has not been checked live.
Earlier versions omit the effect: `captureImageInRect` grew WindowServer's memory
with every capture on macOS 27.2, and no alternative for older systems has been
validated.

Existing Screen Recording permission is required; navigation never requests it.
Unsupported or refused capture, allocation failure, an image over 24 million
pixels and timeout all fall back to an ordinary switch. One capture is normally
in flight and one overlay exists globally. A timed-out callback can only release
its image. A capture without a callback counts as lost after two seconds and a
new one may start; while two captures are unanswered, further crossfades are
omitted. The 150 ms deadline includes starting the capture but cannot interrupt
the framework call, so it does not bound the whole request. An image that arrived
in time stays usable however late the event loop gets to it.

A queued step requests the capture and returns; the callback or the deadline
posts `SPACE_NAVIGATION_CAPTURED`, and the event loop then draws, switches and
activates. Other events run meanwhile, but no other step starts. With pacing off,
a request holds the event loop through the capture.

### Overlay

The image is drawn into the window's backing before the window is shown; a Core
Animation remote surface presented uninitialized white frames during rapid
preparation and cancellation. The window is ordered in at alpha 0 and raised one
refresh later (see [first frame](#first-frame)), and one more bounded refresh
precedes the switch. Neither proves the image was presented.

The window takes the capture's colour space, the display's profile, before its
context is created. Otherwise every pixel is converted to the window's default
space: drawing a 4112 × 2658 capture took 46–69 ms against 15–18 ms, and colours
outside the default space would be clipped. An auxiliary Space, created per
snapshot, holds the window; the daemon recognizes its own Spaces when
WindowServer announces them, because asking for their type during a switch cost
24–41 ms on the event loop for every step of a burst.

A timer applies the [fade curve](#fade-curve) to the window's alpha at the display
mode's refresh interval (60 Hz if unspecified, capped at 240 Hz) and releases
everything at the end; a one-second watchdog retires an overlay if Dock has not
replied. This is not display-link synchronization. Fading the `CALayer` opacity
instead was rejected because captured frames showed a luminosity dip.

### Cancellation and Conditions

Navigation, mouse input, other non-query commands, display reconfiguration,
Mission Control, Dock restart and wake cancel the overlay and a pending capture.
The waiting step then stops before switching if there was a click, Mission
Control or a display animation since the capture, and the queue behind it is
dropped; another command abandons it with the queue. The outgoing frame is a
still image, so video and changing content freeze for the blend.

Steps queued behind others, and those a held key repeats, blend in at most 125 ms
(see [navigation](Navigation.md#pacing)). With pacing off, an interruption
discards the previous image; seamless retargeting is not promised. Reduce Motion
keeps this non-spatial blend. Fullscreen Desktops and visible destinations switch
without it.

### Memory Pressure

While macOS reports memory pressure (warning or critical,
`kern.memorystatus_vm_pressure_level`), a crossfade step follows
`navigation_pressure_fallback`:

- `veil` (default): shows the [veil](#desktop-veil), which captures nothing.
- `keep`: crossfades and accepts the risk below.
- `none`: switches without an effect.

The pressure is read when the step starts, only for a crossfade with a duration.
The risk: in 1 of 20 crossfades recorded under warning-level pressure on two
6016 × 3384 displays at 60 Hz, the overlay reached the screen about 110 ms after
it was ordered, after Dock had switched, so the destination showed, then the
outgoing image returned and faded. No call reports when a window is on screen,
and a longer fixed wait would slow every switch without bounding the delay. The
capture and the overlay's copy take 81 MB each on such a display.

A separate white or light flash under pressure belongs to the destination
application, with or without any effect: a Chromium browser stops drawing windows
on hidden Desktops, discards their last frame under pressure and shows its
default background until it redraws. The crossfade can capture that background in
a burst. `--disable-backgrounding-occluded-windows` keeps such a browser drawing;
none of 97 recorded steps flashed with it, which is consistent with the cause but
not proof.

## Fade Curve

The crossfade's and the veil's alpha follows one of two curves,
`yabai -m config navigation_fade_curve`. Both run over the requested duration and
are read when the overlay is created.

- `smooth` (default) is `1 - (3t² - 2t³)`. It starts slowly: 5% of the change
  takes 13.5% of the duration.
- `ease_out` is `(1 - t)²`. 5% of the change takes 2.5% of the duration, so the
  switch reads as answered sooner.

The window fade keeps its own curve.

## Desktop Veil

The crossfade's capture takes 70–100 ms, a floor of the platform, before anything
changes on screen. The veil skips it: a solid black window, created and ordered
like the crossfade's overlay (auxiliary Space, no activation or mouse events),
appears at 0.4 opacity; Dock switches Desktop and the veil fades out over the
destination. Nothing is captured, so it needs neither Screen Recording permission
nor macOS 26, and no image is held. It shares the crossfade's overlay, timer,
watchdog, cancellation and Space-notification handling, one overlay at a time.

A standalone probe (`tools/effects/veil_probe.m`) measured the first visible
response after 35–60 ms, against about 280 ms for the crossfade, and the end of
the transition after 255–295 ms, against about 455 ms. Opacities 0.3 and 0.5 were
not perceptibly different from 0.4 on the displays tried.

The veil is ordered in at alpha 0 and takes its opacity one refresh later; two
more refreshes pass before Dock is asked to switch (`min(2 × interval, 1/30 s)`;
50 ms at 60 Hz in all). WindowServer can present a new window on a new auxiliary
Space after Dock has switched: switching right after the order showed the
destination unveiled in 2 of 6 trials, and waiting 17 or 34 ms in none of 18.
The wait is still not a presentation fence.

The veil follows the crossfade's conditions: a duration (a quick burst has none),
a hidden destination and ordinary Desktops on both sides. It also needs a window
to reveal on the destination, the one the step would activate or the one it moves
there: over an empty Desktop it only darkens the wallpaper and lifts again, which
reads as a flash, so the switch is Dock's alone. The crossfade has no such
condition. Reduce Motion keeps the veil.

A veil step runs to its end within one request and never leaves the schedule
pending. Mission Control and a display animation stop it when the step is
planned; a click during its three refreshes removes the veil and stops the step.
Window moves keep their effect.

## First Frame

WindowServer can composite a new window's first frame from a white backing, with
its contents arriving in the next frame, even when they were drawn and flushed
before the order. In a process running AppKit, as the daemon does,
`tools/effects/first_frame_probe.m` ordered windows built off the main thread
over a dark Desktop:

- the veil at 0.4 alpha showed one light grey frame in 11 of 40 orders;
- a black full-screen window at alpha 1 with a 2× backing, like the crossfade's
  overlay, showed a white frame in 4 of 40;
- waiting for the main queue, where SkyLight commits contents, did not help
  (9 of 40);
- ordered in at alpha 0 and raised one refresh later, none of 80 orders flashed.

Every overlay is therefore ordered in invisible. In the installed 8.0.1, before
this rule, 4 of 45 veil switches recorded at 60 frames per second showed the grey
frame.

The probe needs Screen Recording permission; it dims the main display briefly
once per trial and changes no Desktop:

```sh
xcrun clang -fobjc-arc -O2 tools/effects/first_frame_probe.m \
  -F/System/Library/PrivateFrameworks -framework Cocoa -framework SkyLight \
  -framework ScreenCaptureKit -framework CoreMedia -framework CoreVideo \
  -o build/tools/first-frame-probe
build/tools/first-frame-probe 40          # the veil: 0.4, one pixel per point
build/tools/first-frame-probe 40 1 2      # the crossfade's overlay
```

## Veil Background Blur

`yabai -m config navigation_veil_blur RADIUS` (0 to 100; `0`, the default, is
off) blurs what lies below the veil, so the switch underneath stays soft.
WindowServer blurs on the GPU, live
(`SLSSetWindowBackgroundBlurRadiusStyle`, style 1); nothing is captured. The
radius is read when the veil is prepared. With a radius above 0:

- the window is ordered in at alpha 0, filled with black at a tint of 0.25 (the
  fill's own alpha, so the blurred Desktop shows through);
- its window alpha, which carries the blur and darkening, fades in on the event
  loop over 100 ms with a quadratic ease-out `1 - (1 - u)²`, one write per
  refresh, each under the overlay's lock while this veil is still the active one;
  a cancellation stops it and the step switches without a veil;
- the plain veil's two refreshes follow, Dock switches, and the veil fades from
  alpha 1 with the [fade curve](#fade-curve).

The fade-in precedes the switch because full blur applied at once popped in, the
destination's brightness change still showed as a jump, the blur doubled Dock's
switch time (about 65 to 135 ms) by contending for the GPU, and once the window
reached the screen later than the two refreshes. The price is about 130 ms of
event loop at 60 Hz (100 ms of fade-in, up to one refresh of rounding and the two
refreshes) against 50 ms for the plain veil. That and the GPU load are why it is
off by default. A radius of 0 is exactly the plain veil.

With Reduce Transparency on, the veil is plain whatever the radius. A failure to
set the blur is a failure to set up the veil. The `effects` signpost reports
`veil blur` or `veil`.

## Rejected and Unverified Alternatives

### Space-Alpha Crossfade (Removed)

The payload used to crossfade Desktops itself, as Dock animates its Space
transitions: one SkyLight transaction per frame set the destination's alpha,
level and visibility. Its opcode, `0x16`, stays reserved. What it established
still holds:

- WindowServer applies a Desktop's alpha to each window, not to the Desktop as a
  whole, so a half-transparent destination shows its wallpaper through its
  windows.
- `SLSTransactionCommit` returns no status; a transaction's effect can only be
  read back or seen in captured frames.
- A Desktop left at another alpha or level stays that way: Dock's switches and
  Mission Control do not reset it.

### Native Compositor Interpolation

The reconstructed
[SkyLight declarations in Mousecape](https://github.com/alexzielenski/Mousecape/blob/master/Mousecape/mousecloak/CGSInternal/CGSWindow.h)
include a duration for `CGSSetWindowListAlpha`. macOS 27.2 forwards it to
WindowServer, but an owned-window probe did not establish rendered
interpolation, interruption, or behavior from Dock on other applications'
windows. That path and spatial spring effects remain experimental.
