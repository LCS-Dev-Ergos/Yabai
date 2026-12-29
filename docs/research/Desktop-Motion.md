# Desktop Motion Research

What Apple documents about motion, and which public APIs could animate a Desktop
switch; sources reviewed on 2026-09-27. It is the background of the
[navigation effects](../Effects.md): it does not establish visual quality, and it
found no supported way to animate Spaces.

## What Apple Documents

Motion should explain state, remain brief, permit interruption and avoid
unnecessary work on frequent interactions. These are design principles, not
a prescribed duration or curve for Desktop switching.
[Apple HIG: Motion](https://developer.apple.com/design/human-interface-guidelines/motion).

Immediate response, reversible spatial paths and redirection during motion
matter more than adding decorative bounce. A keyboard repeat is discrete
intent; it does not provide the velocity of a trackpad gesture.
[Designing Fluid Interfaces](https://developer.apple.com/videos/play/wwdc2018/803/).

Springs can preserve position and velocity when interrupted, including with
zero bounce. Apple distinguishes perceptual duration from the longer settling
tail. Related properties can deliberately have different curves and endings;
coordination does not require every property to finish simultaneously.
[Animate with springs](https://developer.apple.com/videos/play/wwdc2023/10158/).

Core Animation presents intermediate values separately from model values;
use presentation state when retargeting an animation on a layer you own.
Its documented scope is application layers/views, not arbitrary windows
owned by other applications or the Dock's Space transition.
[Core Animation basics](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CoreAnimation_guide/CoreAnimationBasics/CoreAnimationBasics.html).

`CATransaction` groups changes to owned layers; `CAMediaTiming` defines local
timelines, `beginTime`, `duration`, `speed` and `timeOffset`. These concepts
suggest one transition clock, but wrapping private SkyLight calls in a
transaction has no documented guarantee of atomic or synchronized display.
[Advanced animation timing](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CoreAnimation_guide/AdvancedAnimationTricks/AdvancedAnimationTricks.html).

## Public APIs and Their Limits

Availability below was checked against the Xcode SDK headers
(`NSScreen.h`, `NSView.h`, `NSWindow.h`, `NSAccessibility.h`,
`CADisplayLink.h`, `CAAnimation.h`, `CVDisplayLink.h`).

| API | Verified availability and behavior |
| --- | --- |
| `NSScreen/NSView/NSWindow displayLinkWithTarget:selector:` | macOS 14+. Returns `CADisplayLink`; screen-specific callbacks. View/window links follow their display. [NSScreen](https://developer.apple.com/documentation/appkit/nsscreen/displaylink(target:selector:)). |
| `CADisplayLink` | macOS 14+. Add to a run loop; pause/invalidate when idle. The class factory `+displayLinkWithTarget:selector:` is unavailable on macOS: create through AppKit. [CADisplayLink](https://developer.apple.com/documentation/quartzcore/cadisplaylink). |
| `timestamp`, `targetTimestamp`, `preferredFrameRateRange` | Available on macOS with `CADisplayLink`; target the upcoming frame and derive elapsed time dynamically. Rate preference is not a real-time deadline. [Display-link timing](https://developer.apple.com/documentation/quartzcore/cadisplaylink). |
| `CVDisplayLinkCreateWithCGDisplay` and related CVDisplayLink functions | Legacy macOS 10.4 APIs deprecated in macOS 15; Apple directs callers to the AppKit factories above. [CVDisplayLink](https://developer.apple.com/documentation/corevideo/cvdisplaylink). |
| `CASpringAnimation` | macOS 10.11+. Supports `initialVelocity`, mass, stiffness, damping and `settlingDuration`; `initWithPerceptualDuration:bounce:` starts at macOS 14. [CASpringAnimation](https://developer.apple.com/documentation/quartzcore/caspringanimation). |
| `NSWorkspace.accessibilityDisplayShouldReduceMotion` | macOS 10.12+. Observe `NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification` (10.10+) on the workspace notification center. [Reduce Motion](https://developer.apple.com/documentation/appkit/nsworkspace/accessibilitydisplayshouldreducemotion). |

A display link aligns callback opportunities with a display, not arbitrary
SkyLight IPC completion. Keep callbacks bounded; avoid blocking focus work
there. Use one verified clock domain for animation epochs and frame targets.
Keep per-display pacing/lifecycle state, including sleep and reconfiguration;
two displays both reporting 60 Hz need not share a refresh phase.
The last sentence is an engineering precaution, not an Apple synchronization
guarantee. [Apple frame-pacing guidance](https://developer.apple.com/videos/play/wwdc2021/10147/).

`activeSpaceDidChangeNotification` reports a Space change. Its contract does
not promise that every destination application has rendered its first frame;
do not turn it into a presentation fence or add an arbitrary waiting timer.
[Notification contract](https://developer.apple.com/documentation/appkit/nsworkspace/activespacedidchangenotification).

## Consequences for Navigation Effects

What the effects take from these sources. The choices are yabai's, not Apple's
curve or duration.

- **One clock per effect.** Fades submitted one by one, each with its own start
  time, begin at different moments. A window fade therefore has one start time and
  duration for the whole list, interpolated from elapsed time, and overdue frames
  are skipped.
- **A bounded curve without overshoot.** A 0.9-to-1 recovery over 150 ms is nine
  60 Hz intervals, and a cubic ease-out covers 75% of the change in about 56 ms,
  which may read as abrupt. Smoothstep `3t² - 2t³` has zero endpoint slopes;
  interruption still needs explicit continuity handling.
- **Recovery before focus.** Waiting for the application's focus work would hold
  the windows dim, so the recovery starts right after the switch.
- **Pacing by the target display.** On macOS 14 and later an `NSScreen` display
  link wakes the writer at the display's own rate, instead of a timer without
  display sync.
- **Interruption over completion.** A newer navigation cancels an obsolete effect
  and restores the latest intended opacity; a quick burst drops its effects
  instead of waiting for them.
- **No translation.** A fade cannot express left or right travel. Moving real
  windows would need private transforms and strict restoration, and public Core
  Animation does not offer it for windows of other applications. A snapshot shows
  a still image and adds the cost of capture and compositing.

Spatial springs and WindowServer-side interpolation remain unproven; see
[native compositor interpolation](../Effects.md#native-compositor-interpolation).

## Cost of Transparency

A 4K display at 3008×1692 logical points has a 6016×3384 backing mode, about
20.36 million pixels; that is not proof that all of them are repainted every
frame. Apple distinguishes points, backing stores and final display scaling.
[High-resolution rendering](https://developer.apple.com/library/archive/documentation/GraphicsAnimation/Conceptual/HighResolutionOSX/Explained/Explained.html).

Transparency can require background blending, so a persistent inactive-window
alpha below 1 deserves its own A/B measurement. It does not follow that opacity
accounts for WindowServer's CPU use, or that alpha 1 eliminates all compositing.
[Core Animation performance](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/CoreAnimation_guide/ImprovingAnimationPerformance/ImprovingAnimationPerformance.html).

## Judging a New Effect

Clean unit tests and low daemon CPU do not certify fluidity: a visual default
needs recorded frames and a side-by-side comparison. Try single presses, held
keys, reversals, empty and populated Desktops, one application across displays,
cancellation, a window that closes, and display sleep or reconfiguration. Include
Reduce Motion, with immediate or restrained feedback.
[Apple reduced-motion guidance](https://developer.apple.com/help/app-store-connect/manage-app-accessibility/reduced-motion-evaluation-criteria).
