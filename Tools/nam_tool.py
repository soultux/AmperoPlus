#!/usr/bin/env python3
"""
nam_tool.py - NAM A2 Lite (.nam -> .nama2) converter, inspector, offline renderer,
and USB-C MIDI SysEx uploader for Hotone Ampero Mini (V2.2 custom firmware).

Zero mandatory external dependencies (pure Python 3 stdlib).
Optional USB-C MIDI upload uses `mido` (recommended) or Linux ALSA `amidi`.

Examples:
  # Convert a .nam A2 Lite capture to .nama2 (fp16 weights, <= 32 KiB)
  python3 Tools/nam_tool.py convert my_amp.nam -o my_amp.nama2 --name "JCM800 Lite"

  # Inspect a .nam or .nama2 file and estimate MainDSP Cortex-M7 CPU load
  python3 Tools/nam_tool.py inspect my_amp.nama2

  # Render a dry WAV file through the .nama2 model offline (reference check)
  python3 Tools/nam_tool.py render my_amp.nama2 --in dry.wav --out wet.wav

  # Upload directly to AMP slot 60..67 (slot index 0..7) over USB-C MIDI
  python3 Tools/nam_tool.py upload my_amp.nam --slot 0 --name "JCM800 Lite"

  # List or delete NAM A2 Lite slots on a connected Ampero Mini
  python3 Tools/nam_tool.py list
  python3 Tools/nam_tool.py delete --slot 0
"""

import argparse
import array
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import wave
import zlib

# ---------------------------------------------------------------------------
# Shared .nama2 Binary Format Constants (must match nam_a2_format.h)
# ---------------------------------------------------------------------------

NAM_A2_MAGIC = 0x32414D4E  # 'NMA2' little-endian
NAM_A2_FORMAT_VERSION = 2
NAM_A2_MAX_SLOTS = 8
NAM_A2_SLOT_BYTES = 32 * 1024
NAM_A2_NAME_LEN = 32

NAM_A2_MAX_ARRAYS = 4
NAM_A2_MAX_LAYERS_PER_ARRAY = 24
NAM_A2_MAX_CHANNELS = 16
NAM_A2_MAX_BOTTLENECK = 16
NAM_A2_MAX_KERNEL = 16
NAM_A2_MAX_DILATION = 512
NAM_A2_MAX_WEIGHTS = 15900
NAM_A2_RING_POOL_FLOATS = 40960
NAM_A2_BLOCK_SIZE = 64

NAM_A2_HEADER_SIZE = 72 + NAM_A2_MAX_ARRAYS * 188
NAM_A2_CRC_OFFSET = 68
NAM_A2_FLAG_FP16_WEIGHTS = 1 << 0
NAM_A2_FLAG_RESAMPLE_48K = 1 << 1

# Activation enum (must match NamA2Activation_t in nam_a2_format.h)
ACT_NAME_TO_ID = {
    "tanh": 0,
    "hardtanh": 1,
    "fasttanh": 2,
    "relu": 3,
    "leakyrelu": 4,
    "leaky_relu": 4,
    "silu": 5,
    "swish": 5,
    "sigmoid": 6,
    "hardswish": 7,
    "hard_swish": 7,
    "gelu": 8,
    "identity": 9,
    "none": 9,
    "linear": 9,
}

ACT_ID_TO_NAME = {
    0: "Tanh",
    1: "HardTanh",
    2: "FastTanh",
    3: "ReLU",
    4: "LeakyReLU",
    5: "SiLU",
    6: "Sigmoid",
    7: "HardSwish",
    8: "GELU",
    9: "Identity",
}

# Struct formats (little-endian, matching NamA2LayerArrayDesc_t & NamA2Header_t)
# NamA2LayerArrayDesc_t (188 bytes): 6x uint16 + 8x uint8 + 24 dilations (uint16)
# + 24 kernel sizes + 24 activations + 24 gating modes (uint8) + 24 fp16 slopes.
ARRAY_DESC_FMT = "<6H8B24H24B24B24B24H"
assert struct.calcsize(ARRAY_DESC_FMT) == 188

# Fixed part of NamA2Header_t (72 bytes):
#   uint32 magic, uint16 format_ver, uint16 flags, 32s name,
#   uint32 sample_rate, float input_gain, float output_gain, float head_scale,
#   uint8 num_arrays, 3s reserved, uint32 num_weights, uint32 payload_bytes, uint32 crc32
HEADER_FIXED_FMT = "<IHH32sIfffB3sIII"
assert struct.calcsize(HEADER_FIXED_FMT) == 72
assert struct.calcsize(HEADER_FIXED_FMT) + NAM_A2_MAX_ARRAYS * struct.calcsize(ARRAY_DESC_FMT) == NAM_A2_HEADER_SIZE

# USB-C MIDI SysEx protocol constants (must match MidiDeal.h)
HOTONE_SYSEX_PREFIX = bytes([0x21, 0x25, 0x7F, 0x4D, 0x50, 0x2D, 0x32])
SYSEX_CMD_REQUEST = 0x11
SYSEX_CMD_SEND = 0x12
ADDR_NAM_A2_UPLOAD_BEGIN = 0x00021800
ADDR_NAM_A2_UPLOAD_CHUNK = 0x00021801
ADDR_NAM_A2_UPLOAD_COMMIT = 0x00021802
ADDR_NAM_A2_DELETE_SLOT = 0x00021803
SYSEX_CHUNK_BYTES = 24


# ---------------------------------------------------------------------------
# IEEE 754 FP16 Helpers & CRC-32
# ---------------------------------------------------------------------------

def fp32_to_fp16(val: float) -> int:
    """Convert Python float to IEEE 754 binary16 uint16 (clamping overflow to max finite)."""
    if math.isnan(val):
        return 0x7E00
    if math.isinf(val):
        return 0xFBFF if val < 0 else 0x7BFF
    # Clamp to IEEE 754 binary16 finite range [-65504, 65504]
    if val > 65504.0:
        val = 65504.0
    elif val < -65504.0:
        val = -65504.0
    return struct.unpack("<H", struct.pack("<e", val))[0]


def fp16_to_fp32(h: int) -> float:
    """Convert IEEE 754 binary16 uint16 to Python float."""
    return struct.unpack("<e", struct.pack("<H", h & 0xFFFF))[0]


def compute_blob_crc32(blob: bytes) -> int:
    """IEEE 802.3 CRC-32 with the crc32 header field zeroed (matches nam_a2_compute_blob_crc32)."""
    if len(blob) < NAM_A2_HEADER_SIZE:
        return 0
    crc = zlib.crc32(blob[:NAM_A2_CRC_OFFSET], 0)
    crc = zlib.crc32(b"\x00\x00\x00\x00", crc)
    crc = zlib.crc32(blob[NAM_A2_CRC_OFFSET + 4:], crc)
    return crc & 0xFFFFFFFF


def _next_pow2(v: int) -> int:
    p = 64
    while p < v:
        p <<= 1
    return p


# ---------------------------------------------------------------------------
# Weight Count & DSP Load Estimation
# ---------------------------------------------------------------------------

