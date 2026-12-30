"""Host + static tests for Build 015 (Polytune / YIN tuner on the MainDSP).

The host test compiles the real engine sources (tuner_engine.c, polytune.c, pitch.c,
rfft.c) with a tiny config.h shim and feeds synthetic guitar/bass waveforms in
64-frame stereo blocks, draining the background ring exactly like the 1 ms TMR2 task.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TUNER_DIR = REPO_ROOT / "Components" / "Tuner"
TUNER_DSP_DIR = TUNER_DIR / "dsp"

CONFIG_SHIM = r'''
#ifndef TUNER_TEST_CONFIG_H
#define TUNER_TEST_CONFIG_H
#define MP1000_SECTION_INIT(var, sect) var
#ifndef __ARM_ARCH
static inline void __DMB(void) { __sync_synchronize(); }
#endif
#endif
'''

HARNESS = r'''
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "tuner_engine.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FS 44100.0
#define SCALE (1.0 / 8388608.0)
#define AMP 0.04

typedef struct { double hz; double amp; } partial_t;

static int run_signal(const partial_t *parts, int nparts, double total_s,
                      double delay_s, double sig_s, TunerDspResult_t *last)
{
    double phase[64] = {0};
    long total = (long)(total_s * FS);
    long delay = (long)(delay_s * FS);
    long sig = (long)(sig_s * FS);
    long done = 0;
    int32_t buf[128];
    float scale = (float)SCALE;

    TunerDspSetConfig(1U, 440U);
    while (done < total) {
        long n = 64;
        if (done + n > total) n = total - done;
        for (long i = 0; i < n; i++) {
            double s = 0.0;
            if (done + i >= delay && done + i < delay + sig) {
                for (int p = 0; p < nparts; p++) {
                    s += parts[p].amp * sin(phase[p]);
                    phase[p] += 2.0 * M_PI * parts[p].hz / FS;
                    if (phase[p] > 2.0 * M_PI) phase[p] -= 2.0 * M_PI;
                }
            }
            int32_t iv = (int32_t)((s * AMP) / SCALE);
            if (iv > 8388607) iv = 8388607;
            if (iv < -8388608) iv = -8388608;
            buf[2 * i] = iv;
            buf[2 * i + 1] = iv;
        }
        TunerDspAudio(buf, (uint32_t)n, scale);
        while (TunerDspProcess()) { }
        done += n;
    }
    TunerDspGetResult(last);
    return 0;
}

static int near_int(int v, int expect, int tol)
{
    int d = v - expect;
    if (d < 0) d = -d;
    return d <= tol;
}

int main(void)
{
    TunerDspResult_t r;
    if (sizeof(TunerDspResult_t) != TUNER_DSP_RESULT_BYTES) {
        printf("protocol struct size mismatch: %u\n", (unsigned)sizeof(TunerDspResult_t));
        return 1;
    }
    TunerDspInit();
    TunerDspGetResult(&r);
    if (r.note != 0xFFU || r.valid != 0U) {
        printf("init result not cleared\n");
        return 2;
    }

    /* A4 = 440 Hz -> note A (9), octave 4. */
    {
        partial_t a4[] = {{440.0, 1.0}, {880.0, 0.4}, {1320.0, 0.2}};
        run_signal(a4, 3, 0.8, 0.1, 0.7, &r);
        if (!r.valid || r.note != 9U || r.octave != 4 || !near_int(r.cents, 0, 3) || r.strummed) {
            printf("A4 failed: valid=%u note=%u oct=%d cents=%d strum=%u\n",
                   r.valid, r.note, r.octave, r.cents, r.strummed);
            return 3;
        }
    }

    /* Open low E2 (82.4 Hz) uses the short YIN range. */
    {
        partial_t e2[] = {{82.4069, 1.0}, {164.8138, 0.5}, {247.22, 0.25}};
        run_signal(e2, 3, 0.8, 0.1, 0.7, &r);
        if (!r.valid || r.note != 4U || r.octave != 2 || !near_int(r.cents, 0, 4) || r.strummed) {
            printf("E2 failed: valid=%u note=%u oct=%d cents=%d strum=%u\n",
                   r.valid, r.note, r.octave, r.cents, r.strummed);
            return 4;
        }
    }

    /* B0 (30.87 Hz, five-string bass low B) needs the long 11.025 kHz YIN path. */
    {
        partial_t b0[] = {{30.8677, 1.0}, {61.735, 0.5}, {92.603, 0.3}};
        run_signal(b0, 3, 0.9, 0.1, 0.8, &r);
        if (!r.valid || r.note != 11U || r.octave != 0 || !near_int(r.cents, 0, 5) || r.strummed) {
            printf("B0 failed: valid=%u note=%u oct=%d cents=%d strum=%u\n",
                   r.valid, r.note, r.octave, r.cents, r.strummed);
            return 5;
        }
    }

    /* Six-string strum: E2 A2 D3 G3 B3 E4 with known detunes; second partial
     * (0.6) drives the Polytune six-string view. */
    {
        static const double cents[6] = {-12.0, 3.0, 18.0, -7.0, 25.0, -20.0};
        static const double nom[6] = {82.4069, 110.0, 146.8324, 195.9977, 246.9417, 329.6276};
        partial_t strum[12];
        for (int i = 0; i < 6; i++) {
            double f = nom[i] * pow(2.0, cents[i] / 1200.0);
            strum[2 * i] = (partial_t){f, 1.0};
            strum[2 * i + 1] = (partial_t){2.0 * f, 0.6};
        }
        run_signal(strum, 12, 1.8, 0.1, 1.6, &r);
        if (!r.strummed) {
            printf("STRUM view not entered\n");
            return 6;
        }
        for (int i = 0; i < 6; i++) {
            if (!r.str_valid[i] || !near_int(r.str_cents[i], (int)cents[i], 5)) {
                printf("STRUM string %d failed: valid=%u cents=%d expect=%d\n",
                       i, r.str_valid[i], r.str_cents[i], (int)cents[i]);
                return 7;
            }
        }
    }

    /* Disable publishes an invalid/empty result. */
    TunerDspSetConfig(0U, 0U);
    (void)TunerDspProcess();
    TunerDspGetResult(&r);
    if (r.valid || r.strummed || r.note != 0xFFU) {
        printf("disable did not clear result: valid=%u strum=%u note=%u\n",
               r.valid, r.strummed, r.note);
        return 8;
    }

    printf("TUNER_POLYTUNE_OK\n");
    return 0;
}
'''


class TestTunerPolytune(unittest.TestCase):
    def test_engine_host(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if cc is None:
            self.skipTest("No host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tmpd = Path(tmp)
            (tmpd / "config.h").write_text(CONFIG_SHIM, encoding="utf-8")
            src = tmpd / "harness.c"
            exe = tmpd / "harness"
            src.write_text(HARNESS, encoding="utf-8")
            sources = [
                TUNER_DSP_DIR / "tuner_engine.c",
                TUNER_DSP_DIR / "polytune.c",
                TUNER_DSP_DIR / "pitch.c",
                TUNER_DSP_DIR / "rfft.c",
            ]
            cmd = [
                cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                f"-I{tmpd}", f"-I{TUNER_DIR}", f"-I{TUNER_DSP_DIR}",
                str(src), *[str(p) for p in sources], "-lm", "-o", str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, check=False)
            self.assertEqual(res.returncode, 0, f"Compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, check=False)
            self.assertEqual(run.returncode, 0, f"Engine test failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("TUNER_POLYTUNE_OK", run.stdout)

    def test_protocol_and_architecture_guards(self):
        proto = (TUNER_DIR / "tuner_dsp_protocol.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn("TUNER_DSP_STRINGS      6U", proto)
        self.assertIn("TUNER_DSP_RESULT_BYTES 17U", proto)
        self.assertIn("TunerDspPackResult", proto)
        self.assertIn("TunerDspUnpackResult", proto)

        dsp_h = (REPO_ROOT / "MainDSP" / "Audio" / "app.h").read_text(encoding="utf-8", errors="replace")
        mcu_c = (REPO_ROOT / "MainMCU" / "Audio" / "dsp_realtime_control.c").read_text(encoding="utf-8", errors="replace")
        for text, label in ((dsp_h, "DSP app.h"), (mcu_c, "MCU dsp_realtime_control.c")):
            self.assertRegex(text, r"ADDR_TUNER_CONFIG\s*=\s*0x30010064", label)
            self.assertRegex(text, r"ADDR_GET_TUNER\s*=\s*0x30010065", label)

        dsp_msg = (REPO_ROOT / "MainDSP" / "Audio" / "app_msg_process.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("case ADDR_GET_TUNER", dsp_msg)
        self.assertIn("case ADDR_TUNER_CONFIG", dsp_msg)
        self.assertIn("TunerDspGetResult", dsp_msg)
        self.assertIn("TunerDspSetConfig", dsp_msg)

        dsp_audio = (REPO_ROOT / "MainDSP" / "Audio" / "app_audio_process.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("TunerDspAudio((const int32_t *)intput_audio_buff", dsp_audio)

        dsp_time = (REPO_ROOT / "MainDSP" / "Core" / "time.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("void TMR2_IRQHandler(void)", dsp_time)
        self.assertIn("TunerDspProcess()", dsp_time)
        self.assertIn("NVIC_SetPriority(TMR2_IRQn, 7)", dsp_time)
        self.assertIn("CLOCK_EnableClock(kCLOCK_Timer2)", dsp_time)

        dsp_main = (REPO_ROOT / "MainDSP" / "Core" / "main.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("Timer2TaskInit(1000)", dsp_main)

        poly = (TUNER_DSP_DIR / "polytune.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("float *x = p->fx, *X = p->fX, *P = p->fP;", poly)
        self.assertIn("memcpy(p->prev[t], X, sizeof(p->fX));", poly)
        self.assertNotIn("float x[POLYTUNE_N]", poly)
        self.assertNotIn("sizeof X", poly)

        engine = (TUNER_DSP_DIR / "tuner_engine.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn('MP1000_SECTION_INIT(static TunerDspState_t s_tuner, "TUNER_WORK_SDRAM")', engine)
        self.assertIn("TunerDspSetConfig", engine)
        self.assertIn("TunerDspAudio", engine)
        self.assertIn("TunerDspProcess", engine)
        self.assertIn("TUNER_RING_SIZE  2048U", engine)

        # MCU client + UI contracts.
        client = (REPO_ROOT / "MainMCU" / "Audio" / "tuner_dsp.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("ADSP_SetTunerConfig", client)
        self.assertIn("ADSP_GetTunerResult", client)
        self.assertIn("TUNER_CLIENT_POLL_MS 50U", client)

        mcu_time = (REPO_ROOT / "MainMCU" / "Core" / "time.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("TunerClientIsActive()", mcu_time)
        self.assertIn("if(!TunerClientIsActive())", mcu_time)

        screen = (REPO_ROOT / "MainMCU" / "GUI" / "Screens" / "tuner_screen.c").read_text(encoding="utf-8", errors="replace")
        self.assertIn("TunerClientStart(", screen)
        self.assertIn("TunerClientStop()", screen)
        self.assertIn("TunerClientTakeResult(", screen)
        self.assertIn('"E2", "A2", "D3", "G3", "B3", "E4"', screen)
        self.assertIn("STR_IN_TUNE_CENTS 3", screen)
        self.assertIn("STR_OUT_TUNE_CENTS 6", screen)
        self.assertIn("s_strum_mode", screen)

        mcu_cfg = (REPO_ROOT / "MainMCU" / "Config" / "config.h").read_text(encoding="utf-8", errors="replace")
        self.assertIn('DISPLAY_VERSIONS "V2.2 Ampero+ ChampsLab B017"', mcu_cfg)

        dsp_proj = (REPO_ROOT / "MainDSP" / "Project" / "MainDSP.uvprojx").read_text(encoding="utf-8", errors="replace")
        for name in ("tuner_engine.c", "polytune.c", "pitch.c", "rfft.c"):
            self.assertIn(name, dsp_proj)
        mcu_proj = (REPO_ROOT / "MainMCU" / "Project" / "MainMCU.uvprojx").read_text(encoding="utf-8", errors="replace")
        self.assertIn("tuner_dsp.c", mcu_proj)

        ld = (REPO_ROOT / "MainDSP" / "Project" / "Memory" / "MIMXRT1052xxxxx_sdram_MP1000.ld.S").read_text(
            encoding="utf-8", errors="replace"
        )
        self.assertIn("TUNER_WORK_SDRAM", ld)


if __name__ == "__main__":
    unittest.main()
