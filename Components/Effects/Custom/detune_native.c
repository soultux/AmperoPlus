/*
 * Optimized native replacement for the stock Detune effect (see detune.h).
 *
 * The stock blob calls pow(2, ...) once per sample (double-precision libm on a
 * single-precision FPU) and cosf() per sample. Here:
 *   - the pitch ratio is recomputed only when the slewed Range changes (once per block);
 *   - |cos(pi*(tap-12)/4072)| is a linear interpolation in a quarter-wave table;
 *   - delay/tap helpers are inlined into a tight mono loop.
 * Parameter scaling, slew, buffers, LPF, mix and bypass semantics follow the
 * decompiled stock implementation (Components/Effects/Decompiled/FX3_MOD/Detune.c).
 */

#include <math.h>
#include <string.h>
#include "detune.h"

#define DETUNE_INV255 0.003921568859368563f
#define DETUNE_SPAN   4072.0f
#define DETUNE_HALF   2036.0f
#define DETUNE_MAXTAP 4084.0f
#define DETUNE_GUARD  12.0f

/* cos(pi/2 * i / 128), i = 0..128 */
static const float s_cos_q[129] = {
	1.000000000f, 0.999924702f, 0.999698819f, 0.999322385f, 0.998795456f, 0.998118113f, 0.997290457f, 0.996312612f,
	0.995184727f, 0.993906970f, 0.992479535f, 0.990902635f, 0.989176510f, 0.987301418f, 0.985277642f, 0.983105487f,
	0.980785280f, 0.978317371f, 0.975702130f, 0.972939952f, 0.970031253f, 0.966976471f, 0.963776066f, 0.960430519f,
	0.956940336f, 0.953306040f, 0.949528181f, 0.945607325f, 0.941544065f, 0.937339012f, 0.932992799f, 0.928506080f,
	0.923879533f, 0.919113852f, 0.914209756f, 0.909167983f, 0.903989293f, 0.898674466f, 0.893224301f, 0.887639620f,
	0.881921264f, 0.876070094f, 0.870086991f, 0.863972856f, 0.857728610f, 0.851355193f, 0.844853565f, 0.838224706f,
	0.831469612f, 0.824589303f, 0.817584813f, 0.810457198f, 0.803207531f, 0.795836905f, 0.788346428f, 0.780737229f,
	0.773010453f, 0.765167266f, 0.757208847f, 0.749136395f, 0.740951125f, 0.732654272f, 0.724247083f, 0.715730825f,
	0.707106781f, 0.698376249f, 0.689540545f, 0.680600998f, 0.671558955f, 0.662415778f, 0.653172843f, 0.643831543f,
	0.634393284f, 0.624859488f, 0.615231591f, 0.605511041f, 0.595699304f, 0.585797857f, 0.575808191f, 0.565731811f,
	0.555570233f, 0.545324988f, 0.534997620f, 0.524589683f, 0.514102744f, 0.503538384f, 0.492898192f, 0.482183772f,
	0.471396737f, 0.460538711f, 0.449611330f, 0.438616239f, 0.427555093f, 0.416429560f, 0.405241314f, 0.393992040f,
	0.382683432f, 0.371317194f, 0.359895037f, 0.348418680f, 0.336889853f, 0.325310292f, 0.313681740f, 0.302005949f,
	0.290284677f, 0.278519689f, 0.266712757f, 0.254865660f, 0.242980180f, 0.231058108f, 0.219101240f, 0.207111376f,
	0.195090322f, 0.183039888f, 0.170961889f, 0.158858143f, 0.146730474f, 0.134580709f, 0.122410675f, 0.110222207f,
	0.098017140f, 0.085797312f, 0.073564564f, 0.061320736f, 0.049067674f, 0.036807223f, 0.024541229f, 0.012271538f,
	0.000000000f,
};

static inline float detune_slew(float cur, float target)
{
	if (cur == target)
	{
		return cur;
	}
	if (target > cur)
	{
		cur += 0.001f;
		if (cur > target) cur = target;
	}
	else
	{
		cur -= 0.001f;
		if (cur < target) cur = target;
	}
	return cur;
}

static inline float detune_wrap_tap(float tap)
{
	while (tap > DETUNE_MAXTAP) tap -= DETUNE_SPAN;
	while (tap < DETUNE_GUARD)  tap += DETUNE_SPAN;
	return tap;
}

static inline float detune_cos_window(float tap0)
{
	float q = (tap0 - DETUNE_GUARD) * (256.0f / DETUNE_SPAN); /* 0..256 */
	float f;
	int32_t k;
	if (q > 128.0f) q = 256.0f - q;                            /* fold to 0..128 (abs cos) */
	k = (int32_t)q;
	if (k < 0) k = 0;
	if (k > 127) k = 127;
	f = q - (float)k;
	return s_cos_q[k] + f * (s_cos_q[k + 1] - s_cos_q[k]);
}

static inline float detune_delay_rw(float *buf, int32_t *w_idx, float sample, float delay)
{
	int32_t d_int = (int32_t)delay;
	float frac = delay - (float)d_int;
	int32_t w_cur, rd, idx_b;
	float s_a, s_b;

	buf[*w_idx] = sample;
	(*w_idx)++;
	w_cur = *w_idx;
	rd = w_cur - d_int;
	if (rd < 0) rd += (int32_t)DETUNE_NATIVE_BUF_SIZE;
	if (w_cur > (int32_t)(DETUNE_NATIVE_BUF_SIZE - 1U)) *w_idx = 0;

	s_a = buf[rd];
	idx_b = rd - 1;
	if (idx_b < 0) idx_b += (int32_t)DETUNE_NATIVE_BUF_SIZE;
	s_b = buf[idx_b];
	return s_a * (1.0f - frac) + s_b * frac;
}

