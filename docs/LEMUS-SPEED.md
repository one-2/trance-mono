# lemus: how much speed is available

This report reads "how much quality could be gained" as two questions:

- How much **speed** can we gain at each level of effort?
- What does each level cost in **sound quality**?

Date: 2026-12-29. No speed-up in this report is measured yet. The trial variants are in `experiments/`. A CI workflow measures them.

## 1. Answer

**No level alone reaches the target.** The target needs 5.3 times the present speed (computed: 105.8 % / 20 %). All levels together give 2.8 to 8.1 times at 2x oversampling. The middle of each range gives 4.7 times, which is 22 % of the block. This is my judgement.

To reach the target, the whole voice must process 4 notes at once in SIMD lanes. This is a rewrite of the sample loop.

### 1.1 Labels

| label | meaning |
|---|---|
| measured | a CI run gave the number |
| computed | arithmetic on measured numbers or on the source code |
| source | a named document or code base says it |
| assumed | nothing confirms it |
| judgement | my estimate. It is not a measurement. |

### 1.2 Start point

| quantity | value | label |
|---|---|---|
| 1 note, arm64 CI VM, 256 frames | 326.1 µs (sd 11.0, n = 28125 blocks, 5 runs, run means 326.1–326.2) | measured |
| 8 notes, same VM | 2609.2 µs (sd 24.3, n = 28125, p99 2667) | measured |
| 8 notes against 8 × 1 note | 2609 µs and 2609 µs | computed |
| VM time to Galaxy A16 time | × 2.163 | assumed |
| 8 notes on A16 | 105.8 % of the block (p99 108.2, worst 110.6) | measured time × assumed factor |
| Mz101, 8 notes on A16 | 48.1 % (needs 2.4 times for 20 %) | measured time × assumed factor |
| notes of lemus that fit in 20 % now | 1 | computed |

The 2.163 factor is the largest single unknown. Experiment E1 removes it.

### 1.3 Speed by level

| level | speed-up of this level | basis | cumulative | 8 notes on A16, % of block: range (middle) | effect on sound |
|---|---|---|---|---|---|
| now | 1 | | 1 | 106 | |
| (a) compiler flags, LTO, PGO | 1.05–1.3 | judgement | 1.05–1.3 | 81–101 (91) | rounding only, if `-ffinite-math-only` stays off |
| (b) remove waste in C++ | 1.1–1.3 | judgement | 1.2–1.7 | 63–92 (76) | rounding only. The noise sequence changes. |
| (c) better numerics, 2x oversampling kept | 1.2–1.6 | judgement. Parts computed (3.3). | 1.4–2.7 | 39–76 (55) | small. CI must measure it. |
| (d) SIMD: 8 notes in float lanes, whole voice | 2.0–3.0 | judgement, Amdahl (3.4) | 2.8–8.1 | 13–38 (22) | float noise floor. CI must measure it. |
| (e) another language | 1.0 from the language alone | judgement | no change | | none |
| (f) hand assembly on top of (d) | 1.0–1.2 | judgement | 2.8–9.7 | | none |
| option: 1x oversampling | 1.6–2.0 | computed (3.3) | not in the rows above | | **audible risk**: aliasing, cutoff error |

The middle value is the geometric mean of each range. With the 1x option, the middle cumulative value is about 8.5 times (computed from judgements). The 1x option needs a yes from the owner.

Notes that fit in 20 % after levels (a) to (c), middle values: 2 (computed from judgements).

### 1.4 Cost by level

| level | files | size, lines | risk | a maintainer must understand | build targets | can upstream merge it? | fast code comes from readable source? |
|---|---|---|---|---|---|---|---|
| (a) | CMake files | 5–20. PGO adds profile files and a CI step. | low. PGO profiles go stale. | compiler flags | all. MSVC uses other flags. | yes | yes |
| (b) | `vcf_ir3109`, `filter`, `osc`, `osc_circuit`, `env_gen` | 100–200 | low | the present code | all | yes | yes |
| (c) | the files of (b), `vca_ba662`, `voice` | 200–500 | medium: solver stability, sound | filter numerics, control rate | all | yes, if the sound passes | yes |
| (d) | new voice core, `engine.cpp`, `va-voice.h`, tracker `engine-mix.cpp` | 1500–2500 new, 150–300 in the tracker | high | SIMD masks, events per lane | NEON (arm64, ARMv7), SSE2, wasm SIMD. MSVC needs a wrapper. | possible. Large review. | yes, with a `float4` type in C++ |
| (e) ISPC | as (d), and the build | as (d) | high | ISPC | not Miyoo (3.5) | unlikely: new compiler on every target | yes |
| (f) | one version per CPU type | 500 or more per type | high | assembly | one CPU type per version. None for web. | no | no |

