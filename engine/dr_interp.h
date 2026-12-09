/* dr_interp.h - table-based Lanczos-4 interpolation (1024 phases x 8 points): same response as the formula, no sin() per sample */
#ifndef DR_INTERP_H
#define DR_INTERP_H
#define LZP 1024
#ifdef DR_PRETAB
#include "pretab_lz.h"
static void lz_init(void) {}
#else
static float LZT[LZP + 1][8]; static int lz_ok = 0;
static void lz_init(void) {
    if (lz_ok) return;
    const double PI = 3.14159265358979323846;
    for (int ph = 0; ph <= LZP; ph++) { double f = (double)ph / LZP;
        for (int k = -3; k <= 4; k++) { double x = f - k, w;
            if (x < 1e-9 && x > -1e-9) w = 1; else if (x >= 4 || x <= -4) w = 0; else w = 4 * sin(PI * x) * sin(PI * x / 4) / (PI * PI * x * x);
            LZT[ph][k + 3] = (float)w; } }
    lz_ok = 1;
}
#ifdef DR_GENTAB
#include <stdio.h>
static void lz__dump(FILE *f) { lz_init(); fprintf(f, "static const float LZT[%d][8] = {", LZP + 1); for (int p = 0; p <= LZP; p++) for (int k = 0; k < 8; k++) fprintf(f, "%.9ef,", LZT[p][k]); fprintf(f, "};\n"); }
#endif
#endif
static inline float lz_tab(const short *s, int L, float sc, double p) {
    int i = (int)__builtin_floor(p); double f = p - i; float acc = 0;
    if (f < 1e-9) return (i >= 0 && i < L) ? s[i] * sc : 0;
    int ph = (int)(f * LZP + 0.5); const float *w = LZT[ph];
    if (i - 3 < 0 || i + 4 >= L) { for (int k = -3; k <= 4; k++) { int n = i + k; if (n >= 0 && n < L) acc += s[n] * w[k + 3]; } }
    else { const short *q = s + i - 3; for (int k = 0; k < 8; k++) acc += q[k] * w[k]; }
    return acc * sc;
}
#endif
