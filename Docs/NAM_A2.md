# NAM A2 Lite / A2 Slimmable Support for Hotone Ampero Mini (Build 025 / 026)

This firmware adds native real-time **Neural Amp Modeler (NAM) WaveNet** inference (v0.5 / v0.6 /
v0.7, including **SlimmableContainer** captures such as TONE3000 v0.7 exports) on the Ampero Mini's
`MainDSP` (NXP `MIMXRT1052` Cortex-M7 @ 600 MHz, FPv5-SP hardware FPU), exposed as **8 dedicated
user effect slots** (`NAM A2 1`..`NAM A2 8`) inside the `AMP` block, plus the companion Python
converter and USB-C MIDI SysEx uploader (`Tools/nam_tool.py`).

---

## 1. Signal-Chain & UI Integration

`PresetPara_t` (556 bytes) and the 2×5 touchscreen grid keep a fixed 9-block layout (`FX1..REVB`).
NAM A2 is integrated as **8 native effect models at the end of the `AMP` module**:

| AMP Index | Default Name | Type | Flash Slot | MIDI Select (`CC 102 = 2`, `CC 103 = idx`) |
| --- | --- | --- | --- | --- |
| `0..54` | Factory Amps | Built-in CDCM amps | `MainDSP` ROM | `0..54` |
| `55..59` | `Sound Clone 1..5` | Legacy Sound Clone | `0x00660000` | `55..59` |
| **`60..67`** | **`NAM A2 1..8`** *(or uploaded capture name)* | **Native NAM A2 Lite** | **`0x00620000` (`8 × 32 KiB`)** | **`60..67`** |

This preserves 100% preset compatibility with the factory and user banks while giving NAM A2 its
own QSPI partition and a dedicated `MainDSP` engine bound to `AMP_SDRAM_Memory` (256 KiB) and
`AMP_Memory` (6 KiB DTCM). Only one AMP-category slot may be active at a time (NAM A2 conflicts
with other AMP / legacy clones in a second slot, enforced by the firmware).

### Parameters (6 Knobs)

| Param # | MIDI CC (`CC 102 = 2`) | Name | Range | Default | Behavior |
| --- | --- | --- | --- | --- | --- |
| 0 | `CC 105` | **Gain** | `0..100` | `50` | Pre-NAM input trim: `-12 dB` to `+12 dB` (`50` = unity) |
| 1 | `CC 106` | **VOL** | `0..100` | `67` | Post-NAM output level: `-24 dB` to `+12 dB` (`67` = unity) |
| 2 | `CC 107` | **Bass** | `0..100` | `50` | Post-NAM low-shelf @ 120 Hz (`-12 dB` to `+12 dB`) |
| 3 | `CC 108` | **Middle** | `0..100` | `50` | Post-NAM peaking EQ @ 750 Hz, Q = 0.8 (`-12 dB` to `+12 dB`) |
| 4 | `CC 109` | **Treble** | `0..100` | `50` | Post-NAM high-shelf @ 3.2 kHz (`-12 dB` to `+12 dB`) |
| 5 | `CC 110` | **Gate** | `0..100` | `0` | Pre-NAM envelope noise gate (`0` = OFF; `1..100` = `-80..-25 dB` threshold) |

If an empty NAM A2 slot is selected, `MainDSP` outputs safe clean passthrough (Gain / VOL /
3-band EQ / Gate still active).

---

## 2. Supported `.nam` Formats & Real-Time Budget

`Components/Effects/nam_a2_engine.c` supports:

- **Architectures**: `WaveNet` (v0.5 / v0.6 / v0.7) and **`SlimmableContainer`** (v0.7).
  For `SlimmableContainer`, `nam_tool.py` picks the requested `--slim <max_value>` submodel or,
  by default, the **largest submodel that fits** MainDSP limits. For current TONE3000 packs this
  is the `max_value=0.5` submodel (23 layers, `C=3`, head Conv1D K=16, 1.870 weights, 39.552 ring
  floats).
- **Layer arrays**: up to `4` (chained head carry supported)
- **Layers per array**: up to `24` (covers 23-layer Slimmable WaveNet)
- **Channels / bottleneck**: up to `16`
- **Kernel sizes**: per-layer `1..16` (`kernel_sizes` list or legacy scalar `kernel_size`)
- **Dilations**: `1..512` (causal ring-buffer pool, `40.960` floats = `160 KiB` in `AMP_SDRAM`)
- **Head**: causal Conv1D `head.kernel_size` `1..16` with optional bias (legacy `head_size` /
  `head_bias` is treated as kernel 1); optional `head1x1` projection (ungrouped)
- **Grouped convolutions**: `groups_input >= 1` (`C % G == 0`, `conv_out % G == 0`);
  `groups_input_mixin = 1` only
