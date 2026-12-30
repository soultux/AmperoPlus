/*
 * Champs Lab Build 013 - per-preset Modulators (inspired by zxmarcos/waveod, MIT).
 * Shared data model, flash container (312 bytes/preset), DSP compiled config and engine API.
 */

#ifndef __MODULATORS_H
#define __MODULATORS_H

#include <stdint.h>
#include <string.h>

#define MODULATORS_MAGIC        0x4D4FU /* 'MO' little-endian */
#define MODULATORS_VERSION      1U
#define MOD_COUNT               4U
#define MOD_ROUTES_PER_MOD      4U
#define MOD_ROUTE_COUNT         (MOD_COUNT * MOD_ROUTES_PER_MOD) /* 16 */
#define MOD_STEPS_MAX           16U
#define MOD_BLOCK_COUNT         9U
#define MOD_PARAMS_PER_BLOCK    15U
#define MOD_ADSR_MS             10000U
#define MOD_SYNC_MAX            11U

/* Modulator types */
#define MOD_TYPE_OFF            0U
#define MOD_TYPE_LFO            1U
#define MOD_TYPE_ENV            2U
#define MOD_TYPE_SEQ            3U
#define MOD_TYPE_ADSR           4U
#define MOD_TYPE_COUNT          5U

/* LFO shapes */
#define MOD_SHAPE_SINE          0U
#define MOD_SHAPE_TRIANGLE      1U
#define MOD_SHAPE_SQUARE        2U
#define MOD_SHAPE_SAW_UP        3U
#define MOD_SHAPE_SAW_DOWN      4U
#define MOD_SHAPE_RANDOM        5U
#define MOD_SHAPE_SMOOTH        6U
#define MOD_SHAPE_COUNT         7U

/* ADSR trigger modes */
#define MOD_TRIG_HOLD           0U
#define MOD_TRIG_LATCH          1U
#define MOD_TRIG_SHOT           2U
#define MOD_TRIG_PICK           3U
#define MOD_TRIG_COUNT          4U

/* Trigger actions sent MCU -> DSP */
#define MOD_ACTION_GATE_DOWN    1U
#define MOD_ACTION_GATE_UP      2U
#define MOD_ACTION_TAP          3U

/* 44-byte modulator configuration */
typedef struct
{
	uint8_t  type;        /* MOD_TYPE_* */
	uint8_t  shape;       /* MOD_SHAPE_* (LFO) */
	uint8_t  sync;        /* 0 = free rate, 1..11 = note division of tap tempo */
	uint8_t  trig;        /* MOD_TRIG_* (ADSR) */
	uint8_t  steps;       /* 1..16 (SEQ) */
	uint8_t  phase;       /* 0..99 % start phase (LFO) */
	uint8_t  glide;       /* 0..100 % of step (SEQ) */
	uint8_t  sens;        /* 0..60 => -20..+40 dB (ENV) */
	uint8_t  thresh;      /* 0..60 => -60..0 dB (PICK level) */
	uint8_t  curve[3];    /* 0..100, 50 = straight (ADSR attack/decay/release bend) */
	uint8_t  pad0[2];
	uint16_t rate;        /* 0.05..20 Hz * 100 (LFO/SEQ) */
	uint16_t attack;      /* ms 1..2000 (ENV/ADSR) */
	uint16_t decay;       /* ms 1..2000 (ADSR) */
	uint16_t sustain;     /* 0..100 (ADSR) */
	uint16_t release;     /* ms 1..4000 (ENV/ADSR) */
	uint16_t hold;        /* ms 0..10000 (ADSR one-shot hold) */
	uint8_t  step[MOD_STEPS_MAX]; /* 0..100 per step (SEQ) */
	uint8_t  pad1[2];
} ModulatorCfg_t;

/* 8-byte route from MCU UI */
typedef struct
{
	uint8_t enabled;
	uint8_t slot;     /* 0..8 */
	uint8_t param;    /* 0..14 */
	uint8_t depth;    /* 0..100 % of parameter range */
	uint8_t pad[4];
} ModRouteCfg_t;

