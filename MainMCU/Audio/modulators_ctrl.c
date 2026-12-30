/*
 * Champs Lab Build 013 - MCU side of per-preset Modulators.
 */

#include "modulators_ctrl.h"
#include "audio.h"
#include "dsp_realtime_control.h"
#include "FlashDataProcess.h"
#include "algorithmParaNameConstData.h"
#include <string.h>

extern const uint16_t AudioAlgorCun[MAX_ALGOR_NUM];

static PresetModulators_t s_cur_mods;
static uint8_t s_mods_initialized = 0U;
static uint8_t s_mods_dsp_active = 0U;

static const char *const s_type_names[MOD_TYPE_COUNT] = {"OFF", "LFO", "ENV", "SEQ", "ADSR"};
static const char *const s_shape_names[MOD_SHAPE_COUNT] = {
	"Sine", "Triangle", "Square", "Saw Up", "Saw Down", "Random", "Smooth"
};
static const char *const s_trig_names[MOD_TRIG_COUNT] = {"Hold", "Latch", "One Shot", "Pick"};
static const char *const s_sync_names[MOD_SYNC_MAX + 1U] = {
	"Off", "1/1", "1/2", "1/2.", "1/2T", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"
};

const char *ModulatorsTypeName(uint8_t type)
{
	return (type < MOD_TYPE_COUNT) ? s_type_names[type] : "OFF";
}

const char *ModulatorsShapeName(uint8_t shape)
{
	return (shape < MOD_SHAPE_COUNT) ? s_shape_names[shape] : "Sine";
}

const char *ModulatorsTrigName(uint8_t trig)
{
	return (trig < MOD_TRIG_COUNT) ? s_trig_names[trig] : "Hold";
}

const char *ModulatorsSyncName(uint8_t sync)
{
	return (sync <= MOD_SYNC_MAX) ? s_sync_names[sync] : "Off";
}

uint8_t ModulatorsAnyActive(void)
{
	uint8_t i;
	if (!s_mods_initialized)
	{
		return 0U;
	}
	for (i = 0U; i < MOD_ROUTE_COUNT; i++)
	{
		uint8_t mi = (uint8_t)(i / MOD_ROUTES_PER_MOD);
		if ((s_cur_mods.route[i].enabled != 0U) &&
		    (s_cur_mods.mod[mi].type != MOD_TYPE_OFF))
		{
			return 1U;
		}
	}
	return 0U;
}

PresetModulators_t *ModulatorsGetCurrent(void)
{
	if (!s_mods_initialized)
	{
		ModulatorsInitDefault(&s_cur_mods);
		s_mods_initialized = 1U;
	}
	return &s_cur_mods;
}

void ModulatorsSetType(uint8_t mod, uint8_t type)
{
	if ((mod >= MOD_COUNT) || (type >= MOD_TYPE_COUNT))
	{
		return;
	}
	if (!s_mods_initialized)
	{
		(void)ModulatorsGetCurrent();
	}
	ModulatorSetTypeDefaults(&s_cur_mods.mod[mod], type);
	ModulatorsRefreshCrc(&s_cur_mods);
	ModulatorsSyncToDsp(1U);
}

void ModulatorsLoadForPreset(uint8_t PresetNum)
{
	if (ReadFlashPresetModulators(PresetNum, &s_cur_mods) != 0U)
	{
		ModulatorsInitDefault(&s_cur_mods);
	}
	s_mods_initialized = 1U;
	ModulatorsSyncToDsp(1U);
}

void ModulatorsStoreForPreset(uint8_t PresetNum)
{
	if (!s_mods_initialized)
	{
		return;
	}
	ModulatorsRefreshCrc(&s_cur_mods);
	(void)WriteFlashPresetModulators(PresetNum, &s_cur_mods);
}

void ModulatorsSyncToDsp(uint8_t restart)
{
	ModDspConfig_t cfg;
	uint8_t active;
	uint8_t i;
	uint8_t ok = 1U;

	if (!s_mods_initialized)
	{
		return;
	}
	active = ModulatorsAnyActive();
	if ((active == 0U) && (s_mods_dsp_active == 0U) && (restart == 0U))
	{
		return;
	}

	memset(&cfg, 0, sizeof(cfg));
	for (i = 0U; i < MOD_COUNT; i++)
	{
		cfg.mod[i] = s_cur_mods.mod[i];
	}
	for (i = 0U; i < MOD_ROUTE_COUNT; i++)
	{
		const ModRouteCfg_t *src = &s_cur_mods.route[i];
		uint8_t mi = (uint8_t)(i / MOD_ROUTES_PER_MOD);
		uint8_t slot = src->slot;
		uint8_t cat, param;
		uint16_t model, num, max_mcu, max_dsp, span;

		if ((src->enabled == 0U) || (slot >= MOD_BLOCK_COUNT) || (mi >= MOD_COUNT))
		{
			continue;
		}
		cat = GetSlotCategory(slot);
		if (cat >= EXT_CAT_COUNT)
		{
			continue;
		}
		model = HardwareParamter.PresetPara.LoadAlgorNum[slot];
		if (model >= AudioAlgorCun[cat])
		{
			continue;
		}
		num = (uint16_t)GetPareNum(cat, model);
		param = src->param;
		if ((param >= num) || (param >= MOD_PARAMS_PER_BLOCK))
		{
			continue;
		}
		max_mcu = (uint16_t)GetParaMaxVal(cat, model, param);
		max_dsp = MCUParaValToADSPParaVal(cat, model, param, max_mcu);
		if (max_dsp == 0U)
		{
			continue;
		}
		span = (uint16_t)(((uint32_t)max_dsp * (uint32_t)src->depth + 50U) / 100U);
		if (span > max_dsp)
		{
			span = max_dsp;
		}
		cfg.route[i].enabled = 1U;
		cfg.route[i].slot = slot;
		cfg.route[i].param = param;
		cfg.route[i].mod = mi;
		cfg.route[i].span = span;
		cfg.route[i].max = max_dsp;
	}

	{
		const uint8_t *raw = (const uint8_t *)&cfg;
		uint16_t total = (uint16_t)sizeof(cfg);
		uint8_t chunk;
		for (chunk = 0U; chunk < (uint8_t)MOD_CONFIG_CHUNKS; chunk++)
		{
			uint16_t off = (uint16_t)chunk * MOD_CONFIG_CHUNK_BYTES;
			uint8_t n;
			if (off >= total)
			{
				break;
			}
			n = (uint8_t)(((total - off) > MOD_CONFIG_CHUNK_BYTES) ? MOD_CONFIG_CHUNK_BYTES : (total - off));
			if (ADSP_SendModConfigChunk(chunk, raw + off, n) == 0U)
			{
				ok = 0U;
				break;
			}
		}
		if (ok != 0U)
		{
			if (ADSP_SendModConfigCommit(restart) == 0U)
			{
				ok = 0U;
			}
		}
	}
	s_mods_dsp_active = (ok != 0U) ? active : 1U; /* retry next time if failed */
}

void ModulatorsTrigger(uint8_t mod, uint8_t action)
{
	(void)ADSP_ModTrigger(mod, action);
}
