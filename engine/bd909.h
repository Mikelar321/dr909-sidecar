/* TR-909 bass drum (TR-1000 "909 OG") - real-time engine, no dynamic memory.
   48 kHz, mono, float. Controls as on the original 909: TUNE, DECAY, ATTACK and velocity (accent). */
#ifndef BD909_H
#define BD909_H
#include <stdint.h>

#define BD909_SR 48000
#define BD909_TPL_L 480
#define BD909_NB 12
#define BD909_NHX_MAX 96
#define BD909_LAT 5            /* fixed latency (samples): the click starts 4.5 samples before the body */

typedef struct {
    /* parameters derived at note_on */
    float fe, fA, fta, fk, ph0, G, rise, D, tanhD, dcg;
    float hka[5], hkp[5], hkc[5], hks[5];
    int nzf; float nzv0[12], nzv1[12];
    int em; float e0, e1; int64_t fq; float f0q, f1q;   /* caches per ms and per 8 samples */          /* noise variances of the current segment (cache) */
    float hxr[BD909_NHX_MAX], hxi[BD909_NHX_MAX];   /* complex coefficient of each extra harmonic */
    float env_d, env_v;                              /* interpolation of the envelope curves */
    int   env_jd, env_jv; float env_wd, env_wv;
    /* band noise */
    int   nz_jd, nz_jv, nz_jt, nz_ja; float nz_wd, nz_wv, nz_wt, nz_wa, nz_gl, nz_gv;
    /* state */
    int   active; int64_t n;          /* samples since the trigger (body starts at n=BD909_LAT) */
    double ph; float Vp;
    float fade;                       /* 1 = sounding; when released it falls to 0 over 48 samples */
    float gain;
    float bq[BD909_NB][2][2];         /* band filter state (2 biquads x 2 states) */
} bd909_layer;

typedef struct {
    float tune, decay, attack;        /* 0..127 */
    bd909_layer L[2];                 /* current layer and the layer fading out on retrigger */
    int cur;
    float tpl[2][BD909_TPL_L]; int64_t tpl_n[2]; int tpl_cur;   /* clicks in progress (may overlap) */
    float hp_x1, hp_y1, hp_a;         /* one-pole high-pass on the body */
    uint32_t rng;
    float carry;
} bd909;

void bd909_init(bd909 *v, uint32_t seed);
void bd909_set(bd909 *v, float tune, float decay, float attack);
void bd909_note_on(bd909 *v, float vel /*1..127*/);
void bd909_render(bd909 *v, float *out, int n);   /* adds into out */
#endif
