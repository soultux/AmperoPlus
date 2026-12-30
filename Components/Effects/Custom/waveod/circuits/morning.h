/* The Morning Glory (Blues Breaker + JFET output gain stage) circuit for Champs Lab native FX.
 * Netlist adapted from the Aion FX Cerulean / JHS Morning Glory schematics and generated with the
 * waveod tools/circuits (MIT, Copyright (c) 2026 Marcos Medeiros) dk_header method.
 * Stages: morning_stages; knobs: drive 0, tone 1, level 2, hicut 3 (rotations 0..1).
 * Build 022: the two identical 1N4148 antiparallel pairs in series in S2 (nodes 6-7-5) are
 * collapsed into one equivalent antiparallel pair (same Is, nvt x2) across nodes 6-5.
 * That single memoryless port can be tabulated (dk_tab_build) instead of solved by
 * 2-port Newton on every 4x sample. The isolated node 7 conductance is kept so the
 * S2 nodal matrix stays non-singular; it is decoupled from the audio path. */
static const dk_g_t MORNING_S1_G[] = {
    { 1, 0, 4.545454545e-07f },
    { 2, 0, 1.000000000e-06f },
    { 3, 0, 1.000000000e-08f },
    { 4, 6, 2.127659574e-04f },
    { 4, 7, 3.030303030e-04f },
};
static const dk_raw_t MORNING_S1_RAW[] = {
    { 3, 2, -1.000000000e-03f },
    { 3, 4, 1.000000000e-03f },
    { 5, 5, 1.000000000e+04f },
    { 5, 3, -1.000000000e+04f },
};
static const dk_c_t MORNING_S1_C[] = {
    { 1, 2, 4.700000000e-08f },
    { 3, 0, 5.305164770e-11f },
    { 5, 4, 4.700000000e-11f },
    { 7, 6, 1.000000000e-08f },
    { 6, 0, 1.000000000e-08f },
};
static const dk_pot_t MORNING_S1_POT[] = {
    { 4, 5, 8, 0, 1.000000000e+05f },   /* drive */
};
static const dk_port_t MORNING_S1_PORT[] = {
    { 0 }
};
static const uint8_t MORNING_S1_GROUP[] = { 0, 0 };
#define MORNING_S1_NI 1
#define MORNING_S1_NC 5
#define MORNING_S1_NP 0
#define MORNING_S1_NO 1
#define MORNING_S1_KINDS 0x0
static const dk_desc_t MORNING_S1 = { MORNING_S1_G, 5, MORNING_S1_RAW, 4, MORNING_S1_C, 5, MORNING_S1_POT, 1, MORNING_S1_PORT, 0, MORNING_S1_GROUP, 1, 8, 1, { 1 }, { 1.000000000e-03f }, 1, { 8 } };

static const dk_g_t MORNING_S2_G[] = {
    { 2, 3, 1.000000000e-04f },
    { 4, 0, 1.000000000e-08f },
    { 5, 3, 4.545454545e-06f },
    { 3, 6, 1.470588235e-04f },
    { 7, 0, 1.000000000e-07f },
};
static const dk_raw_t MORNING_S2_RAW[] = {
    { 4, 3, 1.000000000e-03f },
    { 5, 5, 1.000000000e+04f },
    { 5, 4, -1.000000000e+04f },
};
static const dk_c_t MORNING_S2_C[] = {
    { 1, 2, 1.000000000e-07f },
    { 4, 0, 5.305164770e-11f },
    { 8, 5, 4.700000000e-10f },
};
static const dk_pot_t MORNING_S2_POT[] = {
    { 3, 8, 8, 3, 1.000000000e+05f },   /* hicut */
};
static const dk_port_t MORNING_S2_PORT[] = {
    { 1, 6, 5, { 6, 5, 0 }, { 1.000000000e+00f, -1.000000000e+00f, 0.000000000e+00f }, 2.520000000e-09f, 9.058540800e-02f, 0.000000000e+00f },
};
static const uint8_t MORNING_S2_GROUP[] = { 0, 1 };
#define MORNING_S2_NI 1
#define MORNING_S2_NC 3
#define MORNING_S2_NP 1
#define MORNING_S2_NO 1
#define MORNING_S2_KINDS 0x1
static const dk_desc_t MORNING_S2 = { MORNING_S2_G, 5, MORNING_S2_RAW, 3, MORNING_S2_C, 3, MORNING_S2_POT, 1, MORNING_S2_PORT, 1, MORNING_S2_GROUP, 1, 8, 1, { 1 }, { 1.000000000e+03f }, 1, { 5 } };

static const dk_g_t MORNING_S3_G[] = {
    { 1, 2, 1.000000000e-03f },
    { 4, 5, 1.470588235e-04f },
    { 5, 0, 1.000000000e-05f },
    { 6, 0, 5.000000000e-05f },
    { 9, 0, 1.000000000e-06f },
};
static const dk_raw_t MORNING_S3_RAW[] = {
    { 6, 5, -1.000000000e-04f },
    { 7, 7, 1.000000000e+04f },
    { 7, 6, -1.000000000e+04f },
};
static const dk_c_t MORNING_S3_C[] = {
    { 3, 0, 1.000000000e-08f },
    { 5, 0, 1.000000000e-08f },
    { 8, 9, 1.000000000e-07f },
};
static const dk_pot_t MORNING_S3_POT[] = {
    { 3, 4, 2, 1, 2.500000000e+04f },   /* tone */
    { 0, 8, 7, 2, 1.000000000e+05f },   /* level */
};
static const dk_port_t MORNING_S3_PORT[] = {
    { 0 }
};
static const uint8_t MORNING_S3_GROUP[] = { 0, 0 };
#define MORNING_S3_NI 1
#define MORNING_S3_NC 3
#define MORNING_S3_NP 0
#define MORNING_S3_NO 1
#define MORNING_S3_KINDS 0x0
static const dk_desc_t MORNING_S3 = { MORNING_S3_G, 5, MORNING_S3_RAW, 3, MORNING_S3_C, 3, MORNING_S3_POT, 2, MORNING_S3_PORT, 0, MORNING_S3_GROUP, 1, 9, 1, { 1 }, { 1.000000000e+03f }, 1, { 9 } };
