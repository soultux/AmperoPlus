"""Host test for the CAB IR partitioned convolution (Components/Effects/cabinet_ir.c).

Compiles the real cabinet_ir.c against a minimal CMSIS shim (128-pt RFFT/IRFFT,
complex multiply) and checks:
  1. output matches direct linear convolution (scaled by 0.27) to ~1e-4,
  2. bypass -> re-enable does not leak pre-bypass convolution history,
  3. per-instance SDRAM footprint stays at 16 KB (packed RFFT ring buffer).
"""
import math
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
EFFECTS_DIR = REPO_ROOT / "Components" / "Effects"

SHIM_ARM_MATH_H = r'''
#ifndef ARM_MATH_H_SHIM
#define ARM_MATH_H_SHIM
#include <stdint.h>

typedef float float32_t;
typedef uint32_t arm_status;
#define ARM_MATH_SUCCESS 0U

typedef struct { uint16_t fftLen; } arm_cfft_instance_f32;
typedef struct { arm_cfft_instance_f32 Sint; uint16_t fftLenRFFT; const float32_t *pTwiddleRFFT; } arm_rfft_fast_instance_f32;

void arm_cfft_f32(const arm_cfft_instance_f32 *S, float32_t *p1, uint8_t ifftFlag, uint8_t bitReverseFlag);
arm_status arm_rfft_fast_init_f32(arm_rfft_fast_instance_f32 *S, uint16_t fftLen);
void arm_rfft_fast_f32(const arm_rfft_fast_instance_f32 *S, float32_t *p, float32_t *pOut, uint8_t ifftFlag);
void arm_cmplx_mult_cmplx_f32(const float32_t *pSrcA, const float32_t *pSrcB, float32_t *pDst, uint32_t numSamples);
#endif
'''

SHIM_ARM_CONST_STRUCTS_H = r'''
#ifndef ARM_CONST_STRUCTS_H_SHIM
#define ARM_CONST_STRUCTS_H_SHIM
#include "arm_math.h"
extern const arm_cfft_instance_f32 arm_cfft_sR_f32_len128;
#endif
'''

SHIM_MEMORY_LAYOUT_H = r'''
#ifndef MEMORY_LAYOUT_SHIM
#define MEMORY_LAYOUT_SHIM
#endif
'''

SHIM_FSL_DEVICE_H = r'''
#ifndef FSL_DEVICE_REGISTERS_SHIM
#define FSL_DEVICE_REGISTERS_SHIM
#endif
'''

SHIM_CONFIG_H = r'''
#ifndef CONFIG_H_SHIM
#define CONFIG_H_SHIM
#define __IO volatile
typedef unsigned char uchar;
#endif
'''

SHIM_GLOBAL_H = r'''
#ifndef GLOBAL_H_SHIM
#define GLOBAL_H_SHIM
#include <stdint.h>
#define PI (3.1415926535f)
extern const float d255;

static inline float knobRotateDelta(float prev, float cur, float delta)
{
    if (prev != cur) {
        if (cur > prev) { prev += delta; if (prev >= cur) prev = cur; }
        else { prev -= delta; if (prev <= cur) prev = cur; }
    } else { prev = cur; }
    return prev;
}

static inline void secondOrderFilter(float *num, float *den, float *X, float *Y)
{
    Y[0] = X[0]*num[0] + X[1]*num[1] + X[2]*num[2] - Y[1]*den[0] - Y[2]*den[1];
    X[2] = X[1]; X[1] = X[0];
    Y[2] = Y[1]; Y[1] = Y[0];
}

static inline void SecondOrderFilterVA(float *num, float *den, float *X, float *Y)
{
    Y[0] = X[0]*num[0] + X[1]*num[1] + X[2]*num[2] - Y[1]*den[1] - Y[2]*den[2];
    Y[0] = Y[0] / den[0];
    X[2] = X[1]; X[1] = X[0];
    Y[2] = Y[1]; Y[1] = Y[0];
}
#endif
'''

