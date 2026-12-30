/*
 * Modulators engine for MainDSP (Build 013), adapted from zxmarcos/waveod
 * src/engine/modulators.c (MIT License, Copyright (c) 2026 Marcos Medeiros).
 * Runs once per audio block, computes LFO / ENV / SEQ / ADSR values and applies
 * the enabled routes to the block's parameter copy (additive, clamped).
 */

#include "modulators.h"

#define ME_RATE       44100.0f
#define TWO_PI_F      6.28318531f
#define PICK_RISE     2.0f
#define PICK_GUARD_MS 30U

#define MST_IDLE      0U
#define MST_ATTACK    1U
#define MST_DECAY     2U
#define MST_SUSTAIN   3U
#define MST_RELEASE   4U

enum { MS_SINE = 0, MS_TRIANGLE, MS_SQUARE, MS_SAW_UP, MS_SAW_DOWN, MS_RANDOM, MS_SMOOTH };

struct mod_state
{
	float phase;
	uint32_t cycle;
	float from, to;
	float env;
	float value;
	uint32_t seed;
	uint8_t edges, taps;
	uint8_t edges_seen, taps_seen;
	uint8_t stage;
	uint8_t shot;
	uint8_t open;
	float start;
	float t;
	float slow;
	uint32_t since;
};

typedef struct
{
	ModDspConfig_t cfg;
	uint8_t restart;
	volatile uint8_t edges[MOD_COUNT];
	volatile uint8_t taps[MOD_COUNT];
	struct mod_state st[MOD_COUNT];
	float value[MOD_COUNT];
} ModEngineState_t;

static ModEngineState_t g_me;

/* beats of the note divisions 1/1 .. 1/16 (matches waveod) */
static const float s_division_beats[11] = {
	4.0f, 2.0f, 3.0f, 4.0f / 3.0f, 1.0f, 1.5f, 2.0f / 3.0f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f
};

static inline float me_clamp(float x, float lo, float hi)
{
	return x < lo ? lo : x > hi ? hi : x;
}

static inline float me_exp2(float x)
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

static inline float me_log2(float x)
{
	if (!(x > 0.0f)) return -127.0f;
	union { float f; uint32_t u; } v;
	v.f = x;
	{
		int e = (int)((v.u >> 23) & 0xff) - 127;
		float m, t, t2, ln;
		v.u = (v.u & 0x007fffffu) | 0x3f800000u;
		m = v.f;
		t = (m - 1.0f) / (m + 1.0f);
		t2 = t * t;
		ln = 2.0f * t * (1.0f + t2 * (0.33333333f + t2 * (0.2f + t2 * (0.14285714f + t2 * 0.11111111f))));
		return (float)e + ln * 1.44269504f;
	}
}

static inline float me_to_db(float x)
{
	return 6.02059991f * me_log2(x);
}

static inline float me_from_db(float db)
{
	return me_exp2(db * 0.16609640474f);
}

static float cos_turns(float x)
{
	float s = 1.0f;
	x -= (float)(int)x;
	if (x < 0.0f) x += 1.0f;
	if (x > 0.5f) x = 1.0f - x;
	if (x > 0.25f)
	{
		x = 0.5f - x;
		s = -1.0f;
	}
	{
		float a = x * TWO_PI_F, a2 = a * a;
		return s * (1.0f - a2 * (0.5f - a2 * (1.0f / 24.0f - a2 * (1.0f / 720.0f - a2 * (1.0f / 40320.0f)))));
	}
}

static float random01(uint32_t *seed)
{
	uint32_t x = *seed ? *seed : 0x9E3779B9u;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*seed = x;
	return (float)(x >> 8) * (1.0f / 16777216.0f);
}

static float period(const ModulatorCfg_t *m, uint32_t beat_ms)
{
	if ((m->sync >= 1U) && (m->sync <= MOD_SYNC_MAX))
	{
		float ms = (float)(beat_ms & 0xffffu) * s_division_beats[m->sync - 1U];
		return ms > 1.0f ? ms * (ME_RATE / 1000.0f) : ME_RATE;
	}
	{
		float hz = me_clamp((float)m->rate * 0.01f, 0.01f, 50.0f);
		return ME_RATE / hz;
	}
}