/* 312-byte per-preset flash container */
typedef struct
{
	uint16_t       magic;
	uint8_t        version;
	uint8_t        reserved0;
	ModulatorCfg_t mod[MOD_COUNT];
	ModRouteCfg_t  route[MOD_ROUTE_COUNT];
	uint16_t       crc16;
	uint16_t       reserved1;
} PresetModulators_t;

/* 8-byte route compiled by MCU for DSP (DSP parameter units) */
typedef struct
{
	uint8_t  enabled;
	uint8_t  slot;
	uint8_t  param;
	uint8_t  mod;
	uint16_t span;    /* depth% of max_dsp */
	uint16_t max;     /* parameter maximum in DSP units */
} ModDspRoute_t;

/* 304-byte config sent to MainDSP */
typedef struct
{
	ModulatorCfg_t mod[MOD_COUNT];
	ModDspRoute_t  route[MOD_ROUTE_COUNT];
} ModDspConfig_t;

/* 7-byte chunk header / payload is sent nibble-encoded over SPI. */
#define MOD_CONFIG_CHUNK_BYTES  28U
#define MOD_CONFIG_CHUNKS       ((sizeof(ModDspConfig_t) + MOD_CONFIG_CHUNK_BYTES - 1U) / MOD_CONFIG_CHUNK_BYTES)

#define MOD_STATIC_ASSERT(name, cond) typedef char mod_static_assert_##name[(cond) ? 1 : -1]
MOD_STATIC_ASSERT(mod_cfg_size, sizeof(ModulatorCfg_t) == 44U);
MOD_STATIC_ASSERT(mod_route_size, sizeof(ModRouteCfg_t) == 8U);
MOD_STATIC_ASSERT(mod_preset_size, sizeof(PresetModulators_t) == 312U);
MOD_STATIC_ASSERT(mod_dsp_route_size, sizeof(ModDspRoute_t) == 8U);
MOD_STATIC_ASSERT(mod_dsp_cfg_size, sizeof(ModDspConfig_t) == 304U);

static inline uint16_t ModulatorsComputeCrc16(const PresetModulators_t *pm)
{
	const uint8_t *p = (const uint8_t *)pm;
	uint32_t len = (uint32_t)sizeof(PresetModulators_t) - 4U; /* crc16 + reserved1 */
	uint16_t crc = 0xFFFFU;
	uint32_t i;
	uint8_t b;
	for (i = 0U; i < len; i++)
	{
		crc ^= (uint16_t)((uint16_t)p[i] << 8);
		for (b = 0U; b < 8U; b++)
		{
			if (crc & 0x8000U)
			{
				crc = (uint16_t)((crc << 1) ^ 0x1021U);
			}
			else
			{
				crc = (uint16_t)(crc << 1);
			}
		}
	}
	return crc;
}

static inline uint8_t ModulatorsIsValid(const PresetModulators_t *pm)
{
	if (!pm)
	{
		return 0U;
	}
	if ((pm->magic != MODULATORS_MAGIC) || (pm->version != MODULATORS_VERSION))
	{
		return 0U;
	}
	return (ModulatorsComputeCrc16(pm) == pm->crc16) ? 1U : 0U;
}

static inline void ModulatorSetTypeDefaults(ModulatorCfg_t *m, uint8_t type)
{
	if (!m)
	{
		return;
	}
	memset(m, 0, sizeof(*m));
	m->type = type;
	m->steps = 8U;
	m->sens = 20U;       /* 0 dB */
	m->thresh = 30U;     /* -30 dB */
	m->curve[0] = 50U;
	m->curve[1] = 50U;
	m->curve[2] = 50U;
	m->rate = 100U;      /* 1.00 Hz */
	m->attack = 10U;
	m->decay = 100U;
	m->sustain = 60U;
	m->release = 200U;
	m->hold = 200U;
	if (type == MOD_TYPE_SEQ)
	{
		m->rate = 200U;  /* 2 steps/s */
		m->step[0] = 100U;
		m->step[1] = 50U;
		m->step[2] = 100U;
		m->step[3] = 0U;
	}
	else if (type == MOD_TYPE_ADSR)
	{
		m->trig = MOD_TRIG_PICK;
	}
	else if (type == MOD_TYPE_LFO)
	{
		m->shape = MOD_SHAPE_SINE;
	}
}

