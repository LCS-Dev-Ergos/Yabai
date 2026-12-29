# Documentation

How the fork works:

- [Architecture](Architecture.md): components, threads, events, state
  ownership and known limits. Start here.
- [Navigation](Navigation.md): `space --navigate`, pacing, relative requests,
  focus and raise.
- [Navigation effects](Effects.md): window fade, crossfade and veil compared,
  their conditions and limits.
- [Scripting addition](OSAX.md): the Dock payload, its protocol and the
  macOS 27 lookups.

How it is checked:

- [Testing](Testing.md): CTest presets, sanitizers, fuzzing, analyzer and the
  live checks with presented frames.
- [Performance](Performance.md): how navigation and effects are measured, the
  figures behind current decisions and open work.
- [Development and releases](Releasing.md): versions, branches, the gates a
  change passes and the release steps.

Research:

- [Desktop motion](research/Desktop-Motion.md): Apple's Desktop motion and the
  APIs behind it.
