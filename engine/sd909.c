#include "sd909.h"
#include <math.h>
#include "dr_math.h"
#include <string.h>
#include "sd_data.h"
#define LAT 24                                  /* fixed latency (samples) */
#define FADE_N 48
static void pos17(float x, int *j, float *w) {
    int k = 0; while (k < 15 && x > SD_V[k + 1]) k++;
    float ww = (x - SD_V[k]) / (SD_V[k + 1] - SD_V[k]); *j = k; *w = ww < 0 ? 0 : (ww > 1 ? 1 : ww);
}
static int vj100; static float vw100; static int inited = 0;
#include "dr_interp.h"
static float lz(const short *s, int L, float sc, double p) { return lz_tab(s, L, sc, p); }
static float cub(const short *s, int L, float sc, double p) {     /* Catmull-Rom */
    int i = (int)floor(p); float t = (float)(p - i);
    float y[4]; for (int k = 0; k < 4; k++) { int n = i - 1 + k; y[k] = (n >= 0 && n < L) ? s[n] * sc : 0; }
    return y[1] + 0.5f * t * (y[2] - y[0] + t * (2 * y[0] - 5 * y[1] + 4 * y[2] - y[3] + t * (3 * (y[1] - y[2]) + y[3] - y[0])));
}
/* tables [17][2][NMS] and [17][NMS] interpolated between nodes */
static float tab2(const float *T, int j, float w, int b, int m) {
    return T[(j * 2 + b) * SD_NMS + m] * (1 - w) + T[((j + 1) * 2 + b) * SD_NMS + m] * w;
}
static float tab1(const float *T, int j, float w, int m) { return T[j * SD_NMS + m] * (1 - w) + T[(j + 1) * SD_NMS + m] * w; }
/* relative log-power of band b of the tonal part of a note, at ms m */
static float dE(const sd_note *r, int b, int m) {
    if (m < 0) m = 0; if (m > SD_NMS - 1) m = SD_NMS - 1;
    float d = tab2(SD_EDEC, r->dj, r->dw, b, m) - SD_EDEC[(8 * 2 + b) * SD_NMS + m]
            + tab2(SD_EVEL, r->vj, r->vw, b, m) - tab2(SD_EVEL, vj100, vw100, b, m);
    return d < -30 ? -30 : (d > 3 ? 3 : d);
}
/* tonal envelope (amplitude, 100 Hz-1 kHz band) of a note t ms after its attack */
static float tenv(const sd_note *r, float t) {
    if (t < 0) return 0;
    float q = t * r->rate; int k = (int)q; if (k >= SD_NMS - 1) return 0; float f = q - k;
    const float *E = SD_TE + r->node * SD_NMS; int m = (int)t;
    return (E[k] * (1 - f) + E[k + 1] * f) * expf(0.5f * dE(r, 1, m));
}
/* log-power of the noise of a note at t ms (sample-exact: linear interpolation between ms) */
static float nlog(const sd_note *r, float t) {
    if (t < 0) return -80;
    int m = (int)t; if (m >= SD_NMS - 1) return -80; float f = t - m;
    float a = tab1(SD_LDEC, r->dj, r->dw, m) + tab1(SD_LVEL, r->vj, r->vw, m) - tab1(SD_LVEL, vj100, vw100, m);
    float b = tab1(SD_LDEC, r->dj, r->dw, m + 1) + tab1(SD_LVEL, r->vj, r->vw, m + 1) - tab1(SD_LVEL, vj100, vw100, m + 1);
    return a * (1 - f) + b * f + r->gs;
}
void sd909_init(sd909 *v, uint32_t seed) {
    lz_init(); memset(v, 0, sizeof(*v)); v->tune = v->decay = v->snappy = 64; v->rng = seed ? seed : 1;
    if (!inited) { pos17(100, &vj100, &vw100); inited = 1; }
#ifndef DR_STAGED
    extern float sd909__warm(sd909 *v); sd909__warm(v);
#endif
}
void sd909_set(sd909 *v, float tune, float decay, float snappy) { v->tune = tune; v->decay = decay; v->snappy = snappy; }
static float tms(const sd909 *v, const sd_note *r) { return (float)(v->clock - r->t0 - LAT) / 48.0f; }
/* updates gains and carry of a layer for the next ms */
static void upd(sd909 *v, sd_layer *L) {
    const sd_note *r = &v->R[L->note];
    float t = (float)(L->n - SD_ON) / 48.0f; int m = t < 0 ? 0 : (int)t;
    float lo0 = expf(0.5f * dE(r, 0, m)), lo1 = expf(0.5f * dE(r, 0, m + 1));
    float hi0 = expf(0.5f * dE(r, 1, m)), hi1 = expf(0.5f * dE(r, 1, m + 1));
    L->glo = lo0; L->ghi = hi0;
    if (t < 0) { L->mlo = L->mhi = 1; } else { L->mlo = powf(lo1 / lo0, 1.0f / 48); L->mhi = powf(hi1 / hi0, 1.0f / 48); }
    /* carry: the envelope does not fall below that of earlier notes still sounding */
    float b0 = 1, b1 = 1;
    if (t >= 0) {
        float e0 = tenv(r, (float)m), e1 = tenv(r, (float)(m + 1));
        for (int k = 0; k < SD_NOTES; k++) {
            const sd_note *q = &v->R[k]; if (!q->used || q == r || q->t0 >= r->t0) continue;
            float dt = (float)(r->t0 - q->t0) / 48.0f;
            float o0 = tenv(q, m + dt), o1 = tenv(q, m + 1 + dt);
            if (e0 > 1e-12f && o0 / e0 > b0) b0 = o0 / e0;
            if (e1 > 1e-12f && o1 / e1 > b1) b1 = o1 / e1;
        }
        if (b0 > 30) b0 = 30; if (b1 > 30) b1 = 30;
    }
    L->bst = b0; L->mbst = powf(b1 / b0, 1.0f / 48);
}
void sd909_note_on(sd909 *v, float vel) {
    /* note register */
    v->curn = (v->curn + 1) % SD_NOTES; sd_note *r = &v->R[v->curn]; memset(r, 0, sizeof(*r));
    r->used = 1; r->t0 = v->clock;
    int i; float w; pos17(v->tune, &i, &w);
    if (w < 1e-6f) { r->node = i; r->rate = 1; }
    else if (w > 1 - 1e-6f) { r->node = i + 1; r->rate = 1; }
    else { int j = w < 0.5f ? i : i + 1; float ft = expf((1 - w) * logf(SD_F0[i]) + w * logf(SD_F0[i + 1])); r->node = j; r->rate = ft / SD_F0[j]; }
    pos17(v->decay, &r->dj, &r->dw); pos17(vel, &r->vj, &r->vw);
    { int j; float ww; pos17(v->snappy, &j, &ww); r->gs = SD_GS[j] * (1 - ww) + SD_GS[j + 1] * ww; }
    /* the sounding layer becomes a ghost: its fast part is cut in 1 ms (after the latency), the slow part continues */
    for (int l = 0; l < SD_LAYERS; l++) if (v->L[l].active && !v->L[l].ghost) { v->L[l].ghost = 1; v->L[l].fade = FADE_N + LAT; }
    /* new layer (if all are busy, the oldest one is reused) */
    int best = -1; long bn = -1;
    for (int l = 0; l < SD_LAYERS; l++) { if (!v->L[l].active) { best = l; break; } if (v->L[l].n > bn) { bn = v->L[l].n; best = l; } }
    sd_layer *L = &v->L[best]; memset(L, 0, sizeof(*L));
    L->active = 1; L->n = SD_ON - LAT; L->node = r->node; L->rate = r->rate; L->note = v->curn;
    upd(v, L);
}
static float gauss(uint32_t *s) {
    float a = 0; for (int k = 0; k < 4; k++) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; a += (x >> 8) * (1.0f / 16777216.0f); }
    return (a - 2.0f) * 1.7320508f;
}
static float sos(const float *C, float z[][2], float x) {
    for (int k = 0; k < SD_NSOS; k++) {
        const float *c = C + 5 * k; float y = c[0] * x + z[k][0];
        z[k][0] = c[1] * x - c[3] * y + z[k][1]; z[k][1] = c[2] * x - c[4] * y; x = y;
    }
    return x;
}
float sd909__warm_n(sd909 *v, int n) {   /* n warm-up steps (the plugin spreads them over blocks) */
    float acc = 0; for (int i = 0; i < n; i++) { float w0 = gauss(&v->rng); acc += sos(SD_NSE, v->zs[0], w0) + sos(SD_NSL, v->zs[1], w0); }
    return acc;
}
float sd909__warm(sd909 *v) {            /* noise filters in steady state from the start */
    float acc = 0; for (int i = 0; i < 4000; i++) { float w0 = gauss(&v->rng); acc += sos(SD_NSE, v->zs[0], w0) + sos(SD_NSL, v->zs[1], w0); }
    return acc;
}
void sd909_render(sd909 *v, float *out, int n) {
    static float hpb0 = 0, hpa1 = 0;
    if (hpb0 == 0) { float K = tanf((float)M_PI * 40.0f / 48000.0f); hpb0 = 1.0f / (1.0f + K); hpa1 = (K - 1.0f) / (K + 1.0f); }
    const float isk = 1.0f / sqrtf(SD_KHF);
    for (int i = 0; i < n; i++) {
        float s = 0;
        /* tonal part */
        for (int l = 0; l < SD_LAYERS; l++) {
            sd_layer *L = &v->L[l]; if (!L->active) continue;
            double p = SD_ON + (L->n - SD_ON) * (double)L->rate;
            if (p >= SD_N - 4) { L->active = 0; continue; }
            if (L->n >= SD_ON && (L->n - SD_ON) % 48 == 0) upd(v, L);
            float hi = L->rate == 1.0f ? (p >= 0 ? SD_HI[L->node * SD_N + (int)p] * SD_HI_SC : 0) : lz(SD_HI + L->node * SD_N, SD_N, SD_HI_SC, p);
            float lo = cub(SD_LO + L->node * SD_NLO, SD_NLO, SD_LO_SC, p / SD_DEC);
            float y = lo * L->glo + hi * L->ghi;
            float f = hpb0 * (y - L->hpx) - hpa1 * L->hpy; L->hpx = y; L->hpy = f;   /* fast part (> 40 Hz) */
            float sl = y - f, o;
            if (!L->ghost) o = sl + f * L->bst;
            else {
                float g = 0;
                if (L->fade > FADE_N) g = 1; else if (L->fade > 0) g = (float)L->fade / (FADE_N + 1);
                if (L->fade > 0) L->fade--;
                o = sl + f * L->bst * g;
            }
            s += o;
            L->n++; L->glo *= L->mlo; L->ghi *= L->mhi; L->bst *= L->mbst;
        }
        /* noise: a single generator; envelope = the largest of the notes still sounding */
        float Lm = -80; const sd_note *last = 0;
        for (int k = 0; k < SD_NOTES; k++) {
            sd_note *r = &v->R[k]; if (!r->used) continue;
            long u = v->clock - r->t0 - LAT; if (u > (long)SD_NMS * 48) continue;
            if (!last || r->t0 > last->t0) last = r;
            if (u < 0) continue;
            int m = (int)(u / 48); if (m >= SD_NMS - 1) continue;
            if (m != r->hm || !r->hok) { r->h0 = nlog(r, (float)m); r->h1 = nlog(r, (float)(m + 1)); r->hm = m; r->hok = 1; }
            float f = (float)(u - 48L * m) / 48.0f, q = r->h0 * (1 - f) + r->h1 * f; if (q > Lm) Lm = q;
        }
        float w0 = gauss(&v->rng);
        float a = sos(SD_NSE, v->zs[0], w0), b = sos(SD_NSL, v->zs[1], w0);
        if (Lm > -79 && last) {
            float t = tms(v, last); float wl = (t - 30) / 30; wl = wl < 0 ? 0 : (wl > 1 ? 1 : wl);
            s += (a * (1 - wl) + b * wl) * expf(0.5f * Lm) * isk;
        }
        out[i] += s; v->clock++;
    }
}