### 1.5 What I recommend

1. Run experiment E1, and read the CI results of E2 to E6 (section 6).
2. Do (a) and (b). They are small and a maintainer can read them.
3. Build a lane prototype of the whole voice (E8) before anyone decides on (d).
4. If 8 notes of lemus are a firm need, plan for (d). If not, lemus at 1–2 notes or Mz101 are the other choices.

Two choices are outside the levels. I did not measure either.

| choice | effect | cost |
|---|---|---|
| render voices on 2 threads (A16 has 2 big cores) | up to 2 times less wall-clock time. The same total CPU. | real-time thread risk, tracker change |
| make Mz101 faster | 2.4 times reaches the target | another model, another sound |

## 2. Code analysis

Paths are under `src/sh101/`.

### 2.1 Call path

| step | place | rate |
|---|---|---|
| LFO, note events, chunks of 64 | `../engine.cpp:123-163` | 48 kHz |
| voice loop | `voice.cpp:83-104` | 96 kHz (2x, `voice.cpp:30`) |
| envelope | `filter.cpp:292` → `env_gen.cpp:112-187` | 96 kHz |
| oscillator, noise, bender, portamento | `osc.cpp:223-291` | 96 kHz |
| cutoff control, source mixer | `filter.cpp:298-330` | 96 kHz |
| filter solver | `vcf_ir3109.cpp:510` → `455` → `201` | 96 kHz |
| VCA | `vca_ba662.cpp:68-139` | 96 kHz |
| output board | `jack_board.cpp:83-112` | 96 kHz |
| decimator | `oversampler.cpp:60-109` | 48 kHz |

One note does 512 internal samples per block. One internal sample takes 637 ns on the VM (computed: 326.1 µs / 512). The target needs 120 ns per note (computed with the assumed factor).

### 2.2 Where the instructions go

Source: callgrind, default patch, 1 note, 96000 host samples (n = 1 run). The build is clang with glibc, not the NDK. Instructions are not time.

| function | share | instructions per internal sample | label |
|---|---|---|---|
| `Ir3109Vcf::solve` | 25.8 % | 1116 | measured |
| `expm1` (libm) | 5.8 % | 249 | measured |
| `FilterSection::tick` | 4.9 % | 212 | measured |
| `tan` (libm) | 4.7 % | 202 | measured |
| `log` (libm) | 2.8 % | 123 | measured |
| `EnvGen::tick` | 2.6 % | 114 | measured |
| `exp` (libm) | 2.6 % | 112 | measured |
| `Decimator::process` | 2.5 % | 108 | measured |
| `log1p` (libm) | 2.4 % | 103 | measured |
| not in the summary | 46.0 % | 1991 | computed |
| total | 100 % | 4329 | measured |

The summary in `ci-results/` stops after these lines. I do not know what is in the other 46 %. The full profile in E2 settles this.

The filter is at least 36 % of the instructions (computed: `solve` + `tan` + `expm1`). Its share of `exp` and `log` adds at most 5 points. The lines that are not shown can add more. I use 36 % to 45 % (the upper value is assumed). **So I expect that the filter is less than half of the cost.**

Patches differ. 8 notes take 2380 µs (`sub`) to 3149 µs (`noise`) (n = 937 blocks, 1 run each, measured).

### 2.3 Work of the filter solver

The solver finds 6 unknowns: 4 capacitors, 1 diode node, 1 transistor emitter. It uses Newton iteration. The Jacobian is a chain, so it reduces to 2 × 2.

One iteration, normal case, without rail limits (computed by reading the source):