static void mod_reset(struct mod_state *s, const ModulatorCfg_t *m)
{
	uint32_t seed = s->seed ? s->seed : 0x1234567u;
	uint8_t edges = s->edges, taps = s->taps;
	memset(s, 0, sizeof(*s));
	s->seed = seed;
	s->edges = s->edges_seen = edges;
	s->taps = s->taps_seen = taps;
	s->phase = (m->type == MOD_TYPE_LFO) ? ((float)m->phase * 0.01f) : 0.0f;
	s->from = random01(&s->seed);
	s->to = random01(&s->seed);
	s->since = 0x7fffffffu;
}

static float lfo(const struct mod_state *s, const ModulatorCfg_t *m)
{
	float p = s->phase;
	switch (m->shape)
	{
	case MS_TRIANGLE: return (p < 0.5f) ? (2.0f * p) : (2.0f - 2.0f * p);
	case MS_SQUARE:   return (p < 0.5f) ? 1.0f : 0.0f;
	case MS_SAW_UP:   return p;
	case MS_SAW_DOWN: return 1.0f - p;
	case MS_RANDOM:   return s->to;
	case MS_SMOOTH:   return s->from + (s->to - s->from) * (0.5f - 0.5f * cos_turns(0.5f * p));
	default:          return 0.5f - 0.5f * cos_turns(p);
	}
}

static float seq(const struct mod_state *s, const ModulatorCfg_t *m)
{
	int n = (m->steps >= 1U && m->steps <= MOD_STEPS_MAX) ? (int)m->steps : (int)MOD_STEPS_MAX;
	int i = (int)(s->cycle % (uint32_t)n);
	int prev = (i + n - 1) % n;
	float v = (float)(m->step[i] > 100U ? 100U : m->step[i]) * 0.01f;
	float g = (float)(m->glide > 100U ? 100U : m->glide) * 0.01f;
	if ((g > 0.0f) && (s->phase < g) && (s->cycle > 0U))
	{
		float u = (float)(m->step[prev] > 100U ? 100U : m->step[prev]) * 0.01f;
		return u + (v - u) * (s->phase / g);
	}
	return v;
}

static float mod_bend(int c, float x)
{
	float k = (float)c * 0.05f;
	if ((k > -1e-3f) && (k < 1e-3f))
	{
		return x;
	}
	return (1.0f - me_exp2(-k * x * 1.44269504f)) / (1.0f - me_exp2(-k * 1.44269504f));
}

static float samples(unsigned ms)
{
	float n = (float)(ms > MOD_ADSR_MS ? MOD_ADSR_MS : ms) * (ME_RATE / 1000.0f);
	return n < 1.0f ? 1.0f : n;
}

static void stage_set(struct mod_state *s, uint8_t st, float from)
{
	s->stage = st;
	s->start = from;
	s->t = 0.0f;
}

static void adsr_attack(struct mod_state *s, const ModulatorCfg_t *m, int shot)
{
	(void)m;
	s->shot = (uint8_t)shot;
	stage_set(s, MST_ATTACK, s->value);
}

static void adsr_release(struct mod_state *s)
{
	s->open = 0U;
	if ((s->stage != MST_IDLE) && (s->stage != MST_RELEASE))
	{
		stage_set(s, MST_RELEASE, s->value);
	}
}

static void adsr_trigger(struct mod_state *s, const ModulatorCfg_t *m, int down, int tap)
{
	uint8_t trig = m->trig;
	if (trig == MOD_TRIG_LATCH)
	{
		if (!down) return;
		if (s->open)
		{
			adsr_release(s);
		}
		else
		{
			s->open = 1U;
			adsr_attack(s, m, 0);
		}
	}
	else if ((trig == MOD_TRIG_SHOT) || (trig == MOD_TRIG_PICK) || tap)
	{
		if (down) adsr_attack(s, m, 1);
	}
	else if (down)
	{
		s->open = 1U;
		adsr_attack(s, m, 0);
	}
	else if (s->open)
	{
		adsr_release(s);
	}
}

