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
 *  - this file builds with -O3 for the audio path; dk_build is shared out-of-line
 *    in waveod_dk.c (compiled -Os) so matrix rebuilds do not inflate DSP ROM.
 */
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
	int i;
	(void)sdram_bytes;
	(void)tap_tempo;
	if (!s) return;
	s->rate = WAVEOD_SAMPLE_RATE;
	s->set = 0U;
	read_knobs(knob, k);
	for (i = 0; i < 4; i++) s->pending_k[i] = k[i];
	drive_init(&s->d, sdram_buf, k, 4);
	dk_init(&s->s1, &MORNING_S1);
	dk_init(&s->s2, &MORNING_S2);
	dk_init(&s->s3, &MORNING_S3);
	os4_init(&s->os);
	s->build_active = 0U;
	s->build_phase = 0U;
	s->build_set = 0U;
	s->build_wait = 0U;
	s->tab_next = 0U;
	s->tab_x = 0.0f;
	build(s, 0U, k);
}

/* Build the tabulated S2 diode port in small chunks (same Newton sequence as dk_tab_build). */
static inline void morning_tab_chunk(WaveodMorningState_t *s, unsigned set, uint16_t k0, uint16_t k1)
{
	dk_stage *st = &s->s2;
	dk_mat_t *m = &st->m[set];
	float qmax = MORNING_TAB_MAX;
	float K = m->K[0][0];
	float x = s->tab_x;
	float tab_s = (float)(MORNING_TAB_N - 1U) / qmax;
	m->tab = s->tab[set];
	m->ntab = (int)MORNING_TAB_N;
	m->tab_s = tab_s;
	for (uint16_t k = k0; k < k1; k++)
	{
		float q = qmax * (float)k / (float)(MORNING_TAB_N - 1U);
		for (int it = 0; it < 40; it++)
		{
			float g;
			float ip = dk_port_i(st, 0, x, &g, 1u);
			float dx = (x - q - K * ip) / (1.0f - K * g);
			if (dx > 0.1f) dx = 0.1f;
			else if (dx < -0.1f) dx = -0.1f;
			x -= dx;
			if (dk_fabsf(dx) < 1.0e-7f) break;
		}
		{
			float g;
			s->tab[set][k] = dk_port_i(st, 0, x, &g, 1u);
		}
	}
	s->tab_x = x;
}

/* Polling runs inside the audio PendSV, so a knob move must not rebuild everything in one
 * block. Wait for the knobs to settle (3 blocks), then spread the rebuild over ~11 blocks
 * (s1, s2, 8x64 table points, s3) and publish only when complete; audio keeps using the
 * previous set meanwhile. */
void waveod_morning_poll(void *state, volatile uint16_t *knob, uint16_t *tap_tempo)
{
	WaveodMorningState_t *s = (WaveodMorningState_t *)state;
	float k[4];
	int i;
	(void)tap_tempo;
	if (!s) return;
	read_knobs(knob, k);

	if (s->build_active)
	{
		int same = 1;
		for (i = 0; i < 4; i++) if (k[i] != s->pending_k[i]) same = 0;
		if (!same)
		{
			/* Knob moved during a rebuild: abort and wait for the new value to settle. */
			s->build_active = 0U;
			s->build_phase = 0U;
			for (i = 0; i < 4; i++) s->pending_k[i] = k[i];
			s->build_wait = 1U;
			return;
		}
	}
	else
	{
		int changed = 0, same = 1;
		for (i = 0; i < 4; i++) if (k[i] != s->d.built[i]) changed = 1;
		if (!changed)
		{
			s->build_wait = 0U;
			return;
		}
		for (i = 0; i < 4; i++) if (k[i] != s->pending_k[i]) same = 0;
		if (!same)
		{
			for (i = 0; i < 4; i++) s->pending_k[i] = k[i];
			s->build_wait = 1U;
			return;
		}
		if (s->build_wait < 3U)
		{
			s->build_wait++;
			return;
		}
		/* Settled: snapshot rotations and start a spread rebuild into the back set. */
		s->build_rot[0] = drive_rot(s->pending_k[0]);
		s->build_rot[1] = drive_rot(s->pending_k[1]);
		s->build_rot[2] = drive_log(drive_rot(s->pending_k[2]));
		s->build_rot[3] = (s->pending_k[3] >= 0.5f) ? 0.0f : 1.0f;
		s->build_set = (uint8_t)(dk_current(&s->d.cur) ^ 1U);
		s->build_phase = 1U;
		s->build_active = 1U;
		s->tab_next = 0U;
		s->tab_x = 0.0f;
		s->build_wait = 0U;
	}

	switch (s->build_phase)
	{
	case 1U:
		dk_build(&s->s1, &s->s1.m[s->build_set], s->d.work, s->build_rot, 2.0f * s->rate);
		s->build_phase = 2U;
		break;
	case 2U:
		dk_build(&s->s2, &s->s2.m[s->build_set], s->d.work, s->build_rot, 4.0f * s->rate);
		s->build_phase = 3U;
		break;
	case 3U:
	{
		uint16_t end = (uint16_t)(s->tab_next + 64U);
		if (end > MORNING_TAB_N) end = MORNING_TAB_N;
		morning_tab_chunk(s, s->build_set, s->tab_next, end);
		s->tab_next = end;
		if (end >= MORNING_TAB_N) s->build_phase = 4U;
		break;
	}
	case 4U:
		dk_build(&s->s3, &s->s3.m[s->build_set], s->d.work, s->build_rot, 2.0f * s->rate);
		for (i = 0; i < 4; i++) s->d.built[i] = s->pending_k[i];
		dk_publish(&s->d.cur, s->build_set);
		s->build_active = 0U;
		s->build_phase = 0U;
		s->d.cooldown = 0U;
		break;
	default:
		s->build_active = 0U;
		s->build_phase = 0U;
		break;
	}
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
