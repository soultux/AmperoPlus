<p align="center">
  <img src="Assets/splash_ampero_plus.png" alt="Ampero+ boot splash — AMPERO MINI // CUSTOM FIRMWARE · AMPERO+ · MAX POWER. MINI SIZE." width="800">
</p>

<h1 align="center">Ampero+ — Custom Firmware for Hotone Ampero Mini</h1>

<p align="center">
  <strong>MAX POWER. MINI SIZE.</strong><br>
  <em>Experimental, AI-assisted community firmware fork · Build 027 · Worship Pack included</em>
</p>

<p align="center">
  <img alt="Firmware" src="https://img.shields.io/badge/firmware-Build%20027%20%C2%B7%20Ampero%2B-2FA4BD?style=for-the-badge&amp;labelColor=11202D">
  <img alt="Base" src="https://img.shields.io/badge/base-Hotone%20V2.2-F2A33A?style=for-the-badge&amp;labelColor=11202D">
  <img alt="Host tests" src="https://img.shields.io/badge/host%20tests-74%2F74%20passing-2E9E6B?style=for-the-badge&amp;labelColor=11202D">
  <img alt="Status" src="https://img.shields.io/badge/status-experimental%20%C2%B7%20use%20at%20your%20own%20risk-C0392B?style=for-the-badge&amp;labelColor=11202D">
</p>

<p align="center">
  <sub>The image above is a frame of our boot splash. The real thing is a 48-frame animation — see <a href="Assets/Power_ON.gif"><code>Assets/Power_ON.gif</code></a>.</sub>
</p>

---

> [!CAUTION]
> # ⚠️ USE AT YOUR OWN RISK ⚠️
>
> **Ampero+ is an experimental, AI-assisted, unofficial custom firmware fork. It is not made, endorsed, supported, or warranted by Hotone.**
>
> **Flashing custom firmware can brick your pedal, void your warranty, wipe your presets and data, produce loud or unexpected audio, or permanently damage hardware. By building, flashing, or using any part of this project you accept that you do so entirely at your own risk. The authors provide NO warranty, NO support and accept NO liability for any loss or damage — to your pedal, your ears, your gear, or anything else. If it breaks, it is on you.**
>
> **Back up your presets, read the release notes for your build, keep a stock firmware package at hand, and never unplug or power off the pedal while flashing.**

---

## Welcome to Ampero+

Hey — welcome to the lab! 👋

**Ampero+** is a community exploration of what the **Hotone Ampero Mini** can do once you open the hood. It is built as a fork of Hotone Labs' source-available **V2.2** firmware release and has grown through 27 builds of new DSP, new UI, new control options and new ways to play: any effect in any block, zero-latency snapshots, 4×4 modulators, polyphonic pitch shifting, circuit-modeled drives, NAM A2 Lite amp captures, a 6-string Polytune, deep MIDI control, a desktop emulator with a macOS AU plugin, and a 16-preset **Worship Pack**.

Everything here is shared in the spirit of learning and tone-chasing. Read it, build it, bend it — just remember the big red box above.

