/*
 * Rodent Dist (RAT circuit model) ported from waveod
 * (MIT, Copyright (c) 2026 Marcos Medeiros) to the Champs Lab Ampero Mini native FX framework.
 *   Distortion, Filter, Volume, Quality (2x < 50 <= 4x)
 */
#define DK_PNJLIM 1
#define DK_PREDICT 1
#include "waveod_drive.h"
#include "circuits/rodent.h"

DK_RUN(rodent_s1, RODENT_S1)
DK_RUN(rodent_s2, RODENT_S2)
DK_RUN(rodent_s3, RODENT_S3)

static void build(WaveodRodentState_t *s, unsigned set, const float *k)
{
	float rot[3] = {
		drive_log(drive_rot(k[0])),
		drive_log(drive_rot(k[1])),
		drive_log(drive_rot(k[2]))
	};
	float fs;
	s->os_of[set] = (k[3] >= 50.0f) ? 4U : 2U;
	fs = (float)s->os_of[set] * s->rate;
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, fs);
	dk_build(&s->s2, &s->s2.m[set], s->d.work, rot, fs);
	dk_tab_build(&s->s2, &s->s2.m[set], s->tab[set], WAVEOD_TAB_N, WAVEOD_TAB_MAX);
	dk_build(&s->s3, &s->s3.m[set], s->d.work, rot, s->rate);
}

void waveod_rodent_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                        volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodRodentState_t *s = (WaveodRodentState_t *)state;
	float k[4];
	int i;
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	for (i = 0; i < 4; i++) k[i] = wo_knob100(knob, i);
	drive_init(&s->d, sdram_buf, k, 4);
	dk_init(&s->s1, &RODENT_S1);
	dk_init(&s->s2, &RODENT_S2);
	dk_init(&s->s3, &RODENT_S3);
	os4_init(&s->os);
	build(s, 0U, k);
}

void waveod_rodent_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodRodentState_t *s = (WaveodRodentState_t *)state;
	float k[4];
	int i, set;
	(void)tap_tempo;
	if (!s) return;
	if (s->d.cooldown > 0U) { s->d.cooldown--; return; }
	for (i = 0; i < 4; i++) k[i] = wo_knob100(knob, i);
	set = drive_stale(&s->d, k, 4);
	if (set < 0) return;
	build(s, (unsigned)set, k);
	dk_publish(&s->d.cur, (unsigned)set);
	s->d.cooldown = 3U;
}

static inline float gain_clip(void *ctx, float u)
{
	WaveodRodentState_t *s = (WaveodRodentState_t *)ctx;
	float a, b;
	rodent_s1(&s->s1, &s->s1.m[s->set], &u, &a);
	rodent_s2(&s->s2, &s->s2.m[s->set], &a, &b);
	return b;
}

static inline float tail(WaveodRodentState_t *s, float g)
{
	float y;
	rodent_s3(&s->s3, &s->s3.m[s->set], &g, &y);
	return y;
}

static inline float run2(void *ctx, float x)
{
	WaveodRodentState_t *s = (WaveodRodentState_t *)ctx;
	return tail(s, os2_run(&s->os, x, 0, gain_clip, s));
}

static inline float run4(void *ctx, float x)
{
	WaveodRodentState_t *s = (WaveodRodentState_t *)ctx;
	return tail(s, os4_run(&s->os, x, gain_clip, s));
}

void waveod_rodent_process(void *state, float *data, uint16_t frame_size,
                           volatile uint16_t *knob, uint8_t *bypass_type,
                           uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param)
{
	WaveodRodentState_t *s = (WaveodRodentState_t *)state;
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