static inline void ModulatorsInitDefault(PresetModulators_t *pm)
{
	uint8_t i;
	if (!pm)
	{
		return;
	}
	memset(pm, 0, sizeof(*pm));
	pm->magic = MODULATORS_MAGIC;
	pm->version = MODULATORS_VERSION;
	for (i = 0U; i < MOD_COUNT; i++)
	{
		ModulatorSetTypeDefaults(&pm->mod[i], MOD_TYPE_OFF);
	}
	pm->crc16 = ModulatorsComputeCrc16(pm);
}

static inline void ModulatorsRefreshCrc(PresetModulators_t *pm)
{
	uint8_t i;
	if (!pm)
	{
		return;
	}
	pm->magic = MODULATORS_MAGIC;
	pm->version = MODULATORS_VERSION;
	pm->reserved0 = 0U;
	pm->reserved1 = 0U;
	for (i = 0U; i < MOD_COUNT; i++)
	{
		if (pm->mod[i].type >= MOD_TYPE_COUNT) pm->mod[i].type = MOD_TYPE_OFF;
		if (pm->mod[i].shape >= MOD_SHAPE_COUNT) pm->mod[i].shape = 0U;
		if (pm->mod[i].sync > MOD_SYNC_MAX) pm->mod[i].sync = 0U;
		if (pm->mod[i].trig >= MOD_TRIG_COUNT) pm->mod[i].trig = 0U;
		if (pm->mod[i].steps < 1U || pm->mod[i].steps > MOD_STEPS_MAX) pm->mod[i].steps = 8U;
		if (pm->mod[i].phase > 99U) pm->mod[i].phase = 0U;
		if (pm->mod[i].glide > 100U) pm->mod[i].glide = 0U;
		if (pm->mod[i].sens > 60U) pm->mod[i].sens = 20U;
		if (pm->mod[i].thresh > 60U) pm->mod[i].thresh = 30U;
		if (pm->mod[i].rate < 5U || pm->mod[i].rate > 2000U) pm->mod[i].rate = 100U;
		if (pm->mod[i].attack > 2000U) pm->mod[i].attack = 10U;
		if (pm->mod[i].decay > 2000U) pm->mod[i].decay = 100U;
		if (pm->mod[i].sustain > 100U) pm->mod[i].sustain = 60U;
		if (pm->mod[i].release > 4000U) pm->mod[i].release = 200U;
		if (pm->mod[i].hold > MOD_ADSR_MS) pm->mod[i].hold = 200U;
	}
	for (i = 0U; i < MOD_ROUTE_COUNT; i++)
	{
		if (pm->route[i].slot >= MOD_BLOCK_COUNT) pm->route[i].slot = 0U;
		if (pm->route[i].param >= MOD_PARAMS_PER_BLOCK) pm->route[i].param = 0U;
		if (pm->route[i].depth > 100U) pm->route[i].depth = 100U;
	}
	pm->crc16 = ModulatorsComputeCrc16(pm);
}

/* ---------------- MainDSP engine API (modulators_engine.c) ---------------- */
void ModEngineReset(void);
void ModEngineSetConfig(const ModDspConfig_t *cfg, uint8_t restart);
void ModEngineTrigger(uint8_t mod, uint8_t action);
float ModEngineValue(uint8_t mod);
void ModEngineRun(const float *audio, uint16_t total_floats, uint32_t beat_ms,
                  uint16_t params[MOD_BLOCK_COUNT][MOD_PARAMS_PER_BLOCK]);

#endif /* __MODULATORS_H */
