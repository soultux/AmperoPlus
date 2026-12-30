/*
 * MainDSP tuner engine: Polytune six-string view + monophonic YIN down to 25 Hz.
 * Adapted from waveod src/model/tuner.c, src/dsp/polytune.c, src/dsp/pitch.c and
 * src/dsp/halfband.h (MIT, Copyright (c) 2026 Marcos Medeiros).
 *
 * Analysis runs in 512-sample chunks (~23 ms at 22.05 kHz), halving the YIN cost compared
 * to a 256-sample estimate while keeping the six-string display at 23 ms and the mono note
 * at 23 ms. Hysteresis/hold constants below are expressed in estimates (x 23 ms).
 */
#include "tuner_engine.h"
#include "polytune.h"
#include "pitch.h"
#include "halfband.h"
#include "config.h"
#include <string.h>

#define CHUNK            512              /* 22.05 kHz input samples per analysis */
#define MIN_CLARITY      0.80f
#define HOLD_EST         18               /* 18 * 23 ms ~= 414 ms */
#define SMOOTH           0.35f
#define STRUM_EVERY      2                /* ~46 ms, same cadence as waveod */
#define LOW_N            1024             /* 11.025 kHz history */
#define LONG_ONLY_HZ     54.0f

#define TUNER_RING_SIZE  2048U            /* 22.05 kHz samples (~93 ms) */
#define TUNER_RING_MASK  (TUNER_RING_SIZE - 1U)

#define TUNER_VIEW_IN    3U               /* TUNER_STRUM_IN in waveod */

#if defined(__ARM_ARCH)
#define TUNER_BARRIER()  __DMB()
#else
#define TUNER_BARRIER()  __sync_synchronize()
#endif

static const struct pitch_cfg long_cfg = { PITCH_RATE / 2.0f, 890U, 448U, 14U, 441U };

typedef struct
{
    /* ---- producer / control side (written only from PendSV context) ---- */
    volatile uint8_t  prod_enabled;
    volatile uint32_t cfg_epoch;
    volatile uint16_t cfg_a4;
    volatile uint32_t ring_head;
    volatile uint32_t prod_overruns;
    float ring[TUNER_RING_SIZE];
    float hb_in[HALFBAND_STATE];
    float even_in;
    uint8_t has_even_in;

    /* ---- consumer side (written only from TMR2 background context) ---- */
    uint8_t running;
    uint32_t seen_epoch;
    uint32_t seen_overruns;
    volatile uint32_t ring_tail;
    float a4;
    float chunk[CHUNK];
    float buf[PITCH_N];                   /* 22.05 kHz mono history, oldest first */
    float low[LOW_N];                     /* 11.025 kHz mono history, oldest first */
    float half[CHUNK / 2 + 2];
    float hb_low[HALFBAND_STATE];
    float even_low;
    uint8_t has_even_low;
    int candidate;
    int candidate_count;
    int shown_midi;
    int seen_at;
    int now;
    struct pitch_result pr_l;
    struct pitch_result pr_s;
    struct pitch_result pr_out;
    struct polytune_string str_tmp[POLYTUNE_STRINGS];
    struct polytune strings;
    uint8_t view_strummed;
    uint8_t view_count;
    uint8_t view_out;
    int strum_tick;
    TunerDspResult_t r;
} TunerDspState_t;

/* Keep the ~26 KB analysis state in SDRAM instead of DTCM. */
MP1000_SECTION_INIT(static TunerDspState_t s_tuner, "TUNER_WORK_SDRAM");

/* Published result: single writer (TMR2), single reader (SPI thread), seqlock. */
static volatile TunerDspResult_t s_tuner_out;
static volatile uint32_t s_tuner_out_seq;

