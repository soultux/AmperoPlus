"""Host tests for Components/Effects/champs_settings.h (Build 007 A3)."""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
EFFECTS_DIR = REPO_ROOT / "Components" / "Effects"
FLASH_CFG = REPO_ROOT / "MainMCU" / "Config" / "FlashSpaceConfig.h"

C_HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include "champs_settings.h"

int main(void)
{
    ChampsSettings_t s;
    ChampsSettings_t copy;

    if (sizeof(ChampsSettings_t) != 16U) return 1;

    ChampsSettingsSetDefaults(&s);
    if (s.magic != CHAMPS_SETTINGS_MAGIC) return 2;
    if (s.version != CHAMPS_SETTINGS_VERSION) return 3;
    if (s.tap_mode != CHAMPS_TAP_MODE_PRESET) return 4;
    if (s.global_tap_ms != CHAMPS_TAP_DEFAULT_MS) return 5;
    if (!ChampsSettingsIsValid(&s)) return 6;

    /* Global mode round trip */
    s.tap_mode = CHAMPS_TAP_MODE_GLOBAL;
    s.global_tap_ms = 750U;
    ChampsSettingsRefreshCrc(&s);
    if (!ChampsSettingsIsValid(&s)) return 7;

    /* CRC mismatch rejected */
    copy = s;
    copy.global_tap_ms = 751U;
    if (ChampsSettingsIsValid(&copy)) return 8;

    /* Bad magic / version rejected (CRC valid over the corrupted header) */
    copy = s; copy.magic ^= 1U; copy.crc16 = ChampsSettingsComputeCrc16(&copy);
    if (ChampsSettingsIsValid(&copy)) return 9;
    copy = s; copy.version = 2U; copy.crc16 = ChampsSettingsComputeCrc16(&copy);
    if (ChampsSettingsIsValid(&copy)) return 10;

    /* Out-of-range tap_mode and tap_ms rejected even with valid CRC */
    copy = s; copy.tap_mode = 2U; ChampsSettingsRefreshCrc(&copy);
    if (ChampsSettingsIsValid(&copy)) return 11;
    copy = s; copy.global_tap_ms = 239U; ChampsSettingsRefreshCrc(&copy);
    if (ChampsSettingsIsValid(&copy)) return 12;
    copy = s; copy.global_tap_ms = 1501U; ChampsSettingsRefreshCrc(&copy);
    if (ChampsSettingsIsValid(&copy)) return 13;
    copy = s; copy.global_tap_ms = 240U; ChampsSettingsRefreshCrc(&copy);
    if (!ChampsSettingsIsValid(&copy)) return 14;
    copy = s; copy.global_tap_ms = 1500U; ChampsSettingsRefreshCrc(&copy);
    if (!ChampsSettingsIsValid(&copy)) return 15;

    printf("CHAMPS_SETTINGS_OK\n");
    return 0;
}
'''


class TestChampsSettings(unittest.TestCase):
    def test_settings_model(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if cc is None:
            self.skipTest("No host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tmpd = Path(tmp)
            src = tmpd / "t.c"
            exe = tmpd / "t"
            src.write_text(C_HARNESS, encoding="utf-8")
            res = subprocess.run(
                [cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                 f"-I{EFFECTS_DIR}", str(src), "-o", str(exe)],
                capture_output=True, text=True,
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"rc={run.returncode} out={run.stdout} err={run.stderr}")
            self.assertIn("CHAMPS_SETTINGS_OK", run.stdout)

    def test_flash_sector_placement_guards(self):
        text = FLASH_CFG.read_text(encoding="utf-8", errors="replace")
        self.assertIn("FLASH_CHAMPS_SETTINGS_START_ADDER", text)
        self.assertIn("FLASH_CHAMPS_SETTINGS_SIZE", text)
        self.assertIn("Champs settings address must be 4K aligned", text)
        self.assertIn("Champs settings sector must stay inside FLASH_RSER_BANK_DATA", text)
        # Dedicated sector must come after the extended slot region
        m = re.search(r"#define\s+FLASH_CHAMPS_SETTINGS_START_ADDER\s+\(FLASH_USER_EXT_SLOTS_START_ADDER\+FLASH_USER_EXT_SLOTS_SIZE\)", text)
        self.assertIsNotNone(m)


if __name__ == "__main__":
    unittest.main()
