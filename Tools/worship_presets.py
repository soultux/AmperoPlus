#!/usr/bin/env python3
"""Build the Ampero+ WORSHIP factory preset pack (Build 022).

The generator replaces P01..P16 of the stock SysBank.bin with 16 worship-oriented
presets. Each preset carries:

  * 9-slot effect chain (Any-Effect-in-Any-Block supported through PresetExtSlots_t)
  * 4 zero-latency Scenes (SnapshotSlot_t / PresetSnapshots_t)
  * up to 4 modulation engines with 4 routes each (PresetModulators_t)

All extended containers are stored in the unused upper tail of SysBank.bin so a
single USB firmware update flashes presets + scenes + ext-slot maps + modulators
together (the Build 022 MainMCU reads them from FLASH_SYS_BANK_DATA for P01..P99).

SysBank.bin layout used by this pack (480 KiB = 491,520 bytes):
  0x00000 .. 0x0D703  99 x PresetPara_t (556 B) - P01..P16 replaced, P17..P99 stock
  0x10000 .. 0x2C53B  99 x PresetSnapshots_t (1,172 B)  -> factory scene bank
  0x30000 .. 0x318BF  99 x PresetExtSlots_t (64 B)      -> factory ext-slot maps
  0x34000 .. 0x3B8A7  99 x PresetModulators_t (312 B)   -> factory modulators

Usage:
  python3 Tools/worship_presets.py --out-bank Tools/worship/SysBank_Worship.bin \
      --out-json Tools/worship/worship_bank.json
"""

import argparse
import json
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import bank_tool  # noqa: E402

SYS_BANK_SIZE = 480 * 1024
SYS_BANK_SNAPSHOT_OFFSET = 0x10000
SYS_BANK_EXT_SLOTS_OFFSET = 0x30000
SYS_BANK_MODULATORS_OFFSET = 0x34000

CAT_NAMES = ("FX1", "FX2", "AMP", "NR", "CAB", "EQ", "FX3", "DLY", "REVB")
SLOT_KEYS = CAT_NAMES  # slot index 0..8 uses the same word as its default category
CAT_INDEX = {n: i for i, n in enumerate(CAT_NAMES)}

SNAPSHOT_MAGIC = 0x534E
SNAPSHOT_VERSION = 1
SNAPSHOT_FMT = "<HBB8sHHHH135HH"
assert struct.calcsize(SNAPSHOT_FMT) == 292
SNAPSHOTS_FMT = "<BBH4s"
assert struct.calcsize("<BBH") == 4
EXT_SLOTS_MAGIC = 0x4558
EXT_SLOTS_VERSION = 2
MOD_MAGIC = 0x4D4F
MOD_VERSION = 1
MOD_FMT = "<HBB4s"
MOD_CFG_FMT = "<14B6H16B2B"
ROUTE_FMT = "<4B4B"
assert struct.calcsize(MOD_CFG_FMT) == 44
assert struct.calcsize(ROUTE_FMT) == 8


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


# ---------------------------------------------------------------------------
# Effect metadata for every model used by the WORSHIP pack
# ---------------------------------------------------------------------------
# params: (name, default, max)  -- dynamic max rules applied after all values set.
CATALOG = {c: {} for c in CAT_NAMES}


def _reg(cat, name, eid, params, native=False):
    CATALOG[cat][name] = {
        "id": eid,
        "params": [(p[0], p[1], p[2]) for p in params],
        "native": native,
    }


# FX1 (slot 0)
_reg("FX1", "Detune", 41, [("Range", 75, 100), ("Wet", 50, 100), ("Dry", 50, 100)], True)
_reg("FX1", "RackComp", 66, [("Thresh", 40, 50), ("Ratio", 5, 9), ("Level", 100, 150), ("Attack", 6, 9)], True)
_reg("FX1", "NativeOD", 61, [("Gain", 45, 100), ("Tone", 55, 100), ("Volume", 65, 100)], True)
_reg("FX1", "PolyWhammy", 60, [("Position", 100, 100), ("Shift", 36, 49), ("Heel", 24, 48),
                                ("Detune", 50, 100), ("Mix", 100, 100), ("Tone", 65, 100), ("Level", 50, 100)], True)
_reg("FX1", "Sweller", 51, [("Attack", 920, 3920), ("Curve", 0, 2)], False)

# FX2 (slot 1)
_reg("FX2", "Morning", 70, [("Drive", 35, 100), ("Tone", 50, 100), ("Level", 50, 100), ("Hi Cut", 0, 1)], True)
_reg("FX2", "RackComp", 66, [("Thresh", 40, 50), ("Ratio", 5, 9), ("Level", 100, 150), ("Attack", 6, 9)], True)
_reg("FX2", "TS808", 67, [("Drive", 50, 100), ("Tone", 50, 100), ("Level", 50, 100)], True)
_reg("FX2", "Detune", 41, [("Range", 75, 100), ("Wet", 50, 100), ("Dry", 50, 100)], True)
_reg("FX2", "Enhancer", 20, [("+3dB", 1, 1), ("Bright", 1, 1), ("Volume", 30, 100)], False)
_reg("FX2", "ZVibrato", 65, [("Depth", 40, 100), ("Rate", 30, 50), ("Bal", 72, 100),
                              ("Tone", 7, 10), ("Level", 120, 150), ("Sync", 0, 1)], True)
_reg("FX2", "NativeOD", 61, [("Gain", 45, 100), ("Tone", 55, 100), ("Volume", 65, 100)], True)

# AMP (slot 2)
_reg("AMP", "JazzClean", 4, [("Volume", 50, 100), ("Bright", 1, 1), ("Bass", 40, 100),
                              ("Middle", 50, 100), ("Treble", 50, 100)])
_reg("AMP", "BlackTwin", 2, [("Gain", 35, 100), ("Master", 50, 100), ("Bass", 60, 100),
                              ("Middle", 33, 100), ("Treble", 70, 100), ("Bright", 0, 1)])
_reg("AMP", "Voxy30TB", 11, [("Volume", 50, 100), ("Tone Cut", 50, 100), ("Master", 50, 100),
                              ("Bass", 50, 100), ("Treble", 50, 100), ("Char", 0, 1)])
_reg("AMP", "Match30Clean", 54, [("Volume", 20, 100), ("Tone Cut", 50, 100), ("Master", 50, 100),
                                  ("Bass", 50, 100), ("Treble", 50, 100)])
_reg("AMP", "Soloist100Crunch", 24, [("Gain", 50, 100), ("Presence", 50, 100), ("Master", 50, 100),
                                      ("Bass", 50, 100), ("Middle", 50, 100), ("Treble", 50, 100)])
_reg("AMP", "MesseIVLead1", 38, [("Gain", 65, 100), ("Presence", 50, 100), ("Master", 50, 100),
                                  ("Bass", 35, 100), ("Middle", 40, 100), ("Treble", 50, 100)])
_reg("AMP", "AcousticPreamp1", 52, [("Volume", 80, 100), ("Tone", 70, 100), ("Balance", 55, 100),
                                     ("EQ Freq", 50, 100), ("EQ Q", 50, 100), ("EQ Gain", 50, 100)])
_reg("AMP", "EmperorClean", 5, [("Gain", 50, 100), ("Presence", 60, 100), ("Master", 50, 100),
                                 ("Bass", 50, 100), ("Middle", 60, 100), ("Treble", 37, 100)])
_reg("AMP", "Marshell45", 14, [("Volume", 77, 100), ("Presence", 50, 100), ("Output", 40, 100),
                                ("Bass", 50, 100), ("Middle", 50, 100), ("Treble", 50, 100)])

# NR (slot 3)
_reg("NR", "SmartGate", 0, [("Threshold", 20, 100)])
_reg("NR", "FastGate", 1, [("Threshold", 20, 100), ("Mode", 0, 1)])
_reg("NR", "NativeGate", 2, [("Threshold", 35, 100), ("Release", 30, 100)], True)

# CAB (slot 4) - model ID = factory IR slot; Low Cut max 1981, Hi Cut max 1801 (fixed below)
_CAB_DEF_MIC = {2: 1, 3: 1, 8: 1, 10: 6, 11: 6, 12: 6, 13: 6, 20: 6, 22: 9, 25: 9, 50: 0}
_CAB_DEF_X = {2: 30, 3: 30, 8: 30, 10: 10, 11: 10, 12: 10, 13: 10, 20: 10, 22: 0, 25: 0, 50: 50}
_CAB_DEF_Y = {2: 15, 3: 15, 8: 15, 10: 15, 11: 15, 12: 15, 13: 15, 20: 15, 22: 45, 25: 45, 50: 50}
_CAB_DEF_Z = {2: 60, 3: 60, 8: 60, 10: 60, 11: 60, 12: 60, 13: 60, 20: 60, 22: 75, 25: 75, 50: 50}
for _cab_id in (2, 3, 8, 10, 11, 12, 13, 20, 22, 25, 50):
    _reg(
        "CAB",
        {2: "BlackLux1x12", 3: "BlackVint1x12", 8: "AC20_1x12", 10: "Voxy2x12", 11: "Emperor2x12",
         12: "JazzTwin2x12", 13: "BlackTwin2x12", 20: "Bluesky2x12", 22: "UKLead4x12",
         25: "UKGreen4x12", 50: "Dreadnought1"}[_cab_id],
        _cab_id,
        [("Mic Type", _CAB_DEF_MIC[_cab_id], 10), ("Volume", 50, 100),
         ("Position X", _CAB_DEF_X[_cab_id], 100), ("Position Y", _CAB_DEF_Y[_cab_id], 100),
         ("Position Z", _CAB_DEF_Z[_cab_id], 100), ("Low Cut", 0, 1981), ("Hi Cut", 1801, 1801)],
        True,
    )

