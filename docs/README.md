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

Design (dated records that describe their own point in time):

- [Version 8 delivery plan](design/VERSION-8-DELIVERY-PLAN.md): integration
  sequence, ownership, reliability work and acceptance gates for version 8.
- [Effects engine proposals](design/EFFECTS-ENGINE-PROPOSALS.md): renderer
  alternatives and the evaluation plan.

Research:

- [Desktop motion](research/DESKTOP-MOTION.md): Apple's Desktop motion and the
  APIs behind it.

## Reports

[Reports](reports/) record what each investigated release or candidate showed.
They are dated records that describe their own point in time, not the current
behaviour. Files are named `Title-Words_VERSION.md`, where the version is the
release the report examines or the candidate it led to, as in
`Title-Words_8.1.0.md`; reports up to 8.0.0-lcs.5 keep their
`Title-Words_VERSION-lcsN.md` names. Raw measurements that
support a report are kept in [reports/data](reports/data/).

Version 7.1.25 (lcs.11 to lcs.32):

- [Opacity conflict](reports/Opacity-Conflict_7.1.25-lcs11.md)
- [Title-bar flash](reports/Title-Bar-Flash_7.1.25-lcs12.md)
- [Space crossfade](reports/Space-Crossfade_7.1.25-lcs22.md)
- [Snapshot crossfade](reports/Snapshot-Crossfade_7.1.25-lcs23.md)
- [Snapshot continuity](reports/Snapshot-Continuity_7.1.25-lcs24.md)
- [WindowServer capture retention](reports/WindowServer-Capture-Retention_7.1.25-lcs32.md)

Version 8.0.0-lcs.1:

- [Capture validation plan](reports/Capture-Validation-Plan_8.0.0-lcs1.md)
- [Crossfade capture backend](reports/Crossfade-Capture-Backend_8.0.0-lcs1.md)
- [Capture live results](reports/Capture-Live-Results_8.0.0-lcs1.md)
- [Capture decision data](reports/Capture-Decision-Data_8.0.0-lcs1.md)
- [Capture extended results](reports/Capture-Extended-Results_8.0.0-lcs1.md)
- [Effects buffer/GPU spike](reports/Effects-Buffer-GPU-Spike_8.0.0-lcs1.md)
- [Effects lifetime hardening](reports/Effects-Lifetime-Hardening_8.0.0-lcs1.md)

Version 8.0.0-lcs.2:

- [Effects GPU review](reports/Effects-GPU-Review_8.0.0-lcs2.md)
- [Effects GPU decision](reports/Effects-GPU-Decision_8.0.0-lcs2.md)

Version 8.0.0-lcs.3:

- [IPC audit](reports/IPC-Audit_8.0.0-lcs3.md)

Version 8.0.0-lcs.4:

- [Loader and payload review](reports/Loader-Payload-Review_8.0.0-lcs4.md)
- [Loader and payload corrections](reports/Loader-Payload-Corrections_8.0.0-lcs4.md)
- [Scripting-addition audit](reports/OSAX-Audit_8.0.0-lcs4.md)
- [Navigation flash](reports/Navigation-Flash_8.0.0-lcs4.md)
