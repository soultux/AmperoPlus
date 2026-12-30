/*
 * Treble Boost (Rangemaster OC44 circuit model) ported from waveod
 * (MIT, Copyright (c) 2026 Marcos Medeiros) to the Champs Lab Ampero Mini native FX framework.
 *   Boost (MCU 0..100)
 */
#define DK_PNJLIM 1
#define DK_PREDICT 1
#define DK_EXTRAP 1
#include "waveod_drive.h"
#include "circuits/treble.h"

DK_RUN(treble_s1, TREBLE_S1)

static void build(WaveodTrebleState_t *s, unsigned set, const float *k)
{
	float rot[1] = { drive_log(drive_rot(k[0])) };
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, 4.0f * s->rate);
}

void waveod_treble_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                        volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodTrebleState_t *s = (WaveodTrebleState_t *)state;
	float k[1];
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	k[0] = wo_knob100(knob, 0);
	drive_init(&s->d, sdram_buf, k, 1);
	dk_init(&s->s1, &TREBLE_S1);
	os4_init(&s->os);
	build(s, 0U, k);
}

void waveod_treble_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodTrebleState_t *s = (WaveodTrebleState_t *)state;
	float k[1];
	int set;
	(void)tap_tempo;
	if (!s) return;
	if (s->d.cooldown > 0U) { s->d.cooldown--; return; }
	k[0] = wo_knob100(knob, 0);
	set = drive_stale(&s->d, k, 1);
	if (set < 0) return;
	build(s, (unsigned)set, k);
	dk_publish(&s->d.cur, (unsigned)set);
	s->d.cooldown = 3U;
}

static inline float stage(void *ctx, float u)
{
	WaveodTrebleState_t *s = (WaveodTrebleState_t *)ctx;
	float y;
	treble_s1(&s->s1, &s->s1.m[s->set], &u, &y);
	return y;
}

static inline float run(void *ctx, float x)
{
	WaveodTrebleState_t *s = (WaveodTrebleState_t *)ctx;
	return os4_run(&s->os, x, stage, s);
}

void waveod_treble_process(void *state, float *data, uint16_t frame_size,
                           volatile uint16_t *knob, uint8_t *bypass_type,
                           uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param)
{
	WaveodTrebleState_t *s = (WaveodTrebleState_t *)state;
	uint8_t enabled;
	(void)knob; (void)bypass_type; (void)tap_tempo; (void)ext_param;
	if (!s || !data) return;
	enabled = module_switch ? ((*module_switch != 0U) ? 1U : 0U) : 1U;
	s->set = dk_current(&s->d.cur);
	drive_process(&s->d, data, frame_size, enabled, run, s);
}