static void detune_update_ratio(DetuneNativeState_t *s)
{
	float semitones;
	float ratio;

	if (s->ratio_range == s->range_cur)
	{
		return;
	}
	semitones = s->range_cur - 0.5f;
	ratio = (float)pow(2.0, (double)(semitones / 12.0f));
	s->ratio = ratio;
	s->tap_inc = (ratio != 1.0f) ? (1.0f - ratio) : 0.0f;
	s->ratio_range = s->range_cur;
}

void detune_native_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                        volatile uint16_t *knob, uint16_t *tap_tempo)
{
	DetuneNativeState_t *s = (DetuneNativeState_t *)state;
	float *base = (float *)sdram_buf;
	(void)tap_tempo;
	if (!s || !base || (sdram_bytes < DETUNE_NATIVE_SDRAM_BYTES))
	{
		return;
	}
	memset(s, 0, sizeof(*s));
	memset(base, 0, DETUNE_NATIVE_SDRAM_BYTES);
	s->buf0 = base;
	s->buf1 = base + DETUNE_NATIVE_BUF_SIZE;
	s->range_cur = (float)(knob ? knob[0] : 0U) * DETUNE_INV255;
	s->wet_cur   = (float)(knob ? knob[1] : 0U) * DETUNE_INV255;
	s->dry_cur   = (float)(knob ? knob[2] : 0U) * DETUNE_INV255;
	{
		float semitones = s->range_cur - 0.5f;
		float ratio = (float)pow(2.0, (double)(semitones / 12.0f));
		s->ratio = ratio;
		s->ratio_range = s->range_cur;
		s->tap_inc = (ratio != 1.0f) ? (1.0f - ratio) : 0.0f;
	}
}

void detune_native_process(void *state, float *data, uint16_t frame_size,
                           volatile uint16_t *knob, uint8_t *bypass_type,
                           uint8_t *module_switch, uint16_t *tap_tempo,
                           uint16_t *ext_param)
{
	DetuneNativeState_t *s = (DetuneNativeState_t *)state;
	float range_target, wet_target, dry_target;
	float delay_tap0, tap_inc, wet_mix, dry_mix;
	float ratio, lpf_x1, lpf_y1;
	float *buf0, *buf1;
	int32_t w0, w1;
	uint16_t i;
	(void)bypass_type;
	(void)tap_tempo;
	(void)ext_param;

	if (!s || !data || !s->buf0 || !s->buf1)
	{
		return;
	}

	range_target = (float)(knob ? knob[0] : 0U) * DETUNE_INV255;
	wet_target   = (float)(knob ? knob[1] : 0U) * DETUNE_INV255;
	dry_target   = (float)(knob ? knob[2] : 0U) * DETUNE_INV255;

	s->range_cur = detune_slew(s->range_cur, range_target);
	s->wet_cur   = detune_slew(s->wet_cur, wet_target);
	s->dry_cur   = detune_slew(s->dry_cur, dry_target);
	detune_update_ratio(s);

	if (frame_size == 0U)
	{
		return;
	}
	if (module_switch && (*module_switch == 0U))
	{
		return;
	}

	ratio = s->ratio;
	tap_inc = s->tap_inc;
	delay_tap0 = s->delay_tap0;
	wet_mix = s->wet_cur * 0.7f;
	dry_mix = s->dry_cur;
	lpf_x1 = s->lpf_x1;
	lpf_y1 = s->lpf_y1;
	buf0 = s->buf0;
	buf1 = s->buf1;
	w0 = s->w_idx0;
	w1 = s->w_idx1;

	for (i = 0U; i < frame_size; i += 2U)
	{
		float x_in = data[i];
		float tap0, tap1, grain0, grain1, w, xfade, y_lpf, out;

		if (ratio != 1.0f)
		{
			delay_tap0 = detune_wrap_tap(delay_tap0 + tap_inc);
		}
		else
		{
			delay_tap0 = DETUNE_HALF + DETUNE_GUARD; /* 2048 */
		}
		tap0 = delay_tap0;
		tap1 = detune_wrap_tap(tap0 + DETUNE_HALF);

		grain0 = detune_delay_rw(buf0, &w0, x_in, tap0);
		grain1 = detune_delay_rw(buf1, &w1, x_in, tap1);

		w = detune_cos_window(tap0);
		xfade = (1.0f - w) * grain0 + w * grain1;

		y_lpf = 0.5347844f * xfade + 0.5347844f * lpf_x1 - 0.06956889f * lpf_y1;
		lpf_x1 = xfade;
		lpf_y1 = y_lpf;

		out = y_lpf * wet_mix + x_in * dry_mix;
		data[i] = out;
		data[i + 1U] = out;
	}

	s->delay_tap0 = delay_tap0;
	s->lpf_x1 = lpf_x1;
	s->lpf_y1 = lpf_y1;
	s->w_idx0 = w0;
	s->w_idx1 = w1;
}