C_HARNESS = r'''
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cabinet_ir.h"

const float d255 = 0.003921568627451f;
int32_t IR_wav_data[1024];

const arm_cfft_instance_f32 arm_cfft_sR_f32_len128 = { 128U };

/* ---- minimal CMSIS-DSP shim (matches CMSIS conventions: forward unscaled,
 * inverse scaled by 1/N as verified in the CMSIS arm_cfft_f32 binary) ---- */
static void dft_generic(float *x, int n, int inverse)
{
    static float ctab[256];
    static float stab[256];
    static int tab_n = 0;
    static int tab_inv = -1;
    float in[256];
    int k, j;
    if (tab_n != n)
    {
        for (j = 0; j < n; j++)
        {
            double a = 2.0 * 3.14159265358979323846 * (double)j / (double)n;
            ctab[j] = (float)cos(a);
            stab[j] = (float)sin(a);
        }
        tab_n = n;
        tab_inv = -1;
    }
    (void)tab_inv;
    memcpy(in, x, sizeof(float) * 2U * (size_t)n);
    for (k = 0; k < n; k++)
    {
        float sr = 0.0f, si = 0.0f;
        for (j = 0; j < n; j++)
        {
            int idx = (k * j) % n;
            float c = ctab[idx];
            float s = inverse ? stab[idx] : -stab[idx];
            float xr = in[2 * j];
            float xi = in[2 * j + 1];
            sr += xr * c - xi * s;
            si += xr * s + xi * c;
        }
        x[2 * k] = sr;
        x[2 * k + 1] = si;
    }
    if (inverse)
    {
        float scale = 1.0f / (float)n;
        for (k = 0; k < 2 * n; k++) x[k] *= scale;
    }
}

void arm_cfft_f32(const arm_cfft_instance_f32 *S, float32_t *p1, uint8_t ifftFlag, uint8_t bitReverseFlag)
{
    (void)bitReverseFlag;
    dft_generic(p1, (int)S->fftLen, ifftFlag ? 1 : 0);
}

arm_status arm_rfft_fast_init_f32(arm_rfft_fast_instance_f32 *S, uint16_t fftLen)
{
    S->fftLenRFFT = fftLen;
    return ARM_MATH_SUCCESS;
}

void arm_rfft_fast_f32(const arm_rfft_fast_instance_f32 *S, float32_t *p, float32_t *pOut, uint8_t ifftFlag)
{
    int n = (int)S->fftLenRFFT;
    int half = n / 2;
    int k;
    if (ifftFlag == 0)
    {
        float x[256];
        for (k = 0; k < n; k++) { x[2 * k] = p[k]; x[2 * k + 1] = 0.0f; }
        dft_generic(x, n, 0);
        pOut[0] = x[0];
        pOut[1] = x[n];             /* Nyquist bin (real) */
        for (k = 1; k < half; k++)
        {
            pOut[2 * k] = x[2 * k];
            pOut[2 * k + 1] = x[2 * k + 1];
        }
    }
    else
    {
        float x[256];
        for (k = 0; k < 2 * n; k++) x[k] = 0.0f;
        x[0] = p[0];
        x[2 * half] = p[1];         /* Nyquist */
        for (k = 1; k < half; k++)
        {
            float re = p[2 * k];
            float im = p[2 * k + 1];
            x[2 * k] = re;
            x[2 * k + 1] = im;
            x[2 * (n - k)] = re;
            x[2 * (n - k) + 1] = -im;
        }
        dft_generic(x, n, 1);
        for (k = 0; k < n; k++) pOut[k] = x[2 * k];
    }
}

void arm_cmplx_mult_cmplx_f32(const float32_t *pSrcA, const float32_t *pSrcB, float32_t *pDst, uint32_t numSamples)
{
    uint32_t i;
    for (i = 0; i < numSamples; i++)
    {
        float ar = pSrcA[2 * i], ai = pSrcA[2 * i + 1];
        float br = pSrcB[2 * i], bi = pSrcB[2 * i + 1];
        pDst[2 * i] = ar * br - ai * bi;
        pDst[2 * i + 1] = ar * bi + ai * br;
    }
}

/* ---- test ---- */
static CabIrState_t g_st;
static CabIrSdram_t g_sdram;
static float g_ir[1024];

static uint32_t rng_state = 12345U;
static float rnd_sym(void)
{
    rng_state = rng_state * 1664525U + 1013904223U;
    return ((float)(int32_t)rng_state / 2147483648.0f);
}

static void fill_ir(void)
{
    int i;
    for (i = 0; i < 1024; i++)
    {
        g_ir[i] = 0.10f * rnd_sym();
        if (i == 0) g_ir[i] += 0.5f;
        IR_wav_data[i] = (int32_t)(g_ir[i] * 8388608.0f);
        g_ir[i] = (float)IR_wav_data[i] / 8388608.0f;
    }
}

int main(void)
{
    uint16_t knob[8] = { 0U, 255U, 0U, 0U, 0U, 0U, 25001U, 0U }; /* mic off, unity gain, filters bypassed */
    uint16_t tap = 500U;
    uint8_t bypass = 0U, on = 1U;
    const int frames = 28;
    float in[64 * 28];
    float out[64 * 28];
    float data[128];
    float ref[64 * 28];
    int f, i, n;

    if (sizeof(CabIrSdram_t) != 16384U)
    {
        fprintf(stderr, "CabIrSdram_t size %u != 16384\n", (unsigned)sizeof(CabIrSdram_t));
        return 1;
    }

    fill_ir();
    for (n = 0; n < 64 * frames; n++)
    {
        in[n] = 0.05f * sinf(0.013f * (float)n) + 0.02f * rnd_sym();
    }

    cabinet_ir_native_init(&g_st, &g_sdram, (uint32_t)sizeof(g_sdram), knob, &tap);

    for (f = 0; f < frames; f++)
    {
        for (i = 0; i < 64; i++)
        {
            data[2 * i] = in[f * 64 + i];
            data[2 * i + 1] = -0.5f; /* right channel must be ignored (mono IR) */
        }
        cabinet_ir_native_process(&g_st, data, 128U, knob, &bypass, &on, &tap, NULL);
        for (i = 0; i < 64; i++)
        {
            out[f * 64 + i] = data[2 * i];
        }
    }

    /* reference: 0.27 * direct convolution (no limiter hit at these levels) */
    for (n = 0; n < 64 * frames; n++)
    {
        float acc = 0.0f;
        int m;
        for (m = 0; m <= n && m < 1024; m++) acc += g_ir[m] * in[n - m];
        ref[n] = 0.27f * acc;
    }
    {
        float max_err = 0.0f, max_ref = 0.0f;
        for (n = 0; n < 64 * frames; n++)
        {
            float e = fabsf(out[n] - ref[n]);
            if (e > max_err) max_err = e;
            if (fabsf(ref[n]) > max_ref) max_ref = fabsf(ref[n]);
        }
        printf("conv max_err=%g max_ref=%g\n", max_err, max_ref);
        if (max_err > 1e-4f * (max_ref + 1.0f))
        {
            fprintf(stderr, "convolution mismatch\n");
            return 2;
        }
    }

    /* bypass cleanup test: warm up with signal, bypass, re-enable with silence */
    for (f = 0; f < 400; f++)
    {
        for (i = 0; i < 64; i++)
        {
            data[2 * i] = 0.2f * sinf(0.05f * (float)(f * 64 + i));
            data[2 * i + 1] = data[2 * i];
        }
        cabinet_ir_native_process(&g_st, data, 128U, knob, &bypass, &on, &tap, NULL);
    }
    on = 0U;
    for (f = 0; f < 40; f++)
    {
        for (i = 0; i < 128; i++) data[i] = 0.0f;
        cabinet_ir_native_process(&g_st, data, 128U, knob, &bypass, &on, &tap, NULL);
    }
    on = 1U;
    {
        float leak = 0.0f;
        for (f = 0; f < 24; f++)
        {
            for (i = 0; i < 128; i++) data[i] = 0.0f;
            cabinet_ir_native_process(&g_st, data, 128U, knob, &bypass, &on, &tap, NULL);
            for (i = 0; i < 128; i++)
            {
                float a = fabsf(data[i]);
                if (a > leak) leak = a;
            }
        }
        printf("bypass leak=%g\n", leak);
        if (leak > 1e-6f)
        {
            fprintf(stderr, "stale history leaked after bypass\n");
            return 3;
        }
    }

    printf("CABINET_IR_HOST_OK\n");
    return 0;
}
'''


