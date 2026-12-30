/*
 * Host microbenchmark for the native C DSP effects exposed by the NativeFX registry.
 *
 * Measures steady-state processing cost for 64-sample stereo frames (128 floats),
 * the exact block size used by MainDSP (44.1 kHz).
 *
 * Build via Tools/bench/bench_effects.py (needs -DNATIVE_FX_HOST_TEST,
 * -DSTONE_PHA_HOST_TEST, -DPOLY_WHAMMY_HOST_TEST).
 */
#define _POSIX_C_SOURCE 199309L

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ext_slots.h"
#include "NativeFX/native_arena.h"
#include "NativeFX/native_fx_registry.h"
#include "NativeFX/native_fx_engines.h"

#define BENCH_BLOCK 64U
#define BENCH_FLOATS (2U * BENCH_BLOCK)
#define BENCH_DTCM_BYTES (64U * 1024U)
#define BENCH_SDRAM_BYTES (1024U * 1024U)

static uint8_t g_dtcm[BENCH_DTCM_BYTES] __attribute__((aligned(8)));
static uint8_t g_sdram[BENCH_SDRAM_BYTES] __attribute__((aligned(8)));
static float g_frame[BENCH_FLOATS];

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void fill_frame(void)
{
    static uint32_t phase = 0U;
    for (uint32_t i = 0U; i < BENCH_BLOCK; i++)
    {
        float s = 0.05f * sinf(0.017f * (float)(phase + i));
        g_frame[2U * i] = s;
        g_frame[2U * i + 1U] = s * 0.9f;
    }
    phase += 37U;
}

typedef struct
{
    const char *name;
    uint8_t category;
    uint16_t effect_id;
    uint16_t knobs[16];
} BenchSpec_t;

static const BenchSpec_t s_specs[] = {
    /* FX1/FX2/FX3 native effects */
    { "Poly Whammy (+12 st)", EXT_CAT_FX1, FX1_NATIVE_POLY_WHAMMY_ID,
      { 255, 36, 24, 128, 255, 166, 128, 0 } },
    { "Poly Whammy (+24 st)", EXT_CAT_FX1, FX1_NATIVE_POLY_WHAMMY_ID,
      { 255, 48, 24, 128, 255, 166, 128, 0 } },
    { "Native OD (2x)", EXT_CAT_FX1, FX1_NATIVE_OD_ID,
      { 160, 128, 160, 0 } },
    { "Stone Pha", EXT_CAT_FX1, FX1_NATIVE_STONE_PHA_ID,
      { 85, 0, 255, 0 } },
    { "Barber Pha", EXT_CAT_FX1, FX1_NATIVE_BARBER_PHA_ID,
      { 128, 100, 0, 200, 0, 0 } },
    { "Zoom Pitch SHFT", EXT_CAT_FX1, FX1_NATIVE_Z_PITCH_ID,
      { 19, 7, 40, 25, 100, 0 } },
    { "Zoom Vibrato", EXT_CAT_FX1, FX1_NATIVE_Z_VIBRATO_ID,
      { 100, 30, 180, 7, 120, 0 } },
    { "Zoom RackComp", EXT_CAT_FX1, FX1_NATIVE_Z_RACKCOMP_ID,
      { 40, 5, 100, 6 } },
    { "Waveod TS808 Ckt", EXT_CAT_FX1, FX1_NATIVE_WAVEOD_TS808_ID,
      { 128, 128, 128, 0 } },
    { "Waveod Muff Lite", EXT_CAT_FX1, FX1_NATIVE_WAVEOD_MUFF_ID,
      { 178, 102, 128, 0 } },
    { "Waveod Treble Ckt", EXT_CAT_FX1, FX1_NATIVE_WAVEOD_TREBLE_ID,
      { 178, 0 } },
    { "Waveod RAT Ckt", EXT_CAT_FX1, FX1_NATIVE_WAVEOD_RAT_ID,
      { 128, 76, 128, 0 } },
    { "Waveod Fuzz Ckt", EXT_CAT_FX1, FX1_NATIVE_WAVEOD_FUZZ_ID,
      { 255, 128, 0, 0 } },
    { "Waveod Morning Glory", EXT_CAT_FX1, FX1_NATIVE_WAVEOD_MORNING_ID,
      { 90, 128, 128, 0 } },
    /* NR / EQ */
    { "Native Gate", EXT_CAT_NR, NR_NATIVE_GATE_ID,
      { 80, 80, 80, 80, 80, 0 } },
    { "Native PEQ 4-band", EXT_CAT_EQ, EQ_NATIVE_PEQ_ID,
      { 50, 128, 170, 80, 128, 128, 128, 128, 128, 0 } },
    /* DLY */
    { "Native Tape Delay", EXT_CAT_DLY, DLY_NATIVE_TAPE_ID,
      { 128, 64, 128, 128, 64, 128, 0, 0 } },
    { "Zoom LoFi Delay", EXT_CAT_DLY, DLY_NATIVE_Z_LOFI_ID,
      { 50, 25, 248, 5, 10, 60, 3, 2, 3, 0, 1 } },
    /* REVB */
    { "Native Plate Reverb", EXT_CAT_REVB, REVB_NATIVE_PLATE_ID,
      { 90, 40, 140, 128, 64, 0, 0 } },
    { "Native Shimmer Reverb", EXT_CAT_REVB, REVB_NATIVE_SHIMMER_ID,
      { 90, 128, 128, 80, 0, 0, 0 } },
};

