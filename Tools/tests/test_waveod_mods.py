"""Host tests for Build 013 portable DSP code ported from waveod (MIT):
- circuit-model drives (Green Drive / Dark Muff Lite / Treble Boost / Rodent Dist / Round Fuzz)
- modulators engine (LFO / ENV / SEQ / ADSR + PICK trigger + additive routes).
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
EFFECTS_DIR = REPO_ROOT / "Components" / "Effects"
WAVEOD_DIR = EFFECTS_DIR / "Custom" / "waveod"

MORNING_HARNESS = r'''
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "Custom/waveod/waveod_drive.h"

static unsigned char state[32768] __attribute__((aligned(8)));
static unsigned char workmem[16384] __attribute__((aligned(8)));
static float buf[128];

int main(void)
{
    uint16_t k[4] = { 128, 128, 128, 0 };
    uint16_t tap = 500;
    uint8_t on = 1, byp = 0;
    int b, i;
    double rms = 0.0, peak = 0.0;
    if (sizeof(WaveodMorningState_t) > 16U * 1024U || sizeof(dk_work) > 8192U) {
        printf("state too large\n");
        return 1;
    }
    memset(state, 0, sizeof(state));
    memset(workmem, 0, sizeof(workmem));
    waveod_morning_init(state, workmem, sizeof(workmem), k, &tap);
    for (b = 0; b < 300; b++) {
        if (b == 100) { k[3] = 1; for (i = 0; i < 6; i++) waveod_morning_poll(state, k, &tap); }
        if (b == 180) { k[0] = 200; k[1] = 220; for (i = 0; i < 6; i++) waveod_morning_poll(state, k, &tap); }
        for (i = 0; i < 64; i++) {
            double ph = (double)(b * 64 + i) * 2.0 * 3.141592653589793 * 220.0 / 44100.0;
            float x = (float)(0.35 * sin(ph));
            buf[2 * i] = x;
            buf[2 * i + 1] = x;
        }
        waveod_morning_process(state, buf, 128, k, &byp, &on, &tap, NULL);
        for (i = 0; i < 128; i++) {
            double v = buf[i];
            if (!isfinite(v)) {
                printf("NON-FINITE block %d sample %d\n", b, i);
                return 1;
            }
            if (b >= 250) {
                rms += v * v;
                if (fabs(v) > peak) peak = fabs(v);
            }
        }
    }
    rms = sqrt(rms / (50.0 * 128.0));
    if (!(rms > 0.001) || !(peak < 4.0)) {
        printf("bad output rms=%g peak=%g\n", rms, peak);
        return 1;
    }
    printf("MORNING_OK rms=%g peak=%g\n", rms, peak);
    return 0;
}
'''

DRIVE_HARNESS = r'''
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "Custom/waveod/waveod_drive.h"

static int run_one(const char *name,
                   void (*init)(void *, void *, uint32_t, volatile uint16_t *, uint16_t *),
                   void (*process)(void *, float *, uint16_t, volatile uint16_t *, uint8_t *, uint8_t *, uint16_t *, uint16_t *),
                   void (*poll)(void *, volatile uint16_t *, uint16_t *),
                   unsigned state_bytes, uint16_t *kv)
{
    static uint8_t state[20000] __attribute__((aligned(8)));
    static dk_work work;
    uint16_t tap = 500;
    uint8_t on = 1, byp = 0;
    float buf[128];
    int i, b;
    double sum_tail = 0.0, sum_all = 0.0;
    memset(state, 0, state_bytes);
    memset(&work, 0, sizeof(work));
    init(state, &work, sizeof(work), kv, &tap);
    for (b = 0; b < 220; b++) {
        if (b == 100) {
            uint16_t old = kv[0];
            kv[0] = (uint16_t)((old + 40) % 256);
            for (i = 0; i < 5; i++) poll(state, kv, &tap);
        }
        for (i = 0; i < 64; i++) {
            double ph = (double)(b * 64 + i) * 2.0 * 3.141592653589793 * 220.0 / 44100.0;
            float x = (float)(0.3 * sin(ph));
            buf[2 * i] = x;
            buf[2 * i + 1] = x;
        }
        process(state, buf, 128, kv, &byp, &on, &tap, NULL);
        for (i = 0; i < 128; i++) {
            double v;
            if (!isfinite(buf[i])) {
                printf("%s: NON-FINITE block %d\n", name, b);
                return 1;
            }
            v = (double)buf[i];
            sum_all += v * v;
            if (b >= 200) sum_tail += v * v;
        }
    }
    if (!(sum_all > 1e-8) || !(sum_tail > 1e-10)) {
        printf("%s: silent or collapsed output (all=%g tail=%g)\n", name, sum_all, sum_tail);
        return 1;
    }
    printf("%s: rms=%g tail_rms=%g\n", name, sqrt(sum_all / (220.0 * 128.0)), sqrt(sum_tail / (20.0 * 128.0)));
    return 0;
}

int main(void)
{
    uint16_t k1[6] = {128, 128, 128, 0, 0, 0};
    uint16_t k2[6] = {179, 102, 128, 0, 0, 0};
    uint16_t k3[6] = {179, 0, 0, 0, 0, 0};
    uint16_t k4[6] = {128, 77, 128, 0, 0, 0};
    uint16_t k5[6] = {255, 128, 0, 0, 0, 0};
    int rc = 0;
    rc |= run_one("green", waveod_green_init, waveod_green_process, waveod_green_poll, (unsigned)sizeof(WaveodGreenState_t), k1);
    rc |= run_one("muff", waveod_muff_init, waveod_muff_process, waveod_muff_poll, (unsigned)sizeof(WaveodMuffState_t), k2);
    rc |= run_one("treble", waveod_treble_init, waveod_treble_process, waveod_treble_poll, (unsigned)sizeof(WaveodTrebleState_t), k3);
    rc |= run_one("rodent", waveod_rodent_init, waveod_rodent_process, waveod_rodent_poll, (unsigned)sizeof(WaveodRodentState_t), k4);
    rc |= run_one("fuzz", waveod_fuzz_init, waveod_fuzz_process, waveod_fuzz_poll, (unsigned)sizeof(WaveodFuzzState_t), k5);
    if (sizeof(WaveodGreenState_t) > 16U * 1024U) { printf("green state too big\n"); rc = 1; }
    if (sizeof(WaveodMuffState_t) > 16U * 1024U) { printf("muff state too big\n"); rc = 1; }
    if (sizeof(WaveodRodentState_t) > 16U * 1024U) { printf("rodent state too big\n"); rc = 1; }
    if (rc == 0) printf("WAVEOD_DRIVES_OK\n");
    return rc;
}
'''

MOD_ENGINE_HARNESS = r'''
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "modulators.h"

static void set_route(ModDspConfig_t *cfg, int k, int mod, int slot, int param, int span, int maxv)
{
    cfg->route[k].enabled = 1U;
    cfg->route[k].mod = (uint8_t)mod;
    cfg->route[k].slot = (uint8_t)slot;
    cfg->route[k].param = (uint8_t)param;
    cfg->route[k].span = (uint16_t)span;
    cfg->route[k].max = (uint16_t)maxv;
}

static void fill_tone(float *audio, int frames, int block, float amp)
{
    int i;
    for (i = 0; i < frames; i++) {
        float s = amp * sinf((float)(block * frames + i) * 0.11f);
        audio[2 * i] = s;
        audio[2 * i + 1] = s;
    }
}

int main(void)
{
    PresetModulators_t pm;
    ModDspConfig_t cfg;
    uint16_t params[MOD_BLOCK_COUNT][MOD_PARAMS_PER_BLOCK];
    float audio[128];
    int t;

    ModulatorsInitDefault(&pm);
    assert(ModulatorsIsValid(&pm) == 1U);
    assert(sizeof(PresetModulators_t) == 312U);
    assert(sizeof(ModDspConfig_t) == 304U);
    pm.mod[0].type = MOD_TYPE_LFO;
    pm.route[0].enabled = 1U;
    pm.route[0].slot = 2U;
    pm.route[0].param = 0U;
    pm.route[0].depth = 50U;
    ModulatorsRefreshCrc(&pm);
    assert(ModulatorsIsValid(&pm) == 1U);
    pm.crc16 ^= 1U;
    assert(ModulatorsIsValid(&pm) == 0U);

    /* LFO sweep: 10 Hz, base 10, max 255, span 127 -> reaches >110 and returns near base */
    ModEngineReset();
    memset(&cfg, 0, sizeof(cfg));
    cfg.mod[0].type = MOD_TYPE_LFO;
    cfg.mod[0].shape = MOD_SHAPE_SINE;
    cfg.mod[0].rate = 1000U;
    set_route(&cfg, 0, 0, 0, 0, 127, 255);
    ModEngineSetConfig(&cfg, 1U);
    {
        uint16_t lo = 65535U, hi = 0U;
        for (t = 0; t < 120; t++) {
            unsigned i, j;
            for (i = 0; i < MOD_BLOCK_COUNT; i++)
                for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 10U;
            fill_tone(audio, 64, t, 0.1f);
            ModEngineRun(audio, 128U, 500U, params);
            assert(params[0][0] >= 10U && params[0][0] <= 137U);
            if (params[0][0] < lo) lo = params[0][0];
            if (params[0][0] > hi) hi = params[0][0];
        }
        assert(lo < 20U);
        assert(hi > 110U);
    }

    /* Two routes on the same param add up and clamp at max */
    memset(&cfg, 0, sizeof(cfg));
    cfg.mod[0].type = MOD_TYPE_LFO;
    cfg.mod[0].shape = MOD_SHAPE_SQUARE;
    cfg.mod[0].rate = 1000U;
    cfg.mod[1].type = MOD_TYPE_LFO;
    cfg.mod[1].shape = MOD_SHAPE_SQUARE;
    cfg.mod[1].rate = 1000U;
    set_route(&cfg, 0, 0, 0, 0, 200, 255);
    set_route(&cfg, 1, 1, 0, 0, 200, 255);
    ModEngineSetConfig(&cfg, 1U);
    {
        unsigned i, j;
        for (i = 0; i < MOD_BLOCK_COUNT; i++)
            for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 50U;
        fill_tone(audio, 64, 0, 0.0f);
        for (t = 0; t < 200; t++) {
            for (i = 0; i < MOD_BLOCK_COUNT; i++)
                for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 50U;
            ModEngineRun(audio, 128U, 500U, params);
            assert(params[0][0] >= 50U && params[0][0] <= 255U);
            if (params[0][0] == 255U) break;
        }
        assert(params[0][0] == 255U);
    }

    /* ENV follows loud input up and quiet input down */
    memset(&cfg, 0, sizeof(cfg));
    cfg.mod[0].type = MOD_TYPE_ENV;
    cfg.mod[0].sens = 20U; /* 0 dB */
    cfg.mod[0].attack = 5U;
    cfg.mod[0].release = 50U;
    set_route(&cfg, 0, 0, 1, 2, 255, 255);
    ModEngineSetConfig(&cfg, 1U);
    {
        unsigned i, j;
        uint16_t hot = 0U, cold = 0U;
        for (t = 0; t < 60; t++) {
            for (i = 0; i < MOD_BLOCK_COUNT; i++)
                for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 0U;
            fill_tone(audio, 64, t, (t < 30) ? 0.5f : 0.0f);
            ModEngineRun(audio, 128U, 500U, params);
        }
        for (i = 0; i < 1U; i++) { }
        hot = params[1][2];
        for (t = 0; t < 300; t++) {
            for (i = 0; i < MOD_BLOCK_COUNT; i++)
                for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 0U;
            fill_tone(audio, 64, t, 0.0f);
            ModEngineRun(audio, 128U, 500U, params);
        }
        cold = params[1][2];
        assert(cold < hot);
        assert(cold == 0U);
    }

    /* ADSR pick trigger: a guitar burst fires the one-shot */
    memset(&cfg, 0, sizeof(cfg));
    cfg.mod[0].type = MOD_TYPE_ADSR;
    cfg.mod[0].trig = MOD_TRIG_PICK;
    cfg.mod[0].attack = 5U;
    cfg.mod[0].decay = 30U;
    cfg.mod[0].sustain = 50U;
    cfg.mod[0].release = 50U;
    cfg.mod[0].hold = 30U;
    cfg.mod[0].thresh = 30U; /* -30 dB */
    set_route(&cfg, 0, 0, 2, 0, 255, 255);
    ModEngineSetConfig(&cfg, 1U);
    {
        unsigned i, j;
        int peak_seen = 0, rest_seen = 0;
        for (t = 0; t < 400; t++) {
            for (i = 0; i < MOD_BLOCK_COUNT; i++)
                for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 0U;
            if (t >= 5 && t < 7) fill_tone(audio, 64, t, 0.6f);
            else fill_tone(audio, 64, t, 0.0f);
            ModEngineRun(audio, 128U, 500U, params);
            if (params[2][0] > 80U) peak_seen = 1;
            if ((t > 300) && (params[2][0] == 0U)) rest_seen = 1;
        }
        assert(peak_seen == 1);
        assert(rest_seen == 1);
    }

    /* ADSR tap trigger via ModEngineTrigger */
    memset(&cfg, 0, sizeof(cfg));
    cfg.mod[0].type = MOD_TYPE_ADSR;
    cfg.mod[0].trig = MOD_TRIG_SHOT;
    cfg.mod[0].attack = 5U;
    cfg.mod[0].decay = 20U;
    cfg.mod[0].sustain = 70U;
    cfg.mod[0].release = 40U;
    cfg.mod[0].hold = 20U;
    set_route(&cfg, 0, 0, 3, 0, 255, 255);
    ModEngineSetConfig(&cfg, 1U);
    {
        unsigned i, j;
        int seen = 0;
        ModEngineTrigger(0U, MOD_ACTION_TAP);
        for (t = 0; t < 40; t++) {
            for (i = 0; i < MOD_BLOCK_COUNT; i++)
                for (j = 0; j < MOD_PARAMS_PER_BLOCK; j++) params[i][j] = 0U;
            fill_tone(audio, 64, t, 0.0f);
            ModEngineRun(audio, 128U, 500U, params);
            if (params[3][0] > 100U) seen = 1;
        }
        assert(seen == 1);
    }

    printf("MOD_ENGINE_OK\n");
    return 0;
}
'''


def _c_array_items(text, name):
    m = re.search(r"\b" + re.escape(name) + r"\s*\[[^\]]*\]\s*=\s*\{(.*?)\n\};", text, re.S)
    if not m:
        raise AssertionError(f"array {name} not found")
    body = re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S)
    return [x.strip() for x in body.split(",") if x.strip()]


class TestWaveodPorts(unittest.TestCase):
    def test_fx_metadata_tables_aligned_with_enum(self):
        """Build 013 fix: inserting the waveod drives must APPEND to every metadata table
        (names, counts, defaults, SyncTab/Max); otherwise selecting TS808 indexes past
        SyncTab/Max tables in JudgeSyncProc() and hard-faults the MCU."""
        root = REPO_ROOT
        audio_dir = root / "MainMCU" / "Audio"
        waveod = ["Waveod_TS808", "Waveod_Muff", "Waveod_Treble", "Waveod_Rat", "Waveod_Fuzz", "Waveod_Morning"]

        for fn, prefix, count in (
            ("fx1_parameters.c", "FX1", 73),
            ("fx2_parameters.c", "FX2", 73),
            ("fx3_mod_parameters.c", "FX3_MOD", 41),
        ):
            text = (audio_dir / fn).read_text(encoding="utf-8", errors="replace")
            names = _c_array_items(text, f"{prefix}_AlgorParaName")
            nums = _c_array_items(text, f"{prefix}_AlgorParaNum")
            self.assertEqual(len(names), count, f"{prefix}_AlgorParaName length")
            self.assertEqual(len(nums), count, f"{prefix}_AlgorParaNum length")
            base = count - 6
            name_suffix = "ParaName" if prefix == "FX3_MOD" else "Name"
            for k, w in enumerate(waveod):
                self.assertEqual(names[base + k], f"{prefix}_{w}_{name_suffix}")
                self.assertEqual(nums[base + k], f"{prefix}_GET_PARA_NUM({prefix}_{w}_{name_suffix})")
            if prefix != "FX3_MOD":
                self.assertEqual(names[count - 7], f"{prefix}_Z_RackComp_Name")
            else:
                self.assertEqual(names[count - 7], "FX3_MOD_Z_Vibrato_ParaName")

        defaults = (audio_dir / "effect_parameter_defaults.c").read_text(encoding="utf-8", errors="replace")
        for arr, count in (("FX1_ParaDefaultValue", 73), ("FX2_ParaDefaultValue", 73), ("FX3_ParaDefaultValue", 41)):
            items = _c_array_items(defaults, arr)
            self.assertEqual(len(items), count, f"{arr} length")
            self.assertEqual(items[count - 6], f"{arr[:-len('ParaDefaultValue')]}Waveod_TS808_ParaDefaultValue")
        self.assertEqual(_c_array_items(defaults, "FX1_ParaDefaultValue")[66], "FX1_Z_RackComp_ParaDefaultValue")
        self.assertEqual(_c_array_items(defaults, "FX2_ParaDefaultValue")[66], "FX2_Z_RackComp_ParaDefaultValue")
        self.assertEqual(_c_array_items(defaults, "FX3_ParaDefaultValue")[34], "FX3_Z_Vibrato_ParaDefaultValue")

        sync = (audio_dir / "SyncTab.c").read_text(encoding="utf-8", errors="replace")
        for prefix, count in (("FX1", 73), ("FX2", 73), ("FX3", 41)):
            st = _c_array_items(sync, f"{prefix}_SyncTab")
            mx = _c_array_items(sync, f"{prefix}_Max")
            self.assertEqual(len(st), count, f"{prefix}_SyncTab length")
            self.assertEqual(len(mx), count, f"{prefix}_Max length")
            for k in range(6):
                self.assertTrue(st[count - 6 + k].startswith(f"{prefix}_Waveod_"), st[count - 6 + k])
                self.assertTrue(mx[count - 6 + k].startswith(f"{prefix}_Waveod_"), mx[count - 6 + k])
        self.assertEqual(_c_array_items(sync, "FX1_SyncTab")[66], "FX1_Z_RackComp_SyncTab")
        self.assertEqual(_c_array_items(sync, "FX2_SyncTab")[66], "FX2_Z_RackComp_SyncTab")
        self.assertEqual(_c_array_items(sync, "FX3_SyncTab")[34], "FX3_Z_Vibrato")

    def _compile_and_run(self, name, harness_text, extra_sources):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("No host C compiler available")
        with tempfile.TemporaryDirectory() as tmpdir:
            src = Path(tmpdir) / f"{name}.c"
            exe = Path(tmpdir) / name
            src.write_text(harness_text, encoding="utf-8")
            cmd = [cc, "-O2", "-std=c99", "-Wall", "-Wextra", "-Werror",
                   f"-I{EFFECTS_DIR}", str(src)] + [str(s) for s in extra_sources] + ["-lm", "-o", str(exe)]
            res = subprocess.run(cmd, capture_output=True, text=True, check=False)
            self.assertEqual(res.returncode, 0, f"Compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, check=False)
            self.assertEqual(run.returncode, 0, f"Run failed:\n{run.stderr}\n{run.stdout}")
            return run.stdout

    def test_waveod_circuit_drives(self):
        srcs = [WAVEOD_DIR / n for n in (
            "green_drive.c", "dark_muff_lite.c", "treble_boost.c", "rodent_dist.c", "round_fuzz.c")]
        out = self._compile_and_run("waveod_drives_test", DRIVE_HARNESS, srcs)
        self.assertIn("WAVEOD_DRIVES_OK", out)

    def test_morning_glory_drive(self):
        out = self._compile_and_run("morning_glory_test", MORNING_HARNESS,
                                    [WAVEOD_DIR / "morning_glory.c"])
        self.assertIn("MORNING_OK", out)

    def test_modulators_engine(self):
        out = self._compile_and_run("modulators_engine_test", MOD_ENGINE_HARNESS,
                                    [EFFECTS_DIR / "modulators_engine.c"])
        self.assertIn("MOD_ENGINE_OK", out)


if __name__ == "__main__":
    unittest.main()
