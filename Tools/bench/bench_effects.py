#!/usr/bin/env python3
"""Host microbenchmark suite for Champs Lab native DSP effects.

Compiles the native C effects for the host (x86) with several optimisation
variants and reports ns per 64-sample stereo frame (the MainDSP block size).

Variants:
  O2            -O2 -march=native -ffp-contract=off
  O3            -O3 -march=native -ffp-contract=off
  O3+FMA        -O3 -march=native -ffp-contract=fast

Note: this is a *relative* benchmark to validate compiler-flag changes quickly
on the PC; final numbers always come from the pedal's own DSP load meter.

Usage:
  python3 Tools/bench/bench_effects.py [--frames N] [--json out.json]
"""
import argparse
import json
import random
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = REPO_ROOT / "Tools"
EFFECTS_DIR = REPO_ROOT / "Components" / "Effects"
NATIVE_DIR = EFFECTS_DIR / "NativeFX"
ZOOM_DIR = EFFECTS_DIR / "Custom" / "ZoomMS70-CDR"
BENCH_DIR = Path(__file__).resolve().parent

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
import nam_tool  # noqa: E402


VARIANTS = [
    ("O2", ["-O2", "-march=native", "-ffp-contract=off"]),
    ("O3", ["-O3", "-march=native", "-ffp-contract=off"]),
    ("O3+FMA", ["-O3", "-march=native", "-ffp-contract=fast"]),
]

NATIVE_SOURCES = [
    BENCH_DIR / "bench_native_fx.c",
    NATIVE_DIR / "native_arena.c",
    NATIVE_DIR / "native_fx_engines.c",
    NATIVE_DIR / "native_fx_registry.c",
    ZOOM_DIR / "stone_pha.c",
    ZOOM_DIR / "zoom_rack_comp.c",
    ZOOM_DIR / "zoom_vibrato.c",
    ZOOM_DIR / "zoom_pitch_shft.c",
    ZOOM_DIR / "zoom_lofi_delay.c",
    EFFECTS_DIR / "Custom" / "poly_whammy.c",
    EFFECTS_DIR / "Custom" / "barber_pha.c",
    EFFECTS_DIR / "Custom" / "waveod" / "green_drive.c",
    EFFECTS_DIR / "Custom" / "waveod" / "dark_muff_lite.c",
    EFFECTS_DIR / "Custom" / "waveod" / "treble_boost.c",
    EFFECTS_DIR / "Custom" / "waveod" / "rodent_dist.c",
    EFFECTS_DIR / "Custom" / "waveod" / "round_fuzz.c",
    EFFECTS_DIR / "Custom" / "waveod" / "morning_glory.c",
]
NATIVE_DEFS = [
    "-DNATIVE_FX_HOST_TEST",
    "-DSTONE_PHA_HOST_TEST",
    "-DPOLY_WHAMMY_HOST_TEST",
]


def _make_synthetic_nam(layer_configs, seed=42, head_scale=0.15):
    rng = random.Random(seed)
    arrays_for_count = []
    for idx, lc in enumerate(layer_configs):
        c = lc["channels"]
        arrays_for_count.append({
            "input_size": lc.get("input_size", 1 if idx == 0 else layer_configs[idx - 1]["channels"]),
            "condition_size": lc.get("condition_size", 1),
            "channels": c,
            "bottleneck": lc.get("bottleneck", c),
            "head_size": lc.get("head_size", 1 if idx == len(layer_configs) - 1 else c),
            "kernel_size": lc.get("kernel_size", 3),
            "num_layers": len(lc["dilations"]),
            "activation": 0,
            "gated": 1 if lc.get("gated", False) else 0,
            "head_bias": 1 if lc.get("head_bias", False) else 0,
            "layer1x1_active": 1 if (lc.get("layer1x1", {"active": True}).get("active", True) if isinstance(lc.get("layer1x1"), dict) else lc.get("layer1x1", True)) else 0,
            "head1x1_active": 1 if (lc.get("head1x1", {"active": False}).get("active", False) if isinstance(lc.get("head1x1"), dict) else lc.get("head1x1", False)) else 0,
            "groups_input": lc.get("groups_input", 1),
            "dilations": lc["dilations"],
        })
    n_weights = nam_tool.expected_weights(arrays_for_count)
    weights = [rng.uniform(-0.25, 0.25) for _ in range(n_weights)]
    weights.append(head_scale)
    return {
        "version": "0.5.4",
        "architecture": "WaveNet",
        "sample_rate": 44100,
        "metadata": {"name": "Bench"},
        "config": {"layers": layer_configs, "head_scale": head_scale},
        "weights": weights,
    }