- **Per-layer activations**: `Tanh`, `HardTanh`, `FastTanh`, `ReLU`, `LeakyReLU` (custom slope),
  `SiLU`, `Sigmoid`, `HardSwish`, `GELU`, `Identity`
- **Per-layer gating**: `none`, `gated`, `blended` (secondary activation `Sigmoid`)
- **Projections**: `rechannel`, `input_mixin`, optional `layer1x1` (inactive = identity residual),
  optional `head1x1`, `head_rechannel`, `head_scale` (final weight of the `.nam` weights vector)
- **Weights**: up to `15.900` weights (`fp16` + 824-byte header <= 32 KiB Flash slot; `fp32`
  also supported for smaller models)
- **48 kHz captures**: automatic exact-rational (`147/160`) 4-point Catmull-Rom cubic resampler
  (`NAM_A2_FLAG_RESAMPLE_48K`, ~1–2% overhead, zero phase drift). Pass `--no-resample` to disable.
- **Rejected with a clear error**: LSTM/other architectures, FiLM conditioning, `condition_dsp`,
  post-stack `head` networks, grouped 1×1 convolutions, and models that exceed weight/ring/slot
  limits (e.g. standard full-size WaveNet 16ch/8ch, 236% CPU, ring 110.592 floats).

### Recommended capture sizes (MainDSP @ 600 MHz, 44.1 kHz)

| Profile | Typical config | Weights | Ring floats | Est. static load | Notes |
| --- | --- | ---: | ---: | ---: | --- |
| **Nano / retrained Lite** | 1 array, C=2..4, 6–8 layers, K=3 | ~137–617 | 1.5k–6k | ~5–14% | `CH_Nano500_*`, `CH_Fender_*` |
| **NAM A2 Slimmable (0.5 submodel)** | 1 array, C=3, 23 layers, K=6/15, head K=16 | 1.870 | 39.552 | ~40% (48 kHz SRC) | **Default fit** for TONE3000 v0.7 packs |
| **Champs Lite** | 2 arrays, C=3..4, 10 layers | ~700–1.250 | 23k–32k | ~20–31% | `Champs_Ruby_*` |
| **Slimmable (1.0 submodel)** | C=8, 23 layers, head K=16 | 12.146 | 105.472 | high | Does **not** fit; tool falls back to 0.5 |
| **Standard WaveNet (full)** | 2 arrays 16/8 ch, 10 layers | 13.802 | 110.592 | ~236% | Exceeds ring pool and real-time CPU |

`python3 Tools/nam_tool.py inspect <file.nam>` reports selected submodel, weights, ring usage and
estimated MainDSP load before uploading. Remember the pedal's **DSP Load** meter is the final
reference in a full preset (CAB/IR, delay, reverb share the DSP).

---

## 3. Binary Format (`.nama2`) & Flash Layout

### QSPI Flash Partition (`MainMCU`)

256 KiB carved from the unused upper tail of `FLASH_APP`:
- **Start**: `0x00620000` (`FLASH_USER_NAM_A2_DATA`)
- **Size**: 256 KiB = `8` slots × `32 KiB` (`NAM_A2_SLOT_BYTES = 32768`)

### `.nama2` Header — Format v2 (`824` bytes, little-endian)

- `0x00`: `magic` (`'NMA2'` = `0x32414D4E`), `format_ver` (`2`), `flags` (`bit 0 = fp16`,
  `bit 1 = 44.1↔48 kHz cubic SRC`)
- `0x08`: `name[32]` (NUL-terminated ASCII display name)
- `0x28`: `sample_rate`, `input_gain`, `output_gain`, `head_scale`
- `0x38`: `num_arrays` (`1..4`), `reserved[3]`, `num_weights`, `payload_bytes`, `crc32`
  (IEEE 802.3 CRC-32 with `crc32 = 0`)
- `0x48`: `arrays[4]` (`4 × 188 B` `NamA2LayerArrayDesc_t`):
  - fixed fields (`input_size`, `condition_size`, `channels`, `bottleneck`, `head_size`,
    `head_kernel_size`, `num_layers`, `head_bias`, `layer1x1_active`, `head1x1_active`,
    `groups_input`, `groups_input_mixin`, `head1x1_out_channels`, `reserved`)
  - `dilations[24]` (`uint16`), `kernel_sizes[24]`, `activations[24]`, `gating_modes[24]`
    (`uint8`), `leaky_slopes_fp16[24]` (`uint16` fp16 bits)
- `0x338` (`824`): weight payload (`num_weights × 2 B` fp16 or `× 4 B` fp32)

> **Build 025/026 note:** format version changed from v1 (264-byte header) to **v2 (824-byte header)**.
> Existing `.nama2` v1 files / old Flash uploads are rejected by the new firmware; reconvert and
> re-upload your `.nam` files with the updated `Tools/nam_tool.py`. NAM presets themselves remain
> valid (they reference AMP model 60..67 and are unaffected).

