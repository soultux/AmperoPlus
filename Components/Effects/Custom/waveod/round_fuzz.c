/*
 * Round Fuzz (Fuzz Face AC128 circuit model) ported from waveod
 * (MIT, Copyright (c) 2026 Marcos Medeiros) to the Champs Lab Ampero Mini native FX framework.
 *   Fuzz, Volume, Quality (2x < 50 <= 4x)
 */
#define DK_PNJLIM 1
#define DK_PREDICT 1
#include "waveod_drive.h"
#include "circuits/fuzz.h"

DK_RUN(fuzz_s1, FUZZ_S1)

static void build(WaveodFuzzState_t *s, unsigned set, const float *k)
{
	float rot[2] = { 1.0f - drive_rot(k[0]), drive_log(drive_rot(k[1])) };
	s->os_of[set] = (k[2] >= 50.0f) ? 4U : 2U;
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, (float)s->os_of[set] * s->rate);
}

void waveod_fuzz_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                      volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodFuzzState_t *s = (WaveodFuzzState_t *)state;
	float k[3];
	int i;
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	for (i = 0; i < 3; i++) k[i] = wo_knob100(knob, i);
	drive_init(&s->d, sdram_buf, k, 3);
	dk_init(&s->s1, &FUZZ_S1);
	os4_init(&s->os);
	build(s, 0U, k);
}

void waveod_fuzz_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodFuzzState_t *s = (WaveodFuzzState_t *)state;
	float k[3];
	int i, set;
	(void)tap_tempo;
	if (!s) return;
	if (s->d.cooldown > 0U) { s->d.cooldown--; return; }
	for (i = 0; i < 3; i++) k[i] = wo_knob100(knob, i);
	set = drive_stale(&s->d, k, 3);
	if (set < 0) return;
	build(s, (unsigned)set, k);
	dk_publish(&s->d.cur, (unsigned)set);
	s->d.cooldown = 3U;
}

static inline float stage(void *ctx, float u)
{
	WaveodFuzzState_t *s = (WaveodFuzzState_t *)ctx;
	float y;
	fuzz_s1(&s->s1, &s->s1.m[s->set], &u, &y);
	return y;
}

static inline float run2(void *ctx, float x)
{
	WaveodFuzzState_t *s = (WaveodFuzzState_t *)ctx;
	return os2_run(&s->os, x, 0, stage, s);
}

static inline float run4(void *ctx, float x)
{
	WaveodFuzzState_t *s = (WaveodFuzzState_t *)ctx;
	return os4_run(&s->os, x, stage, s);
}

void waveod_fuzz_process(void *state, float *data, uint16_t frame_size,
                         volatile uint16_t *knob, uint8_t *bypass_type,
                         uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param)
{
	WaveodFuzzState_t *s = (WaveodFuzzState_t *)state;
	uint8_t enabled;
	(void)knob; (void)bypass_type; (void)tap_tempo; (void)ext_param;
	if (!s || !data) return;
	enabled = module_switch ? ((*module_switch != 0U) ? 1U : 0U) : 1U;
	s->set = dk_current(&s->d.cur);
	if (s->os_of[s->set] == 2U)
		drive_process(&s->d, data, frame_size, enabled, run2, s);
	else
		drive_process(&s->d, data, frame_size, enabled, run4, s);
}
