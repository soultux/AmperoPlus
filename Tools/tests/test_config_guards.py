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
        m = re.search(r"void RecallSnapshot\(uint8_t snap_idx\)\s*\{.*?\n\}", audio_c, re.S)
        self.assertIsNotNone(m, "RecallSnapshot not found")
        recall = m.group(0)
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


if __name__ == "__main__":
    unittest.main()
