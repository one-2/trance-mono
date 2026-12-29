# trance-mono

The MONO engine (Roland SH-101 circuit model) of [TranceTracker](https://github.com/one-2/TranceTracker) at e4ba3bb2, here to make it faster.

License: AGPL-3.0 for src/sh101/, GPL-3.0-or-later for the rest.

## The two engines and CI

| Path | Content |
|---|---|
| `src/sh101/`, `src/engine.cpp` | the present model (lemus), as in TranceTracker |
| `src/mz101/` | the alternative (Mz101), with the same parameters |
| `ci/` | bench, checks, sound renders, report (GPL-3.0-or-later) |

The workflow `MONO` (`.github/workflows/mono.yml`) builds both on x86_64 and arm64. Its job summary and the
artifact `mono-results` hold the times, the device estimates and the check results. The artifact `mono-wav`
holds `<patch>-lemus.wav` and `<patch>-mz101.wav`. CI fails on a failed check or a silent or non-finite
load. It does not fail on a time or on a sound difference. Nothing here is optimised yet.