# EQ (slot 5)
_reg("EQ", "NativePEQ", 7, [("Low 100Hz", 50, 100), ("LoMid 400", 50, 100),
                             ("HiMid 1.6k", 50, 100), ("Hi 4.8kHz", 50, 100), ("Level", 50, 100)], True)

# FX3 (slot 6) - default category MOD
_reg("FX3", "AozoraChorus", 0, [("Depth", 70, 100), ("Rate", 20, 100), ("Tone", 50, 100), ("Sync", 0, 1)])
_reg("FX3", "StonePha", 30, [("Rate", 50, 100), ("Color", 0, 1), ("Blend", 100, 100)], True)
_reg("FX3", "BarberPha", 32, [("Rate", 25, 100), ("Regen", 55, 100), ("Mode", 0, 2),
                               ("Blend", 100, 100), ("Sync", 0, 1)], True)
_reg("FX3", "CleanOcta", 21, [("Low Oct", 50, 100), ("High Oct", 50, 100), ("Dry", 50, 100)])
_reg("FX3", "Sweller", 28, [("Attack", 920, 3920), ("Curve", 0, 2)])
_reg("FX3", "Detune", 4, [("Range", 75, 100), ("Wet", 50, 100), ("Dry", 50, 100)], True)

# DLY (slot 7)
_reg("DLY", "DualTape", 17, [("Mix", 35, 100), ("Feedback", 45, 100), ("Time", 35, 100),
                              ("Tone", 60, 100), ("Mod", 20, 100), ("PingPong", 50, 100),
                              ("Sync", 0, 1), ("Trail", 1, 1)], True)
_reg("DLY", "PureEko", 2, [("Mix", 20, 100), ("Feedback", 40, 100), ("Time", 430, 3980),
                            ("Sync", 0, 1), ("Trail", 0, 1)])
_reg("DLY", "ZLoFiDelay", 18, [("Mix", 50, 100), ("Feedback", 25, 100), ("Time", 248, 1980),
                                ("Sample", 5, 14), ("Bits", 10, 20), ("Blend", 60, 100),
                                ("Damp", 0, 10), ("Filter", 2, 8), ("Vinyl", 0, 18),
                                ("Sync", 0, 1), ("Trail", 1, 1)], True)

# REVB (slot 8)
_reg("REVB", "FDNPlate", 11, [("Mix", 35, 100), ("Decay", 55, 100), ("High Damp", 40, 100), ("Trail", 1, 1)], True)
_reg("REVB", "FDNShimmer", 12, [("Mix", 40, 100), ("Pre Delay", 25, 100), ("Decay", 65, 100),
                                 ("Shimmer", 45, 100), ("High Damp", 35, 100), ("Trail", 1, 1)], True)
_reg("REVB", "Cloud", 10, [("Mix", 25, 100), ("Pre Delay", 30, 100), ("Decay", 90, 100),
                            ("Low Damp", 0, 100), ("Hi Damp", 0, 100), ("Mod", 100, 100), ("Trail", 0, 1)])

# Sync-dependent parameter maxima (mirrors MainMCU/Audio/*_parameters.c)
DYN_RATE_SYNC = {("FX2", "ZVibrato"), ("FX3", "AozoraChorus"), ("FX3", "BarberPha")}
DYN_TIME_SYNC = {("DLY", "PureEko"), ("DLY", "ZLoFiDelay")}


def param_index(cat, effect, pname):
    meta = CATALOG[cat][effect]
    for i, (n, _, _) in enumerate(meta["params"]):
        if n == pname:
            return i
    raise KeyError(f"{cat}/{effect} has no parameter {pname!r}")


def resolve_params(cat, effect, overrides):
    meta = CATALOG[cat][effect]
    names = [p[0] for p in meta["params"]]
    for key in overrides:
        if key not in names:
            raise KeyError(f"{cat}/{effect}: unknown parameter {key!r} (valid: {names})")
    values = [meta["params"][i][1] for i in range(len(meta["params"]))]
    for key, val in overrides.items():
        values[names.index(key)] = int(val)
    # apply dynamic max rules
    for i, (pname, _, static_max) in enumerate(meta["params"]):
        mx = static_max
        if (cat, effect) in DYN_RATE_SYNC and pname == "Rate":
            sync_idx = names.index("Sync")
            mx = 10 if values[sync_idx] != 0 else static_max
        if (cat, effect) in DYN_TIME_SYNC and pname == "Time":
            sync_idx = names.index("Sync")
            mx = 10 if values[sync_idx] != 0 else static_max
        if values[i] < 0 or values[i] > mx:
            raise ValueError(f"{cat}/{effect} {pname}={values[i]} outside 0..{mx}")
    return values


def encode_tables():
    """Read the real PC-Encode tables from MainMCU/Audio/algorithm_id_map.h/.c."""
    sys.path.insert(0, str(REPO_ROOT / "Emulator" / "tools"))
    import gen_dsp_registry  # type: ignore
    return gen_dsp_registry.parse_pc_encodes()


