/*
 * Morning Glory (Marshall Blues Breaker + JHS-style clean output gain stage)
 * circuit model for the Champs Lab Ampero Mini native FX framework.
 * Netlist generated with the waveod tools/circuits (MIT, Copyright (c) 2026
 * Marcos Medeiros) DK-method generator from the published Blues Breaker /
 * Aion Cerulean Morning Glory schematics.
 *   Drive, Tone, Level, Hi Cut (Off/On)
 *
 * Build 022 performance pass:
 *  - S2's two series 1N4148 antiparallel pairs are collapsed into one equivalent
 *    single pair (nvt x2) and tabulated per knob setting, eliminating the 2-port
 *    Newton solve (and its exp/div) from the 4x audio path;
 *  - the three stages and the 2x/4x half-band chain run in one inlined per-block
 *    loop (no per-sample function-pointer callbacks);
 *  - this file builds with -O3 for the audio path while dk_build keeps -Os via
 *    DK_BUILD_ATTR so matrix rebuilds do not inflate DSP ROM.
 */
#if defined(__GNUC__) && !defined(__clang__)
#define DK_BUILD_ATTR __attribute__((optimize("Os")))
#endif
#include "waveod_drive.h"
#include "circuits/morning.h"

#define MORNING_TAB_N   WAVEOD_TAB_N
#define MORNING_TAB_MAX 32.0f