static float block_peak(const float *in, int floats)
{
	float peak = 0.0f;
	for (int k = 0; k < floats; k++)
	{
		float a = in[k] < 0.0f ? -in[k] : in[k];
		if (a > peak) peak = a;
	}
	return peak;
}

static int pick_detect(struct mod_state *s, float db, const float *in, int floats, int frames, float *peak)
{
	float p = block_peak(in, floats);
	float thr = me_from_db(db);
	uint32_t guard = (uint32_t)((PICK_GUARD_MS * (uint32_t)ME_RATE) / 1000U);
	int pick = (s->since >= guard) && (p >= thr) && (p >= PICK_RISE * s->slow);
	s->since = pick ? 0U : ((s->since < 0x7fffffffu - (uint32_t)frames) ? (s->since + (uint32_t)frames) : s->since);
	{
		float ms = (p > s->slow) ? 5.0f : 80.0f;
		float c = me_exp2(-1442.69504f * (float)frames / (ms * ME_RATE));
		s->slow = p + (s->slow - p) * c;
	}
	*peak = p;
	return pick;
}

static float adsr_run(struct mod_state *s, const ModulatorCfg_t *m, const float *in, int floats, int frames)
{
	float sus = (float)(m->sustain > 100U ? 100U : m->sustain) * 0.01f;
	float left = (float)frames;
	int b0, b1, b2;

	while (s->edges_seen != s->edges)
	{
		s->edges_seen++;
		adsr_trigger(s, m, (int)(s->edges_seen & 1U), 0);
	}
	if (s->taps_seen != s->taps)
	{
		s->taps_seen = s->taps;
		adsr_trigger(s, m, 1, 1);
	}
	{
		float pick_peak = 0.0f;
		if ((m->trig == MOD_TRIG_PICK) && pick_detect(s, -(float)(60U - m->thresh), in, floats, frames, &pick_peak))
		{
			adsr_trigger(s, m, 1, 1);
		}
	}
	b0 = ((int)m->curve[0] - 50) * 2;
	b1 = ((int)m->curve[1] - 50) * 2;
	b2 = ((int)m->curve[2] - 50) * 2;
	for (;;)
	{
		float len, to;
		int c;
		switch (s->stage)
		{
		case MST_ATTACK:
			len = samples(m->attack) * (1.0f - s->start);
			to = 1.0f; c = b0;
			break;
		case MST_DECAY:
			len = samples(m->decay); to = sus; c = b1;
			break;
		case MST_RELEASE:
			len = samples(m->release); to = 0.0f; c = b2;
			break;
		case MST_SUSTAIN:
			s->value = sus;
			if (!s->shot) return sus;
			len = samples(m->hold);
			if (s->t + left < len)
			{
				s->t += left;
				return sus;
			}
			left -= len - s->t;
			stage_set(s, MST_RELEASE, sus);
			continue;
		default:
			s->value = 0.0f;
			return 0.0f;
		}
		if (len < 1.0f) len = 1.0f;
		if (s->t + left < len)
		{
			s->t += left;
			s->value = s->start + (to - s->start) * mod_bend(c, s->t / len);
			return s->value;
		}
		left -= len - s->t;
		s->value = to;
		stage_set(s, (s->stage == MST_ATTACK) ? MST_DECAY : ((s->stage == MST_DECAY) ? MST_SUSTAIN : MST_IDLE), to);
	}
}

