/*
 * MainMCU client for the MainDSP tuner engine (Polytune six-string view + mono YIN).
 */
#include "tuner_dsp.h"
#include "dsp_realtime_control.h"
#include "config.h"
#include <string.h>

#define TUNER_CLIENT_POLL_MS 50U

static volatile uint8_t s_active = 0U;
static uint8_t s_has_result = 0U;
static uint8_t s_new_result = 0U;
static uint8_t s_poll_now = 0U;
static uint16_t s_a4_hz = 440U;
static uint32_t s_last_poll_ms = 0U;
static TunerDspResult_t s_result;

void TunerClientStart(uint16_t a4_hz)
{
    uint16_t freq = a4_hz ? a4_hz : 440U;

    memset(&s_result, 0, sizeof(s_result));
    s_result.note = 0xFFU;
    s_has_result = 0U;
    s_new_result = 0U;
    s_a4_hz = freq;
    s_active = 1U;
    s_poll_now = 1U;
    s_last_poll_ms = GetSysTime();
    (void)ADSP_SetTunerConfig(1U, freq);
}

void TunerClientStop(void)
{
    if (s_active == 0U)
    {
        return;
    }
    s_active = 0U;
    s_has_result = 0U;
    s_new_result = 0U;
    s_poll_now = 0U;
    (void)ADSP_SetTunerConfig(0U, 0U);
}

void TunerClientSetA4(uint16_t a4_hz)
{
    uint16_t freq = a4_hz ? a4_hz : 440U;

    if ((s_active == 0U) || (freq == s_a4_hz))
    {
        return;
    }
    memset(&s_result, 0, sizeof(s_result));
    s_result.note = 0xFFU;
    s_has_result = 0U;
    s_new_result = 0U;
    s_a4_hz = freq;
    s_poll_now = 1U;
    (void)ADSP_SetTunerConfig(1U, freq);
}

void TunerClientTick(void)
{
    uint32_t now;
    uint8_t packed[TUNER_DSP_RESULT_BYTES];

    if (s_active == 0U)
    {
        return;
    }
    now = GetSysTime();
    if ((s_poll_now == 0U) && ((now - s_last_poll_ms) < TUNER_CLIENT_POLL_MS))
    {
        return;
    }
    s_poll_now = 0U;
    s_last_poll_ms = now;
    if (ADSP_GetTunerResult(packed, (uint8_t)sizeof(packed)) != 0U)
    {
        TunerDspResult_t tmp;
        TunerDspUnpackResult(packed, &tmp);
        if ((tmp.note != 0xFFU) && (tmp.note >= 12U))
        {
            tmp.note = 0xFFU;
            tmp.valid = 0U;
        }
        s_result = tmp;
        s_has_result = 1U;
        s_new_result = 1U;
    }
}

uint8_t TunerClientIsActive(void)
{
    return s_active;
}

uint8_t TunerClientGetResult(TunerDspResult_t *out)
{
    if ((out == 0) || (s_has_result == 0U))
    {
        return 0U;
    }
    *out = s_result;
    return 1U;
}

uint8_t TunerClientTakeResult(TunerDspResult_t *out)
{
    if ((out == 0) || (s_new_result == 0U))
    {
        return 0U;
    }
    s_new_result = 0U;
    *out = s_result;
    return 1U;
}
