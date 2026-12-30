/*
 * Champs Lab Build 013: wires the portable Modulators engine to the MainDSP
 * algorithm_list parameters. Called once per audio block before the effect chain.
 */

#include "app.h"
#include "ext_slots.h"
#include "modulators.h"

static uint16_t s_mod_params[MOD_BLOCK_COUNT][MOD_PARAMS_PER_BLOCK];

void app_modulators_init(void)
{
    ModEngineReset();
}

void app_modulators_process(const float *audio, uint16_t total_floats)
{
    uint16_t i, j;

    for (i = 0U; i < MOD_BLOCK_COUNT; i++)
    {
        for (j = 0U; j < MOD_PARAMS_PER_BLOCK; j++)
        {
            s_mod_params[i][j] = algorithm_list[i].tmp_param_val[j];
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
