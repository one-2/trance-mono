# Mz101: the alternative MONO model

`sh101/` is from Mz101 by Simon Moscrop. `engine.cpp` is ours: the parameters and the interface of
`../engine.cpp`, on this engine. Not affiliated with Roland.

## Source

| | |
|---|---|
| Repository | https://github.com/simozzer/Mz101 |
| Commit | `b0449e7c54090b9a89dc787fd3b3c5334a34ba7c` |
| Licence | AGPL-3.0 (`LICENSE`) |
| Copied from | `Source/SH101/` |
| Malware scan | ClamAV 1.5.5, database of 2026-12-29, 0 infected. The orchestrator ran it on the host, on this commit. |

Not copied: the plugin, the editor, the presets, the installers, the build files, the tests, `Sync.h`.

| File | Changed | SHA-256 of the original |
|---|---|---|
| `LICENSE` | no | `0d96a4ff68ad6d4b6f1f30f713b18d5184912ba8dd389f86aa7710db079abcb0` |
| `sh101/Dsp.h` | no | `e48e812ca9722775cf51bebcb553535267b38ccb082e98389210533dffa75cb6` |
| `sh101/Decimator.h` | yes | `2758b782b580ef67b3abe63a4615f9350323f0d4f84169748d07ddfdb26e5ed0` |
| `sh101/Envelope.h` | no | `c63d81b139e589ecc8585704a5e6a7ff189d4b3c64d2678f25c14fc3ca0cdbaa` |
| `sh101/Lfo.h` | no | `2660982b46a3f935676dd9e2ffb88d9091cc908057d05d43eb397ebca8153c07` |
| `sh101/Settings.h` | no | `44da42ce098cdf28ff41f2795869471a12a36be4d7d7ca976b16341ac85657dd` |
| `sh101/Vco.h` | no | `3342cf738d6235de8cd356d0445074159d4d050812af7ba33bffa908caffc4d6` |
| `sh101/Vcf.h` | no | `27265492892ca1db1f3ecb2c3f3f851442712d722f4c06804417e9f5bc889b9e` |
| `sh101/Engine.h` | yes | `173ed6930f68c40898ad31f00772bf3ef2183aeb1dcfa6f5e96698916bd32f42` |
| `sh101/Engine.cpp` | yes | `1b0840746fc3a8850a1659903f32282a85a30b3feeac384b640c066197f76af7` |

## Changes

- `Decimator.h`: `clear()` added, so that a reset does not allocate.
- `Engine.h`, `Engine.cpp`: the CPU board is removed (key queue, 1.5 to 3.5 ms loop, arpeggiator,
  sequencer, host clock, MODULATOR sync). The gate and the pitch are driven directly. The pitch takes
  fractions, for slides and vibrato. `reset()`, `idle()`, `envelope()`, `state()`, `setState()` added.
  The arithmetic in `tick()` and `render()` is upstream's.
- RANDOM: a new step on each rise of the MODULATOR, without the CPU's delay.
- A legato note never restarts the envelope, as the interface says. Upstream restarts it in GATE+TRIG
  and LFO modes.
- The CPU loop also used the random generator, so noise and drift sequences differ from the plugin's.

## Choices in `engine.cpp`

- VOLUME 10 (maximum), TRANSPOSE M, RANGE 8', TUNE 0, bender at rest.
- A byte maps linearly to the upstream panel scale 0..10. Upstream applies its own tapers.
- PORTA is AUTO. Velocity, sleep and the finished rule are those of `../engine.cpp`.
- Oversampling is upstream's: 4x up to 50 kHz, 2x up to 100 kHz. The present model runs 2x. CI reports
  both as they are.

Updated 2026-12-29: `engine.cpp` and `sh101/` are now the ones of TranceTracker, commit f0d380bf
(settings matched to the lemus model by mapping).
