/* Shared DK-method matrix builder for the waveod circuit drives (MIT, waveod).
 * Kept as one out-of-line function so every drive does not emit its own copy. */
#include "waveod_dk.h"

/* the state-space matrices into `m` for the pots' rotations rot[] (0..1) at sample rate fs; the state (capacitor
 * histories) is kept, so a pot moves as on the real circuit */
void dk_build(const dk_stage *st, dk_mat_t *m, dk_work *wk, const float *rot, float fs)
{
    const dk_desc_t *d = st->d;
    int n = d->nn, nc = d->nc, np = d->np, ni = d->nin, w = ni + nc + np;
    double (*G)[DK_MAXN] = wk->G, (*Y)[DK_W] = wk->Y;
    for (int r = 0; r < n; r++) {
        for (int c = 0; c < n; c++) G[r][c] = 0.0;
        for (int c = 0; c < w; c++) Y[r][c] = 0.0;
    }
    for (int k = 0; k < d->ng; k++) dk_stamp(wk, d->g[k].a, d->g[k].b, d->g[k].g);
    for (int k = 0; k < d->nraw; k++) G[d->raw[k].r - 1][d->raw[k].c - 1] += d->raw[k].g;
    for (int k = 0; k < d->npot; k++) {
        float x0 = rot[d->pot[k].knob];
        double r = d->pot[k].r, x = x0 < 0.0f ? 0.0 : (x0 > 1.0f ? 1.0 : x0);
        double ra = r * x, rb = r * (1.0 - x);
        dk_stamp(wk, d->pot[k].a, d->pot[k].w, 1.0 / (ra > 1.0 ? ra : 1.0));
        dk_stamp(wk, d->pot[k].w, d->pot[k].b, 1.0 / (rb > 1.0 ? rb : 1.0));
    }
    for (int k = 0; k < nc; k++) dk_stamp(wk, d->c[k].a, d->c[k].b, 2.0 * d->c[k].c * fs);
    /* right-hand sides: each input, each capacitor's history (+ at a, - at b), each port's current (- n w) */
    for (int k = 0; k < ni; k++) {
        G[d->in[k] - 1][d->in[k] - 1] += d->gin[k];
        Y[d->in[k] - 1][k] = d->gin[k];
    }
    for (int k = 0; k < nc; k++) {
        if (d->c[k].a) Y[d->c[k].a - 1][ni + k] += 1.0;
        if (d->c[k].b) Y[d->c[k].b - 1][ni + k] -= 1.0;
    }
    for (int j = 0; j < np; j++)
        for (int t = 0; t < 3; t++)
            if (d->port[j].n[t]) Y[d->port[j].n[t] - 1][ni + nc + j] -= d->port[j].w[t];
    /* Gaussian elimination with partial pivoting on all right-hand sides at once */
    for (int k = 0; k < n; k++) {
        int p = k;
        for (int r = k + 1; r < n; r++) if ((G[r][k] < 0 ? -G[r][k] : G[r][k]) > (G[p][k] < 0 ? -G[p][k] : G[p][k])) p = r;
        if (p != k) {
            for (int c = 0; c < n; c++) { double t = G[k][c]; G[k][c] = G[p][c]; G[p][c] = t; }
            for (int c = 0; c < w; c++) { double t = Y[k][c]; Y[k][c] = Y[p][c]; Y[p][c] = t; }
        }
        double inv = 1.0 / G[k][k];
        for (int r = k + 1; r < n; r++) {
            double f = G[r][k] * inv;
            if (f == 0.0) continue;
            for (int c = k; c < n; c++) G[r][c] -= f * G[k][c];
            for (int c = 0; c < w; c++) Y[r][c] -= f * Y[k][c];
        }
    }
    for (int k = n - 1; k >= 0; k--) {
        double inv = 1.0 / G[k][k];
        for (int c = 0; c < w; c++) {
            double s = Y[k][c];
            for (int j = k + 1; j < n; j++) s -= G[k][j] * Y[j][c];
            Y[k][c] = s * inv;
        }
    }
    /* node voltage = Y [u, h, i]; project onto the capacitors, the ports and the outputs */
#define DK_V(node, col) ((node) ? Y[(node) - 1][col] : 0.0)
    for (int k = 0; k < nc; k++) {
        double g2 = 4.0 * d->c[k].c * fs;      /* h' = 2 Gc vc - h */
        int a = d->c[k].a, b = d->c[k].b;
        for (int c = 0; c < ni; c++) m->B[k][c] = (float)(g2 * (DK_V(a, c) - DK_V(b, c)));
        for (int c = 0; c < nc; c++) m->A[k][c] = (float)(g2 * (DK_V(a, ni + c) - DK_V(b, ni + c)) - (c == k));
        for (int j = 0; j < np; j++) m->C[k][j] = (float)(g2 * (DK_V(a, ni + nc + j) - DK_V(b, ni + nc + j)));
    }
    for (int q = 0; q < np; q++) {
        int a = d->port[q].sp, b = d->port[q].sn;
        for (int c = 0; c < ni; c++) m->E[q][c] = (float)(DK_V(a, c) - DK_V(b, c));
        for (int c = 0; c < nc; c++) m->D[q][c] = (float)(DK_V(a, ni + c) - DK_V(b, ni + c));
        for (int j = 0; j < np; j++) m->K[q][j] = (float)(DK_V(a, ni + nc + j) - DK_V(b, ni + nc + j));
    }
    for (int o = 0; o < d->nout; o++) {
        int a = d->out[o];
        for (int c = 0; c < ni; c++) m->M[o][c] = (float)DK_V(a, c);
        for (int c = 0; c < nc; c++) m->L[o][c] = (float)DK_V(a, ni + c);
        for (int j = 0; j < np; j++) m->N[o][j] = (float)DK_V(a, ni + nc + j);
    }
#undef DK_V
}
