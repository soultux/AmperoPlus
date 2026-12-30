/*
 * Morning Glory (Marshall Blues Breaker + JHS-style clean output gain stage)
 * circuit model for the Champs Lab Ampero Mini native FX framework.
 * Netlist generated with the waveod tools/circuits (MIT, Copyright (c) 2026
 * Marcos Medeiros) DK-method generator from the published Blues Breaker /
 * Aion Cerulean Morning Glory schematics.
 *   Drive, Tone, Level, Hi Cut (Off/On)
 */
#include "waveod_drive.h"
#include "circuits/morning.h"

DK_RUN(morning_s1, MORNING_S1)
DK_RUN(morning_s2, MORNING_S2)
DK_RUN(morning_s3, MORNING_S3)

static void build(WaveodMorningState_t *s, unsigned set, const float *k)
{
	float rot[4];
	rot[0] = drive_rot(k[0]);                    /* Drive 100kB linear */
	rot[1] = drive_rot(k[1]);                    /* Tone 25kB linear */
	rot[2] = drive_log(drive_rot(k[2]));         /* Level 100kA audio taper */
	rot[3] = (k[3] >= 0.5f) ? 0.0f : 1.0f;       /* Hi Cut ON: 470p direct, OFF: 100k series */
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, 2.0f * s->rate);
	dk_build(&s->s2, &s->s2.m[set], s->d.work, rot, 4.0f * s->rate);
	dk_build(&s->s3, &s->s3.m[set], s->d.work, rot, 2.0f * s->rate);
}

static void read_knobs(volatile uint16_t *knob, float k[4])
{
	k[0] = wo_knob100(knob, 0);
	k[1] = wo_knob100(knob, 1);
	k[2] = wo_knob100(knob, 2);
	k[3] = (knob && knob[3]) ? 1.0f : 0.0f;
}

void waveod_morning_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                         volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)state;
	float k[4];
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	read_knobs(knob, k);
	drive_init(&s->d, sdram_buf, k, 4);
	dk_init(&s->s1, &MORNING_S1);
	dk_init(&s->s2, &MORNING_S2);
	dk_init(&s->s3, &MORNING_S3);
	os4_init(&s->os);
	build(s, 0U, k);
}

void waveod_morning_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)state;
	float k[4];
	int set;
	(void)tap_tempo;
	if (!s) return;
	if (s->d.cooldown > 0U) { s->d.cooldown--; return; }
	read_knobs(knob, k);
	set = drive_stale(&s->d, k, 4);
	if (set < 0) return;
	build(s, (unsigned)set, k);
	dk_publish(&s->d.cur, (unsigned)set);
	s->d.cooldown = 3U;
}

static inline float stage1(void *ctx, float u)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)ctx;
	float y;
	morning_s1(&s->s1, &s->s1.m[s->set], &u, &y);
	return y;
}

static inline float stage2(void *ctx, float x)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)ctx;
	float y;
	morning_s2(&s->s2, &s->s2.m[s->set], &x, &y);
	return y;
}

static inline float stage3(void *ctx, float x)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)ctx;
	float y;
	morning_s3(&s->s3, &s->s3.m[s->set], &x, &y);
	return y;
}

static inline float run(void *ctx, float x)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)ctx;
	return os4_run2(&s->os, x, stage1, stage2, stage3, s);
}

void waveod_morning_process(void *state, float *data, uint16_t frame_size,
                            volatile uint16_t *knob, uint8_t *bypass_type,
                            uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)state;
	uint8_t enabled;
	(void)knob; (void)bypass_type; (void)tap_tempo; (void)ext_param;
	if (!s || !data) return;
	enabled = module_switch ? ((*module_switch != 0U) ? 1U : 0U) : 1U;
	s->set = dk_current(&s->d.cur);
	drive_process(&s->d, data, frame_size, enabled, run, s);
}
