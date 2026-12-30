/*
 * Shared result layout between the MainDSP Polytune engine and the MainMCU tuner UI.
 * 17 bytes; sent over the LPSPI1 control link as 34 nibbles.
 */
#ifndef TUNER_DSP_PROTOCOL_H
#define TUNER_DSP_PROTOCOL_H

#include <stdint.h>

#define TUNER_DSP_STRINGS      6U
#define TUNER_DSP_RESULT_BYTES 17U

typedef struct
{
	uint8_t valid;                          /* mono note reading valid */
	uint8_t note;                           /* 0 = C .. 11 = B, 0xFF = none */
	int8_t  octave;                         /* scientific pitch octave */
	int8_t  cents;                          /* deviation from note, rounded cents */
	uint8_t strummed;                       /* six-string view active */
	uint8_t str_valid[TUNER_DSP_STRINGS];   /* E2 A2 D3 G3 B3 E4 */
	int8_t  str_cents[TUNER_DSP_STRINGS];
} TunerDspResult_t;

static inline void TunerDspPackResult(const TunerDspResult_t *r, uint8_t out[TUNER_DSP_RESULT_BYTES])
{
	uint8_t i;
	out[0] = r->valid;
	out[1] = r->note;
	out[2] = (uint8_t)r->octave;
	out[3] = (uint8_t)r->cents;
	out[4] = r->strummed;
	for (i = 0U; i < TUNER_DSP_STRINGS; i++)
	{
		out[5U + i] = r->str_valid[i];
		out[11U + i] = (uint8_t)r->str_cents[i];
	}
}

static inline void TunerDspUnpackResult(const uint8_t in[TUNER_DSP_RESULT_BYTES], TunerDspResult_t *r)
{
	uint8_t i;
	r->valid = in[0];
	r->note = in[1];
	r->octave = (int8_t)in[2];
	r->cents = (int8_t)in[3];
	r->strummed = in[4];
	for (i = 0U; i < TUNER_DSP_STRINGS; i++)
	{
		r->str_valid[i] = in[5U + i];
		r->str_cents[i] = (int8_t)in[11U + i];
	}
}

#endif /* TUNER_DSP_PROTOCOL_H */
