/*
 * Champs Lab Build 013: wires the portable Modulators engine to the MainDSP
 * algorithm_list parameters. Called once per audio block before the effect chain.
 *
 * Build 029: modulation uses a shadow copy of the ACTIVE (unmodulated) base
 * parameters instead of tmp_param_val. tmp_param_val is the staging buffer for
 * an incoming preset/model; reading it here exposed the old active effect to
 * parameters belonging to the new model during preset load (e.g. Harmony pitch
 * receiving Super Drive/Smooth Dist values), which could hang the DSP.
 */

#include "app.h"
#include "ext_slots.h"
#include "modulators.h"

static uint16_t s_mod_params[MOD_BLOCK_COUNT][MOD_PARAMS_PER_BLOCK];
static uint16_t s_mod_base[MOD_BLOCK_COUNT][MOD_PARAMS_PER_BLOCK];

void app_modulators_sync_all(void)
{
    uint16_t i, j;

    for (i = 0U; i < MOD_BLOCK_COUNT; i++)
    {
        for (j = 0U; j < MOD_PARAMS_PER_BLOCK; j++)
        {
            s_mod_base[i][j] = algorithm_list[i].param_val[j];
        }
    }
}

void app_modulators_sync_param(uint8_t slot, uint8_t param, uint16_t value)
{
    if ((slot < MOD_BLOCK_COUNT) && (param < MOD_PARAMS_PER_BLOCK))
    {
        s_mod_base[slot][param] = value;
    }
}

void app_modulators_init(void)
{
    ModEngineReset();
    app_modulators_sync_all();
}

void app_modulators_process(const float *audio, uint16_t total_floats)
{
    uint16_t i, j;

    for (i = 0U; i < MOD_BLOCK_COUNT; i++)
    {
        for (j = 0U; j < MOD_PARAMS_PER_BLOCK; j++)
        {
            s_mod_params[i][j] = s_mod_base[i][j];
        }
    }

    ModEngineRun(audio, total_floats, (uint32_t)_param.tap_tempo, s_mod_params);

    for (i = 0U; i < MOD_BLOCK_COUNT; i++)
    {
        uint8_t cat = algorithm_list[i].slot_category;
        for (j = 0U; j < MOD_PARAMS_PER_BLOCK; j++)
        {
            if ((cat == EXT_CAT_CAB) && (j == 0U))
            {
                continue; /* CAB IR slot never modulated / reloaded here */
            }
            algorithm_list[i].param_val[j] = s_mod_params[i][j];
        }
    }
}
