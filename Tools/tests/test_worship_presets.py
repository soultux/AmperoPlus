"""Build 022 WORSHIP pack regression tests (factory presets + scenes + ext slots + modulators)."""

import struct
import sys
import unittest
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import bank_tool  # noqa: E402
import worship_presets as wp  # noqa: E402


SNAP_HDR = struct.Struct("<HBB8sHHHH")
assert SNAP_HDR.size == 20
EXT_ENTRY = struct.Struct("<BBHH")
MOD_CFG = struct.Struct("<14B6H16B2B")
ROUTE = struct.Struct("<4B4B")


class TestWorshipPresets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.base_bytes = (TOOLS_DIR / "Bin" / "SysBank.bin").read_bytes()
        cls.bank_bytes, cls.meta, cls.presets = wp.build_worship_bank(TOOLS_DIR / "Bin" / "SysBank.bin")

    def test_bank_layout_and_stock_presets(self):
        bank = self.bank_bytes
        self.assertEqual(len(bank), wp.SYS_BANK_SIZE)
        parsed = bank_tool.parse_bank(bank)
        self.assertEqual(len(parsed), 99)
        self.assertTrue(all(p["crc_valid"] for p in parsed))
        stock = bank_tool.parse_bank(self.base_bytes)
        for i, m in enumerate(self.meta):
            self.assertEqual(parsed[i]["preset_name"].rstrip(), m["name"])
            self.assertTrue(parsed[i]["crc_valid"])
        for i in range(len(self.meta), 99):
            self.assertEqual(parsed[i], stock[i], f"P{i + 1} must stay stock")
        # Regions do not overlap the 99*556 PresetPara table
        self.assertGreaterEqual(wp.SYS_BANK_SNAPSHOT_OFFSET, 99 * 556)
        self.assertLessEqual(wp.SYS_BANK_SNAPSHOT_OFFSET + 99 * 1172, wp.SYS_BANK_SIZE)
        self.assertLessEqual(wp.SYS_BANK_EXT_SLOTS_OFFSET + 99 * 64, wp.SYS_BANK_SIZE)
        self.assertLessEqual(wp.SYS_BANK_MODULATORS_OFFSET + 99 * 312, wp.SYS_BANK_SIZE)

    def test_factory_flash_offsets_match_firmware_header(self):
        hdr = (REPO_ROOT / "MainMCU" / "Config" / "FlashSpaceConfig.h").read_text(encoding="utf-8")
        self.assertIn("FLASH_SYS_BANK_SNAPSHOT_OFFSET\t\t(64*1024)", hdr)
        self.assertIn("FLASH_SYS_BANK_EXT_SLOTS_OFFSET\t\t(192*1024)", hdr)
        self.assertIn("FLASH_SYS_BANK_MODULATORS_OFFSET\t(208*1024)", hdr)
        flash_c = (REPO_ROOT / "Drivers" / "FlexSPI" / "FlashDataProcess.c").read_text(encoding="utf-8")
        for sym in ("FLASH_SYS_BANK_SNAPSHOT_OFFSET", "FLASH_SYS_BANK_EXT_SLOTS_OFFSET",
                    "FLASH_SYS_BANK_MODULATORS_OFFSET"):
            self.assertIn(sym, flash_c)
        audio_c = (REPO_ROOT / "MainMCU" / "Audio" / "audio.c").read_text(encoding="utf-8")
        self.assertIn("WorshipGlobalEQMigrate", audio_c)
        self.assertIn("GlobalPara->Reserve[EQ_ONOFF] = 1;", audio_c)
        # snapshots/ext-slot loading must not be gated to user bank anymore
        self.assertNotIn("if ((PresetNum <= USER_BANK_NUM_MAX) &&\n\t    (ReadFlashPresetSnapshots", audio_c)
        self.assertNotIn("if ((PresetNum <= USER_BANK_NUM_MAX) && (ReadFlashPresetExtSlots", audio_c)

    def _snap_container(self, i):
        bank = self.bank_bytes
        off = wp.SYS_BANK_SNAPSHOT_OFFSET + i * 1172
        return bank[off:off + 1172]

    def _ext_container(self, i):
        bank = self.bank_bytes
        off = wp.SYS_BANK_EXT_SLOTS_OFFSET + i * 64
        return bank[off:off + 64]

    def _mod_container(self, i):
        bank = self.bank_bytes
        off = wp.SYS_BANK_MODULATORS_OFFSET + i * 312
        return bank[off:off + 312]

    def test_snapshots_valid_and_scene0_matches_preset(self):
        base_parsed = bank_tool.parse_bank(self.bank_bytes)
        for i, m in enumerate(self.meta):
            blob = self._snap_container(i)
            default_snap, flags, reserved = struct.unpack_from("<BBH", blob, 0)
            self.assertEqual(default_snap, 0)
            self.assertEqual(flags, 0)
            self.assertEqual(reserved, 0)
            p = base_parsed[i]
            for s in range(4):
                slot = blob[4 + s * 292: 4 + (s + 1) * 292]
                magic, ver, color, name, mask, vol, tempo, res = SNAP_HDR.unpack_from(slot, 0)
                crc, = struct.unpack_from("<H", slot, 290)
                self.assertEqual(magic, 0x534E)
                self.assertEqual(ver, 1)
                self.assertEqual(color, s)
                self.assertEqual(crc, wp.crc16_ccitt(slot[:290]), f"P{i + 1} S{s + 1} CRC")
                self.assertEqual(name.rstrip(b"\x00").decode("ascii"), m["scenes"][s]["name"])
                self.assertEqual(mask, m["scenes"][s]["on_mask"])
                self.assertEqual(vol, m["scenes"][s]["vol"])
                self.assertEqual(tempo, m["tempo_ms"])
                params = struct.unpack_from("<135H", slot, 20)
                if s == 0:
                    # scene 0 == PresetPara base state
                    self.assertEqual(mask, sum(1 << b for b in range(9) if p["algor_off_on"][b]))
                    self.assertEqual(vol, p["patch_vol"])
                    self.assertEqual(tempo, p["tap_tempo_ms"])
                    for b in range(9):
                        for k in range(15):
                            row = p["algor_preset_para"][b]
                            snap_val = params[b * 15 + k]
                            if k < len(m["slots"][b]["params"]):
                                self.assertEqual(snap_val, row[k], f"P{i + 1} slot {b} p{k}")
                            else:
                                self.assertEqual(snap_val, 0xFFFF)
                # CAB param0 (mic type) must stay preset-level across scenes
                snap_cab_p0 = params[4 * 15]
                self.assertEqual(snap_cab_p0, m["slots"][4]["params"][0])

    def test_ext_slots_valid(self):
        for i, m in enumerate(self.meta):
            blob = self._ext_container(i)
            magic, ver, flags = struct.unpack_from("<HBB", blob, 0)
            self.assertEqual(magic, 0x4558)
            self.assertEqual(ver, 2)
            crc, = struct.unpack_from("<H", blob, 62)
            self.assertEqual(crc, wp.crc16_ccitt(blob[:62]))
            custom = False
            for b, sl in enumerate(m["slots"]):
                cat, sflags, eff, reserved = EXT_ENTRY.unpack_from(blob, 4 + b * 6)
                self.assertEqual(cat, wp.CAT_INDEX[sl["category"]])
                self.assertEqual(eff, sl["id"])
                self.assertEqual(reserved, 0)
                self.assertEqual(sflags, 1 if sl["native"] else 0)
                self.assertTrue(eff < (71 if sl["category"] in ("FX1", "FX2") else 200))
                if sl["remapped"]:
                    custom = True
            self.assertEqual(flags, 1 if custom else 0)
        # expected Any-Effect remaps in the pack
        remapped = {
            i: [s["slot"] for s in m["slots"] if s["remapped"]]
            for i, m in enumerate(self.meta)
            if any(s["remapped"] for s in m["slots"])
        }
        self.assertEqual(remapped, {0: [6], 3: [6], 12: [6], 13: [6], 14: [6]})

    def test_modulators_valid(self):
        for i, m in enumerate(self.meta):
            blob = self._mod_container(i)
            magic, ver, res0 = struct.unpack_from("<HBB", blob, 0)
            self.assertEqual(magic, 0x4D4F)
            self.assertEqual(ver, 1)
            self.assertEqual(res0, 0)
            crc, res1 = struct.unpack_from("<HH", blob, 308)
            self.assertEqual(crc, wp.crc16_ccitt(blob[:308]))
            self.assertEqual(res1, 0)
            for mi in range(4):
                raw = blob[4 + mi * 44: 4 + (mi + 1) * 44]
                vals = MOD_CFG.unpack(raw)
                mtype = vals[0]
                if mi < len(m["mods"]):
                    self.assertEqual(mtype, m["mods"][mi]["type"])
                    self.assertLess(mtype, 5)
                else:
                    self.assertEqual(mtype, 0)
            for ri in range(16):
                enabled, slot, param, depth, p0, p1, p2, p3 = ROUTE.unpack_from(blob, 4 + 4 * 44 + ri * 8)
                if enabled:
                    self.assertLess(slot, 9)
                    self.assertLess(param, len(m["slots"][slot]["params"]))
                    self.assertLessEqual(depth, 100)
            # every active mod has at least one enabled route
            for mi in range(4):
                if mi < len(m["mods"]) and m["mods"][mi]["type"] != 0:
                    any_route = any(blob[4 + 4 * 44 + (mi * 4 + r) * 8] for r in range(4))
                    self.assertTrue(any_route, f"P{i + 1} mod {mi + 1} has no route")

    def test_encoded_ids_and_presetcheck_invariants(self):
        tables = wp.encode_tables()
        parsed = bank_tool.parse_bank(self.bank_bytes)
        for i, m in enumerate(self.meta):
            p = parsed[i]
            # process sequence permutation of 0..8 (+ identity 9..11 like factory)
            self.assertEqual(p["algor_process_sequence"], list(range(12)))
            self.assertTrue(240 <= p["tap_tempo_ms"] <= 1500)
            self.assertTrue(0 <= p["patch_vol"] <= 255)
            for b, sl in enumerate(m["slots"]):
                enc = p["load_algor_encode"][b]
                default_cat = wp.CAT_INDEX[wp.SLOT_KEYS[b]]
                dec = tables[default_cat].index(enc)
                if sl["remapped"]:
                    # Stock PC-editor fallback = model 0 of the physical slot category
                    self.assertEqual(dec, 0, f"P{i + 1} slot {b} remap fallback")
                else:
                    self.assertEqual(dec, sl["id"], f"P{i + 1} slot {b} decode")
                    self.assertEqual(wp.CAT_INDEX[sl["category"]], default_cat)
                # ext map overrides the model id for the actual category
                self.assertLess(sl["id"], 71 if sl["category"] in ("FX1", "FX2") else 200)
            # QAK target must match live model id after ext-slot override
            model_ids = [s["id"] for s in m["slots"]]
            for q in range(3):
                slot = p["qak_target_mode"][q]
                self.assertLess(slot, 9)
                self.assertEqual(p["qak_target_effect"][q], model_ids[slot])
                self.assertEqual(p["qak_target_para_num"][q], 0)
                self.assertEqual(p["exp_target"][0], 1)
                self.assertEqual(p["exp_target"][1], 1)
                self.assertTrue(all(x == 0xFF for x in p["exp_target_algor_mode"][0]))
                self.assertTrue(all(x == 0xFF for x in p["exp_target_algor_mode"][1]))
            self.assertEqual(p["ctrl_tap_flag"], 0)
            self.assertEqual(p["ctrl_fun"], 0)
            self.assertEqual(p["file_num"], 0)
            # CAB mic type (param 0) constant in every scene, all params valid
            cab_mic = m["slots"][4]["params"][0]
            for sc in m["scenes"]:
                self.assertEqual(sc["params"][4][0], cab_mic)

    def test_global_eq_worship_defaults(self):
        import re
        src = (REPO_ROOT / "MainMCU" / "Audio" / "Algorithm" / "GlobalEQ" /
               "global_eq_parameters.c").read_text(encoding="utf-8")

        def table(name):
            m = re.search(r"const\s+uint16_t\s+" + name + r"\[\]\s*=\s*\{([^}]*)\}", src)
            self.assertIsNotNone(m, name)
            return [int(eval(tok.strip(), {"__builtins__": {}}, {}))
                    for tok in m.group(1).split(",") if tok.strip()]

        mins = table("Global_EQ_Min_Value")
        maxs = table("Global_EQ_Max_Value")
        defs = table("Global_EQ_Def_Value")
        self.assertEqual(defs, [210, 108, 420, 111, 109, 1135, 114, 150])
        for mn, mx, df in zip(mins, maxs, defs):
            self.assertTrue(mn <= df <= mx)
        # decoded meaning: low shelf 110 Hz -4 dB, peak 320 Hz Q1.2 -3 dB,
        # high shelf 4.5 kHz +2 dB, volume 50% (unity)
        low_freq = defs[0] - 100
        low_db = (defs[1] - 100) - 12
        peak_freq = defs[2] - 100
        peak_q = (defs[3] - 100 + 1) / 10.0
        peak_db = (defs[4] - 100) - 12
        hi_disp = defs[5] - 100
        hi_freq = 1000 + (hi_disp - 1000) * 100
        hi_db = (defs[6] - 100) - 12
        vol = (defs[7] - 100) / 100.0
        self.assertEqual((low_freq, low_db), (110, -4))
        self.assertEqual((peak_freq, peak_q, peak_db), (320, 1.2, -3))
        self.assertEqual((hi_freq, hi_db, vol), (4500, 2, 0.5))


if __name__ == "__main__":
    unittest.main()
