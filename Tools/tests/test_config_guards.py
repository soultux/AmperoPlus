"""Static regression guards for MainMCU/Config/config.h and Global EQ parameter tables.

Guards the A1 fix (Champs Lab Build 007): CTRL 2 / CTRL 3 states must never
overlap the Global EQ parameter block in GlobalPara_t.Reserve[].
"""
import re
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
CONFIG_H = REPO_ROOT / "MainMCU" / "Config" / "config.h"
GLOBAL_EQ_PARAMS_C = REPO_ROOT / "MainMCU" / "Audio" / "Algorithm" / "GlobalEQ" / "global_eq_parameters.c"


def _parse_int_macros(text, names):
    out = {}
    for name in names:
        m = re.search(r"^\s*#define\s+" + re.escape(name) + r"\s+(0x[0-9A-Fa-f]+|\d+)", text, re.MULTILINE)
        if not m:
            raise AssertionError(f"macro {name} not found")
        out[name] = int(m.group(1), 0)
    return out


class TestConfigGuards(unittest.TestCase):
    def test_ctrl_states_do_not_overlap_global_eq(self):
        text = CONFIG_H.read_text(encoding="utf-8", errors="replace")
        v = _parse_int_macros(text, [
            "EQ_ONOFF", "EQ_PARA", "EQ_PARA_SIZE",
            "GLOBAL_CTRL2_FS", "GLOBAL_CTRL3_FS",
            "GLOBAL_MAX", "GLOBAL_MIDI_CLOCK_SYNC_OFF",
        ])
        m = re.search(r"uint16_t\s+Reserve\[(\d+)\]\s*;", text)
        self.assertIsNotNone(m, "GlobalPara_t.Reserve[] not found")
        reserve_len = int(m.group(1))

        eq_lo = v["EQ_PARA"]
        eq_hi = v["EQ_PARA"] + v["EQ_PARA_SIZE"] - 1
        for name in ("GLOBAL_CTRL2_FS", "GLOBAL_CTRL3_FS"):
            idx = v[name]
            self.assertGreaterEqual(idx, 0, name)
            self.assertLess(idx, reserve_len, f"{name} out of Reserve[] bounds")
            self.assertFalse(eq_lo <= idx <= eq_hi, f"{name}={idx} overlaps Global EQ range {eq_lo}..{eq_hi}")
            self.assertNotIn(idx, (v["EQ_ONOFF"], v["GLOBAL_MIDI_CLOCK_SYNC_OFF"]), f"{name} collides with another setting")
            self.assertGreaterEqual(idx, v["GLOBAL_MAX"], f"{name} inside the stock/legacy settings range")
        self.assertNotEqual(v["GLOBAL_CTRL2_FS"], v["GLOBAL_CTRL3_FS"])
        self.assertLessEqual(v["EQ_PARA"] + v["EQ_PARA_SIZE"], reserve_len)
        # Compile-time guard typedef must be present in the header
        self.assertIn("global_para_ctrl_eq_overlap_guard", text)

    def test_no_unresolved_slot_as_category_calls(self):
        """Any-Effect-in-Any-Block: slot index != category. Parameter-query helpers
        take a category, so callers must resolve slot -> category first
        (GetAlgorCategory / HomeAlgorCat / GetSlotCategory / PresetCheckCategory)."""
        fn = r"(?:GetPareNum|GetParaName|GetParaMaxVal|GetParaMainVal|GetParaValDisplay|GetAlgorName)"
        raw = r"(?:Paratype|Konb_Paratype|EXP_Paratype|PresetPara->QuickAccessKnobTargetMode\[[0-2]\]|PresetPara->EXPTargetAlgorMode\[[01]\]\[i\])"
        pat = re.compile(fn + r"\(\s*" + raw)
        offenders = []
        mcu = REPO_ROOT / "MainMCU"
        for path in sorted(mcu.rglob("*.c")):
            for lineno, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                stripped = line.lstrip()
                if stripped.startswith("//") or stripped.startswith("*"):
                    continue
                if pat.search(line):
                    offenders.append(f"{path.relative_to(REPO_ROOT)}:{lineno}: {line.strip()}")
        self.assertEqual([], offenders, "unresolved slot-as-category query calls:\n" + "\n".join(offenders))

    def test_edit1_nr_swipelist_scroll_guard(self):
        """Regression for the NR edit freeze (Build 009).

        NR is the only effect category with fewer than 4 models (3 items, 3 * 60 px
        = 180 px) than the SWIPELIST view height (233 px). emWin's
        SWIPELIST_SetScrollPos() clamps Pos to (view_height - content_height), which
        becomes POSITIVE (53) when content is shorter than the view; _CalcVisibleItems()
        then loops forever in _OnPaint() (Pos + item_y > 0 while FirstVisible == 0)
        and freezes the UI. So Edit1PopulateSwipeList() must only scroll lists with
        >= 4 items and must never call SWIPELIST_SetScrollPos(hItem, 0).
        """
        src = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "preset_edit_screen.c").read_text(
            encoding="utf-8", errors="replace"
        )
        m = re.search(r"static void Edit1PopulateSwipeList\(.*?\n\}", src, re.S)
        self.assertIsNotNone(m, "Edit1PopulateSwipeList not found")
        body = re.sub(r"/\*.*?\*/", "", m.group(0), flags=re.S)
        body = re.sub(r"//[^\n]*", "", body)
        self.assertNotIn("SWIPELIST_SetScrollPos(hItem, 0)", body)
        self.assertRegex(
            body,
            r"if\s*\(\(algorCun\[edit_cat\]\)\s*>=\s*4\)\s*\{\s*SWIPELIST_SetScrollPos\(hItem, \(Algor \* 60\)\);\s*\}",
        )
        self.assertIn("WM_InvalidateWindow(hItem);", body)

    def test_spi_touch_restore_on_all_exit_paths(self):
        """ADSP_* transfer helpers that call StopTouchRead() must restore touch with
        StartTouchRead() on every exit path (no early return while touch is stopped)."""
        src = (REPO_ROOT / "MainMCU" / "Audio" / "dsp_realtime_control.c").read_text(
            encoding="utf-8", errors="replace"
        )
        offenders = []
        checked = 0
        for m in re.finditer(r"^uint8_t\s+(ADSP_\w+)\s*\([^;]*?\)\s*\{\r?\n(.*?)^\}", src, re.S | re.M):
            name, body = m.group(1), m.group(2)
            if "StopTouchRead()" not in body:
                continue
            checked += 1
            first_stop = body.index("StopTouchRead()")
            tail = body[first_stop + len("StopTouchRead()"):]
            stopped = True
            for tok in re.finditer(r"StopTouchRead\(\)|StartTouchRead\(\)|\breturn\b", tail):
                t = tok.group(0)
                if t == "StopTouchRead()":
                    stopped = True
                elif t == "StartTouchRead()":
                    stopped = False
                elif stopped:
                    offenders.append(f"{name}: return while touch stopped")
                    break
        self.assertGreaterEqual(checked, 10, "expected all ADSP_* touch-stop helpers to be scanned")
        self.assertEqual([], offenders, "touch left stopped on exit:\n" + "\n".join(offenders))

    def test_sync_dependent_params_scope_and_snapshot_recall(self):
        """Build 010: sync-dependent params (Custom Trem Rate vs Sync, Chorus Rate vs Sync,
        Delay Time vs Sync, ...) must be evaluated against the right context everywhere:
        - metadata helpers receive a CATEGORY, so they must use GetParaOfCategory()
          (resolves the live slot even with Any-Effect remaps);
        - PresetParaCheck() must evaluate against the preset/ext-map being checked;
        - RecallSnapshot() must evaluate clamp/conversion against the TARGET snapshot and
          compare converted DSP values (not raw MCU values) for deltas;
        - SetPara() must push the sync-linked param to the DSP when Sync changes."""
        audio_c = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        m = re.search(r"static uint8_t snapshot_apply_slot_to_live\(.*?\n\}", audio_c, re.S)
        self.assertIsNotNone(m, "snapshot_apply_slot_to_live not found")
        recall = m.group(0)
        # Build 013: RecallSnapshot must delegate to the shared atomic apply helper;
        # one-shot snapshot_apply_slot_to_live intentionally evaluates with capture_outgoing=0.
        self.assertIn("snapshot_apply_slot_to_live(snap_idx, &s_cur_snapshots.snap[snap_idx], 1U)", audio_c)
        self.assertIn("HardwareParamter.PresetPara.AlgorPresetPara[b][p] = tgt_safe.param_val[b][p];", recall)
        self.assertIn("HardwareParamter.PresetPara.AlgorPresetPara[b][p] = cur_slot->param_val[b][p];", recall)
        self.assertIn("cur_dsp != tgt_dsp[b][p]", recall)

        m = re.search(r"void SetPara\(.*?\n\}", audio_c, re.S)
        self.assertIsNotNone(m, "SetPara not found")
        self.assertIn("ADSP_SetPara(Paratype, Effect, linkedPara, linkedDsp)", m.group(0))

        m = re.search(r"static void PresetParaCheck\(.*?\n\}", audio_c, re.S)
        self.assertIsNotNone(m, "PresetParaCheck not found")
        self.assertIn("s_meta_preset_ctx = PresetPara;", m.group(0))
        self.assertIn("s_meta_preset_ctx = NULL;", m.group(0))

        self.assertIn("GetParaOfCategory", audio_c)
        for fn in ("fx1_parameters.c", "fx2_parameters.c", "fx3_mod_parameters.c",
                   "delay_parameters.c", "algorithmParaNameConstData.c"):
            text = (REPO_ROOT / "MainMCU" / "Audio" / fn).read_text(encoding="utf-8", errors="replace")
            self.assertNotIn("GetPara(algorType", text, f"{fn} still passes a category to slot-indexed GetPara()")
            self.assertIn("GetParaOfCategory(algorType", text, f"{fn} missing category-aware sync lookup")

    def test_build013_snapshot20_and_modulators_wiring(self):
        root = REPO_ROOT
        audio_c = (root / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        for token in ("SnapshotCopy(", "SnapshotRevertActiveToSaved(", "SnapshotSetEditAll(",
                      "snapshot_broadcast_param(", "snapshot_broadcast_bypass(",
                      "snapshot_broadcast_patch_vol(", "snapshot_broadcast_tempo("):
            self.assertIn(token, audio_c, f"missing Snapshots 2.0 token {token}")
        # Per-snapshot clamping preserved on model change instead of overwriting all 4
        self.assertIn("snapshot_resync_slot_params", audio_c)
        # Modulators persisted + synced with the preset lifecycle
        self.assertIn("ModulatorsLoadForPreset(PresetNum);", audio_c)
        self.assertIn("ModulatorsStoreForPreset(PresetNum);", audio_c)
        self.assertIn("ModulatorsSyncToDsp(0U);", audio_c)
        mcu_h = (root / "MainMCU" / "GUI" / "Screens" / "snapshot_menu.h").read_text(encoding="utf-8")
        self.assertIn("SnapshotMenuOpen", mcu_h)
        home_c = (root / "MainMCU" / "GUI" / "Screens" / "preset_home_screen.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("SNAP_LONGPRESS_MS", home_c)
        self.assertIn("MODULATOR_WORK_STATE", home_c)
        cfg = (root / "MainMCU" / "Config" / "config.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("#define MODULATOR_WORK_STATE", cfg)
        self.assertIn("#define MAX_STATE_NUM\t\t\t15", cfg)
        sm = (root / "MainMCU" / "Core" / "app_state_machine.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("ModulatorWork1ms", sm)
        self.assertIn("ModulatorWorkInit", sm)
        self.assertIn("ModulatorWorkDeInit", sm)
        self.assertIn("ModulatorWorkProcess", sm)
        # Flash space config for per-preset modulators
        fsc = (root / "MainMCU" / "Config" / "FlashSpaceConfig.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("FLASH_USER_MODULATORS_START_ADDER", fsc)
        self.assertIn("FLASH_USER_MODULATORS_SIZE", fsc)
        # SPI protocol addresses must match MCU/DSP
        dsp_app_h = (root / "MainDSP" / "Audio" / "app.h").read_text(encoding="utf-8", errors="replace")
        mcu_spi = (root / "MainMCU" / "Audio" / "dsp_realtime_control.c").read_text(encoding="utf-8", errors="replace")
        for macro, val in (("ADDR_MOD_CONFIG_CHUNK", "0x30010061"),
                           ("ADDR_MOD_CONFIG_COMMIT", "0x30010062"),
                           ("ADDR_MOD_TRIGGER", "0x30010063")):
            self.assertIn(macro, dsp_app_h)
            self.assertIn(macro, mcu_spi)
            self.assertIn(val, dsp_app_h)
            self.assertIn(val, mcu_spi)
        # Engine runs before the audio chain. Poll and modulators must use ACTIVE params,
        # never the staged tmp_param_val of an incoming preset/model.
        alg_c = (root / "MainDSP" / "Audio" / "app_algorithm.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("app_modulators_process(float_audio_buff, AUDIO_FRAME_LEN);", alg_c)
        self.assertIn("vt->poll(algorithm_list[i].dtcm_state, algorithm_list[i].param_val", alg_c)
        self.assertNotIn("vt->poll(algorithm_list[i].dtcm_state, algorithm_list[i].tmp_param_val", alg_c)
        mod_c = (root / "MainDSP" / "Audio" / "app_modulators.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("s_mod_base[i][j] = algorithm_list[i].param_val[j];", mod_c)
        self.assertNotIn("algorithm_list[i].tmp_param_val", mod_c)
        dsp_msg = (root / "MainDSP" / "Audio" / "app_msg_process.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("app_modulators_sync_param(s, p, v);", dsp_msg)
        self.assertIn("app_modulators_sync_param((uint8_t)algor_type, (uint8_t)para_num, param_val);", dsp_msg)
        dsp_algo = alg_c
        self.assertIn("app_modulators_sync_all();", dsp_algo)
        # Shared container sizes
        mod_h = (root / "Components" / "Effects" / "modulators.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("sizeof(PresetModulators_t) == 312U", mod_h)
        self.assertIn("sizeof(ModDspConfig_t) == 304U", mod_h)

    def test_build013_waveod_drives_registered(self):
        root = REPO_ROOT
        ext = (root / "Components" / "Effects" / "ext_slots.h").read_text(encoding="utf-8", errors="replace")
        for name in ("TS808", "TREBLE", "RAT", "MORNING"):
            self.assertIn(f"FX1_NATIVE_WAVEOD_{name}_ID", ext)
            self.assertIn(f"FX2_NATIVE_WAVEOD_{name}_ID", ext)
            self.assertIn(f"FX3_NATIVE_WAVEOD_{name}_ID", ext)
        for name in ("MUFF", "FUZZ"):
            self.assertNotIn(f"WAVEOD_{name}_ID", ext)
        reg = (root / "Components" / "Effects" / "NativeFX" / "native_fx_registry.c").read_text(encoding="utf-8", errors="replace")
        self.assertEqual(reg.count("waveod_green_init, waveod_green_process, waveod_green_poll"), 3)
        self.assertEqual(reg.count("waveod_treble_poll"), 3)
        self.assertEqual(reg.count("waveod_rodent_poll"), 3)
        self.assertEqual(reg.count("waveod_morning_poll"), 3)
        self.assertEqual(reg.count("waveod_fuzz_poll"), 0)
        self.assertEqual(reg.count("waveod_muff_poll"), 0)
        reg_h = (root / "Components" / "Effects" / "NativeFX" / "native_fx_registry.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("NativeFxPollFn", reg_h)
        self.assertIn("poll;", reg_h)
        cfg = (root / "MainMCU" / "Config" / "config.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("(7+13+13+14+3+4+1+5+1+1+1+1+3+3+1)", cfg)
        self.assertIn("(13+7+13+14+3+4+1+5+1+1+1+1+3+3+1)", cfg)
        self.assertIn("(17+12+1+1+1+1+2+3+1)", cfg)
        for fn in ("fx1_parameters.c", "fx2_parameters.c", "fx3_mod_parameters.c"):
            text = (root / "MainMCU" / "Audio" / fn).read_text(encoding="utf-8", errors="replace")
            self.assertIn("Waveod_TS808", text, fn)
            self.assertIn("Waveod_Morning", text, fn)
            self.assertNotIn("Waveod_Fuzz", text, fn)
            self.assertNotIn("Waveod_Muff", text, fn)
        defaults = (root / "MainMCU" / "Audio" / "effect_parameter_defaults.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("FX1_Waveod_TS808_ParaDefaultValue", defaults)
        self.assertIn("FX1_Waveod_Morning_ParaDefaultValue", defaults)
        self.assertNotIn("Waveod_Fuzz_ParaDefaultValue", defaults)
        self.assertNotIn("Waveod_Muff_ParaDefaultValue", defaults)
        # Tier A (Build 021): removed drives must not be compiled by DSP project/Makefile
        dsp_proj = (root / "MainDSP" / "Project" / "MainDSP.uvprojx").read_text(encoding="utf-8", errors="replace")
        makefile = (root / "Makefile").read_text(encoding="utf-8", errors="replace")
        for gone in ("dark_muff_lite.c", "round_fuzz.c"):
            self.assertNotIn(gone, dsp_proj)
            self.assertNotIn(gone.replace(".c", ".o"), makefile)
            self.assertFalse((root / "Components" / "Effects" / "Custom" / "waveod" / gone).exists(), gone)
        # MIT attribution retained in ported header(s)
        dk = (root / "Components" / "Effects" / "Custom" / "waveod" / "waveod_dk.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("MIT License", dk)
        self.assertIn("Marcos Medeiros", dk)

    def test_global_eq_min_default_max_tables_are_consistent(self):
        text = GLOBAL_EQ_PARAMS_C.read_text(encoding="utf-8", errors="replace")

        def table(name):
            m = re.search(r"const\s+uint16_t\s+" + name + r"\[\]\s*=\s*\{([^}]*)\}", text)
            self.assertIsNotNone(m, f"{name} not found")
            vals = []
            for tok in m.group(1).split(","):
                tok = tok.strip()
                if not tok:
                    continue
                if not re.fullmatch(r"[0-9xXa-fA-F+\-*() ]+", tok):
                    raise AssertionError(f"unexpected token in {name}: {tok!r}")
                vals.append(int(eval(tok, {"__builtins__": {}}, {})))  # noqa: S307 - validated arithmetic only
            return vals

        mins = table("Global_EQ_Min_Value")
        maxs = table("Global_EQ_Max_Value")
        defs = table("Global_EQ_Def_Value")
        self.assertEqual(len(mins), 8)
        self.assertEqual(len(maxs), 8)
        self.assertEqual(len(defs), 8)
        for i, (mn, mx, df) in enumerate(zip(mins, maxs, defs)):
            self.assertLessEqual(mn, mx, f"param {i}: min > max")
            self.assertTrue(mn <= df <= mx, f"param {i}: default {df} outside [{mn}, {mx}]")

    def test_legacy_itcm_layout_matches_prebuilt_blobs(self):
        """Build 018: ADSP_Algor legacy blobs contain absolute ITCM entry addresses.
        The ITCM region bases after FIRMWARE_ROM must stay identical to stock."""
        hdr = (REPO_ROOT / "MainDSP" / "Project" / "Memory" / "memory_layout.h").read_text(
            encoding="utf-8", errors="replace"
        )
        expected = {
            "Firmware_ROM_OC_SIZE": "((143*1024)-(2*1024))",
            "FX1_ROM_OC_SIZE": "((25*1024))",
            "FX2_DRV_ROM_OC_SIZE": "((25*1024))",
            "AMP_ROM_OC_SIZE": "((30*1024)+(2*1024))",
            "NR_ROM_OC_SIZE": "((13*1024))",
            "IR_CAB_ROM_OC_SIZE": "((1*1024))",
            "EQ_ROM_OC_SIZE": "((19*1024))",
            "FX3_MOD_ROM_OC_SIZE": "((20*1024))",
            "DLY_ROM_OC_SIZE": "((15*1024))",
            "REVB_ROM_OC_SIZE": "((25*1024))",
        }
        for name, expr in expected.items():
            m = re.search(r"#define\s+" + name + r"\s+(.+)", hdr)
            self.assertIsNotNone(m, name)
            self.assertEqual(m.group(1).strip(), expr, name)

    def test_ampero_plus_branding_guards(self):
        """Build 016: public firmware identity is Ampero+ (no 'Mini' in USB/version/file names);
        the FRMW package model tag stays 'Ampero Mini' for stock updater compatibility."""
        cfg = CONFIG_H.read_text(encoding="utf-8", errors="replace")
        m = re.search(r'^#define\s+DISPLAY_VERSIONS\s+"([^"]+)"', cfg, re.MULTILINE)
        self.assertIsNotNone(m)
        version = m.group(1)
        self.assertEqual(version, "V2.2 Ampero+ ChampsLab B029")
        self.assertNotIn("Mini", version)

        hw = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "hardware_test_screen.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("char VersionString[64];", hw)
        self.assertLessEqual(len("Software Version:") + len(version) + 1, 64)

        usb = (REPO_ROOT / "Components" / "USB" / "MainMCU" / "AudioPlayRecMIDIDeviceClass" / "usb_device_descriptor.c").read_text(
            encoding="utf-8", errors="replace"
        )
        for needle in (
            '#define USBD_PRODUCT_HS_STRING        \t"Ampero+"',
            '#define USBD_CONFIGURATION_HS_STRING  \t"Ampero+ HS Config"',
            '#define USBD_INTERFACE_HS_STRING      \t"Ampero+ Audio"',
            '#define USBD_MIDI_STRING      \t\t\t"Ampero+ MIDI"',
        ):
            self.assertIn(needle, usb)
        self.assertNotIn('"Ampero Mini', usb)
        self.assertIn('"HOTONE AUDIO"', usb)

        pack = (REPO_ROOT / "Tools" / "pack_usb.py").read_text(encoding="utf-8", errors="replace")
        self.assertIn('b"Ampero Mini"', pack)  # FRMW header model tag kept for the stock updater
        self.assertIn("Ampero_Plus_firmware_", pack)

        # Default skin [0] is the Ampero+ navy/cyan/amber theme matching the splash.
        theme = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "ui_text_and_theme.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("/* [0] Ampero+ (default): deep navy from the splash, cyan main accent, amber highlight */", theme)
        first_row = theme[theme.index("const uint32_t COLORTYPE"):]
        first_row = first_row[: first_row.index("\n\t},\n")]
        for color in ("0x001B1009", "0x00B49B40", "0x00D4BE60", "0x004894CB", "0x0084705C", "0x00EDEAE8"):
            self.assertIn(color, first_row)
        glob = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "global_settings.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn('if (skin_type == 0U)\n\t{\n\t\treturn "Ampero+";', glob)
        audio = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("GlobalPara->Reserve[GLOBAL_SKINTYPE] = 0;", audio)

        # Build 019: snapshot selection uses the cyan primary highlight (not amber).
        snap_home = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "preset_home_screen.c").read_text(
            encoding="utf-8", errors="replace"
        )
        m = re.search(r"static int _DrawSkinFlex_SNAPBTN\(.*?\n\}", snap_home, re.S)
        self.assertIsNotNone(m)
        self.assertIn("COLOR_BTN1_PRESSED", m.group(0))
        self.assertNotIn("COLOR_BTN2_PRESSED", m.group(0))
        m = re.search(r"static void UpdateSnapshotPills\(.*?\n\}", snap_home, re.S)
        self.assertIsNotNone(m)
        self.assertIn("COLOR_BTN1_PRESSED", m.group(0))
        self.assertNotIn("COLOR_BTN2_PRESSED", m.group(0))
        snap_menu = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "snapshot_menu.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("COLOR_BTN1_PRESSED", snap_menu)
        self.assertNotIn("COLOR_BTN2_PRESSED", snap_menu)

    def test_led_default_blue_tap_cyan(self):
        """Build 020: default footswitch LED is blue; tap tempo flashes cyan."""
        audio = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        m = re.search(r"static void LEDProc\(void\).*?\n\}", audio, re.S)
        self.assertIsNotNone(m)
        led = m.group(0)
        self.assertRegex(led, r"FsMode\[0\] == 0\)\s*\{\s*SetLEDState\(FS_LED_FunOFF\[0\], LED_STATE_OFF, 0\);\s*SetLEDState\(FS_LED_Blue\[0\], LED_STATE_ON, 0\);")
        self.assertRegex(led, r"FsMode\[1\] == 0\)\s*\{\s*SetLEDState\(FS_LED_FunOFF\[1\], LED_STATE_OFF, 0\);\s*SetLEDState\(FS_LED_Blue\[1\], LED_STATE_ON, 0\);")
        self.assertRegex(led, r"SetLEDState\(FS_LED_Cyan\[1\],\s*LED_STATE_FLASH,\s*TepTempoTime/2\);")
        self.assertNotRegex(led, r"SetLEDState\(FS_LED_Cyan\[[01]\],\s*LED_STATE_ON")
        self.assertNotRegex(led, r"SetLEDState\(FS_LED_Blue\[1\],\s*LED_STATE_FLASH")

    def test_b022_performance_guards(self):
        """Build 022: Morning Glory tabulated single-port path + -O3, native Detune
        override, and Poly Whammy compact synthesis metadata / downshift scheduler."""
        makefile = (REPO_ROOT / "Makefile").read_text(encoding="utf-8", errors="replace")
        self.assertIn("morning_glory.o: COMMON_CFLAGS += -O3", makefile)
        self.assertIn("detune_native.o: COMMON_CFLAGS += -O3", makefile)

        morning = (REPO_ROOT / "Components" / "Effects" / "Custom" / "waveod" / "morning_glory.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("dk_tab_build", morning)
        self.assertIn("morning_run", morning)
        self.assertNotIn("os4_run2", morning)
        mh = (REPO_ROOT / "Components" / "Effects" / "Custom" / "waveod" / "circuits" / "morning.h").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("#define MORNING_S2_NP 1", mh)
        self.assertIn("#define MORNING_S2_KINDS 0x1", mh)

        detune = (REPO_ROOT / "Components" / "Effects" / "Custom" / "detune_native.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("detune_update_ratio", detune)
        self.assertIn("s_cos_q", detune)
        dsp_proj = (REPO_ROOT / "MainDSP" / "Project" / "MainDSP.uvprojx").read_text(encoding="utf-8", errors="replace")
        self.assertIn("detune_native.c", dsp_proj)

        pw_h = (REPO_ROOT / "Components" / "Effects" / "Custom" / "poly_whammy.h").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertNotIn("syn_buf[", pw_h)
        pw = (REPO_ROOT / "Components" / "Effects" / "Custom" / "poly_whammy.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("prev_peak_bound", pw)
        self.assertIn("64.0f / r", pw)

    def test_b023_performance_guards(self):
        """Build 023: spread Morning Glory knob rebuilds across audio blocks (no DSP
        spikes), TS808 Green Drive inlined -O3 path, shared out-of-line dk_build, and
        Poly Whammy in-place radix-4 FFT with DTCM twiddles."""
        makefile = (REPO_ROOT / "Makefile").read_text(encoding="utf-8", errors="replace")
        self.assertIn("green_drive.o: COMMON_CFLAGS += -O3", makefile)
        morning = (REPO_ROOT / "Components" / "Effects" / "Custom" / "waveod" / "morning_glory.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("morning_tab_chunk", morning)
        self.assertIn("build_active", morning)
        self.assertIn("build_wait < 3U", morning)
        green = (REPO_ROOT / "Components" / "Effects" / "Custom" / "waveod" / "green_drive.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("green_run", green)
        self.assertIn("s1_run", green)
        self.assertIn("s2_run", green)
        self.assertNotIn("os4_run2", green)
        dsp_proj = (REPO_ROOT / "MainDSP" / "Project" / "MainDSP.uvprojx").read_text(encoding="utf-8", errors="replace")
        self.assertIn("waveod_dk.c", dsp_proj)
        self.assertFalse((REPO_ROOT / "Components" / "Effects" / "Custom" / "waveod" / "waveod_dk.h").read_text(
            encoding="utf-8", errors="replace"
        ).count("static inline DK_BUILD_ATTR void dk_build"))
        pw = (REPO_ROOT / "Components" / "Effects" / "Custom" / "poly_whammy.c").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("pw_cfft_radix4", pw)
        self.assertIn("pw_rfft_fwd", pw)
        self.assertIn("pw_rfft_inv", pw)
        self.assertIn("g_pw_dtcm_tw", pw)
        self.assertNotIn("arm_rfft_fast_f32(&st->rfft", pw)
        self.assertNotIn("arm_rfft_fast_init_f32", pw)
        self.assertNotIn("host_rfft", pw)

    def test_b026_algor_encode_bounds_safe(self):
        """Build 026: AlgorNumberToEncode never asserts on stale/remapped slot
        effect IDs or out-of-range Paratype; callers get a safe unmapped result."""
        src = (REPO_ROOT / "MainMCU" / "Audio" / "algorithm_id_map.c").read_text(encoding="utf-8", errors="replace")
        start = src.index("uint16_t AlgorNumberToEncode(")
        end = src.index("uint16_t AlgorEncodeToNumber(", start)
        fn = src[start:end]
        self.assertNotIn("_assert_", fn)
        self.assertIn("Paratype >= MAX_ALGOR_NUM", fn)
        self.assertIn("algorNumber < Encode_AlgorCun[Paratype]", fn)
        self.assertIn("*algorEncode = 0U", fn)
        start2 = src.index("uint16_t AlgorEncodeToNumber(")
        fn2 = src[start2:]
        self.assertNotIn("_assert_", fn2)
        self.assertIn("Paratype >= MAX_ALGOR_NUM", fn2)

    def test_b028_worship_reverted_generic_features_kept(self):
        """Build 028: WORSHIP pack removed (stock Global EQ OFF/flat, no worship
        migration/assets), while the generic factory SysBank-tail containers for
        scenes/ext-slots/modulators remain supported."""
        geq = (REPO_ROOT / "MainMCU" / "Audio" / "Algorithm" / "GlobalEQ" / "global_eq_parameters.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("const uint16_t Global_EQ_Def_Value[] = {100+100,12+100,1000+100,6+100,12+100,1040+100,12+100,50+100};", geq)
        self.assertNotIn("Build 022 WORSHIP mix contour", geq)
        audio = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        self.assertNotIn("WorshipGlobalEQMigrate", audio)
        self.assertIn("GlobalPara->Reserve[EQ_ONOFF] = 0;", audio)
        # Generic factory-tail read capability preserved for scenes/ext-slots
        self.assertIn("ReadFlashPresetSnapshots(PresetNum, &s_cur_snapshots)", audio)
        self.assertIn("ReadFlashPresetExtSlots(PresetNum, &ext_tmp)", audio)
        self.assertNotIn("if ((PresetNum <= USER_BANK_NUM_MAX) && (ReadFlashPresetExtSlots(PresetNum, &ext_tmp)", audio)
        flash_c = (REPO_ROOT / "Drivers" / "FlexSPI" / "FlashDataProcess.c").read_text(encoding="utf-8", errors="replace")
        for sym in ("FLASH_SYS_BANK_SNAPSHOT_OFFSET", "FLASH_SYS_BANK_EXT_SLOTS_OFFSET", "FLASH_SYS_BANK_MODULATORS_OFFSET"):
            self.assertIn(sym, flash_c)
        self.assertNotIn("Build 022 WORSHIP", flash_c)
        flash_h = (REPO_ROOT / "MainMCU" / "Config" / "FlashSpaceConfig.h").read_text(encoding="utf-8", errors="replace")
        for sym in ("FLASH_SYS_BANK_SNAPSHOT_OFFSET", "FLASH_SYS_BANK_EXT_SLOTS_OFFSET", "FLASH_SYS_BANK_MODULATORS_OFFSET"):
            self.assertIn(sym, flash_h)
        for gone in ("Tools/worship_presets.py", "Tools/worship/SysBank_Worship.bin",
                     "Tools/tests/test_worship_presets.py", "Docs/WORSHIP_PACK.md",
                     "Docs/WORSHIP_BUILD023_NOTES.md"):
            self.assertFalse((REPO_ROOT / gone).exists(), f"{gone} should be removed")

    def test_b028_pc_editor_stock_compatible_placeholder(self):
        """Build 028: stock PC Editor only knows the original V2.2 model encode
        tables. Presets containing new native effects, NAM or remapped Any-Effect
        slots must export stock-compatible placeholders (model 0 of slot's stock
        category) to the PC Editor, while the pedal keeps the real preset."""
        audio_c = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        start = audio_c.index("uint16_t PcEditorCompatibleModel(")
        end = audio_c.index("\n}", start) + 2
        fn = audio_c[start:end]
        self.assertIn("stock_counts[EXT_SLOTS_COUNT]", fn)
        self.assertIn("return 0U", fn)
        midi = (REPO_ROOT / "Components" / "MIDI" / "MidiDeal.c").read_text(encoding="utf-8", errors="replace")
        up = midi[midi.index("uint32_t Upload_Preset_Data(") : midi.index("uint32_t UploadUseData(")]
        us = midi[midi.index("uint32_t UploadUseData(") : midi.index("void PresetEffective(")]
        self.assertIn("PcEditorCompatibleModel((uint8_t)j, real_cat, real_model)", up)
        self.assertIn("PcEditorCompatibleModel((uint8_t)j, real_cat, real_model)", us)
        self.assertIn("GetParaDefaultValue((uint16_t)j, model", up)
        self.assertIn("GetParaDefaultValue((uint16_t)j, model", us)
        self.assertIn("AlgorNumberToEncode((uint16_t)j, model, AlgorEncode)", up)
        self.assertIn("AlgorNumberToEncode((uint16_t)j, model, AlgorEncode)", us)
        self.assertIn('PcEditorCompatibleModel(', (REPO_ROOT / "Components" / "MIDI" / "AudioToMidi.c").read_text(encoding="utf-8", errors="replace"))

    def test_b027_pc_editor_remap_export_categories(self):
        """Build 027: PC-editor preset/current-state export uses the exported
        preset's own ext-slot map (not the live one) and always passes the
        slot's category to GetPareNum/JudgeSyncProc for remapped Any-Effect
        slots, so PC Editor sync does not read out of bounds or hang."""
        src = (REPO_ROOT / "Components" / "MIDI" / "MidiDeal.c").read_text(encoding="utf-8", errors="replace")
        start = src.index("uint32_t Upload_Preset_Data(")
        end = src.index("uint32_t UploadUseData(", start)
        up = src[start:end]
        self.assertIn("PresetExportCategory", up)
        self.assertIn("ReadFlashPresetExtSlots(patchNum, &sysex_ext)", src)
        self.assertIn("GetPareNum((uint16_t)j, model)", up)
        self.assertIn("JudgeSyncProc((uint16_t)j, model", up)
        self.assertNotIn("GetPareNum(j, presetPara->LoadAlgorNum[j])", up)
        us = src[end : src.index("void PresetEffective(", end)]
        self.assertIn("GetSlotCategory((uint8_t)j)", us)
        self.assertIn("GetPareNum((uint16_t)j, model)", us)
        self.assertIn("JudgeSyncProc((uint16_t)j, model", us)
        self.assertNotIn("GetPareNum(j, Algor[0])", us)

    def test_b024_save_guard(self):
        """Build 024: SavePara never passes out-of-range/sentinel IDs to
        AlgorNumberToEncode, and SetSlotCategory restores the live model if
        SetAlgor refuses the category switch."""
        audio = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("safe_id >= AudioAlgorCun[cat]", audio)
        self.assertIn("safe_id = 0U;", audio)
        self.assertIn("HardwareParamter.PresetPara.LoadAlgorNum[slot_idx] == 0xFFFFU", audio)
        self.assertIn("LoadAlgorNum[slot_idx] = prev_id;", audio)
        self.assertIn("return 0U;", audio)


if __name__ == "__main__":
    unittest.main()