class TestCabinetIR(unittest.TestCase):
    def test_cabinet_ir_host(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if cc is None:
            self.skipTest("No host C compiler available")

        with tempfile.TemporaryDirectory() as tmp:
            tmpd = Path(tmp)
            shim = tmpd / "shim"
            shim.mkdir()
            (shim / "arm_math.h").write_text(SHIM_ARM_MATH_H, encoding="utf-8")
            (shim / "arm_const_structs.h").write_text(SHIM_ARM_CONST_STRUCTS_H, encoding="utf-8")
            (shim / "memory_layout.h").write_text(SHIM_MEMORY_LAYOUT_H, encoding="utf-8")
            (shim / "fsl_device_registers.h").write_text(SHIM_FSL_DEVICE_H, encoding="utf-8")
            (shim / "config.h").write_text(SHIM_CONFIG_H, encoding="utf-8")
            (shim / "global.h").write_text(SHIM_GLOBAL_H, encoding="utf-8")
            harness = tmpd / "harness.c"
            harness.write_text(C_HARNESS, encoding="utf-8")
            exe = tmpd / "test_cabinet_ir"

            cmd = [
                cc, "-std=c99", "-O2", "-Wall", "-Wextra",
                f"-I{shim}", f"-I{EFFECTS_DIR}",
                str(harness), str(EFFECTS_DIR / "cabinet_ir.c"),
                "-lm", "-o", str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f"compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"harness failed rc={run.returncode}:\n{run.stdout}\n{run.stderr}")
            self.assertIn("CABINET_IR_HOST_OK", run.stdout)


if __name__ == "__main__":
    unittest.main()
