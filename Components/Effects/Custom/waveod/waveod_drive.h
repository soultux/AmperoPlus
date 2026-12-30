/*
 * Shared helpers for the waveod circuit-model drives ported to the Champs Lab
 * Ampero Mini native FX framework (Build 013).
 *
 * Derived from waveod src/blocks/circuits/drive.h, src/sdk/wvos.h and src/sdk/wvfx.h
 * (https://github.com/zxmarcos/waveod), MIT License, Copyright (c) 2026 Marcos Medeiros.
 */

#ifndef WAVEOD_DRIVE_H
#define WAVEOD_DRIVE_H

#include <stdint.h>
#include "waveod_dk.h"
#include "waveod_os.h"

#define DRIVE_VIN   2.5f
#define DRIVE_KNOBS 6
#define WAVEOD_SAMPLE_RATE 44100.0f
#define WAVEOD_MAX_FRAMES 256

struct drive {
	volatile uint32_t cur;          /* the matrix set process uses */
	float built[DRIVE_KNOBS];       /* the knobs the published set was built for */
	float on;                       /* circuit share of the output 0..1 */
	dk_work *work;                  /* SDRAM build workspace */
	uint32_t cooldown;              /* blocks to skip between rebuilds while a knob moves */
};

static inline float wo_clamp(float x, float lo, float hi)
{
	return x < lo ? lo : x > hi ? hi : x;
}

static inline float wo_exp2(float x)
{
	if (x < -126.0f) return 0.0f;
	if (x > 127.0f) x = 127.0f;
	int i = (int)x;
	if ((float)i > x) i--;
	float f = x - (float)i;
	float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
	union { float f; uint32_t u; } v;
	v.u = (uint32_t)(i + 127) << 23;
	return p * v.f;
}

static inline float drive_rot(float knob)
{
	return wo_clamp(knob, 0.0f, 100.0f) * 0.01f;
}

static inline float drive_log(float k)
{
	return (wo_exp2(k * 6.33985f) - 1.0f) * (1.0f / 80.0f);
}

/* MCU 0..100 parameters arrive at native FX as 0..255 DSP units. */
static inline float wo_knob100(volatile uint16_t *knob, int idx)
{
	if (knob == 0) return 50.0f;
	return ((float)knob[idx]) * (100.0f / 255.0f);
}

static inline void drive_init(struct drive *d, void *buffer, const float *knobs, int n)
{
	d->work = (dk_work *)buffer;
	d->cur = 0;
	d->on = -1.0f;
	d->cooldown = 0;
	for (int i = 0; i < n; i++) d->built[i] = knobs[i];
}

/* Returns the matrix set to build into when knobs moved, else -1. Unlike waveod,
 * a rebuild while parameters keep changing is rate-limited to once every 4 blocks
 * to bound the double-precision build time on the single-precision FPU. */
static inline int drive_stale(struct drive *d, const float *knobs, int n)
{
	int moved = 0;
	for (int i = 0; i < n; i++) moved |= knobs[i] != d->built[i];
	if (!moved) return -1;
	if (d->cooldown > 0U) return -1;
	for (int i = 0; i < n; i++) d->built[i] = knobs[i];
	return (int)(dk_current(&d->cur) ^ 1u);
}

static inline __attribute__((always_inline)) void drive_process(struct drive *d, float *data,
                                                                uint16_t total_floats,
                                                                uint8_t enabled,
                                                                float (*run)(void *ctx, float x),
                                                                void *ctx)
{
	float target = enabled ? 1.0f : 0.0f;
	int frames = (int)(total_floats >> 1);
	if (frames <= 0) return;
	if (d->on < 0.0f) d->on = target;
	if (d->on == 0.0f && target == 0.0f) return;
	if (d->on == 1.0f && target == 1.0f) {
		for (int f = 0; f < frames; f++) {
			float u = 0.5f * (data[2 * f] + data[2 * f + 1]) * DRIVE_VIN;
			float y = run(ctx, u) * (1.0f / DRIVE_VIN);
			data[2 * f] = data[2 * f + 1] = y;
		}
		return;
	}
	{
		float on = d->on, step = (target - on) / (float)frames;
		for (int f = 0; f < frames; f++) {
			float l = data[2 * f], r = data[2 * f + 1];
			float y = run(ctx, 0.5f * (l + r) * DRIVE_VIN) * (1.0f / DRIVE_VIN);
			on += step;
			data[2 * f] = l + on * (y - l);
			data[2 * f + 1] = r + on * (y - r);
		}
		d->on = target;
	}
}

