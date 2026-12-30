/*
 * Dark Muff Lite (Big Muff Ram's Head 1973 circuit model) ported from waveod
 * (MIT, Copyright (c) 2026 Marcos Medeiros) to the Champs Lab Ampero Mini native FX framework.
 *   Sustain, Tone, Volume (MCU 0..100)
 */
#include "waveod_drive.h"
#include "circuits/bigmuff_rams73_lite.h"

DK_RUN(muff_s1, BML_RAMS73_S1)
DK_RUN(muff_s2, BML_RAMS73_S2)
DK_RUN(muff_s3, BML_RAMS73_S3)
DK_RUN(muff_s4, BML_RAMS73_S4)

#define MUFF_OS 4

static void build(WaveodMuffState_t *s, unsigned set, const float *k)
{
	float rot[3] = { drive_rot(k[0]), drive_rot(k[1]), drive_rot(k[2]) };
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, s->rate);
	dk_build(&s->s2, &s->s2.m[set], s->d.work, rot, (float)MUFF_OS * s->rate);
	dk_build(&s->s3, &s->s3.m[set], s->d.work, rot, (float)MUFF_OS * s->rate);
	dk_build(&s->s4, &s->s4.m[set], s->d.work, rot, s->rate);
	dk_tab_build(&s->s2, &s->s2.m[set], s->tab2[set], WAVEOD_TAB_N, WAVEOD_TAB_MAX);
	dk_tab_build(&s->s3, &s->s3.m[set], s->tab3[set], WAVEOD_TAB_N, WAVEOD_TAB_MAX);
}

void waveod_muff_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                      volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodMuffState_t *s = (WaveodMuffState_t *)state;
	float k[3];
	int i;
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	for (i = 0; i < 3; i++) k[i] = wo_knob100(knob, i);
	drive_init(&s->d, sdram_buf, k, 3);
	dk_init(&s->s1, &BML_RAMS73_S1);
	dk_init(&s->s2, &BML_RAMS73_S2);
	dk_init(&s->s3, &BML_RAMS73_S3);
	dk_init(&s->s4, &BML_RAMS73_S4);
	os4_init(&s->os);
	build(s, 0U, k);
}

void waveod_muff_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodMuffState_t *s = (WaveodMuffState_t *)state;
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

static inline float s1_run(WaveodMuffState_t *s, float u)
{
	float c4;
	muff_s1(&s->s1, &s->s1.m[s->set], &u, &c4);
	return c4;
}

static inline float os_rest(void *ctx, float c4)
{
	WaveodMuffState_t *s = (WaveodMuffState_t *)ctx;
	float c3, c2;
	muff_s2(&s->s2, &s->s2.m[s->set], &c4, &c3);
	muff_s3(&s->s3, &s->s3.m[s->set], &c3, &c2);
	return c2;
}

static inline float tail(WaveodMuffState_t *s, float c2)
{
	float y;
	muff_s4(&s->s4, &s->s4.m[s->set], &c2, &y);
	return y;
}

static inline float run(void *ctx, float x)
{
	WaveodMuffState_t *s = (WaveodMuffState_t *)ctx;
	return tail(s, os4_run(&s->os, s1_run(s, x), os_rest, s));
}

void waveod_muff_process(void *state, float *data, uint16_t frame_size,
                         volatile uint16_t *knob, uint8_t *bypass_type,
                         uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param)
{
	WaveodMuffState_t *s = (WaveodMuffState_t *)state;
	uint8_t enabled;
	(void)knob; (void)bypass_type; (void)tap_tempo; (void)ext_param;
	if (!s || !data) return;
	enabled = module_switch ? ((*module_switch != 0U) ? 1U : 0U) : 1U;
	s->set = dk_current(&s->d.cur);
	drive_process(&s->d, data, frame_size, enabled, run, s);
}