| | |
| :--- | :--- |
| **Base** | Hotone Ampero Mini V2.2 source release ([`hotonelabs/AmperoMini`](https://github.com/hotonelabs/AmperoMini)) |
| **Latest documented build** | **Build 027** — on-device tag `V2.2 Ampero+ ChampsLab B027` |
| **Flashable packages** | `Tools/Output/Ampero_Plus_ChampsLab_Build027.bin` (regular) and `Tools/Output/Ampero_Plus_Worship_Build027.bin` (with the Worship Pack bank) — generated locally, `.bin` files are git-ignored |
| **Host test suite** | **74/74 passing** (`make test`) |
| **License** | Source Available, non-commercial (Hotone Audio) + MIT for waveod-derived files |

---

## Plus features

### Any Effect in Any Block

Assign **any effect category to any of the 9 signal-chain slots** — `FX1`, `FX2`, `AMP`, `NR`, `CAB`, `EQ`, `FX3`, `DLY`, `REVB` — and stack multiple instances of the same effect (for example three reverbs, or a Poly Whammy before the amp and another after the cab). The mapping is saved per preset.

**How it works:** a per-preset `PresetExtSlots_t` map (64 bytes, CRC-protected) tells the firmware which category/model lives in each physical slot. The MCU resolves parameter metadata by live *(category, model)* instead of by slot number, so scaling, sync-dependent parameters and the UI stay consistent in remapped slots. On the audio side, all native C effects go through a single **`EffectVTable_t` registry** with reentrant `init`/`process` entry points: each instance gets its own state in DTCM and workspace in SDRAM from a dynamic arena, so the same engine can run several times at once. Legacy ITCM plugin regions are left untouched, so stock presets keep working.

### Zero-Latency Snapshots 2.0 (S1–S4)

Every preset has **4 snapshots (`S1`–`S4`)** that switch bypass states, parameters, patch volume and tempo instantly, with **zero audio dropout** and full delay/reverb spillover. The active snapshot pills sit right under the preset name on the Home screen.

- **Tap** `S1`–`S4` to recall; **MIDI CC 92** (`0..3` = S1..S4, `126` = previous, `127` = next); external footswitch assignments `Snap 1..4`, `Snap -`, `Snap +`.
- **Long-press (~0.65 s)** a snapshot pill to open the snapshot menu:
  - **COPY S[n] → S1..S4** — copies bypass, volume, tempo and all parameters to another snapshot.
  - **REVERT ACTIVE S[n]** — discards unsaved edits and restores the snapshot from flash.
  - **EDIT ALL: OFF/ON** — with ON, edits are applied to all 4 snapshots at once (resets to OFF on preset load).
- **Changing a block's model preserves each snapshot's values** for the new model, clamped to its range (the active snapshot updates immediately).
- Effect model and CAB IR slot stay preset-level (changing them reloads DSP binaries / re-initializes IR FFTs, so they cannot differ per snapshot).

**How it works:** each snapshot (`SnapshotSlot_t`, 292 bytes, CRC-16) stores a 9-block bypass mask, all `param_val[9][15]`, patch volume and tap tempo. On recall, the MCU streams only the differences to the DSP over LPSPI1 using an atomic **BEGIN → DELTA → COMMIT** protocol (up to 7 parameter tuples per SPI packet, typically 1–2 packets). The DSP stages everything and commits inside `PendSV` right before the next 64-sample audio frame — **≤ 1.45 ms, atomically, inside the audio frame**. Stock `PresetPara_t` stays untouched; the snapshots live in the flash tail for user presets and in the `SysBank` tail for factory presets (Worship Pack scenes use this too).

### 4×4 Modulators — 4 modulators, 4 routes each, per preset

Every preset can carry **4 modulators (`MOD 1`–`MOD 4`)**, each with **4 routes (`R1`–`R4`)** to any block parameter.

- **LFO** — 7 shapes (Sine, Triangle, Square, Saw Up, Saw Down, Random, Smooth), Rate 0.05–20 Hz, Sync to tap-tempo divisions, Phase.
- **ENV** — envelope follower on the guitar input: Sens −20…+40 dB, Attack, Release.
- **SEQ** — 1–16 step sequencer: Step #, Step Val 0–100 %, Rate, Sync, Glide.
- **ADSR** — A/D/S/R plus Hold, **Pick** trigger (default — fires on every pick above Pick Lvl), Latch, One Shot, and a **TRIG** test button. (External footswitch/MIDI ADSR triggering is not wired in this v1 — use Pick or the TRIG button.)

**How it works:** open with a **long-press on `CTRL/EXP`** (a short tap still opens the normal CTRL/EXP screen). The DSP engine runs before the effects chain on every 64-sample block and adds modulation on top of the live base value: `value = clamp(base + mod(0..1) × depth% × max)`. Stored preset/snapshot values are never overwritten by modulation, and several routes to the same parameter add up. Each preset's modulator setup is 312 bytes (magic, version, CRC-16) in a dedicated 64 KB flash region covering all 198 presets, saved and loaded together with the preset.

### Custom and native DSP effects

| Effect | Slots | What it is |
| :--- | :--- | :--- |
| **Poly Whammy** | FX1 / FX2 / FX3 | Polyphonic pitch shifter / Whammy / Dive Bomb, **−24…+24 semitones** + −4 octave dive, ~15–16 ms total latency. Controls: Position, Shift, Heel, Detune, Mix, Tone, Level. Driven by EXP1/EXP2, **MIDI CC 93**, pitch bend, or the touchscreen. |
| **Stone Pha** | FX1 / FX2 / FX3 | Electro-Harmonix Small Stone–style 4-stage OTA phaser ported from the Zoom MS-70CDR; Rate, Color, Blend. |
| **Dual Barberpole Phaser** | FX1 / FX2 / FX3 | Two opposing barberpole phasers inspired by the Meris Polymoon; free-running 0.10–2.00 Hz or tap-tempo synced (default 1/4), with Regen, Mode and Blend. |
| **Zoom Pitch SHFT / Vibrato / RackComp** | FX1 / FX2 / FX3 | C99 ports of the Zoom MS-70CDR effects, single-precision, no libm in hot paths. |
| **Zoom Lo-Fi Delay** | DLY | Lo-fi delay with sample-rate reduction, bit crush, vinyl texture, damping and filter. |
| **TS808 Ckt · Treble Ckt · RAT Ckt · Morning Glory** | FX1 / FX2 / FX3 | Component-level circuit models (waveod DK method, MIT): TS808 / Green Drive, Rangemaster OC44 treble boost, RAT (Quality 2×/4×) and Blues Breaker–style Morning Glory (Drive, Tone, Level, Hi Cut). |
| **FDN Plate · FDN Shimmer** | REVB | Native 8-channel Hadamard feedback-delay-network reverbs; Shimmer adds +12 st pitch shifting inside the tank. |
| **Dual Tape** | DLY | Stereo tape delay with wow/flutter and ping-pong. |
| **Native OD · Native PEQ · Native Gate** | FX1/FX2 · EQ · NR | Fast multi-instance native overdrive, 4-band parametric EQ and noise gate (used by the Worship Pack). |
| **Optimized Detune** | stock FX1/FX2/FX3 Detune slots | The stock Detune model IDs now run a native engine: no per-sample `pow()`/`cosf()`, quarter-wave window table, sample-matched to the decompiled stock effect (max difference < 2e-3). |
| **151 stock effects** | all blocks | Fully extracted and decompiled to C99 and documented in [`Docs/Effects/`](Docs/Effects/README.md) (248 plugin slots). |

**How it works:**

- **Poly Whammy** runs a 4096-point-equivalent STFT — a 2× half-band decimator to 22.05 kHz feeding a 2048-point FFT (exact 10.77 Hz/bin resolution at 44.1 kHz) — with a two-stage pipelined hop, **peak-only Scaled Identity Phase Locking** (Laroche & Dolson), spectral-flux transient phase reset and zero-phase brickwall anti-aliasing. Build 022 removed the second spectrum buffer (previous synthesis state is reconstructed from compact peak metadata), dropped an `atan2f` per persistent peak, and made the hop scheduler adaptive for downshifts — up to **2× fewer FFTs** on negative shifts with the same latency. Shifts up to ±12 st are especially comfortable on CPU.
- **Circuit drives (waveod, MIT © 2026 Marcos Medeiros)** use the DK (discrete Kirchhoff) state-space method: nonlinear stages are solved with 2×/4× oversampling, and the system matrices are rebuilt only when a knob moves (via a new `poll` hook in the DSP main loop, rate-limited to one rebuild every 4 blocks) and published atomically. In Build 022 the **Morning Glory** clipping stage was collapsed and tabulated (512 points) and all stages inlined into one `-O3` block loop (host per-frame time dropped from ~17 µs to ~5–8 µs; the pedal's DSP meter is always the final reference). Build 021 retired the redundant Muff Lite and Round Fuzz models to free ~14 KB of DSP ROM for the rest.
- **Zoom ports** are pure C99, multi-instance safe, and derived from Zoom MS-70CDR firmware 2.1 effect code (`STONEPHA.ZDL`, `PTCHSHFT.ZDL`, `VIBRATO.ZDL`, `RACKCOMP.ZDL`, `LOFIDLY.ZDL`).
- All native effects live in `Components/Effects/NativeFX/native_fx_registry.c`; each table entry declares its DTCM state size, SDRAM workspace and parameter count, and the same engine can be instantiated in several slots.

### NAM A2 Lite amp captures

Run **Neural Amp Modeler** WaveNet captures (v0.5/v0.6/v0.7, including **SlimmableContainer** TONE3000 packs) natively on the pedal in **8 dedicated slots** at the end of the `AMP` block (`NAM A2 1`…`NAM A2 8`, indices 60–67).

- Up to 15,900 weights in fp16 inside a 32 KiB flash slot (fp32 also supported for small models); 256 KiB flash partition (`0x00620000`).
- **Automatic 48 kHz → 44.1 kHz resampling** (exact-rational 147/160, 4-point Catmull-Rom cubic) for community captures trained at 48 kHz.
- Six knobs: **Gain** (input trim ±12 dB), **VOL**, **Bass** (120 Hz shelf), **Middle** (750 Hz peak, Q 0.8), **Treble** (3.2 kHz shelf) and a pre-model **Gate**. An empty slot passes clean audio through the EQ section.
- Upload / inspect / render / list / delete with [`Tools/nam_tool.py`](Tools/nam_tool.py) over USB-C MIDI SysEx (or convert `.nam` → `.nama2` offline). Hot-reloads the DSP if the slot is active.

**How it works:** the hot WaveNet core in `nam_a2_engine.c` compiles at `-O3`; causal dilated-convolution ring buffers (40,960 floats, 160 KiB; the 32 KiB upload staging overlays them) live in the AMP SDRAM region, reads are split into non-wrapping spans with 4×-unrolled `VFMA.F32`-friendly MAC loops, EQ/gate coefficients are cached until a knob moves, and `__DMB()` barriers make live slot hot-reload safe. The MCU streams the `.nama2` blob to the DSP over LPSPI1; the DSP verifies the CRC-32, unpacks fp16 → fp32 and starts inference. Build 025 adds native support for NAM v0.7 per-layer kernels/activations/gating, a causal Conv1D head and up to 24 layers. `Tools/nam_tool.py` automatically selects the largest **SlimmableContainer** submodel that fits MainDSP (e.g. the `0.5` submodel of TONE3000 packs, 1,870 weights, ~40% estimated load); use `--slim <max_value>` to force another. The `.nama2` format is now v2 (824-byte header), so re-upload `.nam` captures after updating. Because NAM A2 uses the fixed AMP arena and a single global engine, **no other AMP-category slot** (legacy amp, Sound Clone or another NAM) can coexist with it in the same preset map — the guard rejects the conflict. Other categories, including any Any-Effect remaps, are unaffected. Start with Nano / Feather / A2 Lite or Slimmable 0.5 sizes for full-chain headroom. See [`Docs/NAM_A2.md`](Docs/NAM_A2.md).

### Polytune 6-string tuner and a 25 Hz floor

The tuner no longer relies only on the MCU pulse comparator: **MainDSP analyses the digital input audio** and sends the result back to the MCU.

- **Polytune mode:** strum all six strings and the tuner switches to a six-row view (`E2 A2 D3 G3 B3 E4`) with a per-string cents marker (green within ±3 cents with hysteresis to ±6, cyan to ±20, blue beyond).
- **Single-note mode:** the classic big note, sharp sign and 21-segment needle.
- **Low tuning:** a long YIN pass at 11.025 kHz covers down to **25 Hz** (B0 on 5-string bass), with the short 22.05 kHz pass handling the upper range.
- Reference A4 adjustable 432–447 Hz; Mute / Thru / Bypass modes and layout unchanged.

**How it works:** a DSP audio tap feeds a 2048-sample ring buffer in SDRAM (with a 2× half-band decimation to 22.05 kHz). A 1 ms task on **TMR2, priority 7** (below the priority-5 audio PendSV) drains 512-sample blocks every ~23 ms: a half-band pyramid (2.756 / 1.378 / 0.689 kHz) feeds a 256-point real FFT per tier and reads the 2nd partial of each string, using a median of the last 64 reads, a −80 dBFS floor and a 15-cent spread test; YIN runs short (512 samples, 52 Hz–1.1 kHz) and long (890 samples at 11.025 kHz, periods 14–441). Display hysteresis, clarity ≥ 0.80, 35 % cents smoothing and ~414 ms note-off match the waveod logic. The MCU enables config (`ADDR_TUNER_CONFIG`) and polls the 17-byte result (`ADDR_GET_TUNER`) every 50 ms with a seqlock; when the tuner screen closes, the stock tuner path returns as a fallback.

### Global EQ screen, Global Tap Tempo and tappable BPM

- **Global EQ** is now editable on-device under **Global › I/O › `>`** (pages 1–3): ON/OFF, Low Freq/Gain, Mid Freq/Q/Gain, High Freq/Gain and EQ Volume, with tap or drag on each row. (There was no on-device screen for it before.)
- **Build 022 worship contour** is the new default (and is applied by a one-time migration to pedals coming from older firmware that still had the factory OFF values; custom/active EQs are preserved):
  **Low shelf 110 Hz / −4.0 dB · Peak 320 Hz / Q 1.2 / −3.0 dB · High shelf 4.5 kHz / +2.0 dB · Volume 50 %** — a gentle “guitar in the mix” cut of boom and mud with a little air on top. Factory Reset returns to this contour.
- **Global Tap Tempo:** **Global › Display** page 2 switches `TAP TEMPO` between `PRESET` (default) and `GLOBAL`. In GLOBAL mode the tempo persists across presets and reboots; MIDI clock, taps, the knob and saves all update it.
- **Tappable BPM:** the BPM readout on the Home screen is now a button; tapping it injects a tap into the same path as the footswitch TAP (150 ms visual feedback, no interference with snapshot pills, quick-peek, arrows or sliders).

**How it works:** the global tempo mode and value live in a `ChampsSettings_t` block (magic, version, tap mode, tempo, CRC-16) in a dedicated 4 KB sector at `0x007C0000`. The Global EQ screen was added to the existing emWin I/O page container with a new frequency-stepping fix around 1 kHz, and CTRL2/3 settings were moved out of the EQ parameter memory they used to overlap with.

### Expanded MIDI control

USB-C **class-compliant USB MIDI** (no drivers) with a full control map, plus an optional DIY hardware MIDI IN mod.

- Receive channel: **Omni** by default; set channel 1–16 via `CC 90`, SysEx, or **Global › USB** page 2.
- Preset recall: Program Change `0..98` with Bank Select `CC 0` / `CC 32` (User / Factory bank).
- Block bypass, block selection, effect model and parameter control via `CC 48..56` and `CC 102..119` (see the MIDI reference for the exact block IDs and ranges).
- **Snapshots:** `CC 92` `0..3` = S1..S4, `126` = previous, `127` = next.
- **Poly Whammy:** `CC 93` or 14-bit Pitch Bend directly drives Position; its seven parameters are also reachable via the normal block/param CCs.
- **MIDI Clock:** `0xF8` (24 PPQN) syncs tap tempo with jitter smoothing; `0xFA` Start / `0xFB` Continue / `0xFC` Stop also drive the drum machine. Toggle sync with `CC 91` or **Global › USB** page 2.
- **DIY hardware MIDI IN:** solder an opto-isolated receiver to one of two unused MCU pins (`LPUART8_RX` on ball J2 or `LPUART4_RX` on ball M5) and build with `make MIDI_IN_HW_ENABLED=1 pack`. Full schematic, BOM and safety notes in [`Docs/MIDI_HARDWARE_MOD.md`](Docs/MIDI_HARDWARE_MOD.md).

> Note: the USB product strings now identify the pedal as **Ampero+** (`Ampero+`, `Ampero+ Audio`, `Ampero+ MIDI`); VID/PID and drivers are unchanged, but DAWs that saved the old “Ampero Mini MIDI” port name may need to remap it.

### Ampero+ identity, splash and theme

- **Boot splash:** 800×480 animated GIF, **48 frames**, 1.92 s on the pedal — “AMPERO MINI // CUSTOM FIRMWARE”, signal-wave emblem, **AMPERO+** with an amber “+”, “MAX POWER. MINI SIZE.”, and the 9 signal-chain pills. Only the wave strip (`y = 111..190`) changes between frames; the rest is a static base frame. The firmware version is drawn on top by the MCU.
- **Default theme “Ampero+” (skin 0):** deep navy background `#0B101B`, slate panels `#11202D` / `#182B3C`, cyan primary controls, amber highlights, cool light-grey text `#EDEAE8`. The other 7 skins (Red, Blue, Purple, Cyan, Green, Orange, Burg. Mist) remain selectable in **Global › Display**.
- **Snapshot pills** highlight in cyan to match the theme; **footswitch LEDs** are blue by default and the TAP tempo LED flashes cyan/green in time.
- **Version and About:** the build's `DISPLAY_VERSIONS` tag (e.g. `V2.2 Ampero+ ChampsLab B027` for Build 027) is shown in the splash footer, **Global › About** and the hardware test screen.

**How it works:** `Assets/Power_ON.gif` is embedded into `MainMCU/GUI/Assets/Images/Power_ON.c` by [`Tools/splash_tool.py`](Tools/splash_tool.py) (`build Assets/Power_ON.gif --pad-black --install`), which validates the GIF (GIF89a, 256-color global palette, first full frame + delta frames, no interlace) and keeps `power_on_screen.c`'s extern size in sync. emWin decodes frames on the fly from flash — no extra RAM — and the delta frames only compress the wave strip (~13–14 KB per frame). The splash screen with `Power_ON.orig.gif` is the stock reference.

### Worship Pack — 16 presets, P01–P16

A complete factory-bank pack for worship players, built into the `Ampero_Plus_Worship_Build022.bin` package:

`P01 WORSHIP SHIMMER` · `P02 GLORY CLEAN` · `P03 EDGE OF GLORY` · `P04 DOTTED EIGHTH` · `P05 SHIMMER WASH` · `P06 GLORY DRIVE` · `P07 LEAD GLORY` · `P08 ACOUSTIC WORSHIP` · `P09 MODERN PRAISE` · `P10 LO-FI WORSHIP` · `P11 BIG RIVER` · `P12 HEAVENLY OCTAVE` · `P13 OCEAN PAD` · `P14 TOTAL WORSHIP` · `P15 AMBIENT SWELL` · `P16 GLORY BALLAD`

- Every preset has **4 zero-latency scenes (S1–S4)**, **2 active modulators × 4 routes** (pick-triggered ADSR bloom or slow LFO movement on delay/reverb mix; Lo-Fi Delay filter LFO in P10), **Any-Effect remaps** (a second reverb or delay in FX3, dual delays in P04, stacked TS808 in P14) and a 4-band **Native PEQ**, with the **Global EQ** contour above already active.
- Scenes cover ambient shimmer pads, dotted-eighth delay, edge-of-breakup, lead, acoustic, lo-fi, octave/pitch and swells. P12 uses the Poly Whammy for +12 / −12 / octave-pad scenes; P10 uses the Zoom Lo-Fi Delay.
- `P17`–`P99` keep the original factory presets. To customise a Worship preset, **Save** it to a user slot (`U01`–`U99`): scenes, Any-Effect maps and modulators are stored with it, and you can then rename, copy or edit it.

**How it works:** [`Tools/worship_presets.py`](Tools/worship_presets.py) regenerates `Tools/worship/SysBank_Worship.bin` (480 KiB: the 99-preset bank with P01–P16 replaced, plus factory-tail containers for scenes at `0x10000`, Any-Effect maps at `0x30000` and modulators at `0x34000`) and a JSON manifest, and `Tools/tests/test_worship_presets.py` validates CRCs, structure, scenes, modulations and the Global EQ. On the device, the MCU reads snapshots/Any-Effect maps/modulators for factory presets from the `SysBank` tail (`BankNum 99..197`) while user writes stay in the user tail. The pack only works with the matching Build 022 MCU firmware or newer (**Build 027 recommended**; `SysBank_Worship.bin` alone is not enough). Static CPU estimate is ~43–70 % on base scenes and ~56–77 % at peak — always check the **DSP Load** meter on the pedal. Full details: [`Docs/WORSHIP_PACK.md`](Docs/WORSHIP_PACK.md).

### Desktop emulator and macOS AUv2 plugin

- A native **C99 + SDL3** desktop emulator for macOS, Linux and Windows that builds and runs **all 151 decompiled stock effects**, plus **Poly Whammy** and **Stone Pha**, all **60 factory cabinet IRs**, **10 user WAV IR slots** (drag-and-drop) and the **99 factory presets** + 4 showcase presets (`U01 Poly Whammy +12`, `U02 Poly Drop −6`, `U03 Dive Bomb Metal`, `U04 Stone Pha Clean`).
- Authentic 9-block reorderable chain with **329 effect slots**, exact MCU→DSP parameter scaling/defaults/formatting, hardware-style touchscreen UI with 7 skins, live audio input, WAV playback, a built-in DI riff generator, and offline WAV rendering (`--render`).
- CoreMIDI input for CC 11 (EXP1), CC 93 / pitch bend (Whammy), PC preset recall, CC 48–56 and CC 102–119.
- **macOS Audio Unit v2** (`AmperoMini.component`) with Cocoa pedalboard UI, `auval`-validated, works in GarageBand, Logic Pro, MainStage, Reaper, Ableton Live and other AU hosts.

Build and usage: [`Emulator/README.md`](Emulator/README.md). (`cd Emulator && make -j8` for the app, `make -j8 au && make install-au` for the plugin.)

### Open build system and CLI toolbox

No Keil required on Linux or macOS: install `arm-none-eabi-gcc`, GNU Make and Python 3.8+ and run:

```bash
make -j8 pack                 # builds MainDSP + MainMCU and packs the USB .bin into Tools/Output/
make dsp                      # DSP only
make mcu                      # MCU only
make test                     # host test suite (74 tests)
make clean
```

On Windows, build the `Firmware` target in Keil µVision 5 (Arm Compiler 5.06) for both projects, then run `Tools/pack_usb.cmd`. The [`Makefile`](Makefile) is generated/synchronised from both `.uvprojx` projects by [`Tools/uvprojx_to_mk.py`](Tools/uvprojx_to_mk.py).

| Tool | What it does |
| :--- | :--- |
| [`Tools/pack_usb.py`](Tools/pack_usb.py) | Packs MCU + DSP images + `SysWavIR.bin` + `SysBank.bin` into a flashable `FRMW` USB package (0xFF-padded to the expected layout); supports `--bank`, `--output`. |
| [`Tools/splash_tool.py`](Tools/splash_tool.py) | Build a `Power_ON.c` from any GIF, extract/inspect the embedded splash, validate frame/delta budgets. |
| [`Tools/bank_tool.py`](Tools/bank_tool.py) | Inspect, unpack, rebuild and edit preset banks (`SysBank.bin`). |
| [`Tools/ir_tool.py`](Tools/ir_tool.py) | Inspect/unpack/replace the 60 factory IRs in `SysWavIR.bin` with your own WAVs. |
| [`Tools/drum_tool.py`](Tools/drum_tool.py) | Inspect and edit drum samples, patterns, styles, and import MIDI grooves. |
| [`Tools/nam_tool.py`](Tools/nam_tool.py) | `.nam` → `.nama2` conversion, inspect/estimate CPU, offline render, USB-MIDI SysEx upload/list/delete. |
| [`Tools/bin_inspect.py`](Tools/bin_inspect.py) | Inspect any `Tools/Bin/*.bin` or packed `FRMW` USB package (headers, sizes, CRCs, embedded MP50/ADSP_Algor, drum data). |
| [`Tools/extract_algor.py`](Tools/extract_algor.py) · [`Tools/convert_algor.py`](Tools/convert_algor.py) | Extract and disassemble `_acADSP_Algor` effect blobs and convert Thumb-2 code to C for review (pipeline behind the 151 decompiled effects). |
| [`Tools/worship_presets.py`](Tools/worship_presets.py) | Regenerate the Worship Pack bank + JSON metadata. |
| [`Tools/fix_armcc_lib.py`](Tools/fix_armcc_lib.py) | Prepare Arm Compiler runtime libraries for the open-source build. |

Formats and safe-editing workflows are described in [`Docs/BIN_FORMATS.md`](Docs/BIN_FORMATS.md).

### Performance, memory and reliability work

- **Live DSP load meter** on Home/Edit with real-time CPU % and a colour-coded bar (green → amber → red overload warning), plus per-slot profiling (`DSP_PROFILE_SLOTS=1`, see [`Docs/DSP_PROFILING.md`](Docs/DSP_PROFILING.md)).
- **Cortex-M7 tuning:** 32-byte burst `memcpy`/`memset` for fast emWin UI rendering, FMA contraction and `-O3` on hot audio files, `-Os` on the rest to stay inside the stock 141 KB `FIRMWARE_ROM` window.
- **Optimizations in Builds 022–027:** Morning Glory clipping tabulated + inlined (`-O3`) with incremental knob rebuilds (debounced, spread over blocks to avoid DSP spikes), TS808 Green Drive inlined `-O3`, stock Detune model IDs overridden by a native optimized engine, Poly Whammy memory/hop improvements plus an in-place radix-4 real FFT with DTCM twiddles; Build 024 hardens preset save against invalid/0xFFFF algorithm IDs and rolls back failed slot category changes; Build 025 adds NAM v0.7 / SlimmableContainer support (up to 24 layers, per-layer kernels/activations/gating, causal Conv1D head) with the DSP hot core still at `-O3` and cold paths at `-Os`; Build 026 makes `AlgorNumberToEncode`/`AlgorEncodeToNumber` bounds-safe (no more line-433 asserts from remapped slots, EXP/Quick-Access targets or PC-editor export); Build 027 fixes PC-editor sync/export of remapped Any-Effect presets (uses the exported preset's ext-slots map and correct category for GetPareNum/JudgeSyncProc).
- **Build 021 cleanup:** retired Muff Lite and Round Fuzz to free ~14.1 KB of DSP ROM; old presets/Any-Effect maps automatically fall back / migrate (ext-slots v1 → v2).
- **Notable fixes:** stock ITCM layout restored so legacy blobs and the DSP boot work (Build 018), QTMR2 clock gate for the tuner (Build 017), NR edit freeze (emWin SWIPELIST), Quick Access/EXP slot-vs-category crash, sync-dependent parameters (Custom Trem, Delay Time, Chorus, etc.) across snapshots/preset load/remapped slots, Global EQ 1 kHz step boundary, NAM/AMP arena conflict guard, snapshot model-change clamping, metadata table alignment regression tests.
- **Host tests:** 74 tests in `Tools/tests/` covering snapshots, ext slots/config guards, Poly Whammy, waveod mods, Zoom effects, nam A2, tuner, splash, MIDI mapping, pack/bank/IR/drum tools, Worship presets and more.

---

## How it works under the hood

Ampero+ keeps the stock two-processor architecture of the Ampero Mini: two **NXP i.MX RT1052** Cortex-M7 CPUs at 600 MHz, each with 32 MB SDRAM and 8 MB QSPI flash.

```mermaid
flowchart LR
    UI["MainMCU<br/>emWin 800×480 UI · touch, footswitches, encoder, EXP<br/>USB Audio/MIDI · presets, IRs, captures · updater"]
    DSP["MainDSP<br/>CS4272 codec @ 44.1 kHz · 64-sample frames<br/>9-slot chain · CAB IR · Global EQ · looper<br/>native FX · NAM · tuner · modulators"]
    UI <-->|"LPSPI1 DMA: parameters, atomic snapshot deltas, IR/NAM upload, tuner results, telemetry"| DSP
    IN["Guitar In"] --> DSP --> OUT["Audio Out"]
```

**Audio path (MainDSP).** Audio runs synchronously in **64-sample stereo frames at 44.1 kHz** (~1.45 ms/frame). Each slot executes either a legacy precompiled ITCM plugin or a native C engine from the `EffectVTable_t` registry. Parameter changes arrive over LPSPI1 and are applied in the PendSV message task before the next frame; snapshots use the atomic BEGIN/DELTA/COMMIT path. Modulators run before the chain and write the live parameter array per block. The tuner analysis, NAM inference and Global EQ live alongside the chain inside the same DSP budget, which the load meter measures and reports to the MCU.

**Control path (MainMCU).** The MCU owns the emWin UI, preset storage, MIDI/USB handling, and the metadata tables that map `(category, model)` to parameter ranges, defaults, display strings, sync rules and MIDI encodings. Any-Effect remaps are resolved at this layer; the DSP receives ordinary per-slot parameters. New SPI commands added on top of stock cover snapshot staging, modulators, NAM blob upload, tuner config/results and extended telemetry.

**Flash persistence (non-breaking additions).**

| Region | Contents |
| :--- | :--- |
| `SysBank.bin` (480 KiB factory bank) | P01–P99 preset structs at the start; factory-tail scenes at `0x10000` (99 × 1,172 B), Any-Effect maps at `0x30000` (99 × 64 B), modulators at `0x34000` (99 × 312 B) |
| `FLASH_RSER_BANK_DATA` user tail | User snapshots (128 KiB), Any-Effect maps (32 KiB), `ChampsSettings_t` tap/tempo (4 KiB at `0x7C0000`), user modulators (64 KiB at `0x7C1000`) |
| `0x00620000` (256 KiB) | NAM A2 captures: 8 slots × 32 KiB `.nama2` blobs with header + fp16/fp32 weights + CRC-32 |
| Stock `PresetPara_t` (556 B) | Untouched — stock presets, PC Editor compatibility and Factory Reset behavior preserved |

**Memory budget (Build 027):**

| Region | Used | Limit | Usage |
| :--- | ---: | ---: | ---: |
| MainDSP `FIRMWARE_ROM` (ITCM) | 142,464 B | 144,384 B | 98.67 % |
| MainDSP `FIRMWARE_RAM` (DTCM) | 85,304 B | 89,088 B | 95.75 % |
| MainDSP `VOIDEO_SDRAM` | 2,627,888 B | 3,997,696 B | 65.74 % |
| MainMCU `FIRMWARE_ROM` | 323,548 B | 325,888 B | 99.28 % |
| MainMCU `FIRMWARE_RAM` | 104,308 B | 110,592 B | 94.32 % |

The budget is tight — especially MCU ROM (~3.2 KB free) and DSP RAM/ROM — which is why new features go to SDRAM or reclaimed regions, why unused drives were retired, and why every release carries a host test suite.

---

## Thank you and credits

Nothing here was built in a vacuum. Huge thanks to everyone whose work, code, documentation and knowledge we borrowed, studied or leaned on:

- **Hotone Labs / Hotone Audio** — for open-sourcing the Ampero Mini V2.2 firmware and keeping the upstream repository ([`hotonelabs/AmperoMini`](https://github.com/hotonelabs/AmperoMini)) available. The dual-CPU platform, the decompiled stock effects and every preset compatibility guarantee start there. Thanks also to the firmware contributors whose commits appear in the repository history (Olivier Huguenot, chenfenghu, and everyone at Hotone).
- **Marcos Medeiros — [waveod](https://github.com/zxmarcos/waveod) (MIT, © 2026 Marcos Medeiros)** — for the DK-method circuit modeling tools and drive implementations (TS808 / Green Drive, Treble Boost / Rangemaster, Rodent Dist / RAT, Morning Glory netlists), for the Polytune / YIN / FFT / half-band tuner code and logic ported to our DSP, and for the scenes/modulators ideas that inspired Snapshots 2.0 and the 4×4 Modulator engine. MIT copyright notices are kept in every derived file.
- **Neural Amp Modeler (NAM)** — Steven Atkinson and all contributors to the open-source NAM project, plus the capture community (TONE3000 and everyone sharing `.nam` profiles): the WaveNet A1/A2/A2 Lite architecture and file format made native amp captures on the pedal possible.
- **Zoom MS-70CDR** — Zoom's firmware 2.1 effect implementations (`STONEPHA.ZDL`, `PTCHSHFT.ZDL`, `VIBRATO.ZDL`, `RACKCOMP.ZDL`, `LOFIDLY.ZDL`) served as the reference for the Stone Pha, Pitch SHFT, Vibrato, RackComp and Lo-Fi Delay ports, and we thank the Zoom MS-70CDR tinkering community whose reverse-engineering and documentation culture made that analysis approachable.
- **Laroche & Dolson** — for the phase-vocoder / Scaled Identity Phase Locking research behind Poly Whammy's chord tracking.
- **The gear that inspired the sounds:** DigiTech Whammy V and Boss XS-1 / Poly Capo (Poly Whammy), Electro-Harmonix Small Stone (Stone Pha), Meris Polymoon (Dual Barberpole Phaser), and all the classic amps, pedals, delays and reverbs whose topology is analyzed in the effect docs under [`Docs/Effects/`](Docs/Effects/README.md). No affiliation or endorsement is implied.
- **Open-source and platform software:** NXP / Freescale MCUXpresso SDK and CMSIS (Arm), SEGGER emWin, the GNU Arm Embedded Toolchain, SDL3, Apple CoreAudio / AudioUnit, Python, and the makers of every tool in our build and test pipeline.
- **The Hotone / Ampero community** — every player, tinkerer, worship guitarist and tester who shares presets, reports bugs, asks “what if?” and documents what they find. And **you**, for reading this far and keeping the experimental spirit alive.

If your work or knowledge is in here and isn't credited properly, please open an issue or reach out — it is an oversight, not a claim of originality, and we'll fix it right away.

---

## Quick start

> [!WARNING]
> Re-read the warning at the top before flashing anything. Back up your presets first. You do this at your own risk.

### 1. Build the firmware (Linux / macOS)

```bash
# Ubuntu / Debian
sudo apt install gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi make python3

# macOS (Homebrew)
brew install --cask gcc-arm-embedded

make -j8 pack              # outputs Tools/Output/Ampero_Plus_firmware_<version>_<date>.bin (or --output NAME.bin)
make test                  # host tests, 74/74 expected
```

To produce the exact Build 027 package with the Worship Pack:

```bash
python3 Tools/worship_presets.py
make -j4 pack PACK_ARGS="--bank Tools/worship/SysBank_Worship.bin --output Tools/Output/Ampero_Plus_Worship_Build027.bin"
```

To build the plain Build 027 firmware: `make -j4 pack PACK_ARGS="--output Tools/Output/Ampero_Plus_ChampsLab_Build027.bin"`.

On Windows with Keil: build the `Firmware` target for `MainDSP` and `MainMCU`, then run `Tools/pack_usb.cmd` (Python 3.8+).

### 2. Flash the pedal

1. Download and install the **Hotone Ampero Mini PC Editor** from [hotone.com](https://www.hotone.com/) (Software section at the bottom of the page).
2. Back up your presets, connect the pedal via USB-C and open the firmware update function in the editor.
3. Select the generated `.bin` from `Tools/Output/` (e.g. `Ampero_Plus_Worship_Build027.bin`) and follow the prompts. Do not disconnect or power off while updating.
4. On boot you should see the animated **AMPERO+** splash and the version footer; check **Global › About** as well. The USB device will now enumerate as **Ampero+**.

### 3. Build the desktop emulator / AU plugin (macOS)

```bash
cd Emulator
make -j8                 # build/ampero_mini_emu
./ampero_mini_emu        # or: ./ampero_mini_emu --live | --self-test | --render in.wav out.wav
make -j8 au              # build & ad-hoc sign build/AmperoMini.component
make install-au          # copy to ~/Library/Audio/Plug-Ins/Components/
```

See [`Docs/BUILD.md`](Docs/BUILD.md) and [`Emulator/README.md`](Emulator/README.md).

---

## Documentation

- [Build guide (Linux & macOS)](Docs/BUILD.md) · [High-level architecture](Docs/ARCHITECTURE.md) · [Firmware internals](Docs/FIRMWARE_INTERNALS.md)
- [Snapshots guide](Docs/SNAPSHOTS.md) · [MIDI reference](Docs/MIDI.md) · [DIY hardware MIDI IN](Docs/MIDI_HARDWARE_MOD.md)
- [NAM A2 Lite guide](Docs/NAM_A2.md) · [Worship Pack (Build 027)](Docs/WORSHIP_PACK.md) · [waveod study](Docs/WAVEOD_STUDY.md)
- [Stock & custom effects index](Docs/Effects/README.md) · [Poly Whammy](Docs/Effects/Custom/poly_whammy.md)
- [Binary formats & hacking guide](Docs/BIN_FORMATS.md) · [DSP profiling](Docs/DSP_PROFILING.md) · [Resource analysis (Build 020)](Docs/RESOURCE_ANALYSIS_B020.md)
- [Desktop emulator & DAW plugin](Emulator/README.md) · [GitHub fork & sync notes](Docs/GITHUB_SYNC.md) · [Future modification plans](Docs/MODIFICATION_PLANS.md)

### Repository layout

```text
./
├── MainDSP/        DSP audio application (effects chain, native FX, NAM, tuner, modulators)
├── MainMCU/        MCU control application (emWin UI, preset/flash storage, USB, MIDI)
├── Components/     Effects (stock decompiled + custom + native), drum, MIDI, tuner, USB
├── Drivers/        Codec, display, storage, touch, SPI/SAI/UART drivers
├── SDK/            Device support, CMSIS, emWin and USB middleware
├── Assets/         Splash screen GIFs (Power_ON.gif is the Ampero+ animation)
├── Docs/           Build, architecture, feature guides, effect docs, release notes
├── Emulator/       Desktop emulator (SDL3) + macOS AUv2 plugin
└── Tools/          Packing, binary/IR/drum/NAM/splash tools, Worship generator, host tests
    ├── Bin/        Factory IRs, preset bank, image building blocks (some binaries ignored)
    └── Output/     Generated USB firmware packages (git-ignored)
```

---

## License and disclaimer

- The upstream firmware and this fork are provided under the repository's **Source Available Non-Commercial License** (see [`LICENSE`](LICENSE), [`DISCLAIMER_EN.md`](DISCLAIMER_EN.md), [`DISCLAIMER_CN.md`](DISCLAIMER_CN.md)). It is **not** an OSI-approved open-source license; commercial use, resale or redistribution requires authorization from the rights holder. Read the license and disclaimer in full before using or sharing anything here.
- Portions derived from **waveod** (`Components/Effects/Custom/waveod/` and the tuner logic derived from it) are **MIT licensed, © 2026 Marcos Medeiros**; their copyright and permission notices are retained in the source files.
- Ampero+ is a personal/community experiment, **not affiliated with, sponsored or endorsed by Hotone**. “Hotone”, “Ampero” and other marks belong to their respective owners. Zoom, DigiTech, Boss, Electro-Harmonix, Meris, Neural Amp Modeler and other product names are mentioned for reference and inspiration only.

> **Reminder, one more time: this is experimental firmware. If you build it, flash it or play through it, you do so entirely at your own risk — no warranty, no support, no liability.**

---

<details>
<summary><strong>Upstream Hotone README (original 简体中文 / English content — preserved)</strong></summary>

# Ampero Mini 固件 / Firmware

[简体中文](#简体中文) · [English](#english)

## 简体中文

### 项目简介与源码开放范围

本仓库以源码开放（Source Available）形式提供 Ampero Mini V2.2 的两个 Keil 应用工程和 USB 固件打包工具。MainDSP 负责音频效果处理，MainMCU 负责设备控制和用户界面。[MainDSP 工程](MainDSP/Project/MainDSP.uvprojx) · [MainMCU 工程](MainMCU/Project/MainMCU.uvprojx)

### 工程目录

```text
./
├── MainDSP/        DSP 音频应用，Keil 工程位于 Project/
├── MainMCU/        MCU 控制应用，界面位于 GUI/，Keil 工程位于 Project/
├── Components/     效果算法、鼓机、MIDI、调音器和 USB 组件
├── Drivers/        编解码器、显示、存储及总线驱动
├── SDK/            芯片支持包、CMSIS 和中间件
├── Tools/          算法转换与 USB 固件打包工具
│   ├── Bin/        MCU、DSP 应用镜像及出厂资源
│   └── Output/     生成的 USB 固件包
├── Emulator/       桌面端模拟器与 macOS Audio Unit (AUv2) 插件
└── Docs/           构建指南、技术架构文档、底层原理文档
```

### 技术文档

- [Linux / macOS 开源构建指南](Docs/BUILD.md)
- [高层架构总览](Docs/ARCHITECTURE.md)
- [固件底层实现详解](Docs/FIRMWARE_INTERNALS.md)
- [USB-C MIDI 控制参考](Docs/MIDI.md) · [DIY 硬件 MIDI IN 改装指南](Docs/MIDI_HARDWARE_MOD.md)
- [Tools/Bin 二进制格式与魔改指南](Docs/BIN_FORMATS.md)
- [NAM A2 Lite 音箱捕获支持指南](Docs/NAM_A2.md)
- [零延迟快照（Snapshots）指南](Docs/SNAPSHOTS.md)
- [内置及自定义效果文档索引](Docs/Effects/README.md) · [Poly Whammy 效果说明](Docs/Effects/Custom/poly_whammy.md)
- [桌面模拟器与 DAW 插件](Emulator/README.md)
- [未来固件改造与功能规划](Docs/MODIFICATION_PLANS.md)

### 依赖说明

两个工程使用 Keil µVision 5 和 Arm Compiler 5.06 update 7。MainMCU 使用 emWin V5.38 和调音器库 `Components/Tuner/tunerlib3.lib`。

### 一键生成 USB 固件包

#### Linux / macOS（开源工具链）

在 Linux 或 macOS 上无需 Keil，仅需安装开源的 GNU Arm Embedded Toolchain（`arm-none-eabi-gcc`）、GNU Make 和 Python 3.8+：

- **Ubuntu / Debian**: `sudo apt install gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi make python3`
- **Arch Linux**: `sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib make python`
- **macOS (Homebrew)**: `brew install --cask gcc-arm-embedded`（或 `brew install arm-none-eabi-gcc`）

在仓库根目录运行：

```bash
make -j$(nproc) pack           # Linux：编译 MainDSP、MainMCU 并打包到 Tools/Output/
make -j$(sysctl -n hw.ncpu) pack # macOS
```

也可单独执行 `make dsp`、`make mcu`、`make clean` 或 `make test`。构建规则由 [Makefile](Makefile) 和 [Tools/uvprojx_to_mk.py](Tools/uvprojx_to_mk.py) 直接同步自两个 `.uvprojx` 工程。

#### Windows（Keil）

两个工程的 `Firmware` 目标构建成功后，在装有 Python 3.8 或更高版本的 Windows 上双击 `Tools/pack_usb.cmd`。脚本会自动使用本次构建的 MCU 和 DSP 镜像以及随附的出厂资源，将 USB 固件包写入 `Tools/Output/`。[打包脚本](Tools/pack_usb.cmd)

### 固件升级

前往 [Hotone 官网](https://www.hotone.com/)，在页面底部的 **Software** 下载适用于 Ampero Mini 的 PC 编辑器。安装后，用 USB 连接设备与电脑，在编辑器的固件升级功能中选择 `Tools/Output/` 中刚生成的 `.bin` 固件包，按提示完成升级。

### 许可证与项目声明

源码的使用、修改及分发条件以项目许可证为准。请一并阅读项目声明。[许可证](LICENSE) · [中文声明](DISCLAIMER_CN.md) · [英文声明](DISCLAIMER_EN.md)

## English

### Project overview and source availability

This repository makes the two Keil application projects and the USB firmware packaging tool for Ampero Mini V2.2 available under a source-available license. MainDSP processes audio effects. MainMCU handles device control and the user interface. [MainDSP project](MainDSP/Project/MainDSP.uvprojx) · [MainMCU project](MainMCU/Project/MainMCU.uvprojx)

### Repository layout

```text
./
├── MainDSP/        DSP audio application, with its Keil project in Project/
├── MainMCU/        MCU control application, with the UI in GUI/ and the Keil project in Project/
├── Components/     Effects, drum machine, MIDI, tuner, and USB components
├── Drivers/        Codec, display, storage, and bus drivers
├── SDK/            Device support files, CMSIS, and middleware
├── Tools/          Algorithm conversion and USB firmware packaging tools
│   ├── Bin/        MCU and DSP application images and factory resources
│   └── Output/     Generated USB firmware packages
├── Emulator/       Desktop Ampero Mini emulator and macOS Audio Unit (AUv2) plugin
└── Docs/           Build guide, architecture docs, low-level internals
```

### Documentation

- [Linux & macOS Open-Source Build Guide](Docs/BUILD.md)
- [High-Level Technical Architecture](Docs/ARCHITECTURE.md)
- [Detailed Low-Level Firmware Internals](Docs/FIRMWARE_INTERNALS.md)
- [USB-C MIDI Reference](Docs/MIDI.md) · [DIY Hardware MIDI IN Mod Guide](Docs/MIDI_HARDWARE_MOD.md)
- [Tools/Bin Binary Formats & Hacking Guide](Docs/BIN_FORMATS.md)
- [NAM A2 Lite Capture Support](Docs/NAM_A2.md)
- [Zero-Latency Snapshots Guide](Docs/SNAPSHOTS.md)
- [Stock & Custom Effects Index](Docs/Effects/README.md) · [Poly Whammy Docs](Docs/Effects/Custom/poly_whammy.md)
- [Desktop Emulator & DAW Plugin](Emulator/README.md)
- [Future Firmware Modification Plans (Roadmap)](Docs/MODIFICATION_PLANS.md)

### Dependencies

Both projects use Keil µVision 5 and Arm Compiler 5.06 update 7. MainMCU uses emWin V5.38 and the tuner library at `Components/Tuner/tunerlib3.lib`.

### One-click USB firmware packaging

#### Linux / macOS (open-source toolchain)

No Keil or commercial tools are required on Linux or macOS. Install the open-source GNU Arm Embedded Toolchain (`arm-none-eabi-gcc`), GNU Make, and Python 3.8+:

- **Ubuntu / Debian**: `sudo apt install gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi make python3`
- **Arch Linux**: `sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib make python`
- **macOS (Homebrew)**: `brew install --cask gcc-arm-embedded` (or `brew install arm-none-eabi-gcc`)

From the repository root, run:

```bash
make -j$(nproc) pack             # Linux: build MainDSP + MainMCU and pack into Tools/Output/
make -j$(sysctl -n hw.ncpu) pack # macOS
```

You can also run `make dsp`, `make mcu`, `make clean`, or `make test`. The [Makefile](Makefile) stays synchronized with both Keil `.uvprojx` files via [Tools/uvprojx_to_mk.py](Tools/uvprojx_to_mk.py).

#### Windows (Keil)

After building the `Firmware` target in both projects, double-click `Tools/pack_usb.cmd` on a Windows system with Python 3.8 or later. The script uses the newly built MCU and DSP images and the bundled factory resources to create a USB firmware package in `Tools/Output/`. [Packaging script](Tools/pack_usb.cmd)

### Firmware update

Visit the [Hotone website](https://www.hotone.com/) and select **Software** at the bottom of the page to download the PC editor for Ampero Mini. Install the editor and connect your Ampero Mini to the computer via USB. In the editor, start the firmware update, select the `.bin` package you just generated in `Tools/Output/`, and follow the prompts.

### License and project disclaimer

The project license governs use, modification, and distribution of the source code. Please read it together with the project disclaimer. [License](LICENSE) · [Disclaimer in English](DISCLAIMER_EN.md) · [Disclaimer in Chinese](DISCLAIMER_CN.md)

</details>