| operation | count | place (`vcf_ir3109.cpp`) |
|---|---|---|
| `sqrt` | 4 | `:132`, one per stage |
| `expm1` | 4 | `:44`, one per stage |
| `exp` | 2 | `:302` transistor, `:307` diode |
| divisions | 23 | buffers 8 (`:133,135`), tanh 4 (`:45`), diode 1, elimination 8 (`:326-331`), 2 × 2 solve 2 (`:340-341`) |
| `asinh` | 0 or 1 | `:349`, when the diodes conduct |
| `log` | 0 or 1 | `:360`, when the transistor step is large |
| `log1p`, `exp` for soft limits | 0 near the middle of the range | `:298-299`, `:137-141` |

Each solve adds 4 divisions of values that rarely change (`:207-209`).

Iterations per sample: **not measured**. I compute about 1.0 to 1.3 for the default patch from the `expm1` count, with an assumed 50–60 instructions per `expm1`. The lemus documents give these means at 4x (source: lemus, `machines/sh101/docs/model-filter.md`):

| setting | mean iterations |
|---|---|
| resonance 0 and 0.7 | 1.0 |
| resonance 10, 50 µA | 2.6 |
| resonance 10, 100 µA | 3.7 (worst 10) |

At 2x the step is twice as long. I expect more iterations (assumed). If the default patch already needs about 1 iteration, a better start value or solver cannot save much there. The cost of one iteration is then the target.

### 2.4 Waste, by place

| # | place | problem | how often | fix | level |
|---|---|---|---|---|---|
| 1 | `vcf_ir3109.cpp:215-237` | filter coefficients: 3 `tan`, 1 `log`, about 15 divisions | on every internal sample (inferred: `tan` is exactly 202.0 instructions per sample) | update every 8th sample | c |
| 2 | `vcf_ir3109.cpp:227` | libm `tan` for `tan(x)/x` | 3 per update | rational approximation | c |
| 3 | `vcf_ir3109.cpp:44,302,307` | libm calls in the solver loop. The compiler cannot inline or vectorise them. | 6 per iteration | inline approximations | b or c |
| 4 | `vcf_ir3109.cpp:207-209` | divisions of constants | per solve | compute once | b |
| 5 | `vcf_ir3109.cpp:326-341` | 5 pairs of divisions share a divisor | per iteration | multiply by 1 reciprocal: 23 divisions become 18 | b |
| 6 | `vcf_ir3109.h:112-156` | all state in double | always | float | c, d |
| 7 | `vcf_ir3109.cpp:270-294` | 4 equal stages in a scalar loop with calls and branches | per iteration | SIMD | d |
| 8 | `filter.cpp:197-215` | cutoff sum: about 7 divisions, mostly of control values | every sample | cache on control change | b |
| 9 | `filter.cpp:308-315` | mixer: up to 8 divisions by constant resistances | every sample | cache reciprocals | b |
| 10 | `filter.cpp:240-243` | `exp` and `cbrt` for the cutoff current | every sample while the value moves | control rate | c |
| 11 | `env_gen.cpp:168` | libm `log` in decay and sustain | every sample in that phase | inline, or control rate | b, c |
| 12 | `env_gen.cpp:131-186` | divisions by constants | every sample | compute once | b |
| 13 | `vca_ba662.cpp:87-100` | second Newton solver with `log1p`, tolerance 1e-13 A | every sample while the envelope moves | looser tolerance or control rate | c |
| 14 | `vca_ba662.cpp:123-127` | 4 divisions in `:124-125`, `tanh`, soft limits | every sample | inline `tanh` | b |
| 15 | `osc.cpp:230-231`, `osc_circuit.cpp:400-421` | noise runs when the noise level is 0 (`log`, `sqrt`, `sin`, `cos` per 2 samples) | every sample | run only when used | b |
| 16 | `osc_circuit.cpp:72-136` | portamento works when it is off and settled | every sample | return early | b |
| 17 | `osc_circuit.cpp:162-206` | bender board: about 12 divisions. `engine.cpp` never sets the lever or the mod push. | every sample | cache | b |
| 18 | `oversampler.cpp:60-74` | 32-tap filter in double through `std::vector`. The sum does not vectorise without reassociation. | per host sample | float and SIMD | b, d |
| 19 | `voice.cpp:86-93` | per-sample calls across source files. A frame struct is returned by value (`osc.cpp:280-290`). | every sample | LTO | a |
| 20 | `voice.cpp:30` | 2x oversampling multiplies all of the above by 2 | always | 1x with antialiasing | option |

These are **not** problems:

