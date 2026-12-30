# Host DSP microbenchmarks (`Tools/bench`)

Quick A/B harness for the native C DSP effects, compiled for the **host PC** with
the same engine sources used by `MainDSP`. It measures nanoseconds per 64-sample
stereo frame (the exact MainDSP block size at 44.1 kHz) for several compile
variants:

| Variant | Flags |
|---|---|
| `O2` | `-O2 -march=native -ffp-contract=off` |
| `O3` | `-O3 -march=native -ffp-contract=off` |
| `O3+FMA` | `-O3 -march=native -ffp-contract=fast` |

> This is a **relative** benchmark to validate compiler-flag changes quickly on
> the development machine (x86). Absolute M7 cycle numbers always come from the
> pedal itself (see `Docs/DSP_PROFILING.md`).

## Usage

```bash
python3 Tools/bench/bench_effects.py            # full table (default 1500 frames)
python3 Tools/bench/bench_effects.py --frames 4000 --json bench.json
```

Requirements: host `gcc`/`cc` and Python 3. The NAM A2 models are generated
synthetically at runtime using `Tools/nam_tool.py` (no external files needed).

## What is covered

- `bench_native_fx.c` — all native effects exposed by `NativeFX`:
  Poly Whammy (+12 / +24 st), Native OD, Stone Pha, Barber Pha, Zoom Pitch SHFT,
  Zoom Vibrato, Zoom RackComp, Native Gate, Native PEQ, Native Tape Delay,
  Zoom LoFi Delay, Native Plate Reverb, Native Shimmer Reverb.
- `bench_nam_a2.c` — NAM A2 Lite engine with two synthetic models:
  "A2 Lite C8 gated" (2 arrays, 6+4 layers, bottleneck 4) and "Nano C4".
- CAB IR (`cabinet_ir.c`) is CMSIS/ARM-specific and is **not** in this host
  harness; use the on-device DSP load meter for it.

## Baseline (2026-12-30, host x86, ns per 64-sample stereo frame — lower is better)

| Effect | O2 | O3 | O3+FMA | O3+FMA vs O2 |
|---|---:|---:|---:|---:|
| Poly Whammy (+12 st) | 19596 | 19835 | 16499 | **1.19x** |
| Poly Whammy (+24 st) | 38060 | 38057 | 31792 | **1.20x** |
| Native OD (2x) | 756 | 748 | 736 | 1.03x |
| Stone Pha | 1386 | 1517 | 1645 | 0.84x |
| Barber Pha | 5307 | 5330 | 4175 | **1.27x** |
| Zoom Pitch SHFT | 1183 | 1152 | 937 | **1.26x** |
| Zoom Vibrato | 1664 | 1619 | 1391 | **1.20x** |
| Zoom RackComp | 1206 | 1202 | 1042 | **1.16x** |
| Native Gate | 620 | 616 | 580 | 1.07x |
| Native PEQ 4-band | 941 | 962 | 866 | 1.09x |
| Native Tape Delay | 1910 | 2027 | 1787 | 1.07x |
| Zoom LoFi Delay | 1641 | 1702 | 1456 | **1.13x** |
| Native Plate Reverb | 3983 | 3517 | 3230 | **1.23x** |
| Native Shimmer Reverb | 3903 | 3470 | 3135 | **1.24x** |
| NAM A2 Lite C8 gated | 12164 | 12947 | 12521 | 0.97x* |
| NAM Nano C4 | 3599 | 3810 | 3585 | 1.00x* |

\* On x86 the NAM loops are already auto-vectorised by GCC; FMA gains are less
visible there. On the Cortex-M7 (scalar FPv5-SP, no auto-vectorisation) the
firmware objects show the direct effect: `nam_a2_engine.o` went from
**0 → 128 VFMA** instructions (and `poly_whammy.o` 0 → 101, `native_fx_engines.o`
0 → 156, `cabinet_ir.o` 0 → 45). Validate the real gain on the pedal.
