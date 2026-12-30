/*
 * MainDSP tuner engine: Polytune six-string view + monophonic YIN down to 25 Hz.
 * Adapted from waveod src/model/tuner.c and src/dsp/polytune.c (MIT, Copyright (c) 2026
 * Marcos Medeiros) for the Champs Lab Ampero Mini firmware.
 *
 * Threading model on the MainDSP:
 *   - TunerDspSetConfig() runs in the control/audio PendSV context (same context that
 *     applies ADDR_TUNER_CONFIG and runs TunerDspAudio()).
 *   - TunerDspAudio() runs in the audio PendSV path (64 stereo frames per block) and only
 *     decimates to 22.05 kHz mono and pushes into a ring buffer.
 *   - TunerDspProcess() runs from the low-priority TMR2 1 ms interrupt, below the audio
 *     PendSV priority, and performs the YIN/Polytune analysis from the ring buffer.
 *   - TunerDspGetResult() is lock-free (seqlock) and may be called from the SPI thread.
 */
#ifndef TUNER_ENGINE_H
#define TUNER_ENGINE_H

#include <stdint.h>
#include "tuner_dsp_protocol.h"

/* One-time reset (called during init_param). */
void TunerDspInit(void);

/* Request start/stop and A4 reference (Hz). Safe from the PendSV control context. */
void TunerDspSetConfig(uint8_t enable, uint16_t a4_hz);

/* Audio capture: 44.1 kHz interleaved stereo 32-bit samples, scale = 1 / full-scale. */
void TunerDspAudio(const int32_t *stereo, uint32_t frames, float scale);

/* Background analysis slice, called from TMR2 (low priority, 1 ms). Returns non-zero if
 * a chunk was processed. */
int TunerDspProcess(void);

/* Copy the latest result (safe for a concurrent single reader/writer). */
void TunerDspGetResult(TunerDspResult_t *out);

#endif /* TUNER_ENGINE_H */
