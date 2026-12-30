/*
 * MainMCU client for the MainDSP tuner engine (Polytune six-string view + mono YIN).
 * Polls the DSP over LPSPI1 while the tuner screen is open and caches the latest reading.
 */
#ifndef TUNER_DSP_CLIENT_H
#define TUNER_DSP_CLIENT_H

#include <stdint.h>
#include "tuner_dsp_protocol.h"

/* Tuner screen lifecycle. */
void TunerClientStart(uint16_t a4_hz);
void TunerClientStop(void);
void TunerClientSetA4(uint16_t a4_hz);

/* Called from TunerWork1ms: polls the DSP every ~50 ms while active. */
void TunerClientTick(void);

/* Non-zero while the tuner screen owns the DSP tuner (suppresses the stock comparator tuner). */
uint8_t TunerClientIsActive(void);

/* Returns 1 when at least one valid result has arrived since Start. */
uint8_t TunerClientGetResult(TunerDspResult_t *out);

/* Returns 1 once per new DSP result (clears the pending flag). */
uint8_t TunerClientTakeResult(TunerDspResult_t *out);

#endif /* TUNER_DSP_CLIENT_H */
