# DSP load profiling (MainDSP)

The Ampero Mini runs 64-sample stereo frames at 44.1 kHz on the MainDSP
(i.MX RT1052 Cortex-M7 @ 600 MHz). **One frame = 1.451,25 µs ≈ 100 % of the DSP
budget.** The DSP load meter on the Home/Edit screen shows the peak frame time
(µs) of the current patch, smoothed, as a percentage of that budget.

## 1. Total load (normal build)

`make dsp mcu` → the `DSP xx%` widget shows the whole chain. Use it to compare
before/after builds on the same patch.

## 2. Per-slot load on the pedal (debug build)

Every chain slot can be measured individually without changing the MCU/GUI:

```bash
make clean
make dsp DSP_PROFILE_SLOTS=1 DSP_PROFILE_SLOT_IDX=N
make mcu                      # MCU firmware is unchanged
```

With `DSP_PROFILE_SLOTS=1`, MainDSP times each slot with `DWT->CYCCNT` inside
`dsp_run_slot()` (`MainDSP/Audio/app_algorithm.c`). When `DSP_PROFILE_SLOT_IDX`
is 0..8, the existing `DSP xx%` widget reports **that slot's** smoothed peak
instead of the whole chain:

| `DSP_PROFILE_SLOT_IDX` | Slot (default chain order) |
|---:|---|
| 0 | FX1 |
| 1 | FX2 |
| 2 | AMP |
| 3 | NR |
| 4 | CAB |
| 5 | EQ |
| 6 | FX3 |
| 7 | DLY |
| 8 | REVB |

> With *Any Effect in Any Block* the index is the **chain position** (0..8);
> a custom mapping stores the effect there.

Build with `DSP_PROFILE_SLOTS=0` (default) for normal firmware — the profiler
code is compiled out and costs zero cycles.

## 3. Test patch matrix

Create these presets (all effects OFF except the one under test) and note the
`DSP %` on screen for each. Repeat with the normal build for total load and with
the per-slot build if you want the exact slot breakdown.

| Patch | Content | What it isolates |
|---|---|---|
| P0 | all slots OFF, Empty amp/cab | base pipeline overhead (I/O, EQ, conversions) |
| P1 | FX1 = Poly Whammy +12 st, rest OFF | Whammy typical cost |
| P2 | FX1 = Poly Whammy +24 st, rest OFF | Whammy worst case (1 hop/block) |
| P3 | AMP = NAM A2 Lite C8, rest OFF | NAM A2 Lite cost |
| P4 | CAB = IR Factory 1, rest OFF | CAB IR convolution cost |
| P5 | DLY = Native Tape Delay, REVB = Native Plate, rest OFF | delays/reverbs pair |
| P6 | P1 + P3 + P4 + P5 enabled | worst-case full chain stress |
| P7 | stock preset of your choice (reference) | regression baseline |

Record values in a small table (build / DSP % / date) so each optimisation can
be compared against the baseline.

## 4. Host A/B microbench

See `Tools/bench/README.md` (`python3 Tools/bench/bench_effects.py`) for the
fast relative benchmark of the native effects with/without FMA and `-O3`.