static void build(WaveodMorningState_t *s, unsigned set, const float *k)
{
	float rot[4];
	rot[0] = drive_rot(k[0]);                    /* Drive 100kB linear */
	rot[1] = drive_rot(k[1]);                    /* Tone 25kB linear */
	rot[2] = drive_log(drive_rot(k[2]));         /* Level 100kA audio taper */
	rot[3] = (k[3] >= 0.5f) ? 0.0f : 1.0f;       /* Hi Cut ON: 470p direct, OFF: 100k series */
	dk_build(&s->s1, &s->s1.m[set], s->d.work, rot, 2.0f * s->rate);
	dk_build(&s->s2, &s->s2.m[set], s->d.work, rot, 4.0f * s->rate);
	dk_tab_build(&s->s2, &s->s2.m[set], s->tab[set], MORNING_TAB_N, MORNING_TAB_MAX);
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

static inline __attribute__((always_inline)) float s1_run(WaveodMorningState_t *s, float u)
{
	const dk_mat_t *m = &s->s1.m[s->set];
	float h0 = s->s1.h[0], h1 = s->s1.h[1], h2 = s->s1.h[2], h3 = s->s1.h[3], h4 = s->s1.h[4];
	float y = m->M[0][0] * u
	        + m->L[0][0] * h0 + m->L[0][1] * h1 + m->L[0][2] * h2 + m->L[0][3] * h3 + m->L[0][4] * h4;
	float n0 = m->B[0][0] * u + m->A[0][0] * h0 + m->A[0][1] * h1 + m->A[0][2] * h2 + m->A[0][3] * h3 + m->A[0][4] * h4;
	float n1 = m->B[1][0] * u + m->A[1][0] * h0 + m->A[1][1] * h1 + m->A[1][2] * h2 + m->A[1][3] * h3 + m->A[1][4] * h4;
	float n2 = m->B[2][0] * u + m->A[2][0] * h0 + m->A[2][1] * h1 + m->A[2][2] * h2 + m->A[2][3] * h3 + m->A[2][4] * h4;
	float n3 = m->B[3][0] * u + m->A[3][0] * h0 + m->A[3][1] * h1 + m->A[3][2] * h2 + m->A[3][3] * h3 + m->A[3][4] * h4;
	float n4 = m->B[4][0] * u + m->A[4][0] * h0 + m->A[4][1] * h1 + m->A[4][2] * h2 + m->A[4][3] * h3 + m->A[4][4] * h4;
	s->s1.h[0] = n0; s->s1.h[1] = n1; s->s1.h[2] = n2; s->s1.h[3] = n3; s->s1.h[4] = n4;
	return y;
}

static inline __attribute__((always_inline)) float s2_run(WaveodMorningState_t *s, float u)
{
	const dk_mat_t *m = &s->s2.m[s->set];
	float h0 = s->s2.h[0], h1 = s->s2.h[1], h2 = s->s2.h[2];
	float q = m->E[0][0] * u + m->D[0][0] * h0 + m->D[0][1] * h1 + m->D[0][2] * h2;
	float ic = dk_tab_read(m, q);
	float y = m->M[0][0] * u + m->L[0][0] * h0 + m->L[0][1] * h1 + m->L[0][2] * h2 + m->N[0][0] * ic;
	float n0 = m->B[0][0] * u + m->A[0][0] * h0 + m->A[0][1] * h1 + m->A[0][2] * h2 + m->C[0][0] * ic;
	float n1 = m->B[1][0] * u + m->A[1][0] * h0 + m->A[1][1] * h1 + m->A[1][2] * h2 + m->C[1][0] * ic;
	float n2 = m->B[2][0] * u + m->A[2][0] * h0 + m->A[2][1] * h1 + m->A[2][2] * h2 + m->C[2][0] * ic;
	s->s2.h[0] = n0; s->s2.h[1] = n1; s->s2.h[2] = n2;
	s->s2.i[0] = ic;
	return y;
}

static inline __attribute__((always_inline)) float s3_run(WaveodMorningState_t *s, float u)
{
	const dk_mat_t *m = &s->s3.m[s->set];
	float h0 = s->s3.h[0], h1 = s->s3.h[1], h2 = s->s3.h[2];
	float y = m->M[0][0] * u + m->L[0][0] * h0 + m->L[0][1] * h1 + m->L[0][2] * h2;
	float n0 = m->B[0][0] * u + m->A[0][0] * h0 + m->A[0][1] * h1 + m->A[0][2] * h2;
	float n1 = m->B[1][0] * u + m->A[1][0] * h0 + m->A[1][1] * h1 + m->A[1][2] * h2;
	float n2 = m->B[2][0] * u + m->A[2][0] * h0 + m->A[2][1] * h1 + m->A[2][2] * h2;
	s->s3.h[0] = n0; s->s3.h[1] = n1; s->s3.h[2] = n2;
	return y;
}

static inline __attribute__((always_inline)) float hb_sym_f(const float *w)
{
	float acc = 0.0f;
	for (int j = 0; j < HB_TAPS; j++)
		acc += HB[HB_TAPS - 1 - j] * (w[j] + w[HB_N - 1 - j]);
	return acc;
}

static inline __attribute__((always_inline)) float hb2_sym_f(const float *w)
{
	float acc = 0.0f;
	for (int j = 0; j < HB2_TAPS; j++)
		acc += HB2[HB2_TAPS - 1 - j] * (w[j] + w[HB2_N - 1 - j]);
	return acc;
}

static inline __attribute__((always_inline)) float morning_run(WaveodMorningState_t *s, float x)
{
	os4_t *o = &s->os;
	float va, vb;

	o->up_h[o->up_p] = o->up_h[o->up_p + HB_N] = x;
	{
		const float *w = &o->up_h[o->up_p];
		float u0 = 2.0f * HB_CENTER * w[HB_TAPS - 1];
		float u1 = 2.0f * hb_sym_f(w);
		o->up_p = o->up_p == 0 ? HB_N - 1 : o->up_p - 1;
		for (int ph = 0; ph < 2; ph++) {
			float s2in = ph == 0 ? u1 : u0;
			float g = s1_run(s, s2in);
			float t0, t1, a, b, ys, h;
			o->up2_h[o->up2_p] = o->up2_h[o->up2_p + HB2_N] = g;
			{
				const float *w2 = &o->up2_h[o->up2_p];
				t0 = w2[HB2_TAPS - 1];
				t1 = 2.0f * hb2_sym_f(w2);
			}
			o->up2_p = o->up2_p == 0 ? HB2_N - 1 : o->up2_p - 1;
			a = s2_run(s, t1);
			b = s2_run(s, t0);
			o->dn2_a[o->dn2_p] = o->dn2_a[o->dn2_p + HB2_N] = a;
			o->dn2_b[o->dn2_p] = o->dn2_b[o->dn2_p + HB2_N] = b;
			ys = 0.5f * o->dn2_b[o->dn2_p + HB2_TAPS] + hb2_sym_f(&o->dn2_a[o->dn2_p]);
			o->dn2_p = o->dn2_p == 0 ? HB2_N - 1 : o->dn2_p - 1;
			h = s3_run(s, ys);
			if (ph == 0) va = h; else vb = h;
		}
	}
	o->dn_a[o->dn_p] = o->dn_a[o->dn_p + HB_N] = va;
	o->dn_b[o->dn_p] = o->dn_b[o->dn_p + HB_N] = vb;
	{
		float y = HB_CENTER * o->dn_b[o->dn_p + HB_TAPS] + hb_sym_f(&o->dn_a[o->dn_p]);
		o->dn_p = o->dn_p == 0 ? HB_N - 1 : o->dn_p - 1;
		return y;
	}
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
	{
		float target = enabled ? 1.0f : 0.0f;
		int frames = (int)(frame_size >> 1);
		if (frames <= 0) return;
		if (s->d.on < 0.0f) s->d.on = target;
		if (s->d.on == 0.0f && target == 0.0f) return;
		if (s->d.on == 1.0f && target == 1.0f) {
			for (int f = 0; f < frames; f++) {
				float u = 0.5f * (data[2 * f] + data[2 * f + 1]) * DRIVE_VIN;
				float y = morning_run(s, u) * (1.0f / DRIVE_VIN);
				data[2 * f] = data[2 * f + 1] = y;
			}
			return;
		}
		{
			float on = s->d.on, step = (target - on) / (float)frames;
			for (int f = 0; f < frames; f++) {
				float l = data[2 * f], r = data[2 * f + 1];
				float y = morning_run(s, 0.5f * (l + r) * DRIVE_VIN) * (1.0f / DRIVE_VIN);
				on += step;
				data[2 * f] = l + on * (y - l);
				data[2 * f + 1] = r + on * (y - r);
			}
			s->d.on = target;
		}
	}
}