### MainDSP Memory

- `AMP_SDRAM_Memory` (256 KiB): `NamA2SdramArena_t` = 160 KiB ring pool + 63.6 KiB expanded fp32
  weights + ~25 KiB working/head buffers + header/runtime metadata. The 32 KiB upload staging
  buffer overlays the start of `ring_pool` while loading (the engine consumes the staged blob
  before clearing `ring_pool`).
- `AMP_Memory` (6 KiB DTCM): hot `x_buf` / `cond_buf` / SRC history / EQ / gate / knob caches.

---

## 4. `Tools/nam_tool.py` Usage

Pure Python 3 stdlib for conversion, inspection and offline WAV rendering. For USB-C MIDI
upload/list/delete install `mido` + `python-rtmidi` (`pip install mido python-rtio`) or Linux ALSA
`amidi` (`alsa-utils`). NAM uploads use 24-byte SysEx chunks and are slow (hundreds of messages
for a 5–6 KiB Slimmable model); keep the pedal connected until the final `Success!`.

```bash
# 1. Inspect a .nam (SlimmableContainer picks the largest fitting submodel; shows all options)
python3 Tools/nam_tool.py inspect my_amp.nam
python3 Tools/nam_tool.py inspect my_amp.nam --slim 0.5

# 2. Convert to .nama2 (fp16 by default; auto-enables 48 kHz SRC for 48 kHz captures)
python3 Tools/nam_tool.py convert my_amp.nam -o my_amp.nama2 --name "My Amp"
# Optional calibration / resampling / submodel flags:
#   --slim 0.5              Force SlimmableContainer submodel by max_value
#   --input-gain-db <dB>    Pre-model input trim
#   --output-gain-db <dB>   Post-model output trim
#   --normalize-loudness    Auto-trim output to -18 LUFS using metadata.loudness
#   --no-resample           Disable 44.1<->48 kHz cubic resampler for 48 kHz captures
#   --fp32                  Store weights as fp32 (larger, smaller models only)

# 3. Offline preview render (16-bit PCM WAV)
python3 Tools/nam_tool.py render my_amp.nama2 --in dry_guitar.wav --out wet_amp.wav

# 4. Upload directly over USB-C MIDI to NAM A2 slot 0..7 (AMP model index 60..67)
python3 Tools/nam_tool.py upload my_amp.nam --slot 0 --name "My Amp"
python3 Tools/nam_tool.py upload my_amp.nam --slot 0 --name "My Amp" --slim 0.5

# 5. List occupied/empty slots and erase a slot
python3 Tools/nam_tool.py list
python3 Tools/nam_tool.py delete --slot 0
```

Tip: if your MIDI port is not auto-detected, pass `--port "Ampero"` (mido) or
`--port hw:2,0,0` (Linux `amidi`).

---

## 5. USB-C MIDI SysEx Upload Protocol

All commands use the standard Hotone Ampero Mini SysEx envelope:
```
F0 21 25 7F 4D 50 2D 32 <CMD> <ADDR3> <ADDR2> <ADDR1> <ADDR0> <PAYLOAD...> F7
```
Data bytes inside `F0..F7` are 7-bit (`0x00..0x7F`); binary payload bytes are nibble-packed
(`high_nibble, low_nibble`). Replies use the raw `SendDataBuff` bytes (slot names masked `& 0x7F`).

| Operation | `CMD` | Address | Request payload | Reply (`CMD=0x12`, same addr) |
| --- | --- | --- | --- | --- |
| **Query Slot** | `0x11` | `0x00021800` | `[slot]` | `[slot, present(0/1), name[32]]` |
| **Upload Begin** | `0x12` | `0x00021800` | `[slot, len_nib7..len_nib0]` | `[slot, ok(0/1)]` |
| **Upload Chunk** | `0x12` | `0x00021801` | `[slot, idx_nib3..0, len_hi, len_lo, data_nibs...]` (max 24 raw bytes) | `[slot, idx>>7, idx&0x7F, ok(0/1)]` |
| **Upload Commit** | `0x12` | `0x00021802` | `[slot]` | `[slot, ok(0/1)]` (verifies header + CRC-32, flashes slot, hot-reloads DSP if active) |
| **Delete Slot** | `0x12` | `0x00021803` | `[slot]` | `[slot, ok(0/1)]` |

When a NAM A2 slot is selected on the device (or hot-reloaded after commit), `MainMCU` streams the
`.nama2` blob from QSPI Flash to `MainDSP` over `LPSPI1` using `ADDR_LOAD_NAM_A2_DATA`
(`0x30010050`), where `MainDSP` verifies the CRC-32, unpacks `fp16` weights to `fp32` in
`AMP_SDRAM_Memory`, and starts real-time inference immediately.