# ---------------------------------------------------------------------------
# WORSHIP preset definitions (P01..P16)
# ---------------------------------------------------------------------------
# Each slot: ("EFFECT", {params}) or ("CATEGORY", "EFFECT", {params}) for slot remap.
# Each scene: name + "off" (slots bypassed) + "vol" (0..255) + optional "params" overrides.
# Modulators: type LFO/ADSR/ENV/SEQ with routes to (slot, param, depth%).
WORSHIP_PRESETS = [
    {
        "name": "WORSHIP SHIMMER",
        "tempo_ms": 833,  # 72 BPM
        "slots": {
            "FX1": ("Detune", {"Range": 32, "Wet": 38, "Dry": 62}),
            "FX2": ("Morning", {"Drive": 10, "Tone": 55, "Level": 55, "Hi Cut": 0}),
            "AMP": ("JazzClean", {"Volume": 55, "Bright": 0, "Bass": 42, "Middle": 48, "Treble": 58}),
            "NR": ("SmartGate", {"Threshold": 35}),
            "CAB": ("BlackLux1x12", {"Mic Type": 1, "Volume": 50, "Position X": 30, "Position Y": 15,
                                     "Position Z": 60, "Low Cut": 101, "Hi Cut": 700}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 40, "HiMid 1.6k": 53,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("REVB", "FDNShimmer", {"Mix": 30, "Pre Delay": 35, "Decay": 78,
                                           "Shimmer": 55, "High Damp": 40, "Trail": 1}),
            "DLY": ("DualTape", {"Mix": 30, "Feedback": 52, "Time": 62, "Tone": 62,
                                 "Mod": 22, "PingPong": 75, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 30, "Decay": 60, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "PAD", "off": ["FX2"], "vol": 128},
            {"name": "CLEAN", "off": ["FX2", "FX3", "DLY"], "vol": 136,
             "params": {"REVB": {"Mix": 22, "Decay": 50}}},
            {"name": "BIG AMBI", "off": ["FX2"], "vol": 124,
             "params": {"FX3": {"Mix": 46, "Decay": 84, "Shimmer": 65},
                        "DLY": {"Mix": 38, "Feedback": 58},
                        "REVB": {"Mix": 36, "Decay": 68}}},
            {"name": "LEAD", "off": [], "vol": 142,
             "params": {"FX2": {"Drive": 45, "Tone": 52, "Level": 60, "Hi Cut": 1},
                        "AMP": {"Volume": 60},
                        "FX3": {"Mix": 28, "Decay": 70, "Shimmer": 45},
                        "DLY": {"Mix": 30, "Feedback": 45},
                        "REVB": {"Mix": 30, "Decay": 58}}},
        ],
        "mods": [
            {"type": "LFO", "shape": 6, "rate": 12, "sync": 0, "phase": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 15}]},
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 220, "decay": 900,
             "sustain": 25, "release": 1400,
             "routes": [{"slot": 6, "param": 0, "depth": 35}]},
        ],
    },
    {
        "name": "GLORY CLEAN",
        "tempo_ms": 750,  # 80 BPM
        "slots": {
            "FX1": ("RackComp", {"Thresh": 38, "Ratio": 5, "Level": 105, "Attack": 6}),
            "FX2": ("Detune", {"Range": 28, "Wet": 35, "Dry": 65}),
            "AMP": ("BlackTwin", {"Gain": 28, "Master": 52, "Bass": 55, "Middle": 40,
                                  "Treble": 62, "Bright": 0}),
            "NR": ("NativeGate", {"Threshold": 38, "Release": 30}),
            "CAB": ("BlackLux1x12", {"Mic Type": 1, "Volume": 50, "Position X": 30, "Position Y": 15,
                                     "Position Z": 60, "Low Cut": 101, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 40, "HiMid 1.6k": 53,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("AozoraChorus", {"Depth": 45, "Rate": 22, "Tone": 55, "Sync": 0}),
            "DLY": ("DualTape", {"Mix": 20, "Feedback": 38, "Time": 55, "Tone": 65,
                                 "Mod": 15, "PingPong": 60, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 25, "Decay": 55, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "CLEAN", "off": ["FX3", "DLY"], "vol": 130,
             "params": {"REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "CHORUS", "off": ["DLY"], "vol": 128,
             "params": {"FX3": {"Depth": 50, "Rate": 24, "Tone": 55, "Sync": 0},
                        "REVB": {"Mix": 22, "Decay": 54}}},
            {"name": "DOTTED 8", "off": ["FX3"], "vol": 126,
             "params": {"DLY": {"Mix": 34, "Feedback": 45},
                        "REVB": {"Mix": 26, "Decay": 58}}},
            {"name": "AMBIENT", "off": [], "vol": 124,
             "params": {"FX3": {"Depth": 40}, "DLY": {"Mix": 30, "Feedback": 50},
                        "REVB": {"Mix": 38, "Decay": 65}}},
        ],
        "mods": [
            {"type": "LFO", "shape": 0, "rate": 25, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 250, "decay": 700,
             "sustain": 20, "release": 1200,
             "routes": [{"slot": 7, "param": 0, "depth": 18}]},
        ],
    },
    {
        "name": "EDGE OF GLORY",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 108, "Attack": 6}),
            "FX2": ("Morning", {"Drive": 32, "Tone": 55, "Level": 58, "Hi Cut": 0}),
            "AMP": ("Voxy30TB", {"Volume": 46, "Tone Cut": 58, "Master": 50, "Bass": 40,
                                 "Treble": 55, "Char": 0}),
            "NR": ("NativeGate", {"Threshold": 36, "Release": 28}),
            "CAB": ("AC20_1x12", {"Mic Type": 1, "Volume": 50, "Position X": 30, "Position Y": 15,
                                  "Position Z": 60, "Low Cut": 101, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 53,
                                 "Hi 4.8kHz": 57, "Level": 50}),
            "FX3": ("StonePha", {"Rate": 28, "Color": 0, "Blend": 100}),
            "DLY": ("DualTape", {"Mix": 25, "Feedback": 45, "Time": 62, "Tone": 62,
                                 "Mod": 20, "PingPong": 70, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 26, "Decay": 56, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "CLEAN", "off": ["FX2", "FX3", "DLY"], "vol": 132,
             "params": {"REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "EDGE", "off": ["FX3"], "vol": 130,
             "params": {"FX2": {"Drive": 32, "Tone": 55, "Level": 58, "Hi Cut": 0},
                        "DLY": {"Mix": 20}, "REVB": {"Mix": 24, "Decay": 55}}},
            {"name": "LEAD", "off": ["FX3"], "vol": 142,
             "params": {"FX2": {"Drive": 52, "Tone": 52, "Level": 64, "Hi Cut": 1},
                        "DLY": {"Mix": 30, "Feedback": 50},
                        "REVB": {"Mix": 30, "Decay": 60}}},
            {"name": "SWELL", "off": [], "vol": 126,
             "params": {"FX2": {"Drive": 22, "Tone": 55, "Level": 57},
                        "FX3": {"Rate": 22, "Color": 0, "Blend": 100},
                        "DLY": {"Mix": 34}, "REVB": {"Mix": 40, "Decay": 68}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 28, "attack": 200, "decay": 800,
             "sustain": 20, "release": 1300,
             "routes": [{"slot": 7, "param": 0, "depth": 22}]},
        ],
    },
    {
        "name": "DOTTED EIGHTH",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 106, "Attack": 6}),
            "FX2": ("Morning", {"Drive": 24, "Tone": 58, "Level": 58, "Hi Cut": 0}),
            "AMP": ("Match30Clean", {"Volume": 38, "Tone Cut": 52, "Master": 48, "Bass": 50, "Treble": 56}),
            "NR": ("NativeGate", {"Threshold": 36, "Release": 28}),
            "CAB": ("BlackLux1x12", {"Mic Type": 1, "Volume": 50, "Position X": 30, "Position Y": 15,
                                     "Position Z": 60, "Low Cut": 101, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 53,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("DLY", "PureEko", {"Mix": 34, "Feedback": 45, "Time": 8, "Sync": 1, "Trail": 1}),
            "DLY": ("DualTape", {"Mix": 30, "Feedback": 48, "Time": 62, "Tone": 62,
                                 "Mod": 20, "PingPong": 80, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 25, "Decay": 55, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "DRY", "off": ["FX2", "FX3", "DLY"], "vol": 132,
             "params": {"REVB": {"Mix": 20, "Decay": 50}}},
            {"name": "DOTTED 1/8", "off": ["DLY"], "vol": 128,
             "params": {"FX2": {"Drive": 16, "Level": 56},
                        "FX3": {"Mix": 36, "Feedback": 48, "Time": 8, "Sync": 1},
                        "REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "TAPE DUAL", "off": ["FX3"], "vol": 128,
             "params": {"FX2": {"Drive": 18},
                        "DLY": {"Mix": 34, "Feedback": 52, "Time": 62},
                        "REVB": {"Mix": 24, "Decay": 55}}},
            {"name": "STACKED", "off": [], "vol": 126,
             "params": {"FX2": {"Drive": 28},
                        "FX3": {"Mix": 28, "Feedback": 42, "Time": 8, "Sync": 1},
                        "DLY": {"Mix": 24, "Feedback": 42, "Time": 62},
                        "REVB": {"Mix": 32, "Decay": 62}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 150, "decay": 600,
             "sustain": 15, "release": 900,
             "routes": [{"slot": 6, "param": 0, "depth": 18}]},
            {"type": "LFO", "shape": 0, "rate": 20, "sync": 0,
             "routes": [{"slot": 7, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "SHIMMER WASH",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("Detune", {"Range": 30, "Wet": 35, "Dry": 65}),
            "FX2": ("RackComp", {"Thresh": 38, "Ratio": 5, "Level": 100, "Attack": 6}),
            "AMP": ("JazzClean", {"Volume": 52, "Bright": 0, "Bass": 42, "Middle": 45, "Treble": 58}),
            "NR": ("SmartGate", {"Threshold": 32}),
            "CAB": ("JazzTwin2x12", {"Mic Type": 6, "Volume": 50, "Position X": 10, "Position Y": 15,
                                     "Position Z": 60, "Low Cut": 101, "Hi Cut": 600}),
            "EQ": ("NativePEQ", {"Low 100Hz": 42, "LoMid 400": 40, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("Sweller", {"Attack": 2400, "Curve": 1}),
            "DLY": ("DualTape", {"Mix": 26, "Feedback": 50, "Time": 62, "Tone": 60,
                                 "Mod": 25, "PingPong": 80, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNShimmer", {"Mix": 34, "Pre Delay": 32, "Decay": 78,
                                    "Shimmer": 52, "High Damp": 42, "Trail": 1}),
        },
        "scenes": [
            {"name": "SWELL PAD", "off": [], "vol": 126,
             "params": {"FX3": {"Attack": 2400, "Curve": 1},
                        "DLY": {"Mix": 28},
                        "REVB": {"Mix": 38, "Decay": 82, "Shimmer": 58}}},
            {"name": "SOFT CLEAN", "off": ["FX3", "DLY"], "vol": 134,
             "params": {"REVB": {"Mix": 20, "Decay": 50, "Shimmer": 30}}},
            {"name": "SHIMMER CLOUD", "off": ["FX3"], "vol": 122,
             "params": {"DLY": {"Mix": 36, "Feedback": 58},
                        "REVB": {"Mix": 46, "Pre Delay": 45, "Decay": 88, "Shimmer": 68}}},
            {"name": "PICK BLOOM", "off": [], "vol": 128,
             "params": {"FX3": {"Attack": 1800, "Curve": 0},
                        "DLY": {"Mix": 28},
                        "REVB": {"Mix": 32, "Decay": 74, "Shimmer": 50}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 28, "attack": 500, "decay": 1200,
             "sustain": 30, "release": 1800,
             "routes": [{"slot": 8, "param": 0, "depth": 30}]},
            {"type": "LFO", "shape": 0, "rate": 10, "sync": 0,
             "routes": [{"slot": 7, "param": 0, "depth": 12}]},
        ],
    },
    {
        "name": "GLORY DRIVE",
        "tempo_ms": 750,
        "slots": {
            "FX1": ("NativeOD", {"Gain": 20, "Tone": 55, "Volume": 62}),
            "FX2": ("Morning", {"Drive": 48, "Tone": 54, "Level": 60, "Hi Cut": 0}),
            "AMP": ("Soloist100Crunch", {"Gain": 30, "Presence": 52, "Master": 45,
                                         "Bass": 42, "Middle": 50, "Treble": 52}),
            "NR": ("FastGate", {"Threshold": 34, "Mode": 0}),
            "CAB": ("UKGreen4x12", {"Mic Type": 9, "Volume": 50, "Position X": 0, "Position Y": 45,
                                    "Position Z": 75, "Low Cut": 81, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 42, "HiMid 1.6k": 55,
                                 "Hi 4.8kHz": 55, "Level": 50}),
            "FX3": ("BarberPha", {"Rate": 4, "Regen": 45, "Mode": 0, "Blend": 75, "Sync": 1}),
            "DLY": ("DualTape", {"Mix": 24, "Feedback": 42, "Time": 55, "Tone": 62,
                                 "Mod": 18, "PingPong": 70, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 24, "Decay": 55, "High Damp": 42, "Trail": 1}),
        },
        "scenes": [
            {"name": "CRUNCH", "off": ["FX1", "FX3"], "vol": 126,
             "params": {"FX2": {"Drive": 42, "Tone": 54, "Level": 60, "Hi Cut": 0},
                        "AMP": {"Gain": 28}, "DLY": {"Mix": 18},
                        "REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "LEAD", "off": ["FX3"], "vol": 138,
             "params": {"FX1": {"Gain": 28, "Tone": 55, "Volume": 64},
                        "FX2": {"Drive": 62, "Tone": 52, "Level": 64, "Hi Cut": 1},
                        "AMP": {"Gain": 36}, "DLY": {"Mix": 30, "Feedback": 48},
                        "REVB": {"Mix": 28, "Decay": 60}}},
            {"name": "SOAR", "off": [], "vol": 136,
             "params": {"FX1": {"Gain": 24, "Tone": 55, "Volume": 62},
                        "FX2": {"Drive": 58, "Tone": 52, "Level": 63, "Hi Cut": 1},
                        "AMP": {"Gain": 36},
                        "FX3": {"Rate": 3, "Regen": 50, "Mode": 0, "Blend": 70, "Sync": 1},
                        "DLY": {"Mix": 32, "Feedback": 50},
                        "REVB": {"Mix": 34, "Decay": 66}}},
            {"name": "AMBIENT CR", "off": ["FX1", "FX3"], "vol": 122,
             "params": {"FX2": {"Drive": 38, "Tone": 54, "Level": 60, "Hi Cut": 0},
                        "AMP": {"Gain": 28},
                        "DLY": {"Mix": 38, "Feedback": 55, "Time": 55},
                        "REVB": {"Mix": 40, "Decay": 72}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 180, "decay": 800,
             "sustain": 30, "release": 1400,
             "routes": [{"slot": 7, "param": 0, "depth": 22}]},
            {"type": "LFO", "shape": 0, "rate": 18, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "LEAD GLORY",
        "tempo_ms": 750,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 106, "Attack": 5}),
            "FX2": ("Morning", {"Drive": 52, "Tone": 54, "Level": 62, "Hi Cut": 1}),
            "AMP": ("MesseIVLead1", {"Gain": 48, "Presence": 55, "Master": 48,
                                     "Bass": 40, "Middle": 48, "Treble": 52}),
            "NR": ("FastGate", {"Threshold": 36, "Mode": 0}),
            "CAB": ("UKLead4x12", {"Mic Type": 9, "Volume": 50, "Position X": 0, "Position Y": 45,
                                   "Position Z": 75, "Low Cut": 81, "Hi Cut": 600}),
            "EQ": ("NativePEQ", {"Low 100Hz": 42, "LoMid 400": 42, "HiMid 1.6k": 56,
                                 "Hi 4.8kHz": 55, "Level": 51}),
            "FX3": ("CleanOcta", {"Low Oct": 22, "High Oct": 28, "Dry": 70}),
            "DLY": ("DualTape", {"Mix": 28, "Feedback": 48, "Time": 55, "Tone": 62,
                                 "Mod": 20, "PingPong": 75, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 26, "Decay": 58, "High Damp": 42, "Trail": 1}),
        },
        "scenes": [
            {"name": "DRY LEAD", "off": ["FX3"], "vol": 136,
             "params": {"FX2": {"Drive": 48, "Tone": 54, "Level": 61, "Hi Cut": 1},
                        "DLY": {"Mix": 18, "Feedback": 35},
                        "REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "OCTAVE", "off": [], "vol": 136,
             "params": {"FX2": {"Drive": 50},
                        "FX3": {"Low Oct": 25, "High Oct": 32, "Dry": 68},
                        "DLY": {"Mix": 20, "Feedback": 40},
                        "REVB": {"Mix": 24, "Decay": 56}}},
            {"name": "ECHO LEAD", "off": ["FX3"], "vol": 138,
             "params": {"FX2": {"Drive": 54, "Tone": 53, "Level": 63, "Hi Cut": 1},
                        "DLY": {"Mix": 34, "Feedback": 55},
                        "REVB": {"Mix": 32, "Decay": 64}}},
            {"name": "AMBIENT LD", "off": [], "vol": 136,
             "params": {"FX2": {"Drive": 58, "Tone": 52, "Level": 63, "Hi Cut": 1},
                        "FX3": {"Low Oct": 22, "High Oct": 28, "Dry": 72},
                        "DLY": {"Mix": 34, "Feedback": 52},
                        "REVB": {"Mix": 40, "Decay": 72}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 150, "decay": 700,
             "sustain": 25, "release": 1200,
             "routes": [{"slot": 7, "param": 0, "depth": 20}]},
            {"type": "LFO", "shape": 0, "rate": 15, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "ACOUSTIC WORSHIP",
        "tempo_ms": 750,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 34, "Ratio": 4, "Level": 108, "Attack": 5}),
            "FX2": ("Enhancer", {"+3dB": 1, "Bright": 1, "Volume": 34}),
            "AMP": ("AcousticPreamp1", {"Volume": 74, "Tone": 68, "Balance": 55,
                                        "EQ Freq": 48, "EQ Q": 50, "EQ Gain": 52}),
            "NR": ("SmartGate", {"Threshold": 28}),
            "CAB": ("Dreadnought1", {"Mic Type": 0, "Volume": 48, "Position X": 50, "Position Y": 50,
                                     "Position Z": 50, "Low Cut": 81, "Hi Cut": 720}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 52,
                                 "Hi 4.8kHz": 57, "Level": 50}),
            "FX3": ("AozoraChorus", {"Depth": 32, "Rate": 18, "Tone": 58, "Sync": 0}),
            "DLY": ("DualTape", {"Mix": 18, "Feedback": 34, "Time": 55, "Tone": 68,
                                 "Mod": 12, "PingPong": 55, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 22, "Decay": 50, "High Damp": 50, "Trail": 1}),
        },
        "scenes": [
            {"name": "STRUM", "off": ["FX2", "FX3", "DLY"], "vol": 132,
             "params": {"REVB": {"Mix": 20, "Decay": 48}}},
            {"name": "FINGERPICK", "off": ["FX3", "DLY"], "vol": 134,
             "params": {"FX2": {"+3dB": 1, "Bright": 1, "Volume": 36},
                        "REVB": {"Mix": 20, "Decay": 50}}},
            {"name": "LEAD", "off": ["FX3"], "vol": 138,
             "params": {"DLY": {"Mix": 26, "Feedback": 42},
                        "REVB": {"Mix": 26, "Decay": 55}}},
            {"name": "AMBIENT", "off": ["FX2"], "vol": 128,
             "params": {"FX3": {"Depth": 36, "Rate": 20, "Tone": 58, "Sync": 0},
                        "DLY": {"Mix": 28, "Feedback": 45},
                        "REVB": {"Mix": 34, "Decay": 64}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 26, "attack": 200, "decay": 700,
             "sustain": 20, "release": 1000,
             "routes": [{"slot": 7, "param": 0, "depth": 16}]},
            {"type": "LFO", "shape": 0, "rate": 18, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "MODERN PRAISE",
        "tempo_ms": 667,  # 90 BPM
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 106, "Attack": 6}),
            "FX2": ("NativeOD", {"Gain": 18, "Tone": 58, "Volume": 62}),
            "AMP": ("Voxy30TB", {"Volume": 42, "Tone Cut": 55, "Master": 50, "Bass": 42,
                                 "Treble": 58, "Char": 0}),
            "NR": ("FastGate", {"Threshold": 34, "Mode": 0}),
            "CAB": ("Voxy2x12", {"Mic Type": 6, "Volume": 50, "Position X": 10, "Position Y": 15,
                                 "Position Z": 60, "Low Cut": 91, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("BarberPha", {"Rate": 2, "Regen": 50, "Mode": 0, "Blend": 72, "Sync": 1}),
            "DLY": ("DualTape", {"Mix": 24, "Feedback": 45, "Time": 49, "Tone": 64,
                                 "Mod": 18, "PingPong": 70, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 25, "Decay": 55, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "CHIME", "off": ["FX2", "FX3", "DLY"], "vol": 132,
             "params": {"REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "PRAISE", "off": ["FX3"], "vol": 132,
             "params": {"FX2": {"Gain": 26, "Tone": 58, "Volume": 66},
                        "DLY": {"Mix": 24}, "REVB": {"Mix": 24, "Decay": 55}}},
            {"name": "PHASE PAD", "off": ["FX2"], "vol": 126,
             "params": {"FX3": {"Rate": 2, "Regen": 55, "Mode": 0, "Blend": 75, "Sync": 1},
                        "DLY": {"Mix": 30, "Feedback": 52},
                        "REVB": {"Mix": 34, "Decay": 66}}},
            {"name": "SOAR", "off": [], "vol": 138,
             "params": {"FX2": {"Gain": 32, "Tone": 56, "Volume": 68},
                        "FX3": {"Rate": 3, "Regen": 50, "Mode": 0, "Blend": 65, "Sync": 1},
                        "DLY": {"Mix": 30, "Feedback": 50},
                        "REVB": {"Mix": 32, "Decay": 62}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 180, "decay": 700,
             "sustain": 25, "release": 1200,
             "routes": [{"slot": 7, "param": 0, "depth": 20}]},
            {"type": "LFO", "shape": 0, "rate": 16, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "LO-FI WORSHIP",
        "tempo_ms": 750,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 38, "Ratio": 5, "Level": 104, "Attack": 6}),
            "FX2": ("ZVibrato", {"Depth": 28, "Rate": 28, "Bal": 78, "Tone": 6, "Level": 118, "Sync": 0}),
            "AMP": ("Match30Clean", {"Volume": 36, "Tone Cut": 46, "Master": 48, "Bass": 48, "Treble": 52}),
            "NR": ("SmartGate", {"Threshold": 32}),
            "CAB": ("BlackVint1x12", {"Mic Type": 1, "Volume": 50, "Position X": 30, "Position Y": 15,
                                      "Position Z": 60, "Low Cut": 101, "Hi Cut": 600}),
            "EQ": ("NativePEQ", {"Low 100Hz": 42, "LoMid 400": 41, "HiMid 1.6k": 52,
                                 "Hi 4.8kHz": 54, "Level": 50}),
            "FX3": ("StonePha", {"Rate": 22, "Color": 1, "Blend": 100}),
            "DLY": ("ZLoFiDelay", {"Mix": 32, "Feedback": 45, "Time": 300, "Sample": 5, "Bits": 10,
                                   "Blend": 55, "Damp": 3, "Filter": 2, "Vinyl": 3, "Sync": 0, "Trail": 1}),
            "REVB": ("Cloud", {"Mix": 28, "Pre Delay": 35, "Decay": 72, "Low Damp": 12,
                               "Hi Damp": 18, "Mod": 65, "Trail": 1}),
        },
        "scenes": [
            {"name": "VINYL CLEAN", "off": ["FX3"], "vol": 130,
             "params": {"FX2": {"Depth": 22, "Rate": 26, "Bal": 80, "Tone": 6, "Level": 116, "Sync": 0},
                        "DLY": {"Mix": 26, "Feedback": 38, "Time": 280},
                        "REVB": {"Mix": 24, "Decay": 65}}},
            {"name": "LOOP JUNKY", "off": ["FX3"], "vol": 128,
             "params": {"FX2": {"Depth": 38, "Rate": 30, "Bal": 72, "Tone": 5, "Level": 120, "Sync": 0},
                        "DLY": {"Mix": 38, "Feedback": 52, "Time": 320},
                        "REVB": {"Mix": 28, "Decay": 70}}},
            {"name": "DREAM PHASE", "off": [], "vol": 126,
             "params": {"FX2": {"Depth": 30, "Rate": 28},
                        "FX3": {"Rate": 18, "Color": 1, "Blend": 100},
                        "DLY": {"Mix": 32},
                        "REVB": {"Mix": 36, "Decay": 78, "Mod": 75}}},
            {"name": "SWELL ROOM", "off": ["FX2"], "vol": 122,
             "params": {"FX3": {"Rate": 14, "Color": 0, "Blend": 100},
                        "DLY": {"Mix": 42, "Feedback": 55, "Time": 360},
                        "REVB": {"Mix": 42, "Decay": 82, "Low Damp": 20, "Hi Damp": 25, "Mod": 70}}},
        ],
        "mods": [
            {"type": "LFO", "shape": 6, "rate": 35, "sync": 0,
             "routes": [{"slot": 7, "param": 7, "depth": 25}]},
            {"type": "LFO", "shape": 0, "rate": 12, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 12}]},
        ],
    },
    {
        "name": "BIG RIVER",
        "tempo_ms": 750,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 106, "Attack": 6}),
            "FX2": ("TS808", {"Drive": 18, "Tone": 55, "Level": 60}),
            "AMP": ("Voxy30TB", {"Volume": 44, "Tone Cut": 54, "Master": 50, "Bass": 44,
                                 "Treble": 56, "Char": 0}),
            "NR": ("NativeGate", {"Threshold": 36, "Release": 28}),
            "CAB": ("Voxy2x12", {"Mic Type": 6, "Volume": 50, "Position X": 10, "Position Y": 15,
                                 "Position Z": 60, "Low Cut": 91, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 57, "Level": 50}),
            "FX3": ("Detune", {"Range": 26, "Wet": 32, "Dry": 68}),
            "DLY": ("DualTape", {"Mix": 24, "Feedback": 44, "Time": 55, "Tone": 62,
                                 "Mod": 18, "PingPong": 70, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 24, "Decay": 54, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "CLEAN", "off": ["FX2", "FX3", "DLY"], "vol": 132,
             "params": {"REVB": {"Mix": 22, "Decay": 50}}},
            {"name": "BREAKUP", "off": ["FX3"], "vol": 130,
             "params": {"FX2": {"Drive": 22, "Tone": 55, "Level": 62},
                        "DLY": {"Mix": 18}, "REVB": {"Mix": 22, "Decay": 52}}},
            {"name": "LEAD", "off": [], "vol": 138,
             "params": {"FX2": {"Drive": 42, "Tone": 54, "Level": 66},
                        "FX3": {"Range": 26, "Wet": 32, "Dry": 68},
                        "DLY": {"Mix": 30, "Feedback": 48},
                        "REVB": {"Mix": 30, "Decay": 60}}},
            {"name": "AMBIENT", "off": [], "vol": 126,
             "params": {"FX2": {"Drive": 18, "Tone": 56, "Level": 60},
                        "FX3": {"Range": 30, "Wet": 36, "Dry": 64},
                        "DLY": {"Mix": 34, "Feedback": 52},
                        "REVB": {"Mix": 38, "Decay": 68}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 200, "decay": 800,
             "sustain": 25, "release": 1200,
             "routes": [{"slot": 7, "param": 0, "depth": 18}]},
            {"type": "LFO", "shape": 0, "rate": 14, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "HEAVENLY OCTAVE",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("PolyWhammy", {"Position": 100, "Shift": 36, "Heel": 24, "Detune": 50,
                                   "Mix": 100, "Tone": 70, "Level": 50}),
            "FX2": ("RackComp", {"Thresh": 38, "Ratio": 5, "Level": 104, "Attack": 6}),
            "AMP": ("Match30Clean", {"Volume": 40, "Tone Cut": 52, "Master": 48, "Bass": 50, "Treble": 56}),
            "NR": ("NativeGate", {"Threshold": 36, "Release": 28}),
            "CAB": ("BlackLux1x12", {"Mic Type": 1, "Volume": 50, "Position X": 30, "Position Y": 15,
                                     "Position Z": 60, "Low Cut": 101, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("Detune", {"Range": 30, "Wet": 35, "Dry": 65}),
            "DLY": ("DualTape", {"Mix": 28, "Feedback": 48, "Time": 62, "Tone": 62,
                                 "Mod": 22, "PingPong": 75, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNShimmer", {"Mix": 34, "Pre Delay": 30, "Decay": 78,
                                    "Shimmer": 55, "High Damp": 42, "Trail": 1}),
        },
        "scenes": [
            {"name": "DRY CLEAN", "off": ["FX1", "DLY"], "vol": 132,
             "params": {"REVB": {"Mix": 22, "Decay": 55, "Shimmer": 30}}},
            {"name": "+12 SHIMMER", "off": [], "vol": 126,
             "params": {"FX1": {"Position": 100, "Shift": 36, "Heel": 24, "Detune": 50,
                                "Mix": 65, "Tone": 68, "Level": 50},
                        "DLY": {"Mix": 30},
                        "REVB": {"Mix": 34, "Decay": 78, "Shimmer": 55}}},
            {"name": "-12 SUB", "off": [], "vol": 130,
             "params": {"FX1": {"Position": 100, "Shift": 12, "Heel": 24, "Detune": 50,
                                "Mix": 55, "Tone": 62, "Level": 53},
                        "DLY": {"Mix": 26},
                        "REVB": {"Mix": 30, "Decay": 70, "Shimmer": 45}}},
            {"name": "OCTAVE PAD", "off": [], "vol": 122,
             "params": {"FX1": {"Position": 100, "Shift": 36, "Heel": 24, "Detune": 50,
                                "Mix": 80, "Tone": 64, "Level": 50},
                        "DLY": {"Mix": 38, "Feedback": 58},
                        "REVB": {"Mix": 44, "Decay": 85, "Shimmer": 65}}},
        ],
        "mods": [
            {"type": "LFO", "shape": 0, "rate": 10, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 14}]},
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 250, "decay": 900,
             "sustain": 25, "release": 1500,
             "routes": [{"slot": 7, "param": 0, "depth": 20}]},
        ],
    },
    {
        "name": "OCEAN PAD",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("Sweller", {"Attack": 2800, "Curve": 1}),
            "FX2": ("RackComp", {"Thresh": 38, "Ratio": 5, "Level": 100, "Attack": 6}),
            "AMP": ("EmperorClean", {"Gain": 30, "Presence": 55, "Master": 50, "Bass": 42,
                                     "Middle": 45, "Treble": 55}),
            "NR": ("SmartGate", {"Threshold": 30}),
            "CAB": ("Emperor2x12", {"Mic Type": 6, "Volume": 50, "Position X": 10, "Position Y": 15,
                                    "Position Z": 60, "Low Cut": 101, "Hi Cut": 600}),
            "EQ": ("NativePEQ", {"Low 100Hz": 42, "LoMid 400": 40, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("REVB", "FDNShimmer", {"Mix": 30, "Pre Delay": 40, "Decay": 84,
                                           "Shimmer": 60, "High Damp": 38, "Trail": 1}),
            "DLY": ("DualTape", {"Mix": 30, "Feedback": 55, "Time": 62, "Tone": 60,
                                 "Mod": 28, "PingPong": 85, "Sync": 0, "Trail": 1}),
            "REVB": ("Cloud", {"Mix": 34, "Pre Delay": 40, "Decay": 82, "Low Damp": 15,
                               "Hi Damp": 20, "Mod": 80, "Trail": 1}),
        },
        "scenes": [
            {"name": "SWELLS", "off": [], "vol": 126,
             "params": {"FX1": {"Attack": 2800, "Curve": 1},
                        "FX3": {"Mix": 32}, "DLY": {"Mix": 30}, "REVB": {"Mix": 34}}},
            {"name": "CLEAN PAD", "off": ["FX1", "DLY"], "vol": 132,
             "params": {"FX3": {"Mix": 24, "Decay": 72, "Shimmer": 45},
                        "REVB": {"Mix": 28, "Decay": 70}}},
            {"name": "OCEAN", "off": ["FX1"], "vol": 122,
             "params": {"FX3": {"Mix": 42, "Decay": 90, "Shimmer": 68},
                        "DLY": {"Mix": 40, "Feedback": 62},
                        "REVB": {"Mix": 44, "Decay": 88}}},
            {"name": "LEAD WASH", "off": ["FX1"], "vol": 136,
             "params": {"AMP": {"Gain": 38, "Master": 55},
                        "FX3": {"Mix": 26}, "DLY": {"Mix": 30}, "REVB": {"Mix": 32}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 26, "attack": 600, "decay": 1400,
             "sustain": 35, "release": 2200,
             "routes": [{"slot": 6, "param": 0, "depth": 35}]},
            {"type": "LFO", "shape": 0, "rate": 8, "sync": 0,
             "routes": [{"slot": 7, "param": 0, "depth": 15}]},
        ],
    },
    {
        "name": "TOTAL WORSHIP",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 106, "Attack": 6}),
            "FX2": ("Morning", {"Drive": 38, "Tone": 54, "Level": 58, "Hi Cut": 0}),
            "AMP": ("Marshell45", {"Volume": 52, "Presence": 52, "Output": 45, "Bass": 45,
                                   "Middle": 50, "Treble": 52}),
            "NR": ("NativeGate", {"Threshold": 36, "Release": 28}),
            "CAB": ("UKGreen4x12", {"Mic Type": 9, "Volume": 50, "Position X": 0, "Position Y": 45,
                                    "Position Z": 75, "Low Cut": 81, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 42, "HiMid 1.6k": 55,
                                 "Hi 4.8kHz": 56, "Level": 50}),
            "FX3": ("FX2", "TS808", {"Drive": 16, "Tone": 55, "Level": 62}),
            "DLY": ("DualTape", {"Mix": 24, "Feedback": 44, "Time": 62, "Tone": 62,
                                 "Mod": 18, "PingPong": 75, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 24, "Decay": 55, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "CLEAN", "off": ["FX2", "FX3", "DLY"], "vol": 132,
             "params": {"AMP": {"Volume": 45}, "REVB": {"Mix": 22, "Decay": 50}}},
            {"name": "PRAISE", "off": ["FX3"], "vol": 130,
             "params": {"FX2": {"Drive": 38, "Tone": 54, "Level": 58, "Hi Cut": 0},
                        "AMP": {"Volume": 50}, "DLY": {"Mix": 22},
                        "REVB": {"Mix": 24, "Decay": 54}}},
            {"name": "LEAD", "off": [], "vol": 136,
             "params": {"FX2": {"Drive": 55, "Tone": 52, "Level": 64, "Hi Cut": 1},
                        "FX3": {"Drive": 22, "Tone": 55, "Level": 64},
                        "AMP": {"Volume": 56}, "DLY": {"Mix": 30, "Feedback": 50},
                        "REVB": {"Mix": 30, "Decay": 60}}},
            {"name": "AMBIENT", "off": ["FX3"], "vol": 124,
             "params": {"FX2": {"Drive": 20, "Tone": 56, "Level": 56, "Hi Cut": 0},
                        "AMP": {"Volume": 48},
                        "DLY": {"Mix": 36, "Feedback": 55},
                        "REVB": {"Mix": 38, "Decay": 70}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 180, "decay": 800,
             "sustain": 25, "release": 1300,
             "routes": [{"slot": 7, "param": 0, "depth": 20}]},
            {"type": "LFO", "shape": 0, "rate": 14, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
    {
        "name": "AMBIENT SWELL",
        "tempo_ms": 833,
        "slots": {
            "FX1": ("Sweller", {"Attack": 2000, "Curve": 0}),
            "FX2": ("RackComp", {"Thresh": 38, "Ratio": 5, "Level": 102, "Attack": 6}),
            "AMP": ("BlackTwin", {"Gain": 26, "Master": 52, "Bass": 52, "Middle": 42,
                                  "Treble": 60, "Bright": 0}),
            "NR": ("SmartGate", {"Threshold": 30}),
            "CAB": ("BlackTwin2x12", {"Mic Type": 6, "Volume": 50, "Position X": 10, "Position Y": 15,
                                      "Position Z": 60, "Low Cut": 101, "Hi Cut": 620}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 40, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 58, "Level": 50}),
            "FX3": ("REVB", "FDNShimmer", {"Mix": 30, "Pre Delay": 30, "Decay": 80,
                                           "Shimmer": 55, "High Damp": 40, "Trail": 1}),
            "DLY": ("DualTape", {"Mix": 28, "Feedback": 52, "Time": 62, "Tone": 60,
                                 "Mod": 24, "PingPong": 80, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 28, "Decay": 62, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "SOFT SWELL", "off": ["DLY"], "vol": 128,
             "params": {"FX1": {"Attack": 2000, "Curve": 0},
                        "FX3": {"Mix": 28}, "REVB": {"Mix": 26}}},
            {"name": "PAD CLEAN", "off": ["FX1"], "vol": 128,
             "params": {"FX3": {"Mix": 30}, "DLY": {"Mix": 26},
                        "REVB": {"Mix": 30}}},
            {"name": "BIG SHIMMER", "off": ["FX1"], "vol": 122,
             "params": {"FX3": {"Mix": 44, "Decay": 88, "Shimmer": 68},
                        "DLY": {"Mix": 36, "Feedback": 58},
                        "REVB": {"Mix": 34, "Decay": 70}}},
            {"name": "SWELL LEAD", "off": [], "vol": 134,
             "params": {"FX1": {"Attack": 1500, "Curve": 0},
                        "AMP": {"Gain": 38, "Master": 54},
                        "FX3": {"Mix": 28}, "DLY": {"Mix": 30},
                        "REVB": {"Mix": 32}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 28, "attack": 450, "decay": 1200,
             "sustain": 30, "release": 1800,
             "routes": [{"slot": 6, "param": 0, "depth": 30}]},
            {"type": "LFO", "shape": 0, "rate": 10, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 12}]},
        ],
    },
    {
        "name": "GLORY BALLAD",
        "tempo_ms": 750,
        "slots": {
            "FX1": ("RackComp", {"Thresh": 36, "Ratio": 5, "Level": 106, "Attack": 6}),
            "FX2": ("Morning", {"Drive": 30, "Tone": 56, "Level": 58, "Hi Cut": 0}),
            "AMP": ("Match30Clean", {"Volume": 42, "Tone Cut": 50, "Master": 48, "Bass": 50, "Treble": 56}),
            "NR": ("NativeGate", {"Threshold": 36, "Release": 28}),
            "CAB": ("Bluesky2x12", {"Mic Type": 6, "Volume": 50, "Position X": 10, "Position Y": 15,
                                    "Position Z": 60, "Low Cut": 101, "Hi Cut": 650}),
            "EQ": ("NativePEQ", {"Low 100Hz": 43, "LoMid 400": 41, "HiMid 1.6k": 54,
                                 "Hi 4.8kHz": 57, "Level": 50}),
            "FX3": ("Detune", {"Range": 30, "Wet": 35, "Dry": 65}),
            "DLY": ("DualTape", {"Mix": 24, "Feedback": 45, "Time": 55, "Tone": 64,
                                 "Mod": 18, "PingPong": 70, "Sync": 0, "Trail": 1}),
            "REVB": ("FDNPlate", {"Mix": 26, "Decay": 58, "High Damp": 45, "Trail": 1}),
        },
        "scenes": [
            {"name": "CLEAN", "off": ["FX2", "FX3"], "vol": 132,
             "params": {"DLY": {"Mix": 18}, "REVB": {"Mix": 24, "Decay": 55}}},
            {"name": "DRIVE", "off": ["FX3"], "vol": 130,
             "params": {"FX2": {"Drive": 32, "Tone": 56, "Level": 60, "Hi Cut": 0},
                        "DLY": {"Mix": 24}, "REVB": {"Mix": 26, "Decay": 58}}},
            {"name": "LEAD", "off": [], "vol": 138,
             "params": {"FX2": {"Drive": 52, "Tone": 54, "Level": 64, "Hi Cut": 1},
                        "FX3": {"Range": 30, "Wet": 34, "Dry": 66},
                        "DLY": {"Mix": 32, "Feedback": 52},
                        "REVB": {"Mix": 32, "Decay": 66}}},
            {"name": "AMBIENT", "off": [], "vol": 124,
             "params": {"FX2": {"Drive": 26, "Tone": 58, "Level": 58, "Hi Cut": 0},
                        "FX3": {"Range": 34, "Wet": 38, "Dry": 62},
                        "DLY": {"Mix": 36, "Feedback": 56},
                        "REVB": {"Mix": 38, "Decay": 72}}},
        ],
        "mods": [
            {"type": "ADSR", "trig": 3, "thresh": 30, "attack": 180, "decay": 800,
             "sustain": 25, "release": 1300,
             "routes": [{"slot": 7, "param": 0, "depth": 18}]},
            {"type": "LFO", "shape": 0, "rate": 14, "sync": 0,
             "routes": [{"slot": 8, "param": 0, "depth": 10}]},
        ],
    },
]


# ---------------------------------------------------------------------------
# Builders
# ---------------------------------------------------------------------------
def native_flag(cat, effect_id):
    """Mirror ExtEffectIsNative() for flags (informational, firmware refreshes flags)."""
    if cat == "FX1":
        return effect_id in (41, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70)
    if cat == "FX2":
        return effect_id in (41, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70)
    if cat == "FX3":
        return effect_id in (4, 30, 31, 32, 33, 34, 35, 36, 37, 38)
    if cat == "AMP":
        return 60 <= effect_id <= 67
    if cat == "NR":
        return effect_id == 2
    if cat == "CAB":
        return True
    if cat == "EQ":
        return effect_id == 7
    if cat == "DLY":
        return effect_id in (17, 18)
    if cat == "REVB":
        return effect_id in (11, 12)
    return False


def cpu_estimate(cat, effect_id):
    table_fx = {41: 4, 67: 13, 68: 15, 69: 18, 70: 14, 60: 22, 66: 2,
                62: 3, 63: 3, 65: 3, 61: 4, 64: 4}
    if cat in ("FX1", "FX2"):
        return table_fx.get(effect_id, 6)
    if cat == "AMP":
        return 28 if 60 <= effect_id < 68 else 14
    if cat == "NR":
        return 2 if effect_id == 2 else 3
    if cat == "CAB":
        return 8
    if cat == "EQ":
        return 2 if effect_id == 7 else 3
    if cat == "FX3":
        if effect_id == 4:
            return 4
        if effect_id == 35:
            return 13
        if effect_id == 36:
            return 15
        if effect_id == 37:
            return 18
        if effect_id == 38:
            return 14
        if effect_id == 31:
            return 22
        if effect_id == 33:
            return 4
        if effect_id in (30, 32, 34):
            return 3
        return 7
    if cat == "DLY":
        if effect_id == 17:
            return 5
        if effect_id == 18:
            return 6
        return 8
    if cat == "REVB":
        if effect_id == 12:
            return 10
        if effect_id == 11:
            return 7
        return 12
    return 5


def build_preset(spec, index, encode_tables):
    slots = []
    for slot_idx, slot_key in enumerate(SLOT_KEYS):
        raw = spec["slots"][slot_key]
        if len(raw) == 2:
            eff_name, overrides = raw
            cat_name = slot_key  # default category for this slot
        else:
            cat_name, eff_name, overrides = raw
        if cat_name not in CAT_NAMES:
            raise ValueError(f"{spec['name']}:{slot_key} unknown category {cat_name}")
        meta = CATALOG[cat_name][eff_name]
        params = resolve_params(cat_name, eff_name, overrides)
        slots.append({
            "key": slot_key,
            "cat": cat_name,
            "effect": eff_name,
            "id": meta["id"],
            "params": params,
            "native": meta["native"],
        })

    scenes = []
    for sc_idx, sc in enumerate(spec["scenes"]):
        off = set(sc.get("off", []))
        for key in off:
            if key not in SLOT_KEYS:
                raise ValueError(f"{spec['name']} scene {sc['name']}: bad slot {key}")
        params_by_slot = []
        for slot_idx, slot_key in enumerate(SLOT_KEYS):
            sl = slots[slot_idx]
            overrides = dict(sc.get("params", {}).get(slot_key, {}))
            params = resolve_params(sl["cat"], sl["effect"], dict(zip(
                [p[0] for p in CATALOG[sl["cat"]][sl["effect"]]["params"]], sl["params"])))
            if overrides:
                # merge override on base values (validate names/max)
                base_names = [p[0] for p in CATALOG[sl["cat"]][sl["effect"]]["params"]]
                merged = {base_names[i]: params[i] for i in range(len(base_names))}
                merged.update(overrides)
                params = resolve_params(sl["cat"], sl["effect"], merged)
            params_by_slot.append(params)
        # CAB IR model is preset-level; mic type (param 0) is locked by snapshot guard
        vol = int(sc.get("vol", 128))
        if not (0 <= vol <= 255):
            raise ValueError(f"{spec['name']} scene {sc['name']}: bad volume {vol}")
        scenes.append({
            "name": sc["name"][:7],
            "off_mask": sum(1 << SLOT_KEYS.index(k) for k in off),
            "params": params_by_slot,
            "vol": vol,
        })

    if len(scenes) != 4:
        raise ValueError(f"{spec['name']}: must have exactly 4 scenes")
    if len(spec["name"]) > 18:
        raise ValueError(f"preset name too long: {spec['name']}")

    # --- PresetPara_t -----------------------------------------------------
    base_scene = scenes[0]
    flat_params = []
    for slot_idx, sl in enumerate(slots):
        row = list(base_scene["params"][slot_idx])
        row += [0xFFFF] * (15 - len(row))
        flat_params.append(row)
    for _ in range(3):
        flat_params.append([0] * 15)

    load_encode = []
    for slot_idx, slot_key in enumerate(SLOT_KEYS):
        sl = slots[slot_idx]
        default_cat_idx = CAT_INDEX[slot_key]
        encode = encode_tables[default_cat_idx]
        if sl["cat"] == slot_key:
            enc = encode[sl["id"]]
        else:
            enc = encode[0]  # safe stock-PC-editor fallback (SavePara does the same)
        load_encode.append(enc)
    load_encode += [0, 0, 0]

    off_on = [1 - ((base_scene["off_mask"] >> i) & 1) for i in range(9)] + [0, 0, 0]

    # EXP pedals unassigned (0xFF)
    exp_target = [1, 1]
    exp_mode = [[0xFF, 0xFF, 0xFF, 0xFF], [0xFF, 0xFF, 0xFF, 0xFF]]
    exp_effect = [[0, 0, 0, 0], [0, 0, 0, 0]]
    exp_para = [[0, 0, 0, 0], [0, 0, 0, 0]]
    exp_vol_min = [0, 0]
    exp_vol_max = [100, 100]
    exp_vol_curve = [0, 0]
    exp_alg_min = [[0, 0, 0, 0], [0, 0, 0, 0]]
    exp_alg_max = [[100, 100, 100, 100], [100, 100, 100, 100]]
    exp_alg_curve = [[0, 0, 0, 0], [0, 0, 0, 0]]

    # CTRL footswitch toggles: leave unmapped (0) so only snapshots/MIDI change the sound
    ctrl_fun_model = [0] * 12

    # Quick access knobs: FX2 drive / DLY mix / REVB mix
    qak_slots = [1, 7, 8]
    qak_mode = qak_slots
    qak_effect = [slots[s]["id"] for s in qak_slots]
    qak_para = [0, 0, 0]

    preset = {
        "index": index,
        "patch_label": f"P{index + 1:02d}",
        "preset_name": spec["name"],
        "vol_position": 0,
        "patch_vol": base_scene["vol"],
        "algor_process_sequence": list(range(12)),
        "load_algor_encode": load_encode,
        "algor_preset_para": flat_params,
        "algor_off_on": off_on,
        "exp_target": exp_target,
        "exp_target_algor_mode": exp_mode,
        "exp_target_algor_effect": exp_effect,
        "exp_target_algor_para_num": exp_para,
        "exp_target_vol_min": exp_vol_min,
        "exp_target_vol_max": exp_vol_max,
        "exp_target_vol_curve": exp_vol_curve,
        "exp_target_algor_min": exp_alg_min,
        "exp_target_algor_max": exp_alg_max,
        "exp_target_algor_curve": exp_alg_curve,
        "ctrl_tap_flag": 0,
        "ctrl_fun": 0,
        "ctrl_led": 0,
        "ctrl_fun_model": ctrl_fun_model,
        "tap_tempo_ms": int(spec["tempo_ms"]),
        "qak_target_mode": qak_mode,
        "qak_target_effect": qak_effect,
        "qak_target_para_num": qak_para,
        "file_num": 0,
        "crc_valid": True,
    }

    # --- PresetExtSlots_t (64 bytes) --------------------------------------
    entries = []
    for slot_idx, sl in enumerate(slots):
        cat_idx = CAT_INDEX[sl["cat"]]
        flags = 0x01 if native_flag(sl["cat"], sl["id"]) else 0x00
        entries.append(struct.pack("<BBHH", cat_idx, flags, sl["id"], 0))
    custom = any(CAT_INDEX[sl["cat"]] != i for i, sl in enumerate(slots))
    ext_body = struct.pack("<HBB", EXT_SLOTS_MAGIC, EXT_SLOTS_VERSION, 0x01 if custom else 0x00)
    ext_body += b"".join(entries)
    ext_body += struct.pack("<HH", 0, 0)
    assert len(ext_body) == 62
    ext_container = ext_body + struct.pack("<H", crc16_ccitt(ext_body))
    assert len(ext_container) == 64

    # --- PresetSnapshots_t (1,172 bytes) ----------------------------------
    snap_slots = []
    for sc_idx, sc in enumerate(scenes):
        mask = 0
        for i in range(9):
            if not ((sc["off_mask"] >> i) & 1):
                mask |= 1 << i
        row_vals = []
        for slot_idx, sl in enumerate(slots):
            row = list(sc["params"][slot_idx])
            row += [0xFFFF] * (15 - len(row))
            row_vals.extend(row)
        assert len(row_vals) == 135
        name = sc["name"].encode("ascii")[:7].ljust(8, b"\x00")
        body = struct.pack(SNAPSHOT_FMT[:-1], SNAPSHOT_MAGIC, SNAPSHOT_VERSION, sc_idx & 3, name,
                           mask, sc["vol"], int(spec["tempo_ms"]), 0, *row_vals)
        assert len(body) == 290
        snap_slots.append(body + struct.pack("<H", crc16_ccitt(body)))
    snap_container = struct.pack("<BBH", 0, 0, 0) + b"".join(snap_slots)
    assert len(snap_container) == 1172

    # --- PresetModulators_t (312 bytes) -----------------------------------
    mod_cfgs = []
    routes = [[0, 0, 0, 0, [0, 0, 0, 0]] for _ in range(16)]
    mod_specs = spec.get("mods", [])
    if len(mod_specs) > 4:
        raise ValueError(f"{spec['name']}: max 4 modulators")
    for mi in range(4):
        if mi >= len(mod_specs):
            mod_cfgs.append({
                "type": 0, "shape": 0, "sync": 0, "trig": 0, "steps": 8, "phase": 0,
                "glide": 0, "sens": 20, "thresh": 30, "curve": [50, 50, 50],
                "rate": 100, "attack": 10, "decay": 100, "sustain": 60, "release": 200,
                "hold": 200, "step": [0] * 16,
            })
            continue
        ms = mod_specs[mi]
        mtype = {"OFF": 0, "LFO": 1, "ENV": 2, "SEQ": 3, "ADSR": 4}[ms["type"]]
        entry = {
            "type": mtype, "shape": 0, "sync": 0, "trig": 0, "steps": 8, "phase": 0,
            "glide": 0, "sens": 20, "thresh": 30, "curve": [50, 50, 50],
            "rate": 100, "attack": 10, "decay": 100, "sustain": 60, "release": 200,
            "hold": 200, "step": [0] * 16,
        }
        if mtype == 4:
            entry["trig"] = 3
        for key in ("shape", "sync", "trig", "steps", "phase", "glide", "sens", "thresh",
                    "rate", "attack", "decay", "sustain", "release", "hold"):
            if key in ms:
                entry[key] = int(ms[key])
        if "curve" in ms:
            entry["curve"] = [int(x) for x in ms["curve"]]
        if "step" in ms:
            entry["step"] = [int(x) for x in ms["step"]] + [0] * 16
            entry["step"] = entry["step"][:16]
        # sanitize using the same clamps as ModulatorsRefreshCrc
        entry["steps"] = max(1, min(16, entry["steps"]))
        entry["phase"] = max(0, min(99, entry["phase"]))
        entry["glide"] = max(0, min(100, entry["glide"]))
        entry["sens"] = max(0, min(60, entry["sens"]))
        entry["thresh"] = max(0, min(60, entry["thresh"]))
        entry["rate"] = max(5, min(2000, entry["rate"]))
        entry["attack"] = max(0, min(2000, entry["attack"]))
        entry["decay"] = max(1, min(2000, entry["decay"]))
        entry["sustain"] = max(0, min(100, entry["sustain"]))
        entry["release"] = max(1, min(4000, entry["release"]))
        entry["hold"] = max(0, min(10000, entry["hold"]))
        mod_cfgs.append(entry)
        for ri, route in enumerate(ms.get("routes", [])):
            if ri >= 4:
                raise ValueError(f"{spec['name']}: max 4 routes per modulator")
            idx = mi * 4 + ri
            slot_i = int(route["slot"])
            param_i = int(route["param"])
            depth = int(route["depth"])
            if not (0 <= slot_i < 9 and 0 <= param_i < 15 and 0 <= depth <= 100):
                raise ValueError(f"{spec['name']}: bad route {route}")
            sl = slots[slot_i]
            pcount = len(CATALOG[sl["cat"]][sl["effect"]]["params"])
            if param_i >= pcount:
                raise ValueError(f"{spec['name']}: route points to {sl['key']} param {param_i} "
                                 f"but {sl['effect']} only has {pcount} params")
            routes[idx] = [1, slot_i, param_i, depth, [0, 0, 0, 0]]

    mod_blob = struct.pack("<HBB", MOD_MAGIC, MOD_VERSION, 0)
    for m in mod_cfgs:
        mod_blob += struct.pack(MOD_CFG_FMT, m["type"], m["shape"], m["sync"], m["trig"],
                                m["steps"], m["phase"], m["glide"], m["sens"], m["thresh"],
                                m["curve"][0], m["curve"][1], m["curve"][2], 0, 0,
                                m["rate"], m["attack"], m["decay"], m["sustain"], m["release"],
                                m["hold"], *m["step"], 0, 0)
    for rt in routes:
        mod_blob += struct.pack(ROUTE_FMT, rt[0], rt[1], rt[2], rt[3], *rt[4])
    assert len(mod_blob) == 308, len(mod_blob)
    mod_container = mod_blob + struct.pack("<HH", crc16_ccitt(mod_blob), 0)
    assert len(mod_container) == 312

    # CPU estimate (static conservative model in ext_slots.h)
    def _cpu_for_scene(sc):
        total = 8
        for i, sl in enumerate(slots):
            if not ((sc["off_mask"] >> i) & 1):
                total += cpu_estimate(sl["cat"], sl["id"])
        return total

    cpu = _cpu_for_scene(base_scene)
    cpu_max = max(_cpu_for_scene(sc) for sc in scenes)

    metadata = {
        "name": spec["name"],
        "tempo_ms": int(spec["tempo_ms"]),
        "bpm": round(60000.0 / int(spec["tempo_ms"]), 1),
        "slots": [
            {"slot": i, "category": sl["cat"], "effect": sl["effect"], "id": sl["id"],
             "params": sl["params"], "native": sl["native"], "remapped": sl["cat"] != SLOT_KEYS[i]}
            for i, sl in enumerate(slots)
        ],
        "scenes": [
            {"name": sc["name"], "on_mask": (~sc["off_mask"]) & 0x1FF, "vol": sc["vol"],
             "params": sc["params"]}
            for sc in scenes
        ],
        "mods": mod_cfgs,
        "routes": routes,
        "cpu_estimate": cpu,
        "cpu_estimate_max": cpu_max,
    }
    return preset, snap_container, ext_container, mod_container, metadata


def build_worship_bank(base_bank_path: Path):
    base_bytes = base_bank_path.read_bytes()
    presets = bank_tool.parse_bank(base_bytes)
    if len(presets) != 99:
        raise ValueError("expected 99 factory presets in SysBank.bin")
    enc_tables = encode_tables()

    if len(WORSHIP_PRESETS) > 99:
        raise ValueError("too many worship presets")
    metadata = []
    snapshot_blob = b""
    ext_blob = b""
    mod_blob = b""
    for i, spec in enumerate(WORSHIP_PRESETS):
        preset, snap, ext, mod, meta = build_preset(spec, i, enc_tables)
        presets[i] = preset
        metadata.append(meta)
        snapshot_blob += snap
        ext_blob += ext
        mod_blob += mod

    bank = bytearray(bank_tool.build_bank(presets))
    # sanity: untouched factory P17..P99 keep their parsed content (bank_tool normalizes NUL padding/CRC)
    stock_presets = bank_tool.parse_bank(base_bytes)
    rebuilt_presets = bank_tool.parse_bank(bytes(bank))
    for i in range(len(WORSHIP_PRESETS), 99):
        if stock_presets[i] != rebuilt_presets[i]:
            raise AssertionError(f"P{i + 1:02d} should stay stock")
    for off, size, blob, label in (
        (SYS_BANK_SNAPSHOT_OFFSET, 99 * 1172, snapshot_blob, "snapshots"),
        (SYS_BANK_EXT_SLOTS_OFFSET, 99 * 64, ext_blob, "ext slots"),
        (SYS_BANK_MODULATORS_OFFSET, 99 * 312, mod_blob, "modulators"),
    ):
        if off < 99 * bank_tool.PRESET_SIZE:
            raise AssertionError(f"{label} region overlaps PresetPara table")
        if len(blob) > size:
            raise AssertionError(f"{label} blob too large")
        if off + len(blob) > len(bank):
            raise AssertionError(f"{label} does not fit SysBank")
        bank[off:off + len(blob)] = blob
    return bytes(bank), metadata, presets


def main():
    ap = argparse.ArgumentParser(description="Build Ampero+ WORSHIP preset bank")
    ap.add_argument("--base-bank", type=Path, default=TOOLS_DIR / "Bin" / "SysBank.bin")
    ap.add_argument("--out-bank", type=Path, default=TOOLS_DIR / "worship" / "SysBank_Worship.bin")
    ap.add_argument("--out-json", type=Path, default=TOOLS_DIR / "worship" / "worship_bank.json")
    args = ap.parse_args()

    bank, metadata, presets = build_worship_bank(args.base_bank)
    args.out_bank.parent.mkdir(parents=True, exist_ok=True)
    args.out_bank.write_bytes(bank)

    payload = {
        "format": "ampero-worship-bank-v1",
        "sysbank_layout": {
            "snapshots_offset": SYS_BANK_SNAPSHOT_OFFSET,
            "ext_slots_offset": SYS_BANK_EXT_SLOTS_OFFSET,
            "modulators_offset": SYS_BANK_MODULATORS_OFFSET,
        },
        "worship": metadata,
        "presets": presets,
    }
    args.out_json.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    print(f"Worship bank: {args.out_bank} ({len(bank):,} bytes)")
    print(f"Metadata   : {args.out_json}")
    for m in metadata:
        slots_txt = " ".join(
            f"{SLOT_KEYS[s['slot']]}:{s['effect']}" + ("*" if s["remapped"] else "")
            for s in m["slots"]
        )
        print(f"P{metadata.index(m) + 1:02d} {m['name']:<18} {m['bpm']:>5} BPM  "
              f"CPU~{m['cpu_estimate']:>2}%/{m['cpu_estimate_max']:>2}%  {slots_txt}")
        print("     scenes: " + " | ".join(sc["name"] for sc in m["scenes"]) +
              f"   mods: {sum(1 for x in m['mods'] if x['type'])}")


if __name__ == "__main__":
    main()
