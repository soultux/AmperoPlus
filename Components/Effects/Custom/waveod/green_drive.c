/*
 * Green Drive (TS808 circuit model) ported from waveod (MIT, Copyright (c) 2026 Marcos Medeiros)
 * to the Champs Lab Ampero Mini native FX framework.
 *   Drive, Tone, Level (MCU 0..100)
 */
#include "waveod_drive.h"
#include "circuits/green.h"

DK_RUN(green_s1, GREEN_S1)
DK_RUN(green_s2, GREEN_S2)

static void build(WaveodGreenState_t *s, unsigned set, const float *k)
{
	float rot[3] = {
		drive_log(drive_rot(k[0])),
		drive_rot(k[1]),
		drive_log(drive_rot(k[2]))
	};
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, 4.0f * s->rate);
	dk_tab_build(&s->s1, &s->s1.m[set], s->tab[set], WAVEOD_TAB_N, WAVEOD_TAB_MAX);
	dk_build(&s->s2, &s->s2.m[set], s->d.work, rot, 2.0f * s->rate);
}

void waveod_green_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                       volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodGreenState_t *s = (WaveodGreenState_t *)state;
	float k[3];
	int i;
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	for (i = 0; i < 3; i++) k[i] = wo_knob100(knob, i);
	drive_init(&s->d, sdram_buf, k, 3);
	dk_init(&s->s1, &GREEN_S1);
	dk_init(&s->s2, &GREEN_S2);
	os4_init(&s->os);
	build(s, 0U, k);
}

void waveod_green_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodGreenState_t *s = (WaveodGreenState_t *)state;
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

static inline float stage1(void *ctx, float u)
{
	WaveodGreenState_t *s = (WaveodGreenState_t *)ctx;
	float c;
	green_s1(&s->s1, &s->s1.m[s->set], &u, &c);
	return c;
}

static inline float stage2(void *ctx, float c)
{
	WaveodGreenState_t *s = (WaveodGreenState_t *)ctx;
	float y;
	green_s2(&s->s2, &s->s2.m[s->set], &c, &y);
	return y;
}

static inline float run(void *ctx, float x)
{
	WaveodGreenState_t *s = (WaveodGreenState_t *)ctx;
	return os4_run2(&s->os, x, 0, stage1, stage2, s);
}

void waveod_green_process(void *state, float *data, uint16_t frame_size,
                          volatile uint16_t *knob, uint8_t *bypass_type,
                          uint8_t *module_switch, uint16_t *tap_tempo, uint16_t *ext_param)
{
	WaveodGreenState_t *s = (WaveodGreenState_t *)state;
	uint8_t enabled;
	(void)knob; (void)bypass_type; (void)tap_tempo; (void)ext_param;
	if (!s || !data) return;
	enabled = module_switch ? ((*module_switch != 0U) ? 1U : 0U) : 1U;
	s->set = dk_current(&s->d.cur);
	drive_process(&s->d, data, frame_size, enabled, run, s);
}