int main(int argc, char **argv)
{
    uint32_t frames = 1500U;
    uint32_t warmup = 100U;
    const char *only = (argc >= 2 && strcmp(argv[1], "ALL") != 0) ? argv[1] : NULL;
    if (argc >= 3)
    {
        frames = (uint32_t)strtoul(argv[2], NULL, 10);
        if (frames < 10U) frames = 10U;
    }

    printf("# block=64 stereo frames, warmup=%u, frames=%u\n", warmup, frames);

    for (size_t s = 0U; s < sizeof(s_specs) / sizeof(s_specs[0]); s++)
    {
        const BenchSpec_t *spec = &s_specs[s];
        if (only && strcmp(only, spec->name) != 0) continue;
        const EffectVTable_t *vt = NativeFxLookup(spec->category, spec->effect_id);
        if (!vt || !vt->init || !vt->process)
        {
            printf("MISS,%s\n", spec->name);
            continue;
        }
        uint32_t dtcm_need = vt->dtcm_bytes + 64U;
        uint32_t sdram_need = vt->sdram_bytes + 64U;
        if (dtcm_need > sizeof(g_dtcm) || sdram_need > sizeof(g_sdram))
        {
            printf("TOO_BIG,%s,%u,%u\n", spec->name, dtcm_need, sdram_need);
            continue;
        }
        memset(g_dtcm, 0, sizeof(g_dtcm));
        memset(g_sdram, 0, sizeof(g_sdram));
        memset(g_frame, 0, sizeof(g_frame));

        uint16_t knobs[16];
        memcpy(knobs, spec->knobs, sizeof(knobs));
        uint16_t tap = 500U;
        uint8_t bypass = 0U;
        uint8_t on = 1U;
        uint16_t ext[16] = {0};

        void *state = (void *)g_dtcm;
        void *sdram = (void *)g_sdram;
        vt->init(state, sdram, vt->sdram_bytes, knobs, &tap);

        for (uint32_t f = 0U; f < warmup; f++)
        {
            fill_frame();
            vt->process(state, g_frame, 128U, knobs, &bypass, &on, &tap, ext);
        }

        double best_ns_frame = 0.0;
        const uint32_t trials = 5U;
        for (uint32_t trial = 0U; trial < trials; trial++)
        {
            double t0 = now_ns();
            for (uint32_t f = 0U; f < frames; f++)
            {
                fill_frame();
                vt->process(state, g_frame, 128U, knobs, &bypass, &on, &tap, ext);
            }
            double t1 = now_ns();
            double ns_frame = (t1 - t0) / (double)frames;
            if ((trial == 0U) || (ns_frame < best_ns_frame))
            {
                best_ns_frame = ns_frame;
            }
        }
        printf("RESULT,%s,%.2f\n", spec->name, best_ns_frame);
    }
    return 0;
}