def expected_weights(arrays: list) -> int:
    """Compute exact expected fp32 weight count (must match nam_a2_expected_weights)."""
    total = 0
    if not arrays or len(arrays) > NAM_A2_MAX_ARRAYS:
        return 0
    for idx, arr in enumerate(arrays):
        c = arr["channels"]
        b = arr["bottleneck"] or c
        g = arr["groups_input"] or 1
        h1_active = bool(arr["head1x1_active"])
        h1_out = arr["head1x1_out_channels"] if h1_active else arr["head_size"]
        if h1_out == 0:
            h1_out = arr["head_size"]
        head_in = h1_out if h1_active else b
        head_h = arr["head_size"]
        head_k = arr["head_kernel_size"] or 1
        n_layers = len(arr["dilations"])

        if idx > 0:
            prev = arrays[idx - 1]
            if (
                arr["input_size"] != prev["channels"]
                or head_in != prev["head_size"]
            ):
                return 0

        if (
            c <= 0 or c > NAM_A2_MAX_CHANNELS
            or b <= 0 or b > NAM_A2_MAX_BOTTLENECK
            or n_layers <= 0 or n_layers > NAM_A2_MAX_LAYERS_PER_ARRAY
            or arr["input_size"] <= 0 or arr["input_size"] > NAM_A2_MAX_CHANNELS
            or arr["condition_size"] != 1
            or head_h <= 0 or head_h > NAM_A2_MAX_CHANNELS
            or head_k <= 0 or head_k > NAM_A2_MAX_KERNEL
            or (arr.get("groups_input_mixin", 1) or 1) != 1
            or (c % g) != 0
            or (h1_active and (h1_out <= 0 or h1_out > NAM_A2_MAX_CHANNELS))
            or len(arr["kernel_sizes"]) != n_layers
            or len(arr["activations"]) != n_layers
            or len(arr["gating_modes"]) != n_layers
            or len(arr["leaky_slopes"]) != n_layers
        ):
            return 0

        total += c * arr["input_size"]
        for l in range(n_layers):
            k = arr["kernel_sizes"][l]
            d = arr["dilations"][l]
            gated = 1 if arr["gating_modes"][l] != 0 else 0
            conv_out = (2 * b) if gated else b
            if (
                k <= 0 or k > NAM_A2_MAX_KERNEL
                or d <= 0 or d > NAM_A2_MAX_DILATION
                or arr["gating_modes"][l] > 2
                or arr["activations"][l] > 9
                or (conv_out % g) != 0
            ):
                return 0
            total += conv_out * (c // g) * k + conv_out
            total += conv_out * arr["condition_size"]
            if arr["layer1x1_active"]:
                total += c * b + c
            if h1_active:
                total += h1_out * b + h1_out

        total += head_h * head_in * head_k
        if arr["head_bias"]:
            total += head_h
    return total


def estimate_dsp_load(hdr: dict) -> dict:
    """Estimate MACs/sample, SDRAM ring usage, and Cortex-M7 @ 600 MHz CPU load."""
    arrays = hdr["arrays"]
    macs = 0
    activations = 0
    ring_floats = 0
    warnings = []

    for idx, arr in enumerate(arrays):
        c = arr["channels"]
        b = arr["bottleneck"] or c
        g = arr["groups_input"] or 1
        h1_active = bool(arr["head1x1_active"])
        h1_out = arr.get("head1x1_out_channels", 0) if h1_active else arr["head_size"]
        if h1_active and not h1_out:
            h1_out = arr["head_size"]
        head_in = h1_out if h1_active else b
        head_h = arr["head_size"]
        head_k = arr["head_kernel_size"] or 1
        head_bias = bool(arr["head_bias"])

        macs += c * arr["input_size"]
        for l, dil in enumerate(arr["dilations"]):
            k = arr["kernel_sizes"][l]
            gated = arr["gating_modes"][l] != 0
            conv_out = (2 * b) if gated else b
            if dil <= 0 or dil > NAM_A2_MAX_DILATION:
                warnings.append(f"Array {idx} layer {l}: dilation {dil} exceeds max {NAM_A2_MAX_DILATION}")
            if k <= 0 or k > NAM_A2_MAX_KERNEL:
                warnings.append(f"Array {idx} layer {l}: kernel {k} exceeds max {NAM_A2_MAX_KERNEL}")
            need = (k - 1) * dil + NAM_A2_BLOCK_SIZE
            ring_floats += _next_pow2(need) * c
            macs += conv_out * (c // g) * k + conv_out + conv_out * arr["condition_size"]
            if arr["layer1x1_active"]:
                macs += c * b + c
            if h1_active:
                macs += h1_out * b + h1_out
            activations += conv_out
        macs += head_h * head_in * head_k + (head_h if head_bias else 0)
        if head_k > 1:
            ring_floats += _next_pow2((head_k - 1) + NAM_A2_BLOCK_SIZE) * head_in

    # Cortex-M7 @ 600 MHz (-O3, 4x-unrolled linear MACs): ~1.8 cycles/MAC + ~18 cycles/act.
    # If 48 kHz SRC is active, WaveNet runs 48000/44100 = 1.0884x samples + ~200 cycles/sample SRC.
    resample_48k = bool(hdr.get("flags", 0) & NAM_A2_FLAG_RESAMPLE_48K)
    rate_mult = (48000.0 / 44100.0) if resample_48k else 1.0
    src_cycles = 200.0 if resample_48k else 0.0
    cycles_per_sample = (macs * 1.8 + activations * 18.0 + 160.0) * rate_mult + src_cycles
    cycles_budget = 600_000_000.0 / 44100.0
    cpu_pct = 100.0 * cycles_per_sample / cycles_budget

    w_count = expected_weights(arrays)
    if w_count > NAM_A2_MAX_WEIGHTS:
        warnings.append(f"Weight count {w_count} exceeds limit {NAM_A2_MAX_WEIGHTS}")
    if ring_floats > NAM_A2_RING_POOL_FLOATS:
        warnings.append(f"Ring pool {ring_floats} floats exceeds limit {NAM_A2_RING_POOL_FLOATS}")
    if cpu_pct > 70.0:
        warnings.append(
            f"Estimated MainDSP load {cpu_pct:.1f}% is high (other blocks share the DSP); "
            f"A2 Lite / Feather / Nano captures (<= 45% CPU) are recommended."
        )

    fits_dsp = (
        0 < w_count <= NAM_A2_MAX_WEIGHTS
        and ring_floats <= NAM_A2_RING_POOL_FLOATS
        and all(
            1 <= int(a["dilations"][l]) <= NAM_A2_MAX_DILATION
            and 1 <= int(a["kernel_sizes"][l]) <= NAM_A2_MAX_KERNEL
            and int(a["gating_modes"][l]) <= 2
            for a in arrays
            for l in range(len(a["dilations"]))
        )
        and all(len(a["dilations"]) <= NAM_A2_MAX_LAYERS_PER_ARRAY for a in arrays)
        and (NAM_A2_HEADER_SIZE + 2 * w_count) <= NAM_A2_SLOT_BYTES
    )
    return {
        "weights": w_count,
        "macs_per_sample": macs,
        "activations_per_sample": activations,
        "ring_floats": ring_floats,
        "ring_bytes": ring_floats * 4,
        "est_cycles_per_sample": cycles_per_sample,
        "cpu_pct_600mhz": cpu_pct,
        "fits_dsp": fits_dsp,
        "warnings": warnings,
    }


# ---------------------------------------------------------------------------
# .nam JSON Parser (NAM v0.5 / v0.6 / A2 / A2-Lite WaveNet)
# ---------------------------------------------------------------------------

def _parse_activation(act_spec) -> tuple:
    """Parse NAM activation string or dict -> (act_id, leaky_slope)."""
    slope = 0.01
    if isinstance(act_spec, dict):
        name = str(act_spec.get("type", act_spec.get("name", "Tanh")))
        slope = float(act_spec.get("negative_slope", act_spec.get("slope", 0.01)))
    else:
        name = str(act_spec or "Tanh")
    key = name.strip().lower().replace("-", "").replace(" ", "")
    if key not in ACT_NAME_TO_ID:
        raise ValueError(f"Unsupported NAM activation: {act_spec!r}")
    return ACT_NAME_TO_ID[key], slope


def _parse_bool_block(val, default=True) -> bool:
    if val is None:
        return default
    if isinstance(val, dict):
        return bool(val.get("active", default))
    return bool(val)


def _extract_level_gains(
    doc: dict,
    input_gain_db: float = 0.0,
    output_gain_db: float = 0.0,
    normalize_loudness: bool = False,
) -> tuple:
    """Compute (input_gain, output_gain) from NAM metadata + optional user trim/normalization."""
    meta = doc.get("metadata") or {}
    in_gain = float(meta.get("input_gain", 1.0))
    out_gain = float(meta.get("output_gain", 1.0))
    if normalize_loudness and meta.get("loudness") is not None:
        # Target standard -18.0 LUFS, clamped to [-24, +24] dB for safety
        delta_db = max(-24.0, min(24.0, -18.0 - float(meta["loudness"])))
        out_gain *= 10.0 ** (delta_db / 20.0)
    if input_gain_db != 0.0:
        in_gain *= 10.0 ** (input_gain_db / 20.0)
    if output_gain_db != 0.0:
        out_gain *= 10.0 ** (output_gain_db / 20.0)
    return in_gain, out_gain


def _parse_wavenet_model(
    doc: dict,
    name_override: str = None,
    input_gain_db: float = 0.0,
    output_gain_db: float = 0.0,
    normalize_loudness: bool = False,
    resample_48k: bool = None,
) -> tuple:
    """Parse a plain WaveNet model dict (.nam v0.5 / v0.6 / v0.7)."""
    cfg = doc.get("config") or {}
    if cfg.get("condition_dsp") is not None:
        raise ValueError("WaveNet condition_dsp is not supported on Ampero Mini.")
    if cfg.get("head") is not None:
        raise ValueError(
            "WaveNet post-stack 'head' networks are not supported on Ampero Mini; "
            "use a capture with head=null / A2 Lite."
        )

    raw_layers = cfg.get("layers_configs") or cfg.get("layers")
    if not raw_layers or not isinstance(raw_layers, list):
        raise ValueError("Missing 'config.layers' or 'config.layers_configs' in .nam file.")
    if len(raw_layers) > NAM_A2_MAX_ARRAYS:
        raise ValueError(f"Model has {len(raw_layers)} layer arrays (max {NAM_A2_MAX_ARRAYS}).")

    arrays = []
    for idx, lc in enumerate(raw_layers):
        for unsupported_key in (
            "conv_pre_film",
            "conv_post_film",
            "input_mixin_pre_film",
            "input_mixin_post_film",
            "activation_pre_film",
            "activation_post_film",
            "layer1x1_post_film",
            "head1x1_post_film",
        ):
            val = lc.get(unsupported_key)
            if isinstance(val, dict) and val.get("active"):
                raise ValueError(
                    f"Array {idx}: FiLM conditioning ({unsupported_key}) is not supported on Ampero Mini; "
                    f"use a non-FiLM WaveNet A1 / A2 Lite capture."
                )

        groups_input = int(lc.get("groups_input", 1) or 1)
        groups_input_mixin = int(lc.get("groups_input_mixin", 1) or 1)
        if groups_input_mixin != 1:
            raise ValueError(f"Array {idx}: groups_input_mixin={groups_input_mixin} is not supported (only 1).")

        l1x1_spec = lc.get("layer1x1", {"active": True})
        if isinstance(l1x1_spec, dict):
            layer1x1_active = 1 if l1x1_spec.get("active", True) else 0
            if int(l1x1_spec.get("groups", 1) or 1) > 1:
                raise ValueError(f"Array {idx}: grouped layer1x1 is not supported.")
        else:
            layer1x1_active = 1 if l1x1_spec else 0

        h1x1_spec = lc.get("head1x1", {"active": False})
        if isinstance(h1x1_spec, dict):
            head1x1_active = 1 if h1x1_spec.get("active", False) else 0
            if int(h1x1_spec.get("groups", 1) or 1) > 1:
                raise ValueError(f"Array {idx}: grouped head1x1 is not supported.")
        else:
            head1x1_active = 1 if h1x1_spec else 0

        dilations = [int(d) for d in lc.get("dilations", [])]
        if not dilations:
            raise ValueError(f"Array {idx} has no dilations.")
        if len(dilations) > NAM_A2_MAX_LAYERS_PER_ARRAY:
            raise ValueError(
                f"Array {idx} has {len(dilations)} layers (max {NAM_A2_MAX_LAYERS_PER_ARRAY})."
            )

        channels = int(lc["channels"])
        bottleneck = int(lc.get("bottleneck", channels))
        input_size = int(lc.get("input_size", 1 if idx == 0 else arrays[idx - 1]["channels"]))
        condition_size = int(lc.get("condition_size", 1))
        n_layers = len(dilations)

        # Head configuration: modern nested "head" object (kernel >= 1) or legacy head_size/head_bias.
        head_cfg = lc.get("head")
        if isinstance(head_cfg, dict):
            head_size = int(head_cfg.get("out_channels", lc.get("head_size", 1)))
            head_kernel_size = int(head_cfg.get("kernel_size", 1))
            head_bias = 1 if head_cfg.get("bias", lc.get("head_bias", False)) else 0
            head_dilation = int(head_cfg.get("head_dilation", 1) or 1)
            if head_dilation != 1:
                raise ValueError(f"Array {idx}: head_dilation={head_dilation} is not supported (only 1).")
        else:
            head_size = int(lc.get("head_size", 1 if idx == len(raw_layers) - 1 else channels))
            head_kernel_size = 1
            head_bias = 1 if lc.get("head_bias", False) else 0

        # Per-layer kernel sizes: NAM v0.7 "kernel_sizes" array or legacy scalar "kernel_size".
        if ("kernel_size" in lc) and ("kernel_sizes" in lc):
            raise ValueError(f"Array {idx}: only one of kernel_size or kernel_sizes may be provided.")
        if "kernel_sizes" in lc:
            kernel_sizes = [int(k) for k in lc["kernel_sizes"]]
            if len(kernel_sizes) != n_layers:
                raise ValueError(
                    f"Array {idx}: kernel_sizes length ({len(kernel_sizes)}) must match dilations ({n_layers})."
                )
        else:
            kernel_sizes = [int(lc.get("kernel_size", 3))] * n_layers

        # Per-layer activations (v0.7 array) or a single activation for all layers.
        act_spec = lc.get("activation", "Tanh")
        if isinstance(act_spec, list):
            if len(act_spec) != n_layers:
                raise ValueError(
                    f"Array {idx}: activation array size ({len(act_spec)}) must match dilations ({n_layers})."
                )
            act_list = act_spec
        else:
            act_list = [act_spec] * n_layers
        activations = []
        leaky_slopes = []
        for act in act_list:
            aid, slope = _parse_activation(act)
            activations.append(aid)
            leaky_slopes.append(float(slope))

        # Per-layer gating modes: v0.7 gating_mode list/single or legacy gated boolean.
        gating_modes = []
        if "gating_mode" in lc and lc.get("gating_mode") is not None:
            gm = lc["gating_mode"]
            gm_list = gm if isinstance(gm, list) else [gm] * n_layers
            if len(gm_list) != n_layers:
                raise ValueError(
                    f"Array {idx}: gating_mode array size ({len(gm_list)}) must match dilations ({n_layers})."
                )
            for mode in gm_list:
                key = str(mode or "none").strip().lower()
                if key == "none":
                    gating_modes.append(0)
                elif key == "gated":
                    gating_modes.append(1)
                elif key == "blended":
                    gating_modes.append(2)
                else:
                    raise ValueError(f"Array {idx}: invalid gating_mode {mode!r}.")
        elif lc.get("gated"):
            gating_modes = [1] * n_layers
        else:
            gating_modes = [0] * n_layers

        # Secondary activation is only used by gated/blended layers. NAM defaults to Sigmoid.
        if any(gating_modes):
            sec = lc.get("secondary_activation")
            if isinstance(sec, list):
                if len(sec) != n_layers:
                    raise ValueError(
                        f"Array {idx}: secondary_activation array size ({len(sec)}) must match dilations ({n_layers})."
                    )
                sec_list = sec
            else:
                sec_list = [sec] * n_layers
            for l, mode in enumerate(gating_modes):
                if mode != 0 and sec_list[l] is not None:
                    s_name = sec_list[l].get("type", sec_list[l].get("name", "")) if isinstance(sec_list[l], dict) else str(sec_list[l])
                    if s_name.strip().lower() not in ("sigmoid", ""):
                        raise ValueError(
                            f"Array {idx} layer {l}: unsupported secondary activation {sec_list[l]!r} "
                            f"(only Sigmoid is supported)."
                        )

        h1x1_out = int(h1x1_spec.get("out_channels", head_size)) if (isinstance(h1x1_spec, dict) and head1x1_active) else 0

        arrays.append({
            "input_size": input_size,
            "condition_size": condition_size,
            "channels": channels,
            "bottleneck": bottleneck,
            "head_size": head_size,
            "head_kernel_size": head_kernel_size,
            "num_layers": n_layers,
            "activation": activations[0],
            "gated": 1 if any(gating_modes) else 0,
            "head_bias": head_bias,
            "layer1x1_active": layer1x1_active,
            "head1x1_active": head1x1_active,
            "groups_input": groups_input,
            "groups_input_mixin": groups_input_mixin,
            "head1x1_out_channels": h1x1_out,
            "leaky_slope": leaky_slopes[0],
            "dilations": dilations,
            "kernel_sizes": kernel_sizes,
            "activations": activations,
            "gating_modes": gating_modes,
            "leaky_slopes": leaky_slopes,
        })

    weights = [float(w) for w in doc.get("weights", [])]
    exp_w = expected_weights(arrays)
    if exp_w == 0:
        raise ValueError(
            "Model dimensions exceed Ampero Mini limits "
            f"(max channels={NAM_A2_MAX_CHANNELS}, max bottleneck={NAM_A2_MAX_BOTTLENECK}, "
            f"max kernel={NAM_A2_MAX_KERNEL}, max layers/array={NAM_A2_MAX_LAYERS_PER_ARRAY}, "
            f"max arrays={NAM_A2_MAX_ARRAYS})."
        )

    head_scale = float(cfg.get("head_scale", 1.0))
    if len(weights) == exp_w + 1:
        head_scale = weights[-1]
        weights = weights[:-1]
    elif len(weights) != exp_w:
        raise ValueError(
            f"Weight count mismatch: file has {len(weights)} weights, "
            f"expected {exp_w} (or {exp_w + 1} with trailing head_scale)."
        )

    if exp_w > NAM_A2_MAX_WEIGHTS:
        raise ValueError(
            f"Model has {exp_w} weights (max {NAM_A2_MAX_WEIGHTS} for 32 KiB fp16 slot)."
        )

    meta = doc.get("metadata") or {}
    raw_name = name_override or meta.get("name") or meta.get("model_name") or "NAM A2 Capture"
    clean_name = "".join(ch if 32 <= ord(ch) < 127 else " " for ch in str(raw_name)).strip()
    clean_name = (clean_name or "NAM A2 Capture")[: NAM_A2_NAME_LEN - 1]

    sample_rate = int(doc.get("sample_rate") or cfg.get("sample_rate") or 44100)
    in_gain, out_gain = _extract_level_gains(
        doc,
        input_gain_db=input_gain_db,
        output_gain_db=output_gain_db,
        normalize_loudness=normalize_loudness,
    )

    use_resample = (sample_rate == 48000) if resample_48k is None else bool(resample_48k)
    flags = NAM_A2_FLAG_FP16_WEIGHTS | (NAM_A2_FLAG_RESAMPLE_48K if use_resample else 0)

    hdr = {
        "magic": NAM_A2_MAGIC,
        "format_ver": NAM_A2_FORMAT_VERSION,
        "flags": flags,
        "name": clean_name,
        "sample_rate": sample_rate,
        "input_gain": in_gain,
        "output_gain": out_gain,
        "head_scale": head_scale,
        "num_arrays": len(arrays),
        "num_weights": exp_w,
        "arrays": arrays,
    }
    return hdr, weights


def parse_nam_json(
    doc: dict,
    name_override: str = None,
    input_gain_db: float = 0.0,
    output_gain_db: float = 0.0,
    normalize_loudness: bool = False,
    resample_48k: bool = None,
    slimmable_choice: float = None,
) -> tuple:
    """Parse a loaded .nam JSON dict into (header_dict, weights_list).

    Supports modern NAM v0.5-v0.7 WaveNet captures and SlimmableContainer
    captures (selecting the requested submodel, or by default the largest
    submodel that fits MainDSP RAM/weight limits).
    """
    arch = str(doc.get("architecture", ""))
    if arch.lower() == "slimmablecontainer":
        cfg = doc.get("config") or {}
        subs = cfg.get("submodels")
        if not isinstance(subs, list) or not subs:
            raise ValueError("SlimmableContainer has no submodels.")
        outer_meta = doc.get("metadata") or {}
        candidates = []
        errors = []
        for sm in subs:
            if not isinstance(sm, dict) or "model" not in sm:
                continue
            max_val = float(sm.get("max_value", 1.0))
            inner = dict(sm["model"])
            inner_meta = dict(inner.get("metadata") or {})
            merged_meta = dict(outer_meta)
            for k, v in inner_meta.items():
                if v is not None:
                    merged_meta[k] = v
            if not merged_meta.get("name") and outer_meta.get("name"):
                merged_meta["name"] = outer_meta["name"]
            inner["metadata"] = merged_meta
            if not inner.get("sample_rate") and doc.get("sample_rate"):
                inner["sample_rate"] = doc["sample_rate"]
            try:
                hdr, weights = _parse_wavenet_model(
                    inner,
                    name_override=name_override,
                    input_gain_db=input_gain_db,
                    output_gain_db=output_gain_db,
                    normalize_loudness=normalize_loudness,
                    resample_48k=resample_48k,
                )
            except ValueError as exc:
                errors.append(f"submodel {max_val:g}: {exc}")
                continue
            stats = estimate_dsp_load(hdr)
            hdr["_slimmable_max_value"] = max_val
            candidates.append((max_val, hdr, weights, stats, inner))
            if not stats["fits_dsp"]:
                errors.append(
                    f"submodel {max_val:g}: does not fit MainDSP (weights={stats['weights']}, "
                    f"ring={stats['ring_floats']}/{NAM_A2_RING_POOL_FLOATS} floats, "
                    + "; ".join(stats["warnings"]) + ")"
                )

        if not candidates:
            raise ValueError("No usable WaveNet submodel in SlimmableContainer: " + " | ".join(errors))

        chosen = None
        if slimmable_choice is not None:
            want = float(slimmable_choice)
            for item in candidates:
                if abs(item[0] - want) < 1e-6:
                    chosen = item
                    break
            if chosen is None:
                for item in candidates:
                    if item[0] >= want:
                        chosen = item
                        break
            if chosen is None:
                chosen = candidates[-1]
            if not chosen[3]["fits_dsp"]:
                raise ValueError(
                    f"Selected SlimmableContainer submodel {chosen[0]:g} does not fit Ampero Mini: "
                    + "; ".join(chosen[3]["warnings"])
                    + f" (weights={chosen[3]['weights']}, ring={chosen[3]['ring_floats']}/{NAM_A2_RING_POOL_FLOATS} floats)."
                )
        else:
            fitting = [item for item in candidates if item[3]["fits_dsp"]]
            if not fitting:
                raise ValueError(
                    "No SlimmableContainer submodel fits Ampero Mini limits: " + " | ".join(errors)
                )
            chosen = max(fitting, key=lambda item: item[0])

        max_val, hdr, weights, stats, _inner = chosen
        hdr["slimmable_max_value"] = max_val
        hdr["slimmable_submodels"] = [
            {"max_value": item[0], "weights": item[3]["weights"], "fits": item[3]["fits_dsp"]}
            for item in candidates
        ]
        return hdr, weights

    if arch.lower() != "wavenet":
        raise ValueError(
            f"Unsupported NAM architecture {arch!r}. Supported: 'WaveNet' and 'SlimmableContainer'."
        )
    return _parse_wavenet_model(
        doc,
        name_override=name_override,
        input_gain_db=input_gain_db,
        output_gain_db=output_gain_db,
        normalize_loudness=normalize_loudness,
        resample_48k=resample_48k,
    )


# ---------------------------------------------------------------------------
# .nama2 Binary Serializer & Deserializer
# ---------------------------------------------------------------------------

def pack_nama2(hdr: dict, weights: list, fp16: bool = True) -> bytes:
    """Serialize header dict + float weights to a validated .nama2 binary blob."""
    arrays = hdr["arrays"]
    exp_w = expected_weights(arrays)
    if exp_w == 0 or exp_w != len(weights):
        raise ValueError(f"Weight count mismatch: expected {exp_w}, got {len(weights)}")

    stats = estimate_dsp_load(hdr)
    if not stats["fits_dsp"]:
        raise ValueError("Model does not fit MainDSP limits: " + "; ".join(stats["warnings"]))

    flags = (hdr.get("flags", 0) & ~NAM_A2_FLAG_FP16_WEIGHTS) | (NAM_A2_FLAG_FP16_WEIGHTS if fp16 else 0)
    if fp16:
        payload = struct.pack(f"<{len(weights)}H", *(fp32_to_fp16(w) for w in weights))
    else:
        payload = struct.pack(f"<{len(weights)}f", *weights)

    total_len = NAM_A2_HEADER_SIZE + len(payload)
    if total_len > NAM_A2_SLOT_BYTES:
        raise ValueError(
            f"Encoded .nama2 is {total_len} bytes (exceeds {NAM_A2_SLOT_BYTES} B slot). "
            + ("Try default --fp16 mode." if not fp16 else "Use a smaller A2 Lite architecture.")
        )

    name_bytes = hdr["name"].encode("ascii", errors="ignore")[: NAM_A2_NAME_LEN - 1]
    name_padded = name_bytes.ljust(NAM_A2_NAME_LEN, b"\x00")

    arr_chunks = []
    for i in range(NAM_A2_MAX_ARRAYS):
        if i < len(arrays):
            a = arrays[i]
            n = len(a["dilations"])
            dils = list(a["dilations"]) + [0] * (NAM_A2_MAX_LAYERS_PER_ARRAY - n)
            ks = list(a["kernel_sizes"]) + [0] * (NAM_A2_MAX_LAYERS_PER_ARRAY - n)
            acts = list(a["activations"]) + [0] * (NAM_A2_MAX_LAYERS_PER_ARRAY - n)
            gates = list(a["gating_modes"]) + [0] * (NAM_A2_MAX_LAYERS_PER_ARRAY - n)
            slopes = [fp32_to_fp16(float(s)) for s in a["leaky_slopes"]] + [0] * (NAM_A2_MAX_LAYERS_PER_ARRAY - n)
            arr_chunks.append(
                struct.pack(
                    ARRAY_DESC_FMT,
                    a["input_size"],
                    a["condition_size"],
                    a["channels"],
                    a["bottleneck"],
                    a["head_size"],
                    a["head_kernel_size"] or 1,
                    n,
                    1 if a["head_bias"] else 0,
                    1 if a["layer1x1_active"] else 0,
                    1 if a["head1x1_active"] else 0,
                    a["groups_input"] or 1,
                    a.get("groups_input_mixin", 1) or 1,
                    a.get("head1x1_out_channels", 0) or 0,
                    0,
                    *dils,
                    *ks,
                    *acts,
                    *gates,
                    *slopes,
                )
            )
        else:
            arr_chunks.append(b"\x00" * 188)

    fixed_zero_crc = struct.pack(
        HEADER_FIXED_FMT,
        NAM_A2_MAGIC,
        NAM_A2_FORMAT_VERSION,
        flags,
        name_padded,
        int(hdr.get("sample_rate", 44100)),
        float(hdr.get("input_gain", 1.0)),
        float(hdr.get("output_gain", 1.0)),
        float(hdr.get("head_scale", 1.0)),
        len(arrays),
        b"\x00\x00\x00",
        len(weights),
        len(payload),
        0,
    )
    pre_blob = fixed_zero_crc + b"".join(arr_chunks) + payload
    crc = compute_blob_crc32(pre_blob)

    blob = pre_blob[:NAM_A2_CRC_OFFSET] + struct.pack("<I", crc) + pre_blob[NAM_A2_CRC_OFFSET + 4 :]
    return blob


def unpack_nama2(blob: bytes) -> tuple:
    """Deserialize and validate a .nama2 binary blob -> (hdr_dict, weights_list)."""
    if len(blob) < NAM_A2_HEADER_SIZE:
        raise ValueError(f"Blob too short ({len(blob)} < {NAM_A2_HEADER_SIZE} bytes)")

    (
        magic,
        format_ver,
        flags,
        name_raw,
        sample_rate,
        input_gain,
        output_gain,
        head_scale,
        num_arrays,
        _res,
        num_weights,
        payload_bytes,
        stored_crc,
    ) = struct.unpack_from(HEADER_FIXED_FMT, blob, 0)

    if magic != NAM_A2_MAGIC:
        raise ValueError(f"Bad magic 0x{magic:08X} (expected 0x{NAM_A2_MAGIC:08X})")
    if format_ver != NAM_A2_FORMAT_VERSION:
        raise ValueError(f"Unsupported format_ver {format_ver}")
    if num_arrays == 0 or num_arrays > NAM_A2_MAX_ARRAYS:
        raise ValueError(f"Invalid num_arrays {num_arrays}")
    if len(blob) < NAM_A2_HEADER_SIZE + payload_bytes:
        raise ValueError(f"Truncated payload: have {len(blob) - NAM_A2_HEADER_SIZE}, need {payload_bytes}")

    total_len = NAM_A2_HEADER_SIZE + payload_bytes
    calc_crc = compute_blob_crc32(blob[:total_len])
    if calc_crc != stored_crc:
        raise ValueError(f"CRC-32 mismatch: stored 0x{stored_crc:08X}, computed 0x{calc_crc:08X}")

    arrays = []
    for i in range(num_arrays):
        off = 72 + i * 188
        f = struct.unpack_from(ARRAY_DESC_FMT, blob, off)
        n_layers = f[6]
        if n_layers == 0 or n_layers > NAM_A2_MAX_LAYERS_PER_ARRAY:
            raise ValueError(f"Array {i}: invalid num_layers {n_layers}")
        dils = list(f[14 : 14 + n_layers])
        ks = list(f[38 : 38 + n_layers])
        acts = list(f[62 : 62 + n_layers])
        gates = list(f[86 : 86 + n_layers])
        slopes = [fp16_to_fp32(x) for x in f[110 : 110 + n_layers]]
        arrays.append({
            "input_size": f[0],
            "condition_size": f[1],
            "channels": f[2],
            "bottleneck": f[3],
            "head_size": f[4],
            "head_kernel_size": f[5],
            "num_layers": n_layers,
            "head_bias": f[7],
            "layer1x1_active": f[8],
            "head1x1_active": f[9],
            "groups_input": f[10],
            "groups_input_mixin": f[11],
            "head1x1_out_channels": f[12],
            "dilations": dils,
            "kernel_sizes": ks,
            "activations": acts,
            "gating_modes": gates,
            "leaky_slopes": slopes,
            "activation": acts[0],
            "gated": 1 if any(gates) else 0,
            "leaky_slope": slopes[0],
        })

    exp_w = expected_weights(arrays)
    if exp_w != num_weights:
        raise ValueError(f"Header num_weights {num_weights} != expected {exp_w}")

    payload = blob[NAM_A2_HEADER_SIZE : NAM_A2_HEADER_SIZE + payload_bytes]
    if flags & NAM_A2_FLAG_FP16_WEIGHTS:
        if payload_bytes != num_weights * 2:
            raise ValueError("Invalid fp16 payload_bytes")
        raw_u16 = struct.unpack(f"<{num_weights}H", payload)
        weights = [fp16_to_fp32(h) for h in raw_u16]
    else:
        if payload_bytes != num_weights * 4:
            raise ValueError("Invalid fp32 payload_bytes")
        weights = list(struct.unpack(f"<{num_weights}f", payload))

    name = name_raw.split(b"\x00", 1)[0].decode("ascii", errors="replace")
    hdr = {
        "magic": magic,
        "format_ver": format_ver,
        "flags": flags,
        "name": name,
        "sample_rate": sample_rate,
        "input_gain": input_gain,
        "output_gain": output_gain,
        "head_scale": head_scale,
        "num_arrays": num_arrays,
        "num_weights": num_weights,
        "payload_bytes": payload_bytes,
        "crc32": stored_crc,
        "arrays": arrays,
    }
    return hdr, weights


# ---------------------------------------------------------------------------
# Pure-Python Reference WaveNet A1 / A2 / A2-Lite Renderer
# ---------------------------------------------------------------------------

def _ref_activation(x: float, act_id: int, leaky_slope: float) -> float:
    if act_id in (0, 2):  # Tanh / FastTanh
        return math.tanh(x)
    if act_id == 1:  # HardTanh
        return -1.0 if x < -1.0 else (1.0 if x > 1.0 else x)
    if act_id == 3:  # ReLU
        return x if x > 0.0 else 0.0
    if act_id == 4:  # LeakyReLU
        return x if x > 0.0 else x * leaky_slope
    if act_id == 5:  # SiLU
        sig = 1.0 / (1.0 + math.exp(-max(-60.0, min(60.0, x))))
        return x * sig
    if act_id == 6:  # Sigmoid
        return 1.0 / (1.0 + math.exp(-max(-60.0, min(60.0, x))))
    if act_id == 7:  # HardSwish
        u = x + 3.0
        if u <= 0.0:
            return 0.0
        if u >= 6.0:
            return x
        return x * u / 6.0
    if act_id == 8:  # GELU
        return 0.5 * x * (1.0 + math.tanh(0.7978845608 * (x + 0.044715 * x * x * x)))
    return x  # Identity


def render_nama2(hdr: dict, weights: list, samples: list) -> list:
    """Sample-accurate pure-Python reference pass (mirrors nam_a2_engine.c v2)."""
    N = len(samples)
    ig = float(hdr.get("input_gain", 1.0))
    og = float(hdr.get("output_gain", 1.0))
    head_scale = float(hdr.get("head_scale", 1.0))

    cond = [s * ig for s in samples]
    layer_next = [list(cond)]

    w_idx = 0
    prev_head_out = None
    for a_idx, arr in enumerate(hdr["arrays"]):
        c_in = arr["input_size"]
        C = arr["channels"]
        B = arr["bottleneck"] or C
        G = arr["groups_input"] or 1
        C_per_g = C // G
        H = arr["head_size"]
        HK = arr["head_kernel_size"] or 1
        h1_active = bool(arr["head1x1_active"])
        h1_out = (arr.get("head1x1_out_channels", 0) or H) if h1_active else 0
        head_in = h1_out if h1_active else B
        cond_size = arr["condition_size"]

        # 1. rechannel [C x c_in]
        w_rc = weights[w_idx : w_idx + C * c_in]
        w_idx += C * c_in
        x_buf = []
        for c in range(C):
            row = [0.0] * N
            for ic in range(c_in):
                w = w_rc[c * c_in + ic]
                src = layer_next[ic]
                for n in range(N):
                    row[n] += w * src[n]
            x_buf.append(row)

        # Head-input accumulator: zero on array 0, previous head outputs afterwards.
        if a_idx == 0:
            head_sum = [[0.0] * N for _ in range(head_in)]
        else:
            assert len(prev_head_out) == head_in, (
                f"Array {a_idx}: previous head_size {len(prev_head_out)} != head input {head_in}"
            )
            head_sum = [list(prev_head_out[b]) for b in range(head_in)]

        # 2. layers
        for l, dil in enumerate(arr["dilations"]):
            K = arr["kernel_sizes"][l]
            gating = arr["gating_modes"][l]
            act_id = arr["activations"][l]
            slope = arr["leaky_slopes"][l] or 0.01
            conv_out = (2 * B) if gating else B
            O_per_g = conv_out // G

            w_conv_len = conv_out * C_per_g * K
            w_conv = weights[w_idx : w_idx + w_conv_len]
            w_idx += w_conv_len
            b_conv = weights[w_idx : w_idx + conv_out]
            w_idx += conv_out
            w_mix = weights[w_idx : w_idx + conv_out * cond_size]
            w_idx += conv_out * cond_size

            if arr["layer1x1_active"]:
                w_1x1 = weights[w_idx : w_idx + C * B]
                w_idx += C * B
                b_1x1 = weights[w_idx : w_idx + C]
                w_idx += C
            if h1_active:
                w_h1 = weights[w_idx : w_idx + h1_out * B]
                w_idx += h1_out * B
                b_h1 = weights[w_idx : w_idx + h1_out]
                w_idx += h1_out

            conv_buf = []
            for o in range(conv_out):
                bo = b_conv[o]
                out_o = [bo + w_mix[o * cond_size] * cond[n] for n in range(N)]
                g_idx = o // O_per_g
                for ic in range(C_per_g):
                    in_ch = g_idx * C_per_g + ic
                    src = x_buf[in_ch]
                    base_k = (o * C_per_g + ic) * K
                    for k in range(K):
                        wk = w_conv[base_k + k]
                        lag = (K - 1 - k) * dil
                        if lag < N:
                            for n in range(lag, N):
                                out_o[n] += wk * src[n - lag]
                conv_buf.append(out_o)

            if gating == 1:
                z_buf = []
                for b in range(B):
                    zb = conv_buf[b]
                    gb = conv_buf[B + b]
                    z_buf.append([
                        _ref_activation(zb[n], act_id, slope) * _ref_activation(gb[n], 6, 0.01)
                        for n in range(N)
                    ])
            elif gating == 2:
                z_buf = []
                for b in range(B):
                    zb = conv_buf[b]
                    gb = conv_buf[B + b]
                    row = []
                    for n in range(N):
                        alpha = _ref_activation(gb[n], 6, 0.01)
                        row.append(alpha * _ref_activation(zb[n], act_id, slope) + (1.0 - alpha) * zb[n])
                    z_buf.append(row)
            else:
                z_buf = [
                    [_ref_activation(conv_buf[b][n], act_id, slope) for n in range(N)]
                    for b in range(B)
                ]

            # Residual: identity when layer1x1 is inactive (NAM v0.7 semantics).
            if arr["layer1x1_active"]:
                for c in range(C):
                    xc = x_buf[c]
                    for n in range(N):
                        xc[n] += b_1x1[c]
                    for b in range(B):
                        wb = w_1x1[c * B + b]
                        zb = z_buf[b]
                        for n in range(N):
                            xc[n] += wb * zb[n]

            # Skip / Head accumulation
            if h1_active:
                for h in range(h1_out):
                    hs = head_sum[h]
                    bh = b_h1[h]
                    for n in range(N):
                        hs[n] += bh
                    for b in range(B):
                        wb = w_h1[h * B + b]
                        zb = z_buf[b]
                        for n in range(N):
                            hs[n] += wb * zb[n]
            else:
                for b in range(B):
                    hs = head_sum[b]
                    zb = z_buf[b]
                    for n in range(N):
                        hs[n] += zb[n]

        # 3. causal Conv1D head rechannel [H x head_in x HK] (+ optional bias)
        w_hr = weights[w_idx : w_idx + H * head_in * HK]
        w_idx += H * head_in * HK
        b_hr = None
        if arr["head_bias"]:
            b_hr = weights[w_idx : w_idx + H]
            w_idx += H

        padded = [[0.0] * (HK - 1) + head_sum[b] for b in range(head_in)]
        prev_head_out = []
        for h in range(H):
            row = [b_hr[h] if b_hr is not None else 0.0] * N
            for b in range(head_in):
                xb = padded[b]
                base = (h * head_in + b) * HK
                for k in range(HK):
                    wk = w_hr[base + k]
                    for n in range(N):
                        row[n] += wk * xb[n + k]
            prev_head_out.append(row)

        layer_next = x_buf

    assert w_idx == len(weights), f"Weight cursor mismatch: {w_idx} != {len(weights)}"
    scale = head_scale * og
    return [prev_head_out[0][n] * scale for n in range(N)]


# ---------------------------------------------------------------------------
# USB-C MIDI SysEx Frame Builders & Parser
# ---------------------------------------------------------------------------

def _build_sysex(cmd: int, addr: int, payload: bytes) -> bytes:
    addr_bytes = struct.pack(">I", addr)
    return b"\xF0" + HOTONE_SYSEX_PREFIX + bytes([cmd]) + addr_bytes + payload + b"\xF7"


def build_sysex_query(slot: int) -> bytes:
    if not (0 <= slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"Invalid slot {slot} (must be 0..7)")
    return _build_sysex(SYSEX_CMD_REQUEST, ADDR_NAM_A2_UPLOAD_BEGIN, bytes([slot]))


def build_sysex_begin(slot: int, total_len: int) -> bytes:
    if not (0 <= slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"Invalid slot {slot}")
    if not (NAM_A2_HEADER_SIZE <= total_len <= NAM_A2_SLOT_BYTES):
        raise ValueError(f"Invalid total_len {total_len}")
    nibbles = bytes((total_len >> shift) & 0x0F for shift in (28, 24, 20, 16, 12, 8, 4, 0))
    return _build_sysex(SYSEX_CMD_SEND, ADDR_NAM_A2_UPLOAD_BEGIN, bytes([slot]) + nibbles)


def build_sysex_chunk(slot: int, chunk_idx: int, chunk: bytes) -> bytes:
    if not (0 <= slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"Invalid slot {slot}")
    if not (1 <= len(chunk) <= SYSEX_CHUNK_BYTES):
        raise ValueError(f"Invalid chunk size {len(chunk)} (must be 1..{SYSEX_CHUNK_BYTES})")
    idx_nibs = bytes((chunk_idx >> shift) & 0x0F for shift in (12, 8, 4, 0))
    len_nibs = bytes([(len(chunk) >> 4) & 0x0F, len(chunk) & 0x0F])
    data_nibs = bytearray(len(chunk) * 2)
    for i, b in enumerate(chunk):
        data_nibs[2 * i] = (b >> 4) & 0x0F
        data_nibs[2 * i + 1] = b & 0x0F
    payload = bytes([slot]) + idx_nibs + len_nibs + bytes(data_nibs)
    return _build_sysex(SYSEX_CMD_SEND, ADDR_NAM_A2_UPLOAD_CHUNK, payload)


def build_sysex_commit(slot: int) -> bytes:
    if not (0 <= slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"Invalid slot {slot}")
    return _build_sysex(SYSEX_CMD_SEND, ADDR_NAM_A2_UPLOAD_COMMIT, bytes([slot]))


def build_sysex_delete(slot: int) -> bytes:
    if not (0 <= slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"Invalid slot {slot}")
    return _build_sysex(SYSEX_CMD_SEND, ADDR_NAM_A2_DELETE_SLOT, bytes([slot]))


def parse_sysex_reply(raw: bytes):
    """Parse a Hotone SysEx reply frame -> (addr, payload_bytes) or None if not matching."""
    if len(raw) < 14 or raw[0] != 0xF0 or raw[-1] != 0xF7:
        return None
    if raw[1:8] != HOTONE_SYSEX_PREFIX:
        return None
    addr = struct.unpack(">I", raw[9:13])[0]
    return addr, raw[13:-1]


# ---------------------------------------------------------------------------
# USB-C MIDI Transport (mido primary, Linux ALSA amidi fallback)
# ---------------------------------------------------------------------------

class MidiTransport:
    def __init__(self, port_hint: str = None, timeout: float = 2.0):
        self.timeout = timeout
        self.backend = None
        self._mido = None
        self._in = None
        self._out = None
        self._amidi_port = None
        self._open(port_hint)

    def _open(self, port_hint: str):
        try:
            import mido  # type: ignore

            in_names = mido.get_input_names()
            out_names = mido.get_output_names()
            match_in = self._match_port(in_names, port_hint)
            match_out = self._match_port(out_names, port_hint)
            if match_in and match_out:
                self._mido = mido
                self._in = mido.open_input(match_in)
                self._out = mido.open_output(match_out)
                self.backend = f"mido ({match_out})"
                return
            if port_hint:
                raise RuntimeError(
                    f"No MIDI port matching {port_hint!r}. Available outputs: {out_names}"
                )
        except ImportError:
            pass

        amidi = shutil.which("amidi")
        if amidi:
            res = subprocess.run([amidi, "-l"], capture_output=True, text=True, check=False)
            ports = []
            for line in res.stdout.splitlines():
                parts = line.split(None, 2)
                if len(parts) >= 3 and parts[1].startswith("hw:"):
                    ports.append((parts[1], parts[2].strip()))
            chosen = None
            for hw, desc in ports:
                if port_hint:
                    if port_hint.lower() in hw.lower() or port_hint.lower() in desc.lower():
                        chosen = (hw, desc)
                        break
                elif any(k in desc.lower() for k in ("ampero", "hotone", "mp-2")):
                    chosen = (hw, desc)
                    break
            if chosen:
                self._amidi_port = chosen[0]
                self.backend = f"amidi ({chosen[0]} {chosen[1]})"
                return
            raise RuntimeError(
                "Could not find Ampero Mini MIDI port via amidi.\n"
                f"Detected ALSA MIDI ports:\n{res.stdout.strip() or '  (none)'}\n"
                "Connect the Ampero Mini via USB-C or pass --port <hw:X,Y,Z>."
            )

        raise RuntimeError(
            "No MIDI backend found. Install `mido` + `python-rtmidi` "
            "(`pip install mido python-rtmidi`) or ALSA `amidi` (`alsa-utils`)."
        )

    @staticmethod
    def _match_port(names: list, hint: str):
        if hint:
            for n in names:
                if hint.lower() in n.lower():
                    return n
            return None
        for n in names:
            if any(k in n.lower() for k in ("ampero", "hotone", "mp-2")):
                return n
        return None

    def exchange(self, frame: bytes, expect_addr: int) -> bytes:
        if self._mido is not None:
            # Drain stale messages
            for _ in self._in.iter_pending():
                pass
            msg = self._mido.Message("sysex", data=list(frame[1:-1]))
            self._out.send(msg)
            deadline = time.monotonic() + self.timeout
            while time.monotonic() < deadline:
                for rx in self._in.iter_pending():
                    if rx.type == "sysex":
                        raw = bytes([0xF0] + list(rx.data) + [0xF7])
                        parsed = parse_sysex_reply(raw)
                        if parsed and parsed[0] == expect_addr:
                            return parsed[1]
                time.sleep(0.002)
            raise TimeoutError(f"Timed out waiting for SysEx reply for 0x{expect_addr:08X}")

        # ALSA amidi fallback
        hex_str = " ".join(f"{b:02X}" for b in frame)
        with tempfile.NamedTemporaryFile(delete=False) as tf:
            rx_path = tf.name
        try:
            proc = subprocess.Popen(
                ["amidi", "-p", self._amidi_port, "-r", rx_path, "-t", str(max(1, int(self.timeout)))],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            time.sleep(0.03)
            subprocess.run(["amidi", "-p", self._amidi_port, "-S", hex_str], check=True)
            deadline = time.monotonic() + self.timeout
            while time.monotonic() < deadline:
                if os.path.exists(rx_path) and os.path.getsize(rx_path) >= 14:
                    with open(rx_path, "rb") as f:
                        buf = f.read()
                    # Scan for F0 ... F7 frames
                    pos = 0
                    while True:
                        s = buf.find(b"\xF0", pos)
                        if s < 0:
                            break
                        e = buf.find(b"\xF7", s + 1)
                        if e < 0:
                            break
                        parsed = parse_sysex_reply(buf[s : e + 1])
                        if parsed and parsed[0] == expect_addr:
                            proc.terminate()
                            return parsed[1]
                        pos = e + 1
                time.sleep(0.01)
            proc.terminate()
            raise TimeoutError(f"Timed out waiting for amidi reply for 0x{expect_addr:08X}")
        finally:
            if os.path.exists(rx_path):
                os.unlink(rx_path)

    def close(self):
        if self._in is not None:
            self._in.close()
        if self._out is not None:
            self._out.close()


# ---------------------------------------------------------------------------
# CLI Helpers & Subcommands
# ---------------------------------------------------------------------------

def load_any_model(
    path: str,
    name_override: str = None,
    fp16: bool = True,
    input_gain_db: float = 0.0,
    output_gain_db: float = 0.0,
    normalize_loudness: bool = False,
    resample_48k: bool = None,
    slimmable_choice: float = None,
) -> tuple:
    """Load either a .nam JSON file or an existing .nama2 binary -> (hdr, weights, blob)."""
    with open(path, "rb") as f:
        raw = f.read()
    if len(raw) >= 4 and struct.unpack_from("<I", raw, 0)[0] == NAM_A2_MAGIC:
        hdr, weights = unpack_nama2(raw)
        modified = False
        if name_override:
            hdr["name"] = name_override[: NAM_A2_NAME_LEN - 1]
            modified = True
        if input_gain_db != 0.0:
            hdr["input_gain"] *= 10.0 ** (input_gain_db / 20.0)
            modified = True
        if output_gain_db != 0.0:
            hdr["output_gain"] *= 10.0 ** (output_gain_db / 20.0)
            modified = True
        if resample_48k is not None:
            if resample_48k:
                hdr["flags"] |= NAM_A2_FLAG_RESAMPLE_48K
            else:
                hdr["flags"] &= ~NAM_A2_FLAG_RESAMPLE_48K
            modified = True
        if modified:
            blob = pack_nama2(hdr, weights, fp16=bool(hdr["flags"] & NAM_A2_FLAG_FP16_WEIGHTS))
            return hdr, weights, blob
        return hdr, weights, raw
    doc = json.loads(raw.decode("utf-8"))
    default_name = name_override or os.path.splitext(os.path.basename(path))[0]
    hdr, weights = parse_nam_json(
        doc,
        name_override=default_name,
        input_gain_db=input_gain_db,
        output_gain_db=output_gain_db,
        normalize_loudness=normalize_loudness,
        resample_48k=resample_48k,
        slimmable_choice=slimmable_choice,
    )
    blob = pack_nama2(hdr, weights, fp16=fp16)
    return hdr, weights, blob


def print_model_summary(hdr: dict, blob_len: int = None):
    stats = estimate_dsp_load(hdr)
    flags = hdr.get("flags", NAM_A2_FLAG_FP16_WEIGHTS)
    fp_str = "fp16" if (flags & NAM_A2_FLAG_FP16_WEIGHTS) else "fp32"
    src_str = "48 kHz <-> 44.1 kHz cubic SRC" if (flags & NAM_A2_FLAG_RESAMPLE_48K) else "44.1 kHz native (no SRC)"
    print(f"Model Name   : {hdr['name']}")
    print(f"Sample Rate  : {hdr['sample_rate']} Hz ({src_str})")
    print(f"Weights      : {stats['weights']} ({fp_str})" + (f", {blob_len} bytes" if blob_len else ""))
    print(f"Gains        : input={hdr['input_gain']:.4f}, output={hdr['output_gain']:.4f}, head_scale={hdr['head_scale']:.5f}")
    if "slimmable_max_value" in hdr:
        avail = ", ".join(
            f"{sm['max_value']:g}{'' if sm['fits'] else ' (no fit)'}" for sm in hdr.get("slimmable_submodels", [])
        )
        print(f"Slimmable    : selected max_value={hdr['slimmable_max_value']:g} (available: {avail})")
    print(f"Layer Arrays : {len(hdr['arrays'])}")
    for idx, arr in enumerate(hdr["arrays"]):
        act_names = "/".join(ACT_ID_TO_NAME.get(a, f"#{a}") for a in sorted(set(arr["activations"])))
        k_min, k_max = min(arr["kernel_sizes"]), max(arr["kernel_sizes"])
        k_str = f"{k_min}" if k_min == k_max else f"{k_min}..{k_max}"
        gate_names = "/".join({0: "none", 1: "gated", 2: "blended"}.get(g, f"#{g}") for g in sorted(set(arr["gating_modes"])))
        print(
            f"  [{idx}] in={arr['input_size']} cond={arr['condition_size']} ch={arr['channels']} bn={arr['bottleneck']} "
            f"head={arr['head_size']} headK={arr['head_kernel_size']} K={k_str} grp={arr['groups_input']} "
            f"act={act_names} gating={gate_names} "
            f"1x1={bool(arr['layer1x1_active'])} head1x1={bool(arr['head1x1_active'])} "
            f"layers={len(arr['dilations'])} dilations={arr['dilations']}"
        )
    print(
        f"DSP Budget   : {stats['macs_per_sample']} MACs/sample, "
        f"ring={stats['ring_floats']}/{NAM_A2_RING_POOL_FLOATS} floats ({stats['ring_bytes'] // 1024} KiB), "
        f"est. MainDSP load ~{stats['cpu_pct_600mhz']:.1f}% @ 600 MHz"
    )
    if "crc32" in hdr:
        print(f"CRC-32       : 0x{hdr['crc32']:08X} (VALID)")
    for w in stats["warnings"]:
        print(f"WARNING      : {w}")


def cmd_convert(args):
    hdr, weights, blob = load_any_model(
        args.input,
        name_override=args.name,
        fp16=not args.fp32,
        input_gain_db=args.input_gain_db,
        output_gain_db=args.output_gain_db,
        normalize_loudness=args.normalize_loudness,
        resample_48k=(False if args.no_resample else None),
        slimmable_choice=getattr(args, "slim", None),
    )
    out_path = args.out or (os.path.splitext(args.input)[0] + ".nama2")
    with open(out_path, "wb") as f:
        f.write(blob)
    hdr_check, _ = unpack_nama2(blob)
    for k in ("slimmable_max_value", "slimmable_submodels"):
        if k in hdr:
            hdr_check[k] = hdr[k]
    print(f"Wrote {out_path} ({len(blob)} bytes / {NAM_A2_SLOT_BYTES} B max)")
    print_model_summary(hdr_check, blob_len=len(blob))


def cmd_inspect(args):
    hdr, _weights, blob = load_any_model(args.input, slimmable_choice=getattr(args, "slim", None))
    hdr_check, _ = unpack_nama2(blob)
    for k in ("slimmable_max_value", "slimmable_submodels"):
        if k in hdr:
            hdr_check[k] = hdr[k]
    print_model_summary(hdr_check, blob_len=len(blob))


def cmd_render(args):
    hdr, weights, _blob = load_any_model(args.model, slimmable_choice=getattr(args, "slim", None))
    with wave.open(args.in_wav, "rb") as wf:
        nch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        nframes = wf.getnframes()
        raw = wf.readframes(nframes)
    if sw != 2:
        raise ValueError(f"Only 16-bit PCM WAV supported for render (got {sw * 8}-bit)")
    pcm = array.array("h")
    pcm.frombytes(raw)
    if sys.byteorder != "little":
        pcm.byteswap()
    mono = [pcm[i * nch] / 32768.0 for i in range(nframes)]
    t0 = time.monotonic()
    wet = render_nama2(hdr, weights, mono)
    dt = time.monotonic() - t0
    out_pcm = array.array("h", (max(-32768, min(32767, int(round(s * 32767.0)))) for s in wet))
    if sys.byteorder != "little":
        out_pcm.byteswap()
    with wave.open(args.out_wav, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(out_pcm.tobytes())
    print(f"Rendered {nframes} samples ({nframes / sr:.2f}s @ {sr} Hz) in {dt:.2f}s -> {args.out_wav}")


def cmd_upload(args):
    if not (0 <= args.slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"--slot must be 0..{NAM_A2_MAX_SLOTS - 1}")
    hdr, _weights, blob = load_any_model(
        args.input,
        name_override=args.name,
        fp16=not args.fp32,
        input_gain_db=args.input_gain_db,
        output_gain_db=args.output_gain_db,
        normalize_loudness=args.normalize_loudness,
        resample_48k=(False if args.no_resample else None),
        slimmable_choice=getattr(args, "slim", None),
    )
    print_model_summary(hdr, blob_len=len(blob))

    midi = MidiTransport(port_hint=args.port, timeout=args.timeout)
    print(f"\nConnected via {midi.backend}")
    try:
        # 1. BEGIN
        rep = midi.exchange(build_sysex_begin(args.slot, len(blob)), ADDR_NAM_A2_UPLOAD_BEGIN)
        if len(rep) < 2 or rep[0] != args.slot or rep[1] != 1:
            raise RuntimeError(f"Device rejected NAM_A2_UPLOAD_BEGIN (reply={list(rep)})")

        # 2. CHUNKS
        total_chunks = (len(blob) + SYSEX_CHUNK_BYTES - 1) // SYSEX_CHUNK_BYTES
        for idx in range(total_chunks):
            chunk = blob[idx * SYSEX_CHUNK_BYTES : (idx + 1) * SYSEX_CHUNK_BYTES]
            frame = build_sysex_chunk(args.slot, idx, chunk)
            for attempt in range(3):
                try:
                    rep = midi.exchange(frame, ADDR_NAM_A2_UPLOAD_CHUNK)
                    rx_idx = (rep[1] << 7) | rep[2] if len(rep) >= 4 else -1
                    if len(rep) >= 4 and rep[0] == args.slot and rx_idx == idx and rep[3] == 1:
                        break
                except TimeoutError:
                    if attempt == 2:
                        raise
            else:
                raise RuntimeError(f"Chunk {idx}/{total_chunks} rejected by device")
            if (idx + 1) % 32 == 0 or (idx + 1) == total_chunks:
                pct = 100.0 * (idx + 1) / total_chunks
                print(f"\rUploading to AMP slot {60 + args.slot} (NAM A2 {args.slot + 1}): {pct:5.1f}% ({idx + 1}/{total_chunks})", end="", flush=True)
        print()

        # 3. COMMIT (verifies CRC-32 & writes QSPI Flash)
        rep = midi.exchange(build_sysex_commit(args.slot), ADDR_NAM_A2_UPLOAD_COMMIT)
        if len(rep) < 2 or rep[0] != args.slot or rep[1] != 1:
            raise RuntimeError(f"Device rejected NAM_A2_UPLOAD_COMMIT (CRC or Flash error, reply={list(rep)})")
        print(f"Success! Saved '{hdr['name']}' to NAM A2 slot {args.slot} (AMP model index {60 + args.slot}).")
    finally:
        midi.close()


def cmd_list(args):
    midi = MidiTransport(port_hint=args.port, timeout=args.timeout)
    print(f"Connected via {midi.backend}")
    try:
        for slot in range(NAM_A2_MAX_SLOTS):
            rep = midi.exchange(build_sysex_query(slot), ADDR_NAM_A2_UPLOAD_BEGIN)
            present = len(rep) >= 2 and rep[1] == 1
            name = bytes(rep[2 : 2 + NAM_A2_NAME_LEN]).split(b"\x00", 1)[0].decode("ascii", errors="replace") if len(rep) > 2 else ""
            status = name if present else "(empty)"
            print(f"  Slot {slot} (AMP #{60 + slot}, 'NAM A2 {slot + 1}'): {status}")
    finally:
        midi.close()


def cmd_delete(args):
    if not (0 <= args.slot < NAM_A2_MAX_SLOTS):
        raise ValueError(f"--slot must be 0..{NAM_A2_MAX_SLOTS - 1}")
    midi = MidiTransport(port_hint=args.port, timeout=args.timeout)
    print(f"Connected via {midi.backend}")
    try:
        rep = midi.exchange(build_sysex_delete(args.slot), ADDR_NAM_A2_DELETE_SLOT)
        if len(rep) < 2 or rep[0] != args.slot or rep[1] != 1:
            raise RuntimeError(f"Delete failed for slot {args.slot} (reply={list(rep)})")
        print(f"Deleted NAM A2 slot {args.slot} (AMP #{60 + args.slot}).")
    finally:
        midi.close()


def main():
    parser = argparse.ArgumentParser(
        description="NAM A2 Lite (.nam -> .nama2) converter & USB-C MIDI uploader for Hotone Ampero Mini."
    )
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_conv = sub.add_parser("convert", help="Convert a .nam JSON file to compact .nama2 binary")
    p_conv.add_argument("input", help="Path to input .nam (or .nama2) file")
    p_conv.add_argument("-o", "--out", help="Output .nama2 path")
    p_conv.add_argument("--name", help="Override display name (max 31 ASCII chars)")
    p_conv.add_argument("--slim", type=float, default=None, help="SlimmableContainer submodel max_value to use (default: largest that fits)")
    p_conv.add_argument("--fp32", action="store_true", help="Store weights as fp32 instead of fp16 (uses 2x Flash)")
    p_conv.add_argument("--no-resample", action="store_true", help="Disable automatic 44.1<->48 kHz cubic resampler for 48 kHz captures")
    p_conv.add_argument("--input-gain-db", type=float, default=0.0, help="Pre-model calibration gain trim in dB")
    p_conv.add_argument("--output-gain-db", type=float, default=0.0, help="Post-model calibration gain trim in dB")
    p_conv.add_argument("--normalize-loudness", action="store_true", help="Auto-normalize output level to -18 LUFS using .nam metadata.loudness")
    p_conv.set_defaults(func=cmd_convert)

    p_insp = sub.add_parser("inspect", help="Inspect a .nam or .nama2 file and estimate MainDSP load")
    p_insp.add_argument("input", help="Path to .nam or .nama2 file")
    p_insp.add_argument("--slim", type=float, default=None, help="SlimmableContainer submodel max_value to inspect")
    p_insp.set_defaults(func=cmd_inspect)

    p_ren = sub.add_parser("render", help="Render a 16-bit WAV file through a .nam/.nama2 model offline")
    p_ren.add_argument("model", help="Path to .nam or .nama2 file")
    p_ren.add_argument("--slim", type=float, default=None, help="SlimmableContainer submodel max_value to use (default: largest that fits)")
    p_ren.add_argument("--in", dest="in_wav", required=True, help="Input dry 16-bit PCM WAV")
    p_ren.add_argument("--out", dest="out_wav", required=True, help="Output wet 16-bit PCM WAV")
    p_ren.set_defaults(func=cmd_render)

    p_up = sub.add_parser("upload", help="Upload a .nam or .nama2 capture to Ampero Mini over USB-C MIDI")
    p_up.add_argument("input", help="Path to .nam or .nama2 file")
    p_up.add_argument("--slot", type=int, required=True, help="Target NAM A2 slot (0..7 -> AMP #60..#67)")
    p_up.add_argument("--name", help="Override display name (max 31 ASCII chars)")
    p_up.add_argument("--slim", type=float, default=None, help="SlimmableContainer submodel max_value to use (default: largest that fits)")
    p_up.add_argument("--fp32", action="store_true", help="Upload fp32 weights instead of fp16")
    p_up.add_argument("--no-resample", action="store_true", help="Disable automatic 44.1<->48 kHz cubic resampler for 48 kHz captures")
    p_up.add_argument("--input-gain-db", type=float, default=0.0, help="Pre-model calibration gain trim in dB")
    p_up.add_argument("--output-gain-db", type=float, default=0.0, help="Post-model calibration gain trim in dB")
    p_up.add_argument("--normalize-loudness", action="store_true", help="Auto-normalize output level to -18 LUFS using .nam metadata.loudness")
    p_up.add_argument("--port", help="MIDI port substring (auto-detects Ampero Mini if omitted)")
    p_up.add_argument("--timeout", type=float, default=2.0, help="SysEx reply timeout in seconds")
    p_up.set_defaults(func=cmd_upload)

    p_ls = sub.add_parser("list", help="List all 8 NAM A2 Lite slots on a connected Ampero Mini")
    p_ls.add_argument("--port", help="MIDI port substring (auto-detects Ampero Mini if omitted)")
    p_ls.add_argument("--timeout", type=float, default=2.0, help="SysEx reply timeout in seconds")
    p_ls.set_defaults(func=cmd_list)

    p_del = sub.add_parser("delete", help="Erase a NAM A2 Lite slot on a connected Ampero Mini")
    p_del.add_argument("--slot", type=int, required=True, help="Target NAM A2 slot (0..7)")
    p_del.add_argument("--port", help="MIDI port substring (auto-detects Ampero Mini if omitted)")
    p_del.add_argument("--timeout", type=float, default=2.0, help="SysEx reply timeout in seconds")
    p_del.set_defaults(func=cmd_delete)

    args = parser.parse_args()
    try:
        args.func(args)
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
