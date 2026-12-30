"""Host test: optimized native Detune matches the decompiled stock Detune and registry override."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
EFFECTS_DIR = REPO_ROOT / "Components" / "Effects"

C_HARNESS = r'''
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void Detune_init(uint16_t *knob, uint16_t *tapTempo);
extern void Detune_process(float *data, uint16_t frameSize, uint16_t *knob,
                           uint8_t *bypassType, uint8_t *moduleSwitch,
                           uint16_t *tapTempo, uint16_t *extParam);
#include "Custom/detune.h"

int main(void)
{
    static uint8_t state[256] __attribute__((aligned(8)));
    static uint8_t sdram[DETUNE_NATIVE_SDRAM_BYTES] __attribute__((aligned(8)));
    enum { N = 64 };
    float ref[N * 2], nat[N * 2];
    uint16_t knob[4] = { 75, 50, 50, 0 };
    uint16_t tap = 500;
    uint8_t byp = 0, sw = 1;
    uint16_t ext[4] = { 0, 0, 0, 0 };
    double maxdiff = 0.0, peak = 0.0;
    int b, i;

    if (sizeof(DetuneNativeState_t) > 256U) {
        printf("state too big\n");
        return 3;
    }
    Detune_init(knob, &tap);
    detune_native_init(state, sdram, sizeof(sdram), knob, &tap);
    for (b = 0; b < 600; b++) {
        if (b == 200) { knob[0] = 120; knob[1] = 100; knob[2] = 80; }
        if (b == 350) { knob[0] = 20; knob[1] = 40; knob[2] = 100; }
        if (b == 450) { sw = 0; }
        if (b == 480) { sw = 1; knob[0] = 128; knob[1] = 128; knob[2] = 128; }
        for (i = 0; i < N; i++) {
            double ph = (double)(b * N + i) * 2.0 * 3.141592653589793 * 220.0 / 44100.0;
            float x = (float)(0.3 * sin(ph) + 0.1 * sin(3.7 * ph));
            ref[2 * i] = nat[2 * i] = x;
            ref[2 * i + 1] = nat[2 * i + 1] = x * 0.7f;
        }
        Detune_process(ref, (uint16_t)(N * 2), knob, &byp, &sw, &tap, ext);
        detune_native_process(state, nat, (uint16_t)(N * 2), knob, &byp, &sw, &tap, ext);
        for (i = 0; i < N * 2; i++) {
            double d;
            if (!isfinite(nat[i])) {
                printf("NON-FINITE block %d sample %d\n", b, i);
                return 4;
            }
            d = fabs((double)ref[i] - (double)nat[i]);
            if (d > maxdiff) maxdiff = d;
            if (fabs((double)ref[i]) > peak) peak = fabs((double)ref[i]);
        }
    }
    printf("DETUNE_OK maxdiff=%.6g peak=%.6g\n", maxdiff, peak);
    if (!(peak > 0.01) || !(maxdiff < 2e-3)) {
        printf("detune mismatch maxdiff=%g peak=%g\n", maxdiff, peak);
        return 5;
    }
    return 0;
}
'''


class TestDetuneNative(unittest.TestCase):
    def test_detune_native_matches_decompiled(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            self.skipTest("No host C compiler available")
        with tempfile.TemporaryDirectory() as tmpdir:
            tmp = Path(tmpdir)
            src = tmp / "test_detune.c"
            exe = tmp / "test_detune"
            src.write_text(C_HARNESS, encoding="utf-8")
            cmd = [
                cc, "-O2", "-std=c99", "-Wall", "-Wextra",
                f"-I{EFFECTS_DIR}",
                str(src),
                str(EFFECTS_DIR / "Decompiled" / "FX3_MOD" / "Detune.c"),
                str(EFFECTS_DIR / "Custom" / "detune_native.c"),
                "-lm", "-o", str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, check=False)
            self.assertEqual(res.returncode, 0, f"Compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, check=False)
            self.assertEqual(run.returncode, 0, f"Run failed:\n{run.stderr}\n{run.stdout}")
            self.assertIn("DETUNE_OK", run.stdout)

    def test_detune_registry_override_and_metadata(self):
        ext = (EFFECTS_DIR / "ext_slots.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("#define FX1_LEGACY_DETUNE_ID 41U", ext)
        self.assertIn("#define FX2_LEGACY_DETUNE_ID 41U", ext)
        self.assertIn("#define FX3_LEGACY_DETUNE_ID 4U", ext)
        reg = (EFFECTS_DIR / "NativeFX" / "native_fx_registry.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("FX1_LEGACY_DETUNE_ID", reg)
        self.assertIn("FX2_LEGACY_DETUNE_ID", reg)
        self.assertIn("FX3_LEGACY_DETUNE_ID", reg)
        self.assertGreaterEqual(reg.count("detune_native_init, detune_native_process"), 3)


if __name__ == "__main__":
    unittest.main()