def _nam_models():
    lite = _make_synthetic_nam([
        {
            "input_size": 1, "condition_size": 1, "head_size": 4,
            "channels": 8, "bottleneck": 4, "kernel_size": 3,
            "dilations": [1, 2, 4, 8, 16, 32],
            "activation": {"type": "LeakyReLU", "negative_slope": 0.05},
            "gated": True, "head_bias": False,
            "layer1x1": {"active": True}, "head1x1": {"active": False},
            "groups_input": 2,
        },
        {
            "input_size": 8, "condition_size": 1, "head_size": 1,
            "channels": 6, "bottleneck": 4, "kernel_size": 3,
            "dilations": [1, 2, 4, 8],
            "activation": "SiLU", "gated": False, "head_bias": True,
            "layer1x1": {"active": True}, "head1x1": {"active": False},
            "groups_input": 1,
        },
    ], seed=202)
    nano = _make_synthetic_nam([
        {
            "input_size": 1, "condition_size": 1, "head_size": 1,
            "channels": 4, "bottleneck": 4, "kernel_size": 3,
            "dilations": [1, 2, 4, 8],
            "activation": "Tanh", "gated": False, "head_bias": True,
            "layer1x1": {"active": True}, "head1x1": {"active": False},
        },
    ], seed=303)
    return {"NAM A2 Lite C8 gated": lite, "NAM Nano C4": nano}


def _build(cc, out_exe, sources, flags, defines, includes):
    cmd = [cc, "-std=c99", *flags, "-Wall", *defines, *[f"-I{d}" for d in includes],
           *[str(s) for s in sources], "-lm", "-o", str(out_exe)]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"compile failed:\n{' '.join(cmd)}\n{res.stderr}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=1500)
    ap.add_argument("--json", type=str, default="")
    args = ap.parse_args()

    cc = shutil.which("gcc") or shutil.which("cc") or shutil.which("clang")
    if not cc:
        print("No host C compiler found", file=sys.stderr)
        return 1

    results = {}  # variant -> {effect: ns}
    with tempfile.TemporaryDirectory(prefix="champs_bench_") as tmp:
        tmpd = Path(tmp)
        includes = [EFFECTS_DIR]
        for vname, vflags in VARIANTS:
            exe = tmpd / f"bench_native_{vname.replace('+', '_')}"
            _build(cc, exe, NATIVE_SOURCES, vflags, NATIVE_DEFS, includes)
            run = subprocess.run([str(exe), "ALL", str(args.frames)], capture_output=True, text=True)
            if run.returncode != 0:
                raise RuntimeError(f"bench failed ({vname}): {run.stderr}")
            if not any(l.startswith("RESULT,") for l in run.stdout.splitlines()):
                sys.stderr.write(f"[debug {vname}] stdout={run.stdout!r} stderr={run.stderr!r}\n")
            vals = {}
            for line in run.stdout.splitlines():
                if line.startswith("RESULT,"):
                    _, name, ns = line.split(",", 2)
                    vals[name] = float(ns)
            results[vname] = vals

        # NAM A2 engine (compiled with -DNAM_A2_HOST_TEST; source has pragma O3)
        nam_models = _nam_models()
        for mname, doc in nam_models.items():
            hdr, weights = nam_tool.parse_nam_json(doc)
            blob = nam_tool.pack_nama2(hdr, weights, fp16=False)
            model_path = tmpd / (mname.replace(" ", "_") + ".nama2")
            model_path.write_bytes(blob)
            for vname, vflags in VARIANTS:
                exe = tmpd / f"bench_nam_{vname.replace('+', '_')}"
                _build(cc, exe, [BENCH_DIR / "bench_nam_a2.c", EFFECTS_DIR / "nam_a2_engine.c"],
                       vflags, ["-DNAM_A2_HOST_TEST"], [EFFECTS_DIR])
                frames = max(200, args.frames // 3)
                run = subprocess.run([str(exe), str(model_path), str(frames)], capture_output=True, text=True)
                if run.returncode != 0:
                    raise RuntimeError(f"nam bench failed ({vname}, {mname}): {run.stderr}")
                for line in run.stdout.splitlines():
                    if line.startswith("RESULT,"):
                        parts = line.split(",")
                        results.setdefault(vname, {})[mname] = float(parts[2])

    # Print markdown table
    names = list(results.get("O2", {}).keys())
    hdr = "| Effect | " + " | ".join(v for v, _ in VARIANTS) + " | O3 vs O2 | O3+FMA vs O2 |"
    print(hdr)
    print("|---|" + "---:|" * len(VARIANTS) + "---:|---:|")
    for n in names:
        row = [n]
        for v, _ in VARIANTS:
            row.append(f"{results.get(v, {}).get(n, float('nan')):.1f}")
        o2 = results.get("O2", {}).get(n, float("nan"))
        o3 = results.get("O3", {}).get(n, float("nan"))
        fma = results.get("O3+FMA", {}).get(n, float("nan"))
        row.append(f"{o2 / o3:.2f}x" if o3 else "-")
        row.append(f"{o2 / fma:.2f}x" if fma else "-")
        print("| " + " | ".join(row) + " |")
    print("\n(valores em ns por frame de 64 amostras estéreo no PC host; menores = melhor)")

    if args.json:
        Path(args.json).write_text(json.dumps(results, indent=2), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
