/*
 * Optimized native replacement for the stock Detune FX3_MOD[4] / FX1[41] / FX2[41].
 * Same dual-tap OLA micro-pitch algorithm and SDRAM buffers as the stock blob, with
 * pitch ratio computed per block and the cosine OLA window read from a quarter-wave table.
 * The stock effect indices remain unchanged so presets and menus keep working.
 */

#ifndef DETUNE_NATIVE_H
#define DETUNE_NATIVE_H

#include <stdint.h>

#define DETUNE_NATIVE_BUF_SIZE 4096U
#define DETUNE_NATIVE_SDRAM_BYTES (2U * DETUNE_NATIVE_BUF_SIZE * sizeof(float))

typedef struct
{
	float    range_cur;
	float    wet_cur;
	float    dry_cur;
	float    ratio;
	float    ratio_range;
	float    tap_inc;
	float    delay_tap0;
	float    lpf_x1;
	float    lpf_y1;
	int32_t  w_idx0;
	int32_t  w_idx1;
	float   *buf0;
	float   *buf1;
} DetuneNativeState_t;

void detune_native_init(void *state, void *sdram_buf, uint32_t sdram_bytes,
                        volatile uint16_t *knob, uint16_t *tap_tempo);
void detune_native_process(void *state, float *data, uint16_t frame_size,
                           volatile uint16_t *knob, uint8_t *bypass_type,
                           uint8_t *module_switch, uint16_t *tap_tempo,
                           uint16_t *ext_param);

#endif /* DETUNE_NATIVE_H */
