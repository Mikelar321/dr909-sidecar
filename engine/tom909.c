#include "tom909.h"
#include <math.h>
#include "dr_math.h"
#include <string.h>
#include "tom_data.h"
#define LAT 24
#ifndef TM_CARRY_EXP
#define TM_CARRY_EXP 0.5f      /* partial carry: best measured compromise between accent->soft at 30 ms and at 100 ms */
#endif
#ifndef FADE_N
#define FADE_N 48
#endif
typedef struct {
    int K; const float *NT, *ND, *NV, *F0, *ED, *EV, *HL, *TE, *NS; float KHF, WD, WT, WV;
    const short *C0, *C1, *C2; float S0, S1, S2;
} tdat;
static tdat TD[2]; static int td_ok = 0;
void tom909_rebind(void) { td_ok = 0; }
static void td_init(void) {   /* at run time: in the plugin the large data come from loaded memory */
    if (td_ok) return;
    const tdat t[2] = {
    { LT_K, LT_NT, LT_ND, LT_NV, LT_F0, LT_ED, LT_EV, LT_HL, LT_TE, LT_NS, LT_KHF, LT_WD, LT_WT, LT_WV, LT_C0, LT_C1, LT_C2, LT_C0_SC, LT_C1_SC, LT_C2_SC },
    { HT_K, HT_NT, HT_ND, HT_NV, HT_F0, HT_ED, HT_EV, HT_HL, HT_TE, HT_NS, HT_KHF, HT_WD, HT_WT, HT_WV, HT_C0, HT_C1, HT_C2, HT_C0_SC, HT_C1_SC, HT_C2_SC } };
    TD[0] = t[0]; TD[1] = t[1]; td_ok = 1;
}
static void pos17(float x, int *j, float *w) {
    int k = 0; while (k < 15 && x > TM_V[k + 1]) k++;
    float ww = (x - TM_V[k]) / (TM_V[k + 1] - TM_V[k]); *j = k; *w = ww < 0 ? 0 : (ww > 1 ? 1 : ww);
}
static float lf0(const tdat *d, float tune) { int j; float w; pos17(tune, &j, &w); return logf(d->F0[j]) * (1 - w) + logf(d->F0[j + 1]) * w; }
static float lz(const short *s, int L, float sc, double p) {
    int i = (int)floor(p); double f = p - i; float acc = 0;
    if (f < 1e-9) return (i >= 0 && i < L) ? s[i] * sc : 0;
    for (int k = -3; k <= 4; k++) {
        int n = i + k; if (n < 0 || n >= L) continue; double x = f - k;
        acc += (float)(s[n] * (4 * sin(M_PI * x) * sin(M_PI * x / 4) / (M_PI * M_PI * x * x)));
    }
    return acc * sc;
}
/* Kaiser-windowed sinc (16 points, cutoff 0.9 Nyquist): decimation images below -85 dB */
#define KP 256
#ifdef DR_PRETAB
#include "pretab_kt.h"
static const int kt_ok = 1;
static void kt_init(void) {}
#else
static float KT[KP + 1][16]; static int kt_ok = 0;
static double i0(double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
static void kt_init(void) {
    for (int ph = 0; ph <= KP; ph++) { double fr = (double)ph / KP;
        for (int k = -7; k <= 8; k++) { double x = fr - k, a = 8, b = 8.0;
            double sn = fabs(x) < 1e-12 ? 1 : sin(M_PI * x * 0.9) / (M_PI * x * 0.9);
            double w = fabs(x) >= a ? 0 : i0(b * sqrt(1 - (x / a) * (x / a))) / i0(b);
            KT[ph][k + 7] = (float)(0.9 * sn * w); } }
    kt_ok = 1;
}
#ifdef DR_GENTAB
#include <stdio.h>
void tom909__dump(FILE *f) { kt_init(); fprintf(f, "static const float KT[%d][16] = {", KP + 1); for (int p = 0; p <= KP; p++) for (int k = 0; k < 16; k++) fprintf(f, "%.9ef,", KT[p][k]); fprintf(f, "};\n"); }
#endif
#endif
static float ks(const short *s, int L, float sc, double p) {
    int i = (int)floor(p); double fr = p - i; int ph = (int)(fr * KP + 0.5); const float *w = KT[ph]; float acc = 0;
    if (i - 7 < 0 || i + 8 >= L) { for (int k = -7; k <= 8; k++) { int n = i + k; if (n >= 0 && n < L) acc += s[n] * w[k + 7]; } }
    else { const short *q = s + i - 7; for (int k = 0; k < 16; k++) acc += q[k] * w[k]; }
    return acc * sc;
}
static float cub(const short *s, int L, float sc, double p) {
    int i = (int)floor(p); float t = (float)(p - i), y[4];
    for (int k = 0; k < 4; k++) { int n = i - 1 + k; y[k] = (n >= 0 && n < L) ? s[n] * sc : 0; }
    return y[1] + 0.5f * t * (y[2] - y[0] + t * (2 * y[0] - 5 * y[1] + 4 * y[2] - y[3] + t * (3 * (y[1] - y[2]) + y[3] - y[0])));
}
/* table [17][3][NMS] interpolated at control value x */
static float tab3(const float *T, float x, int c, int m) {
    int j; float w; pos17(x, &j, &w);
    return T[(j * 3 + c) * TM_NMS + m] * (1 - w) + T[((j + 1) * 3 + c) * TM_NMS + m] * w;
}
/* relative log-power of component c of a note at ms m (decay and vel correction relative to the node) */
static float dE(const tdat *d, const tm_note *r, int c, int m) {
    if (m < 0) m = 0; if (m > TM_NMS - 1) m = TM_NMS - 1;
    float x = tab3(d->ED, r->decay, c, m) - tab3(d->ED, d->ND[r->node], c, m) + tab3(d->EV, r->vel, c, m) - tab3(d->EV, d->NV[r->node], c, m);
    return x < -80 ? -80 : (x > 60 ? 60 : x);
}
static float tenv(const tdat *d, const tm_note *r, float t) {
    if (t < 0) return 0;
    float q = t * r->rate; int k = (int)q; if (k >= TM_NMS - 1) return 0; float f = q - k;
    const float *E = d->TE + r->node * TM_NMS;
    return (E[k] * (1 - f) + E[k + 1] * f) * expf(0.5f * dE(d, r, 2, (int)t));
}
static float hlog(const tdat *d, const tm_note *r, float t) {
    if (t < 0) return -80;
    int m = (int)t; if (m >= TM_NMS - 1) return -80; float f = t - m;
    const float *L = d->HL + r->node * TM_NMS;
    return L[m] * (1 - f) + L[m + 1] * f + dE(d, r, 2, m) * (1 - f) + dE(d, r, 2, m + 1) * f;
}
static float gauss(uint32_t *s) {
    float a = 0; for (int k = 0; k < 4; k++) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; a += (x >> 8) * (1.0f / 16777216.0f); }
    return (a - 2.0f) * 1.7320508f;
}
static float sos(const float *C, float z[][2], float x) {
    for (int k = 0; k < TM_NSOS; k++) {
        const float *c = C + 5 * k; float y = c[0] * x + z[k][0];
        z[k][0] = c[1] * x - c[3] * y + z[k][1]; z[k][1] = c[2] * x - c[4] * y; x = y;
    }
    return x;
}
void tom909_init(tom909 *v, int kind, uint32_t seed) {
    memset(v, 0, sizeof(*v)); v->kind = kind; v->tune = v->decay = 64; v->rng = seed ? seed : 1;
    if (!kt_ok) kt_init();
    td_init();
#ifndef DR_STAGED
    for (int i = 0; i < 4000; i++) sos(TD[kind].NS, v->zs, gauss(&v->rng));
#endif
}
void tom909__warm_n(tom909 *v, int n) { td_init(); for (int i = 0; i < n; i++) sos(TD[v->kind].NS, v->zs, gauss(&v->rng)); }
void tom909_set(tom909 *v, float tune, float decay) { v->tune = tune; v->decay = decay; }
static void upd(tom909 *v, tm_layer *L) {
    const tdat *d = &TD[v->kind]; const tm_note *r = &v->R[L->note];
    float t = (float)(L->n - TM_ON) / 48.0f; int m = t < 0 ? 0 : (int)t;
    for (int c = 0; c < 3; c++) {
        float a = expf(0.5f * dE(d, r, c, m)), b = expf(0.5f * dE(d, r, c, m + 1));
        L->g[c] = a; L->m[c] = (t < 0 || a < 1e-30f) ? 1 : powf(b / a, 1.0f / 48);
    }
    float b0 = 1, b1 = 1;
    if (t >= 0) {
        float e0 = tenv(d, r, (float)m), e1 = tenv(d, r, (float)(m + 1));
        for (int k = 0; k < TM_NOTES; k++) {
            const tm_note *q = &v->R[k]; if (!q->used || q == r || q->t0 >= r->t0) continue;
            float dt = (float)(r->t0 - q->t0) / 48.0f, o0 = tenv(d, q, m + dt), o1 = tenv(d, q, m + 1 + dt);
            if (e0 > 1e-12f && o0 / e0 > b0) b0 = o0 / e0;
            if (e1 > 1e-12f && o1 / e1 > b1) b1 = o1 / e1;
        }
        if (b0 > 30) b0 = 30; if (b1 > 30) b1 = 30;
    }
#ifdef TM_NO_CARRY
    b0 = b1 = 1;
#endif
#ifdef TM_CARRY_EXP
    b0 = powf(b0, TM_CARRY_EXP); b1 = powf(b1, TM_CARRY_EXP);
#endif
    L->bst = b0; L->mbst = powf(b1 / b0, 1.0f / 48);
}
void tom909_note_on(tom909 *v, float vel) {
    const tdat *d = &TD[v->kind];
    v->curn = (v->curn + 1) % TM_NOTES; tm_note *r = &v->R[v->curn]; memset(r, 0, sizeof(*r));
    r->used = 1; r->t0 = v->clock; r->tune = v->tune; r->decay = v->decay; r->vel = vel;
    /* nearest node (distance in decay, log f0 and vel) */
    float lt = lf0(d, v->tune), bd = 1e30f; int best = 0;
    for (int k = 0; k < d->K; k++) {
        float x = fabsf(d->ND[k] - v->decay) * d->WD + fabsf(lf0(d, d->NT[k]) - lt) * d->WT + fabsf(d->NV[k] - vel) * d->WV;
        if (x < bd) { bd = x; best = k; }
    }
    r->node = best; r->rate = expf(lt - lf0(d, d->NT[best]));
    for (int l = 0; l < TM_LAYERS; l++) if (v->L[l].active && !v->L[l].ghost) { v->L[l].ghost = 1; v->L[l].fade = FADE_N + LAT; }
    int s = -1; long bn = -1;
    for (int l = 0; l < TM_LAYERS; l++) { if (!v->L[l].active) { s = l; break; } if (v->L[l].n > bn) { bn = v->L[l].n; s = l; } }
    tm_layer *L = &v->L[s]; memset(L, 0, sizeof(*L));
    L->active = 1; L->n = TM_ON - LAT; L->note = v->curn; upd(v, L);
}
void tom909_render(tom909 *v, float *out, int n) {
    static float hpb0 = 0, hpa1 = 0;
    if (hpb0 == 0) { float K = tanf((float)M_PI * 40.0f / 48000.0f); hpb0 = 1.0f / (1.0f + K); hpa1 = (K - 1.0f) / (K + 1.0f); }
    const tdat *d = &TD[v->kind]; const float isk = 1.0f / sqrtf(d->KHF);
    for (int i = 0; i < n; i++) {
        float s = 0;
        for (int l = 0; l < TM_LAYERS; l++) {
            tm_layer *L = &v->L[l]; if (!L->active) continue;
            const tm_note *r = &v->R[L->note];
            double p = TM_ON + (L->n - TM_ON) * (double)r->rate;
            if (p >= TM_N - 8) { L->active = 0; continue; }
            if (L->n >= TM_ON && (L->n - TM_ON) % 48 == 0) upd(v, L);
            int k = r->node;
            float c0 = cub(d->C0 + k * TM_L0, TM_L0, d->S0, p / TM_D0);
            float c1 = cub(d->C1 + k * TM_L1, TM_L1, d->S1, p / TM_D1);
            float c2 = ks(d->C2 + k * TM_L2, TM_L2, d->S2, p / TM_D2);
            float y = c0 * L->g[0] + c1 * L->g[1] + c2 * L->g[2];
            float f = hpb0 * (y - L->hpx) - hpa1 * L->hpy; L->hpx = y; L->hpy = f;
            float sl = y - f, o;
            if (!L->ghost) o = sl + f * L->bst;
            else {
                float g = 0; if (L->fade > FADE_N) g = 1; else if (L->fade > 0) g = (float)L->fade / (FADE_N + 1);
                if (L->fade > 0) L->fade--;
#ifdef TM_SLOW_CONT
                o = sl + f * L->bst * g;
#else
                o = (sl + f * L->bst) * g;      /* on the toms the new hit also cuts the slow part of the previous one */
#endif
            }
            s += o; L->n++;
            for (int c = 0; c < 3; c++) L->g[c] *= L->m[c];
            L->bst *= L->mbst;
        }
        /* > 4 kHz: noise with the largest envelope of the notes still sounding */
        float Lm = -80;
        for (int k = 0; k < TM_NOTES; k++) {
            tm_note *r = &v->R[k]; if (!r->used) continue;
            long u = v->clock - r->t0 - LAT; if (u < 0) continue;
            int m = (int)(u / 48); if (m >= TM_NMS - 1) continue;
            if (m != r->hm || !r->hok) { r->h0 = hlog(d, r, (float)m); r->h1 = hlog(d, r, (float)(m + 1)); r->hm = m; r->hok = 1; }
            float f = (float)(u - 48L * m) / 48.0f, q = r->h0 * (1 - f) + r->h1 * f; if (q > Lm) Lm = q;
        }
        float nz = sos(d->NS, v->zs, gauss(&v->rng));
#ifndef TM_NO_NOISE
        if (Lm > -79) s += nz * expf(0.5f * Lm) * isk;
#else
        (void)nz; (void)isk;
#endif
        out[i] += s; v->clock++;
    }
}