/* ---------------- Per-effect state layouts (shared with native_fx_registry.c) ---------------- */
#define WAVEOD_TAB_N 512
#define WAVEOD_TAB_MAX 6.0f

typedef struct {
	struct drive d;
	float rate;
	unsigned set;
	dk_stage s1, s2;
	os4_t os;
	float tab[2][WAVEOD_TAB_N + 1];
} WaveodGreenState_t;

typedef struct {
	struct drive d;
	float rate;
	unsigned set;
	dk_stage s1, s2, s3;
	os4_t os;
	float tab[2][WAVEOD_TAB_N + 1];
	uint8_t os_of[2];
	uint8_t pad[2];
} WaveodRodentState_t;

typedef struct {
	struct drive d;
	float rate;
	unsigned set;
	dk_stage s1;
	os4_t os;
	uint8_t os_of[2];
	uint8_t pad[2];
} WaveodFuzzState_t;

typedef struct {
	struct drive d;
	float rate;
	unsigned set;
	dk_stage s1;
	os4_t os;
} WaveodTrebleState_t;

typedef struct {
	struct drive d;
	float rate;
	unsigned set;
	dk_stage s1, s2, s3, s4;
	os4_t os;
	float tab2[2][WAVEOD_TAB_N + 1];
	float tab3[2][WAVEOD_TAB_N + 1];
} WaveodMuffState_t;

/* Morning Glory (Blues Breaker + clean output gain stage) */
typedef struct {
	struct drive d;
	float rate;
	unsigned set;
	dk_stage s1, s2, s3;
	os4_t os;
} WaveodMorningState_t;

/* Native FX adapters (implemented in the per-effect C files). */
void waveod_green_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                       volatile uint16_t *knob, uint16_t *tap_tempo);
void waveod_green_process(void *state, float *data, uint16_t frame_size,
                          volatile uint16_t *knob, uint8_t *bypass_type,
                          uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param);
void waveod_green_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo);

void waveod_muff_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                      volatile uint16_t *knob, uint16_t *tap_tempo);
void waveod_muff_process(void *state, float *data, uint16_t frame_size,
                         volatile uint16_t *knob, uint8_t *bypass_type,
                         uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param);
void waveod_muff_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo);

void waveod_treble_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                        volatile uint16_t *knob, uint16_t *tap_tempo);
void waveod_treble_process(void *state, float *data, uint16_t frame_size,
                           volatile uint16_t *knob, uint8_t *bypass_type,
                           uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param);
void waveod_treble_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo);

void waveod_rodent_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                        volatile uint16_t *knob, uint16_t *tap_tempo);
void waveod_rodent_process(void *state, float *data, uint16_t frame_size,
                           volatile uint16_t *knob, uint8_t *bypass_type,
                           uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param);
void waveod_rodent_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo);

void waveod_fuzz_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                      volatile uint16_t *knob, uint16_t *tap_tempo);
void waveod_fuzz_process(void *state, float *data, uint16_t frame_size,
                         volatile uint16_t *knob, uint8_t *bypass_type,
                         uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param);
void waveod_fuzz_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo);

void waveod_morning_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                         volatile uint16_t *knob, uint16_t *tap_tempo);
void waveod_morning_process(void *state, float *data, uint16_t frame_size,
                            volatile uint16_t *knob, uint8_t *bypass_type,
                            uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param);
void waveod_morning_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo);

#endif /* WAVEOD_DRIVE_H */
