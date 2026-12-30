/*
 * Host microbenchmark for the NAM A2 Lite engine (nam_a2_engine.c).
 *
 * Usage: bench_nam_a2 <model.nama2> [frames]
 * Prints: RESULT,<ns per 64-sample mono frame>
 */
#define _POSIX_C_SOURCE 199309L

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nam_a2_engine.h"

static NamA2SdramArena_t g_sdram;
static NamA2DtcmArena_t g_dtcm;

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: %s <model.nama2> [frames]\n", argv[0]);
        return 2;
    }
    uint32_t frames = (argc >= 3) ? (uint32_t)strtoul(argv[2], NULL, 10) : 600U;
    if (frames < 10U) frames = 10U;
    uint32_t warmup = 50U;

    FILE *f = fopen(argv[1], "rb");
    if (!f)
    {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 3;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *blob = (uint8_t *)malloc((size_t)fsize);
    if (!blob || fread(blob, 1, (size_t)fsize, f) != (size_t)fsize)
    {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 3;
    }
    fclose(f);

    NamA2Engine_t eng;
    int rc = nam_a2_engine_bind(&eng, &g_sdram, (uint32_t)sizeof(g_sdram),
                                &g_dtcm, (uint32_t)sizeof(g_dtcm));
    if (rc != 0) { fprintf(stderr, "bind failed %d\n", rc); return 4; }
    rc = nam_a2_engine_load(&eng, blob, (uint32_t)fsize);
    if (rc != 0) { fprintf(stderr, "load failed %d\n", rc); return 5; }
    free(blob);

    const uint16_t knobs[6] = { 50U, 67U, 50U, 50U, 50U, 0U };
    float in[NAM_A2_BLOCK_SIZE];
    float out[NAM_A2_BLOCK_SIZE];
    uint32_t phase = 0U;

    for (uint32_t f = 0U; f < warmup; f++)
    {
        for (uint32_t i = 0U; i < NAM_A2_BLOCK_SIZE; i++)
            in[i] = 0.05f * sinf(0.017f * (float)(phase + i));
        phase += 37U;
        nam_a2_engine_process_mono(&eng, in, out, NAM_A2_BLOCK_SIZE, knobs);
    }

    double best_ns_frame = 0.0;
    for (uint32_t trial = 0U; trial < 5U; trial++)
    {
        double t0 = now_ns();
        for (uint32_t f = 0U; f < frames; f++)
        {
            for (uint32_t i = 0U; i < NAM_A2_BLOCK_SIZE; i++)
                in[i] = 0.05f * sinf(0.017f * (float)(phase + i));
            phase += 37U;
            nam_a2_engine_process_mono(&eng, in, out, NAM_A2_BLOCK_SIZE, knobs);
        }
        double t1 = now_ns();
        double ns_frame = (t1 - t0) / (double)frames;
        if ((trial == 0U) || (ns_frame < best_ns_frame))
        {
            best_ns_frame = ns_frame;
        }
    }

    printf("RESULT,nam_a2,%.2f\n", best_ns_frame);
    return 0;
}
