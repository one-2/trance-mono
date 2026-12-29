# MONO: a Roland SH-101

The circuit model in `sh101/` is from lemus (machine `sh101`, ro-mono-101). `engine.cpp` is ours. Not
affiliated with Roland. Roland and SH-101 are trademarks of their owner.

## Source

| | |
|---|---|
| Repository | https://github.com/lemus-dev/lemus |
| Commit | `7620196b1ae21ed0f179adc2a16ab9a6f7aebb52` |
| Licence | AGPL-3.0 (`sh101/LICENSE`). The repository states no "or later". |
| Copied from | `machines/sh101/core/` |
| Malware scan | ClamAV 1.5.5, database of 2026-12-29, 3628216 signatures, 0 infected. The orchestrator ran it on the host, on this commit. |

Not copied: the CPU emulator (`mcs48.*`), the CPU board (`machine.*`), the MIDI drivers (`midi.h`,
`voice_keys.h`), the plugin, the tools and the documents. No ROM and no ROM table is here. The CPU ROM
path does not exist in this copy. The constants in the model come, as its comments state, from the
schematic, data sheets, SPICE runs and recordings of real units. We did not check them against those.

The comments in the copied files name `docs/` and `tools/` paths. Those are in the lemus repository.

| File | Changed | SHA-256 of the original |
|---|---|---|
| `sh101/env_gen.cpp` | yes | `c51866cec3d34faa4b8ef21611d1f06c811d59b6c3777196cd1486fbc276c757` |
| `sh101/env_gen.h` | no | `074dfde685703350a50c12f6ab2f5eed51d74b274d8492b639f1430be44975ed` |
| `sh101/filter.cpp` | yes | `9747f6759457bcba863071a3c4064144db2556a02140305256f5670c0249df01` |
| `sh101/filter.h` | no | `9ab6a93520d76d004235308127d131a9730fc6412523c16906464b36197db36d` |
| `sh101/jack_board.cpp` | no | `f5f882b1a120d7fc1739f9e4e2e9dd4d0e5fc5316980db20d4c37e15bca24057` |
| `sh101/jack_board.h` | no | `db260b937b9bca5f02328f424e189c0130c873a38b2216408749d2a402502a70` |
| `sh101/lfo.cpp` | no | `33e472149fbd4f0516b9aa883c8cc254155bc27cf2652ac2ac4c72d8b886421b` |
| `sh101/lfo.h` | no | `ae9e6a8d1a9c76b9bc34d64e09331bcb6e98cfb3ad0d9e07bb6926cb1478d814` |
| `sh101/lines.h` | yes | `3759a87fdf13864c3f36ada065cbd534f0990264918f8109b2e28b0eb7ed4516` |
| `sh101/osc.cpp` | yes | `ac06086695e39c589e7d4b00d1ac4b02bb7a17b8487adf6e8c0e1db7f3ad207e` |
| `sh101/osc.h` | yes | `ca93dcff5d479e3a5ad5a020723e0c33eed2066a808413019a6141e6dd8a007c` |
| `sh101/osc_circuit.cpp` | yes | `23a17450ba0296769f22f775a745dba603f7f375b546b33ecb913e954c0a04ae` |
| `sh101/osc_circuit.h` | yes | `00892bc438103ee7ede19f6687fd3ae45bfa7f24fd7ed4d3a4d924b9ad33dd2f` |
| `sh101/oversampler.cpp` | yes | `80fdfb101a502e55d362710cc51b9ebd145f6b2101841ff1d8dde3a21fb60f09` |
| `sh101/oversampler.h` | no | `28a93552338bceff2dcb879b56f3e99206bf787ac979a2ff8abc5e1da23f2da3` |
| `sh101/solver_stats.h` | yes | `fc823b299c9b9e5778b91ba85d886fd5816b46a41830debf88e36a257b904a99` |
| `sh101/vca_ba662.cpp` | no | `58b0a420f36ce2c080c70b20dae41759b9c3366f7da6f68dc67857d3cb746edd` |
| `sh101/vca_ba662.h` | no | `a53756e7064121508f2b65c5268dd73d11c953aabddd8547eaf37652634f7ada` |
| `sh101/vcf_ir3109.cpp` | yes | `7aca1df6e476c3a2f41be9e2af3adf93cbc5690addfd641bfaf11a4ff469e5ec` |
| `sh101/vcf_ir3109.h` | no | `cc59167189a718e6af593ca2335369f4a5da89a276156719e6dd7a1b1bf3461c` |
| `sh101/voice.cpp` | yes | `ca26ac0bfec5b9b0065f125f678e2495c23e3ef043e7e593783a4abfaf99ba88` |
| `sh101/voice.h` | yes | `ce03a56ccfd1549e247a6923227c6b3e004c6e2c7d9d75afde7bd5bc26903b08` |
| `sh101/LICENSE` (the repo's root `LICENSE`) | no | `0d96a4ff68ad6d4b6f1f30f713b18d5184912ba8dd389f86aa7710db079abcb0` |

Each changed file says what changed in its first line.

## Why this model

The other candidate was `simozzer/Mz101` (AGPL-3.0, commit `b0449e7c54090b9a89dc787fd3b3c5334a34ba7c`).
The task chose lemus for fidelity: it models the schematic part by part, and it states comparisons with
SPICE and with recordings of real units. Its `core/` has no plugin framework in it, so it cuts out. We
did not run either model, and we did not repeat its measurements.

## What AGPL-3.0 obliges

GPL-3.0 section 13 and AGPL-3.0 section 13 permit the two in one program. This is an engineering reading,
not legal advice.

- The files in `sh101/` stay AGPL-3.0. The rest of the tracker stays GPL-3.0-or-later.
- Every binary needs the AGPL text and these notices, and its complete corresponding source.
- Changed files say that they are changed, with a date (section 5a).
- AGPL section 13: a changed version that users use over a network must offer them its source. A build that
  runs wholly on the user's device, including a web build in the browser, is distributed, not used over a
  network (our reading). A service that renders audio on a server has this duty.
- The combination rests on GPL version 3. While this code is in it, the program cannot move to a later GPL
  alone.

## Differences from upstream

- Oversampling is 2x (88.2 or 96 kHz inside at 44.1 or 48 kHz), not 4x. From 60 kHz up it is off. Upstream
  validates at 176 to 192 kHz. The difference at the top of the cutoff range is not measured here.
- The pitch is not quantised to semitones, so slides and vibrato work. Below MIDI note 41 and above 96 the
  pitch is outside the unit's keyboard range.
- The firmware steps the RANDOM wave. Here `engine.cpp` steps it with its own random codes (0..60, an
  assumption about the range).
- VOLUME is at maximum, TRANSPOSE at M, RANGE at 8', TUNE centred, calibration "Real unit". The bender is
  not connected.
- The voice reports finished when the gate is off, the ENV is down and the output stays under -90 dBFS for
  0.1 s. The model's VCA leaks about -115 dBFS at rest.
- Each note that is not legato resets the model. For 0.2 s after a reset the model charges its coupling
  capacitors faster, as upstream does, so this applies to each such note.
- The LFO, the RANDOM wave and the noise source carry on from the track's last note. They do not run
  while no note sounds on the track.

## Parameters

| Name | 00 .. FF |
|---|---|
| OSC | first hex digit: saw level; second: pulse level |
| PW | 00..7F pulse width by hand; 80..BF by the LFO; C0..FF by the envelope |
| SUB | 00..54 one octave down, square; 55..A9 two down, square; AA..FF two down, pulse. Level rises in each band |
| NOISE | noise level |
| CUTOFF, RESO | cutoff, resonance |
| ENV, KYBD | envelope and keyboard amounts on the cutoff |
| MOD | 80 none; above: LFO to cutoff; below: LFO to pitch |
| LFO | LFO rate |
| ATTACK, DECAY, SUSTN, RELSE | the envelope |
| PORTA | 00 off; else the glide time, between overlapping notes (AUTO) |
| SW | first hex digit, LFO wave: 0 triangle, 1 square, 2 random, 3 noise. Second digit: 0 GATE+TRIG, 1 GATE, 2 LFO trigger; 3, 4, 5 the same with the VCA on GATE |