- Virtual calls. Only the `synth::va::Voice` interface is virtual, and it is per render call.
- Memory. 8 notes cost 8 × 1 note (computed), so I see no shared-cache penalty.
- Denormals. The tracker's audio thread sets flush-to-zero.
- Allocation and locks. The CI check found 0 in 1135 cases (measured).

For SIMD across notes, the layout is a problem. Each note keeps its state in separate objects. Lanes need the same field of 4 notes side by side.

## 3. Levels

### 3.1 (a) Compiler flags only

Present flags for MONO: `-O3 -fno-fast-math` (TranceTracker and `ci/CMakeLists.txt`). Upstream gives its arm engine `-ffast-math`.

| flag | changes values? | use it? | note |
|---|---|---|---|
| `-fno-math-errno` | no | yes | clang already does this for Android (source: [LLVM patch D51068](https://reviews.llvm.org/D51068), search summary) |
| `-fno-trapping-math` | no | yes | the code reads no floating-point exception flags |
| `-ffp-contract=fast` | rounding | yes, after E4 | fused multiply-add |
| `-fassociative-math -freciprocal-math -fno-signed-zeros` | rounding | after E4 and E5 | lets the decimator sum vectorise |
| `-ffinite-math-only` (in `-ffast-math`) | behaviour with NaN and infinity | **no** | the solver guards against non-finite values (`vcf_ir3109.cpp:338,524`). `isFinite` is a bit test (`solver_stats.h:10-15`), but other comparisons are not. |
| LTO | rounding at most | yes, after E4 | inlines the calls of item 19 |
| PGO | rounding at most | maybe | needs training runs and profile files for each compiler. NDK supports it (source, search summary). |
| `-mcpu` for newer arm64 | no | no | NEON and fused multiply-add are in the arm64 baseline already (assumed) |

- Speed: 1.05 to 1.3 times (judgement).
- Upstream: yes. The change is some lines of CMake.

### 3.2 (b) Remove waste in C++

Items 3–5, 8, 9, 11, 12, 14–17 of section 2.4.

| item | effect on sound |
|---|---|
| bender and mixer caches, early return of portamento | the same bits (computed: same operations, same order for the bender. The mixer changes from division to multiplication: rounding.) |
| noise only when used | the same until noise is turned on. Then the random sequence is different. |
| inline `exp`, `expm1`, `log` | difference below 1e-12 relative (computed) |

- Speed: 1.1 to 1.3 times (judgement).
- lemus already did one CPU round: 15.8 % fewer instructions (source: lemus, `machines/sh101/docs/improvements.md`). The easy items in the filter are mostly gone.
- Upstream: yes. It is normal C++. lemus can take the same changes.

### 3.3 (c) Better numerical method

| method | speed-up on the whole engine | basis | cost in sound | verdict |
|---|---|---|---|---|
| Padé `tan(x)/x` | up to 1.05 | computed: `tan` is 4.7 % | relative error up to 2e-5 (computed) | do it |
| coefficients every 8th sample (83 µs) | up to 1.07 | computed: `tan` and part of `log` | cutoff moves in 12 kHz steps | test (E5) |
| control rate for envelope, bender, portamento, cutoff sum, VCA current | 1.2–1.4 | judgement | envelope timing within 83 µs at 8 samples | test |
| float filter | 1.0–1.2 | judgement | self-oscillation noise floor. The stop test must change from 1e-7 V to about 2e-6 V. | needed for (d) |
| fixed cap of 1 or 2 iterations | up to 1.1 on the mean, more on the worst case | judgement | lemus got white noise at −11 dB from unconverged samples with a cap of 12 (source, `vcf_ir3109.cpp:458-461`) | do not trust without E5 |
| lookup tables for the nonlinear solve | unknown | | the solve has 4 states and more inputs: a large table | not recommended (judgement) |
| explicit (non-iterative) filter | at most 1.6–1.8 | computed from a filter share of 36–45 % (2.2) | a new model. It is not lemus. | no |

The total for (c) is 1.2 to 1.6 times (judgement). The rows overlap, so do not multiply them.

**1x oversampling (option).**

- Speed: 1.6 to 2.0 times. Computed: the work per host sample halves and the decimator (2.5 %) goes. More iterations per sample reduce the gain.
- Sound: aliasing from the nonlinear parts, and a cutoff error near the top of the range.
- lemus validated its filter only at 176–192 kHz (source). TranceTracker already runs at half of that.
- Antiderivative antialiasing exists for stateful systems (section 4, source 12). Its use in this implicit solver is research work (judgement).

**The sound at 2x is itself not validated by lemus.** E3 and E5 measure retries, failures and the difference from 4x.

### 3.4 (d) SIMD

**Within one note.** The 4 filter stages fit 4 float lanes. The buffer and `tanh` steps vectorise. The elimination chain does not (`vcf_ir3109.cpp:328-332`). Whole engine: 1.05 to 1.3 times (judgement). The tracker needs no change. This is an alternative to the next item, not an addition.

**Across notes.** 4 notes per vector, 2 vectors for 8 notes. The gain depends on the share `p` of the work that runs in lanes. With a lane speed-up `S`, the total is `1 / (1 − p + p/S)`:

| `p`, share in lanes | total at S = 3 | total at S = 4 |
|---|---|---|
| 0.4 (filter only) | 1.36 | 1.43 |
| 0.7 | 1.88 | 2.11 |
| 0.9 (whole voice) | 2.50 | 3.08 |

All values are computed. `S` is assumed. **A lane version of the filter alone cannot reach the target.**

Limits:

- 4 lanes run the largest iteration count of the 4 notes.
- Branches become masks: oscillator edges, rail knees, step limits, envelope phases, retries.
- A bank with 1 active note costs as much as a bank with 4.

**Tracker interface change.** The paths are in TranceTracker, branch `preview`, commit `01373860`.

Today `mixSamplerVoices` (`native/engine-mix.cpp:939-957`) renders the voices one after another. Each voice splits the block at its own table ticks. `renderVaSource` (about `:1121-1141`) sets parameters, calls `render(out, n, note)`, saves the carry and reads `finished()`.

Lanes need three passes:

1. For each MONO track, collect the block's events with their sample positions: note on, note off, pitch, parameters.
2. Render all MONO voices in one call.
3. Mix each output as today.

The interface could be `renderBank(voices, outputs, eventLists, count, frames)` next to `va-voice.h`. The other engines keep `render()`.

**Portability.**

| target | float × 4 | note |
|---|---|---|
| Android arm64, Linux aarch64 | NEON | |
| Miyoo Mini (ARMv7) | NEON, no double | float is necessary. gcc 8.3 has no `__builtin_convertvector` (added in [gcc 9](https://gcc.gnu.org/gcc-9/changes.html): search summary). Use intrinsics. |
| Linux, Windows x86_64 | SSE2 | MSVC has no GCC vector types. Use intrinsics, SIMDe or xsimd. |
| web | wasm SIMD | needs `-msimd128` (assumed) |

- Speed: 2.0 to 3.0 times for the whole voice (judgement).
- Size: the per-sample code is `vcf_ir3109`, `filter`, `osc`, `osc_circuit`, `env_gen`, `vca_ba662`, `jack_board`: 2384 lines in the `.cpp` files (measured). I judge 1500 to 2500 new lines.
- Upstream: possible. The source that is compiled is the source that a maintainer reads. It is harder to read than the present code, and it no longer follows lemus line by line. Updates from lemus need manual work.
- Auto-vectorisation will not do this (judgement): the loops have libm calls and data-dependent exits.

Miyoo Mini: I do not know the time there. I expect that lemus is far over the block even for 1 note (judgement). Running the benchmark on the device settles it.

### 3.5 (e) Other languages and compilers

**The language gains nothing by itself.** The C++ is already compiled to machine code. The gain comes from less work and from SIMD. C++ can express both.

| choice | speed from the choice alone | what it adds | can upstream keep it? |
|---|---|---|---|
| C | 1.0 | nothing | yes, no reason to |
| Rust | 1.0 (same LLVM back end as clang) | a second toolchain on 6 targets | unlikely |
| ISPC | only SIMD, as in (d). "3x or more" on 4-wide SSE (source: ISPC README) | a compiler step in every build. The docs say that ARMv7 CPU targets were removed (source). | unlikely |
| Faust | none expected | it compiles to C++. It does not suit a solver with a data-dependent loop (assumed). | only generated files, and the circuit must be rewritten |
| Cmajor | none shown for this problem | GPLv3-or-later or commercial licence. LLVM JIT, or generated C++ (source). | only generated C++ |
| own code generator (Python to C++) | what the generator does, for example unrolled lanes | the generator becomes the real source | possible if the C++ is committed. Maintainers then maintain 2 things. |
| GCC against clang | unknown, E4 measures it | nothing | yes |

### 3.6 (f) Hand-written or JIT machine code

- C++ at `-O3` is already high-speed machine code. SIMD intrinsics give most of the control that assembly gives.
- Hand assembly on top of intrinsics: 1.0 to 1.2 times (judgement). It needs arm64, ARMv7 and x86_64 versions. The web build has no assembly.
- JIT: the circuit is fixed at compile time, so a JIT has only constants to specialise. A native JIT does not run in the web build.
- Upstream cannot review or maintain it (judgement). **Do not do this.**

## 4. Literature

"Summary" means that I read a search result summary only. This machine cannot open the pages. Treat every claim of a "summary" row as not checked.

### 4.1 Papers

| # | source | claim | use here | read |
|---|---|---|---|---|
| 1 | Holters, Zölzer, *A Generalized Method for the Derivation of Non-linear State-Space Models from Circuit Schematics*, 2015. https://new.eurasip.org/Proceedings/Eusipco/Eusipco2015/papers/1570103545.pdf | builds a nonlinear state-space model from a schematic | lemus has a hand-made form of this. A general solver would not be faster than the hand-made chain (judgement). | summary |
| 2 | Yeh, Abel, Smith, *Automated physical modeling of nonlinear audio circuits for real-time audio effects, Part I*, 2010. https://ccrma.stanford.edu/~dtyeh/papers/yeh10_taslp.pdf | DK method. Tables can replace the run-time solve. | tables fit a small number of nonlinear inputs. This filter has many. | summary |
| 3 | Holmes, van Walstijn, *Improving the robustness of the iterative solver in state-space modelling of guitar distortion circuitry*, 2015. https://pureadmin.qub.ac.uk/ws/files/17395135/improving_the_robustness.pdf | step damping makes Newton converge in hard cases | lemus already limits steps (`:346-389`). It can change the worst case, not the mean. | summary |
| 4 | Holters, Zölzer, *A k-d tree based solution cache* (title cut in the search result), 2016. https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_treecachesolver_EUSIPCO16.pdf | cached start values reduce iterations. Damping and homotopy help. | the default patch already needs about 1 iteration (computed). Little to gain there. | summary |
| 5 | Mačák, Holters, Schimmel, *Simulation of Fender type guitar preamp using approximation and state-space model*, 2012. https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Mačák-Holters-Schimmel-2012-Simulation-of-Fender-Type-Guitar-Preamp-using-Approximation-and-State-Space-Model.pdf | small bilinear tables replace parts of the solve | possible for the buffer and `tanh` curves | summary |
| 6 | Bernardini and co-authors, wave digital Newton-Raphson, 2021. https://re.public.polimi.it/bitstream/11311/1203185/1/WD_NR_TASLP_Bernardini_etal_2021_RG.pdf | Newton in the wave domain for circuits with several nonlinear parts | a change of formulation. A new model, gain unknown. | summary |
| 7 | D'Angelo, Välimäki, *Generalized Moog ladder filter, Part II: explicit nonlinear model through a novel delay-free loop implementation method*, 2014. Record: https://aaltodoc.aalto.fi/items/08b88f1e-4cc4-4dee-a53f-8aa63c5c5da4 | an explicit nonlinear zero-delay ladder without iteration | the base of a new, cheaper filter. It does not model the rails and buffers of lemus (assumed). | summary |
| 8 | Huovilainen, *Non-linear digital implementation of the Moog ladder filter*, 2004. https://dafx.de/paper-archive/2004/P_061.PDF | a simple nonlinear ladder with a delayed feedback and oversampling | the cheap end of the scale, like Mz101 | summary |
| 9 | Ducceschi, Bilbao, *Non-iterative simulation methods for virtual analog modelling*, 2022. https://cris.unibo.it/retrieve/50aa41af-7920-496e-8bba-7ca3824e9ba3/Non-Iterative_Simulation_Methods_for_Virtual_Analog_Modelling.pdf | stable schemes with one linear solve per sample | could remove the iteration. lemus is near 1 iteration already on easy patches, so the gain is mainly a fixed worst case (judgement). | summary |
| 10 | *Non-iterative numerical simulation in virtual analog: a framework incorporating current trends*, 2025, authors not seen. https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_6.pdf | a framework for non-iterative methods | as 9 | summary |
| 11 | Parker, Zavalishin, Le Bivic, *Reducing the aliasing of nonlinear waveshaping using continuous-time convolution*, 2016. https://dafx.de/paper-archive/details/vem_XXF5qBbfiWOH2RVVAA | antiderivative antialiasing reduces aliasing without high oversampling | for memoryless parts such as the VCA `tanh` | summary |
| 12 | Holters, *Antiderivative antialiasing for stateful systems*, 2020. https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/applsci-10-00020-v2.pdf | the method extends to systems with state | the way to a 1x filter. Work on this solver is research. | summary |
| 13 | Chowdhury, *A comparison of virtual analog modelling techniques for desktop and embedded implementations*, 2020. https://arxiv.org/pdf/2009.02833 | compares the CPU cost and accuracy of method families | context for the choice of method. I saw no number that I can use. | summary |
| 14 | Chowdhury and co-authors, *chowdsp_wdf: an advanced C++ library for wave digital circuit modelling*, 2022. https://arxiv.org/pdf/2210.12554 | voices in 4 float lanes: up to 4 times (an estimate) | supports the upper value of `S` in 3.4 | summary, and the project README |
| 15 | Wright, Damskägg, Välimäki, *Real-time black-box modelling with recurrent neural networks*, 2019. https://acris.aalto.fi/ws/portalfiles/portal/36768418/ELEC_Wright_Real_time_black_box_DAFx2019.pdf | a neural network can model a distortion circuit in real time | see below | summary |
| 16 | Simionato, Fasciani, *Comparative study of state-based neural networks for virtual analog audio effects modeling*, 2024. https://arxiv.org/pdf/2405.04124 | compares network types for accuracy and cost | see below | summary |

Neural and surrogate models: a network must follow cutoff and resonance at audio rate, and self-oscillate. 8 notes must cost less than 120 ns per internal sample each. I found no source that shows this. I do not recommend it (judgement).

I did not find or read Zavalishin's book on zero-delay feedback filters, or work on port-Hamiltonian methods.

### 4.2 Code that I read

| project | commit | what I saw | use here |
|---|---|---|---|
| lemus, https://github.com/lemus-dev/lemus | 7620196b | filter documents and CPU history | sections 2.3, 3.2, 3.3 |
| ACME.jl, https://github.com/HSU-ANT/ACME.jl | 006e854 | Holters' solvers: hand-written LU, start-value cache, homotopy | lemus already reduces to 2 × 2 |
| sst-filters, https://github.com/surge-synthesizer/sst-filters | 83ca02c | 4 voices in SIMD lanes, SSE code, SIMDe for NEON | a model for (d), GPL-3.0-or-later |
| math_approx, https://github.com/Chowdhury-DSP/math_approx | e1614a4 | fast `exp`, `log`, `tanh` | candidates for (b) |
| Arm optimized routines, https://github.com/ARM-software/optimized-routines | 6af9c3f | vector `exp`, `expm1`, `log`, `tan`, `tanh` in double, MIT OR Apache-2.0 | ready vector math for (d) on arm64 |
| ISPC, https://github.com/ispc/ispc | e6503ae | README and documents | 3.5 |
| Cmajor, https://github.com/cmajor-lang/cmajor | 1c1056b | README and licence | 3.5 |
| Faust, https://github.com/grame-cncm/faust | 4f5cb33 | README | 3.5 |

## 5. Licence

This is an engineering reading. It is not legal advice.

| fact | source |
|---|---|
| lemus is AGPL-3.0. It states no "or later". | `src/sh101/LICENSE`, `src/README.md` |
| Upstream is GPL-3.0-or-later. | upstream README |
| GPL-3.0 section 13 and AGPL-3.0 section 13 allow one combined program. | licence texts |

A merge upstream means:

- Upstream accepts AGPL-3.0 files in a GPL-3.0-or-later project. Each part keeps its licence.
- The network clause of the AGPL applies to the combination. Distribution of a local or web build is not network use in this project's reading (`src/README.md`).
- Each binary must carry the AGPL text and notices, and its complete source must be available.
- Changed files must say that they were changed, with a date.
- The combined program cannot move to a later GPL version only, because lemus allows AGPL 3.0 only.
- **A fast rewrite of lemus code is still a derivative work.** It stays AGPL-3.0. SIMD or another language does not change this.

Upstream has no CONTRIBUTING file (commit 7eb13e4). Its README asks for issues, discussions and Discord. **Ask the upstream owner about AGPL before anyone starts (d).** Other routes: keep lemus as an optional build part, or ask the lemus author for a second licence.

## 6. Experiments, cheapest first

The workflow `.github/workflows/lemus-experiments.yml` runs E2 to E6 on a push to `feat/lemus-analysis`. None of these results exist yet. `src/` is not changed.

| # | experiment | cost | settles | result that changes this report |
|---|---|---|---|---|
| E1 | run the CI Android benchmark (artifact `bench-android` of the `MONO` workflow) on a real A16 | owner's phone, minutes. No code. | the assumed factor 2.163 | a factor of 1.6 lowers the need from 5.3 to about 3.9 times |
| E2 | full instruction profile: default, noise, lead (job `native`) | 1 CI run | the unknown 46 %, and `p` in 3.4 | a filter share above 60 % raises the value of a filter-only change |
| E3 | solver counts at 1x, 2x, 4x (job `sound`) | same run | iterations, retries, failures, coefficient updates | a mean above 2 lowers the lane gain and raises the value of a better solver |
| E4 | flags, LTO, PGO, GCC against clang (jobs `ndk`, `time`, `native`) | same run | level (a) | more than 1.3 times raises the total |
| E5 | variants: caches, Padé, inline math, float, hold 8, 1 or 2 iterations, 1x, 4x. Time and sound. | same run | levels (b) and (c), and their sound cost | a large residual for a variant removes it |
| E6 | lane kernel: the filter equations as double, float, double × 2, float × 4 (job `native`) | same run | `S` in 3.4 | float × 4 below 2.5 times of float scalar: the target is not reachable with lemus by (d) |
| E7 | listening test of the variants that pass E5 | the owner, 1 hour. The workflow must then upload the audio. | sound cost | the owner rejects a variant |
| E8 | prototype of the whole voice in lanes, 1 patch path | days of work | `p` and the real total | the real decision on (d) |

Limits of the experiments:

- E3 and E5 (sound) run on x86_64. E4 and E5 (time) run on an arm64 VM, not on a phone.
- The E6 kernel has no rail limits or retries. Only its ratios have a meaning.
- The residual in decibels has no meaning for self-oscillation or for noise at another rate. Use the spectrum columns there.

## 7. What I did not check

- No project code ran on this machine. I did not compile the experiments. CI must show that they build.
- No speed-up is measured.
- No time on any phone or handheld.
- The share of time by function. I have instructions only, and only 54 % of them.
- Iterations per sample at 2x.
- The literature beyond search summaries.
- The MSVC, Miyoo and web builds with any change.
- The upstream owner's view on AGPL.

## 8. Papers to fetch

The measurements decide more than the papers do. These could change a conclusion.

| # | title | direct PDF | what it could change |
|---|---|---|---|
| 1 | Non-iterative simulation methods for virtual analog modelling | https://cris.unibo.it/retrieve/50aa41af-7920-496e-8bba-7ca3824e9ba3/Non-Iterative_Simulation_Methods_for_Virtual_Analog_Modelling.pdf | "explicit filter: not lemus" (3.3) |
| 2 | chowdsp_wdf: an advanced C++ library for wave digital circuit modelling | https://arxiv.org/pdf/2210.12554 | the lane speed-up `S` |
| 3 | Antiderivative antialiasing for stateful systems | https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2020/10/applsci-10-00020-v2.pdf | the risk of the 1x option |
| 4 | Non-iterative numerical simulation in virtual analog (DAFx25) | https://dafx25.dii.univpm.it/wp-content/uploads/2025/09/DAFx25_paper_6.pdf | as 1 |
| 5 | A comparison of virtual analog modelling techniques for desktop and embedded implementations | https://arxiv.org/pdf/2009.02833 | the choice of method on small CPUs |
| 6 | Improving the robustness of the iterative solver | https://pureadmin.qub.ac.uk/ws/files/17395135/improving_the_robustness.pdf | the worst case with an iteration cap |
| 7 | A k-d tree based solution cache | https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_treecachesolver_EUSIPCO16.pdf | iterations on hard patches |