static int round_int(float v)
{
    return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

static void publish_result(const TunerDspResult_t *r)
{
    uint8_t i;
    s_tuner_out_seq = s_tuner_out_seq + 1U;
    TUNER_BARRIER();
    s_tuner_out.valid = r->valid;
    s_tuner_out.note = r->note;
    s_tuner_out.octave = r->octave;
    s_tuner_out.cents = r->cents;
    s_tuner_out.strummed = r->strummed;
    for (i = 0U; i < TUNER_DSP_STRINGS; i++)
    {
        s_tuner_out.str_valid[i] = r->str_valid[i];
        s_tuner_out.str_cents[i] = r->str_cents[i];
    }
    TUNER_BARRIER();
    s_tuner_out_seq = s_tuner_out_seq + 1U;
}

static void clear_result_fields(TunerDspResult_t *r)
{
    uint8_t i;
    r->valid = 0U;
    r->note = 0xFFU;
    r->octave = 0;
    r->cents = 0;
    r->strummed = 0U;
    for (i = 0U; i < TUNER_DSP_STRINGS; i++)
    {
        r->str_valid[i] = 0U;
        r->str_cents[i] = 0;
    }
}

static int is_clear(const struct pitch_result *p)
{
    return (p->hz > 0.0f) && (p->clarity >= MIN_CLARITY);
}

/* Reset all consumer-side state for a new configuration epoch. */
static void reset_consumer(uint32_t epoch)
{
    TunerDspState_t *t = &s_tuner;
    float a4_hz = (float)(t->cfg_a4 ? t->cfg_a4 : 440U);

    t->running = 0U;
    t->seen_epoch = epoch;
    t->seen_overruns = t->prod_overruns;
    t->ring_tail = 0U;
    t->a4 = a4_hz;
    t->has_even_low = 0U;
    t->even_low = 0.0f;
    t->candidate = 0;
    t->candidate_count = 0;
    t->shown_midi = -1;
    t->seen_at = 0;
    t->now = 0;
    t->view_strummed = 0U;
    t->view_count = 0U;
    t->view_out = 0U;
    t->strum_tick = 0;
    memset(t->chunk, 0, sizeof(t->chunk));
    memset(t->buf, 0, sizeof(t->buf));
    memset(t->low, 0, sizeof(t->low));
    memset(t->half, 0, sizeof(t->half));
    memset(t->hb_low, 0, sizeof(t->hb_low));
    clear_result_fields(&t->r);
    if (t->prod_enabled != 0U)
    {
        polytune_init(&t->strings, a4_hz);
        t->running = 1U;
    }
    publish_result(&t->r);
}

/* ------------------------------------------------------------------------- */
/* Producer side (PendSV): cheap decimation and ring enqueue.                */
/* ------------------------------------------------------------------------- */

void TunerDspInit(void)
{
    memset((void *)&s_tuner, 0, sizeof(s_tuner));
    s_tuner_out_seq = 0U;
    clear_result_fields((TunerDspResult_t *)&s_tuner_out);
}

void TunerDspSetConfig(uint8_t enable, uint16_t a4_hz)
{
    uint8_t i;

    s_tuner.prod_enabled = 0U;
    s_tuner.cfg_a4 = a4_hz ? a4_hz : 440U;
    s_tuner.ring_head = 0U;
    s_tuner.prod_overruns = 0U;
    s_tuner.has_even_in = 0U;
    s_tuner.even_in = 0.0f;
    for (i = 0U; i < HALFBAND_STATE; i++)
    {
        s_tuner.hb_in[i] = 0.0f;
    }
    if ((enable & 0x0FU) != 0U)
    {
        s_tuner.prod_enabled = 1U;
    }
    TUNER_BARRIER();
    s_tuner.cfg_epoch = s_tuner.cfg_epoch + 1U;
}

void TunerDspAudio(const int32_t *stereo, uint32_t frames, float scale)
{
    TunerDspState_t *t = &s_tuner;
    uint32_t i;
    uint32_t head;

    if ((stereo == 0) || (frames == 0U) || (t->prod_enabled == 0U))
    {
        return;
    }
    if (frames > 128U)
    {
        frames = 128U;
    }
    head = t->ring_head;
    for (i = 0U; i < frames; i++)
    {
        float l = (float)stereo[2U * i] * scale;
        float r = (float)stereo[2U * i + 1U] * scale;
        float m = 0.5f * (l + r);
        if (t->has_even_in != 0U)
        {
            float y = halfband_pair(t->hb_in, t->even_in, m);
            uint32_t next = (head + 1U) & TUNER_RING_MASK;
            t->has_even_in = 0U;
            if (next != t->ring_tail)
            {
                t->ring[head] = y;
                head = next;
            }
            else
            {
                t->prod_overruns = t->prod_overruns + 1U;
            }
        }
        else
        {
            t->even_in = m;
            t->has_even_in = 1U;
        }
    }
    t->ring_head = head;
}

/* ------------------------------------------------------------------------- */
/* Consumer side (TMR2 background): Polytune + long/short YIN.                */
/* ------------------------------------------------------------------------- */

static void view_step(int clear, int low)
{
    TunerDspState_t *t = &s_tuner;
    int sounding = (low >= 2);
    if (!clear && sounding)
    {
        if (t->view_count < TUNER_VIEW_IN)
        {
            t->view_count++;
        }
        t->view_out = 0U;
    }
    else if (sounding && (t->view_strummed != 0U))
    {
        t->view_out = 0U;
    }
    else if ((t->view_strummed == 0U) || (++t->view_out >= TUNER_VIEW_IN))
    {
        t->view_count = 0U;
        t->view_out = 0U;
    }
    t->view_strummed = (t->view_count >= TUNER_VIEW_IN) ? 1U : 0U;
}

static void analyse_strings(int clear)
{
    TunerDspState_t *t = &s_tuner;
    uint8_t i;
    int low = polytune_get(&t->strings, t->str_tmp);
    uint8_t changed;

    view_step(clear, low);
    changed = (t->view_strummed != t->r.strummed) ? 1U : 0U;
    t->r.strummed = t->view_strummed;
    if (t->view_strummed == 0U)
    {
        if (changed)
        {
            for (i = 0U; i < TUNER_DSP_STRINGS; i++)
            {
                t->r.str_valid[i] = 0U;
                t->r.str_cents[i] = 0;
            }
        }
        return;
    }
    if (!changed && (++t->strum_tick < STRUM_EVERY))
    {
        return;
    }
    t->strum_tick = 0;
    for (i = 0U; i < TUNER_DSP_STRINGS; i++)
    {
        t->r.str_valid[i] = (uint8_t)(t->str_tmp[i].valid ? 1U : 0U);
        t->r.str_cents[i] = (int8_t)round_int(t->str_tmp[i].cents);
    }
}

static void analyse_note(const struct pitch_result *pr)
{
    TunerDspState_t *t = &s_tuner;
    struct pitch_result p = *pr;

    if ((p.hz <= 0.0f) || (p.clarity < MIN_CLARITY))
    {
        if ((t->r.valid != 0U) && ((t->now - t->seen_at) > HOLD_EST))
        {
            t->r.valid = 0U;
            t->r.note = 0xFFU;
            t->shown_midi = -1;
        }
        return;
    }
    {
        float midi = 69.0f + 12.0f * pitch_log2(p.hz / t->a4);
        int n = round_int(midi);
        float cents = (midi - (float)n) * 100.0f;

        if (n != t->shown_midi)
        {
            if ((t->shown_midi >= 0) &&
                ((n != t->candidate) || (++t->candidate_count < 2)))
            {
                if (n != t->candidate)
                {
                    t->candidate = n;
                    t->candidate_count = 1;
                }
                return;
            }
            t->shown_midi = n;
            t->r.cents = (int8_t)round_int(cents);
        }
        else
        {
            float cur = (float)t->r.cents;
            cur += SMOOTH * (cents - cur);
            if (cur > 127.0f) cur = 127.0f;
            if (cur < -128.0f) cur = -128.0f;
            t->r.cents = (int8_t)round_int(cur);
        }
        t->candidate_count = 0;
        t->seen_at = t->now;
        t->r.valid = 1U;
        t->r.note = (uint8_t)(((n % 12) + 12) % 12);
        t->r.octave = (int8_t)((n / 12) - 1);
    }
}

static void analyse(void)
{
    TunerDspState_t *t = &s_tuner;
    int lc;
    int sc;

    pitch_detect_cfg(t->low + LOW_N - long_cfg.n, &long_cfg, &t->pr_l);
    pitch_detect(t->buf, &t->pr_s);
    lc = is_clear(&t->pr_l);
    sc = is_clear(&t->pr_s) && (t->pr_s.hz >= LONG_ONLY_HZ);
    if (sc && lc && (t->pr_l.hz < LONG_ONLY_HZ))
    {
        float ratio = t->pr_s.hz / t->pr_l.hz;
        t->pr_out = (ratio > 1.94f && ratio < 2.06f) ? t->pr_l : t->pr_s;
    }
    else
    {
        t->pr_out = sc ? t->pr_s : t->pr_l;
    }
    analyse_strings(is_clear(&t->pr_out));
    analyse_note(&t->pr_out);
}

/* 22.05 kHz -> 11.025 kHz for the long YIN reach (down to 25 Hz). */
static void feed_low(const float *in, int n)
{
    TunerDspState_t *t = &s_tuner;
    int m = 0;
    int i;

    for (i = 0; i < n; i++)
    {
        if (t->has_even_low != 0U)
        {
            t->half[m++] = halfband_pair(t->hb_low, t->even_low, in[i]);
            t->has_even_low = 0U;
        }
        else
        {
            t->even_low = in[i];
            t->has_even_low = 1U;
        }
    }
    if (m <= 0)
    {
        return;
    }
    memmove(t->low, t->low + m, sizeof(float) * (size_t)(LOW_N - m));
    memcpy(t->low + LOW_N - m, t->half, sizeof(float) * (size_t)m);
}

int TunerDspProcess(void)
{
    TunerDspState_t *t = &s_tuner;
    uint32_t epoch = t->cfg_epoch;
    uint32_t over;
    uint32_t head;
    uint32_t tail;
    uint32_t avail;
    uint32_t i;

    if (epoch != t->seen_epoch)
    {
        reset_consumer(epoch);
    }
    if (t->running == 0U)
    {
        t->ring_tail = t->ring_head;
        return 0;
    }
    over = t->prod_overruns;
    if (over != t->seen_overruns)
    {
        t->seen_overruns = over;
        polytune_reset(&t->strings);
    }
    head = t->ring_head;
    tail = t->ring_tail;
    avail = (head - tail) & TUNER_RING_MASK;
    if (avail < CHUNK)
    {
        return 0;
    }
    for (i = 0U; i < CHUNK; i++)
    {
        t->chunk[i] = t->ring[tail];
        tail = (tail + 1U) & TUNER_RING_MASK;
    }
    t->ring_tail = tail;
    if (t->cfg_epoch != epoch)
    {
        return 0;
    }
    polytune_feed(&t->strings, t->chunk, CHUNK);
    feed_low(t->chunk, CHUNK);
    memmove(t->buf, t->buf + CHUNK, sizeof(float) * (size_t)(PITCH_N - CHUNK));
    memcpy(t->buf + PITCH_N - CHUNK, t->chunk, sizeof(float) * (size_t)CHUNK);
    t->now++;
    analyse();
    if (t->cfg_epoch == epoch)
    {
        publish_result(&t->r);
    }
    return 1;
}

void TunerDspGetResult(TunerDspResult_t *out)
{
    uint32_t s1;
    uint32_t s2;
    uint8_t i;

    if (out == 0)
    {
        return;
    }
    do
    {
        s1 = s_tuner_out_seq;
        TUNER_BARRIER();
        out->valid = s_tuner_out.valid;
        out->note = s_tuner_out.note;
        out->octave = s_tuner_out.octave;
        out->cents = s_tuner_out.cents;
        out->strummed = s_tuner_out.strummed;
        for (i = 0U; i < TUNER_DSP_STRINGS; i++)
        {
            out->str_valid[i] = s_tuner_out.str_valid[i];
            out->str_cents[i] = s_tuner_out.str_cents[i];
        }
        TUNER_BARRIER();
        s2 = s_tuner_out_seq;
    } while (((s1 & 1U) != 0U) || (s1 != s2));
}
