# Documentation

How the fork works:

- [Architecture](ARCHITECTURE.md): components, threads, events, state
  ownership and known limits. Start here.
- [Navigation](NAVIGATION.md): `space --navigate`, pacing, relative requests,
  focus and raise.
- [Effects](EFFECTS.md): the snapshot crossfade, the veil, window fades and the
  opacity policy.
- [Scripting addition](OSAX.md): the Dock payload, its protocol and the
  macOS 27 lookups.

How it is checked:

- [Testing](TESTING.md): CTest presets, sanitizers, fuzzing, analyzer and the
  live checks with presented frames.
- [Performance](PERFORMANCE.md): how navigation and effects are measured, the
  figures behind current decisions and open work.
- [Development and releases](RELEASING.md): versions, branches, the gates a
  change passes and the release steps.

Research:

- [Desktop motion](research/DESKTOP-MOTION.md): Apple's Desktop motion and the
  APIs behind it.