static float mod_step(struct mod_state *s, const ModulatorCfg_t *m, const float *in, int floats, int frames, uint32_t beat_ms)
{
	if (m->type == MOD_TYPE_ADSR)
	{
		return adsr_run(s, m, in, floats, frames);
	}
	if (m->type == MOD_TYPE_ENV)
	{
		float peak = block_peak(in, floats);
		float ms = (peak > s->env) ? (float)m->attack : (float)m->release;
		float c = (ms > 0.0f) ? me_exp2(-1442.69504f * (float)frames / (ms * ME_RATE)) : 0.0f;
		float db;
		s->env = peak + (s->env - peak) * c;
		db = me_to_db(s->env) + (float)((int)m->sens - 20);
		s->value = me_clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
		return s->value;
	}
	if (m->type == MOD_TYPE_LFO)
	{
		s->value = lfo(s, m);
	}
	else if (m->type == MOD_TYPE_SEQ)
	{
		s->value = seq(s, m);
	}
	else
	{
		s->value = 0.0f;
		return 0.0f;
	}
	s->phase += (float)frames / period(m, beat_ms);
	while (s->phase >= 1.0f)
	{
		s->phase -= 1.0f;
		s->cycle++;
		s->from = s->to;
		s->to = random01(&s->seed);
	}
	return s->value;
}

void ModEngineReset(void)
{
	memset(&g_me, 0, sizeof(g_me));
	for (uint8_t i = 0U; i < MOD_COUNT; i++)
	{
		ModulatorSetTypeDefaults(&g_me.cfg.mod[i], MOD_TYPE_OFF);
	}
	g_me.restart = 1U;
}

void ModEngineSetConfig(const ModDspConfig_t *cfg, uint8_t restart)
{
	if (!cfg)
	{
		return;
	}
	g_me.cfg = *cfg;
	if (restart)
	{
		g_me.restart = 1U;
		for (uint8_t i = 0U; i < MOD_COUNT; i++)
		{
			g_me.edges[i] = 0U;
			g_me.taps[i] = 0U;
			g_me.st[i].edges = 0U;
			g_me.st[i].taps = 0U;
		}
	}
}

void ModEngineTrigger(uint8_t mod, uint8_t action)
{
	if (mod >= MOD_COUNT)
	{
		return;
	}
	if (action == MOD_ACTION_TAP)
	{
		g_me.taps[mod]++;
	}
	else if ((action == MOD_ACTION_GATE_DOWN) || (action == MOD_ACTION_GATE_UP))
	{
		g_me.edges[mod]++;
	}
}

float ModEngineValue(uint8_t mod)
{
	return (mod < MOD_COUNT) ? g_me.value[mod] : 0.0f;
}

void ModEngineRun(const float *audio, uint16_t total_floats, uint32_t beat_ms,
                  uint16_t params[MOD_BLOCK_COUNT][MOD_PARAMS_PER_BLOCK])
{
	int frames = (int)(total_floats >> 1);
	uint8_t i, k;

	if (!params)
	{
		return;
	}
	if (g_me.restart)
	{
		for (i = 0U; i < MOD_COUNT; i++)
		{
			mod_reset(&g_me.st[i], &g_me.cfg.mod[i]);
		}
		g_me.restart = 0U;
	}
	for (i = 0U; i < MOD_COUNT; i++)
	{
		g_me.st[i].edges = g_me.edges[i];
		g_me.st[i].taps = g_me.taps[i];
		if (g_me.cfg.mod[i].type == MOD_TYPE_OFF)
		{
			g_me.value[i] = 0.0f;
		}
		else
		{
			g_me.value[i] = mod_step(&g_me.st[i], &g_me.cfg.mod[i], audio, (int)total_floats, frames, beat_ms);
		}
	}
	for (k = 0U; k < MOD_ROUTE_COUNT; k++)
	{
		const ModDspRoute_t *r = &g_me.cfg.route[k];
		uint32_t cur, val;
		if ((r->enabled == 0U) || (r->slot >= MOD_BLOCK_COUNT) || (r->param >= MOD_PARAMS_PER_BLOCK) || (r->mod >= MOD_COUNT))
		{
			continue;
		}
		cur = (uint32_t)params[r->slot][r->param];
		val = cur + (uint32_t)(g_me.value[r->mod] * (float)r->span + 0.5f);
		if (val > (uint32_t)r->max)
		{
			val = (uint32_t)r->max;
		}
		params[r->slot][r->param] = (uint16_t)val;
	}
}
