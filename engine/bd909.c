#include "bd909.h"
#include <math.h>
#include "dr_math.h"
#include <string.h>
#include "bd_data.h"

#define TWO_PI 6.283185307179586
#define BETA 0.12f
#define FADE_N 48
#ifndef BD_MINRISE
#define BD_MINRISE 2.5e-4f
#endif
#ifndef BD_KEEP_RATIO
#define BD_KEEP_RATIO 1.0f
#endif

static float lerp_nodes(const float *tab, int stride, int idx, float x) {
    /* tab[idx*stride + j], j = node; linear interpolation in x (0..127) */
    int j = 0; while (j < BD_NN - 2 && x > BD_NODES[j + 1]) j++;
    float w = (x - BD_NODES[j]) / (BD_NODES[j + 1] - BD_NODES[j]);
    if (w < 0) w = 0; if (w > 1) w = 1;
    const float *r = tab + idx * stride;
    return r[j] * (1 - w) + r[j + 1] * w;
}
static void node_pos(float x, int *j, float *w) {
    int k = 0; while (k < BD_NN - 2 && x > BD_NODES[k + 1]) k++;
    float ww = (x - BD_NODES[k]) / (BD_NODES[k + 1] - BD_NODES[k]);
    *j = k; *w = ww < 0 ? 0 : (ww > 1 ? 1 : ww);
}
static int nearest_node(float x) {
    int b = 0; float d = 1e9f;
    for (int j = 0; j < BD_NN; j++) { float e = fabsf(BD_NODES[j] - x); if (e < d) { d = e; b = j; } }
    return b;
}
static void n9_pos(float x, int *k, float *w) {
    int j = 0; while (j < BD_NT9 - 2 && x > BD_N9[j + 1]) j++;
    float ww = (x - BD_N9[j]) / (BD_N9[j + 1] - BD_N9[j]);
    *k = j; *w = ww < 0 ? 0 : (ww > 1 ? 1 : ww);
}
static float urand(uint32_t *s) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; return (x >> 8) * (1.0f / 16777216.0f); }
static float grand(uint32_t *s) { /* approximate Gaussian (sum of 4 uniforms) */
    return (urand(s) + urand(s) + urand(s) + urand(s) - 2.0f) * 1.7320508f;
}

/* noise band filters: 2 band-pass biquads (RBJ, third-octave Q) per band */
#ifdef DR_PRETAB
#include "pretab_bd.h"
static const int bq_ready = 1;
static void design_bands(void) {}
#else
static float BQ[BD909_NB][2][5]; static float BQ_NG[BD909_NB]; static int bq_ready = 0;
static void design_bands(void) {
    for (int b = 0; b < BD909_NB; b++) {
        double fc = BD_FCB[b]; if (fc > 21000) fc = 21000;
        double Q = 4.318; /* third octave */
        double w0 = TWO_PI * fc / BD909_SR, al = sin(w0) / (2 * Q), c = cos(w0);
        double b0 = al, b1 = 0, b2 = -al, a0 = 1 + al, a1 = -2 * c, a2 = 1 - al;
        for (int s = 0; s < 2; s++) {
            BQ[b][s][0] = b0 / a0; BQ[b][s][1] = b1 / a0; BQ[b][s][2] = b2 / a0; BQ[b][s][3] = a1 / a0; BQ[b][s][4] = a2 / a0;
        }
        /* noise gain (output variance for unit-variance white input) from the impulse response */
        double z[2][2] = {{0, 0}, {0, 0}}, acc = 0;
        for (int n = 0; n < 48000; n++) {
            double x = n == 0 ? 1.0 : 0.0;
            for (int s = 0; s < 2; s++) {
                double y = BQ[b][s][0] * x + z[s][0]; z[s][0] = BQ[b][s][1] * x - BQ[b][s][3] * y + z[s][1]; z[s][1] = BQ[b][s][2] * x - BQ[b][s][4] * y; x = y;
            }
            acc += x * x;
        }
        BQ_NG[b] = (float)acc;
    }
    bq_ready = 1;
}
#ifdef DR_GENTAB
#include <stdio.h>
void bd909__dump(FILE *f) { design_bands(); fprintf(f, "static const float BQ[%d][2][5] = {", BD909_NB);
    for (int b = 0; b < BD909_NB; b++) for (int q = 0; q < 2; q++) for (int k = 0; k < 5; k++) fprintf(f, "%.9ef,", BQ[b][q][k]);
    fprintf(f, "};\nstatic const float BQ_NG[%d] = {", BD909_NB); for (int b = 0; b < BD909_NB; b++) fprintf(f, "%.9ef,", BQ_NG[b]); fprintf(f, "};\n"); }
#endif
#endif

void bd909_init(bd909 *v, uint32_t seed) {
    memset(v, 0, sizeof(*v));
    v->tune = v->decay = v->attack = 64;
    v->rng = seed ? seed : 0x9e3779b9u;
    v->tpl_n[0] = v->tpl_n[1] = BD909_TPL_L;
    v->hp_a = expf(-(float)TWO_PI * BD_REF_HP / BD909_SR);
    if (!bq_ready) design_bands();
}
void bd909_set(bd909 *v, float t, float d, float a) { v->tune = t; v->decay = d; v->attack = a; }

static const float DEFV[4] = {64, 64, 64, 100};

static void derive(bd909_layer *L, float X[4]) {
    const float *SC[4] = {BD_SC_tune, BD_SC_decay, BD_SC_ctrl1, BD_SC_vel};
    const float *GT[4] = {BD_G_tune, BD_G_decay, BD_G_ctrl1, BD_G_vel};
    float p[BD_NSC];
    for (int k = 0; k < BD_NSC; k++) {
        float val = BD_REF[k];
        if (BD_OWN[k] >= 0) val = lerp_nodes(SC[BD_OWN[k]], BD_NN, k, X[BD_OWN[k]]);
        for (int a = 0; a < 4; a++) if (BD_FREEM[k] & (1 << a)) {
            float x1 = lerp_nodes(SC[a], BD_NN, k, X[a]), x0 = lerp_nodes(SC[a], BD_NN, k, DEFV[a]);
            if (BD_ISFTA[k]) val *= fmaxf(x1, 1e-6f) / fmaxf(x0, 1e-6f); else val += x1 - x0;
        }
        p[k] = val;
    }
    float G = BD_REF_G;
    for (int a = 0; a < 4; a++) G *= lerp_nodes(GT[a], BD_NN, 0, X[a]) / lerp_nodes(GT[a], BD_NN, 0, DEFV[a]);
    L->fe = p[0]; L->fA = p[1]; L->fta = p[2]; L->fk = p[3]; L->ph0 = p[4]; L->D = fabsf(p[5]) + 1e-3f; L->dcg = p[6];
    for (int i = 0; i < 5; i++) { L->hka[i] = p[7 + 2 * i]; L->hkp[i] = p[8 + 2 * i]; }
    L->tanhD = tanhf(L->D); L->G = G;
    L->rise = lerp_nodes(BD_RISE_vel, BD_NN, 0, X[3]);
    /* harmonics: tune(T) + vel(V) - vel(100) */
    for (int h = 0; h < BD_NHX; h++) {
        float r = lerp_nodes(BD_HXR_tune, BD_NHX, 0, 0); (void)r;
    }
    {
        int jt, jv, j0; float wt, wv, w0; node_pos(X[0], &jt, &wt); node_pos(X[3], &jv, &wv); node_pos(100, &j0, &w0);
        for (int h = 0; h < BD_NHX; h++) {
            #define HX(tab, j, w) (tab[(j) * BD_NHX + h] * (1 - (w)) + tab[((j) + 1) * BD_NHX + h] * (w))
            L->hxr[h] = HX(BD_HXR_tune, jt, wt) + HX(BD_HXR_vel, jv, wv) - HX(BD_HXR_vel, j0, w0);
            L->hxi[h] = HX(BD_HXI_tune, jt, wt) + HX(BD_HXI_vel, jv, wv) - HX(BD_HXI_vel, j0, w0);
            #undef HX
        }
    }
    node_pos(X[1], &L->env_jd, &L->env_wd); node_pos(X[3], &L->env_jv, &L->env_wv);
    /* noise */
    node_pos(X[1], &L->nz_jd, &L->nz_wd); node_pos(X[3], &L->nz_jv, &L->nz_wv); node_pos(X[0], &L->nz_jt, &L->nz_wt); node_pos(X[2], &L->nz_ja, &L->nz_wa);
    L->nz_gl = 2.0f * logf(lerp_nodes(BD_G_vel, BD_NN, 0, X[3]) / lerp_nodes(BD_G_vel, BD_NN, 0, 100));
}

static float env_at(const bd909_layer *L, int ms) {
    if (ms >= BD_NENV) return 0;
    static int j0 = -1; static float w0;
    if (j0 < 0) node_pos(100, &j0, &w0);
    #define EV(tab, j, w) (tab[(j) * BD_NENV + ms] * (1 - (w)) + tab[((j) + 1) * BD_NENV + ms] * (w))
    float dv = EV(BD_ENV_vel, L->env_jv, L->env_wv) - EV(BD_ENV_vel, j0, w0); if (dv > 1.0f) dv = 1.0f; if (dv < -20.0f) dv = -20.0f;
    float lg = EV(BD_ENV_decay, L->env_jd, L->env_wd) + dv;
    #undef EV
    float e = expf(lg) - 1e-7f; return e < 1e-6f ? 0 : e;
}

/* variance of band b in segment fr (same composition as the Python reference) */
static float nz_var(const bd909_layer *L, int b, int fr, float gv) {
    if (fr >= BD_NNF) return 0;
    static int j100 = -1, j64; static float w100, w64;
    if (j100 < 0) { node_pos(100, &j100, &w100); node_pos(64, &j64, &w64); }
    #define NZ(tab, j, w) (tab[((j) * BD_NB + b) * BD_NNF + fr] * (1 - (w)) + tab[(((j) + 1) * BD_NB + b) * BD_NNF + fr] * (w))
    float ld = NZ(BD_NZ_decay, L->nz_jd, L->nz_wd);
    float dv = NZ(BD_NZ_vel, L->nz_jv, L->nz_wv) - NZ(BD_NZ_vel, j100, w100) - L->nz_gl;
    if (dv > 4.6f) dv = 4.6f; if (dv < -4.6f) dv = -4.6f;
    float dt = NZ(BD_NZ_tune, L->nz_jt, L->nz_wt) - NZ(BD_NZ_tune, j64, w64);
    if (dt > 2.3f) dt = 2.3f; if (dt < -2.3f) dt = -2.3f;
    float var = expf(ld + L->nz_gl + dv + dt);
    float da = (NZ(BD_NZ_att, L->nz_ja, L->nz_wa) - NZ(BD_NZ_att, j64, w64)) * gv;
    #undef NZ
    var += da; if (var < 0.1f * expf(ld + L->nz_gl + dv + dt)) var = 0.1f * expf(ld + L->nz_gl + dv + dt);
    return var;
}

void bd909_note_on(bd909 *v, float vel) {
    float X[4] = {v->tune, v->decay, v->attack, vel};
    bd909_layer *old = &v->L[v->cur];
    float Vprem = 0;
    float carry = 1.0f;
    if (old->active) {
        float t = (float)(old->n - BD909_LAT) / BD909_SR; if (t < 0) t = 0;
        Vprem = old->Vp * expf(-powf(t / old->fta, old->fk));
        /* if the previous hit is still louder than the new one (accent followed by a soft hit), its envelope is not
           reset downwards: it keeps sounding and the new one is added */
        float lvl_old = old->G * env_at(old, (int)(t * 1000.0f));
        float X0[4] = {v->tune, v->decay, v->attack, vel}; bd909_layer tmp; derive(&tmp, X0);
        float lvl_new = tmp.G * env_at(&tmp, 3);
        /* if the previous hit is still louder (accent then soft hit), the new one starts from that level */
        if (lvl_old > BD_KEEP_RATIO * lvl_new) carry = lvl_old / fmaxf(lvl_new, 1e-12f);
        old->fade = 0.999f;   /* 1 ms fade-out of the previous hit */
    }
    v->cur ^= 1;
    bd909_layer *L = &v->L[v->cur];
    memset(L->bq, 0, sizeof(L->bq));
    derive(L, X);
    L->G *= carry;
    L->Vp = L->fA + BETA * Vprem;
    L->ph = L->ph0; L->n = 0; L->active = 1; L->fade = 1.0f; L->nzf = -1; L->em = -1; L->fq = -1;
    for (int k = 0; k < 5; k++) { L->hkc[k] = L->hka[k] * cosf(L->hkp[k]); L->hks[k] = L->hka[k] * sinf(L->hkp[k]); }
#ifdef BD_NO_NOISE
    L->gain = 1.0f;
#else
    L->gain = powf(10.0f, 0.156f * grand(&v->rng) / 20.0f);
#endif
    /* click: owner = the control furthest from its default value; the other one, interpolated EQ */
    float *T = v->tpl[v->tpl_cur ^= 1]; v->tpl_n[v->tpl_cur] = 0;
    int owner_vel = fabsf(vel - 100) / 27.0f > fabsf(v->attack - 64) / 64.0f;
    int k; float w;
    if (owner_vel) {
        int j = nearest_node(vel); n9_pos(v->attack, &k, &w);
        const short *a0 = BD_TPL_V + (j * BD_NT9 + k) * BD909_TPL_L, *a1 = a0 + BD909_TPL_L;
        for (int i = 0; i < BD909_TPL_L; i++) T[i] = (a0[i] * (1 - w) + a1[i] * w) * BD_TPL_SC * L->gain;
    } else {
        int j = nearest_node(v->attack); n9_pos(vel, &k, &w);
        const short *a0 = BD_TPL_A + (j * BD_NT9 + k) * BD909_TPL_L, *a1 = a0 + BD909_TPL_L;
        for (int i = 0; i < BD909_TPL_L; i++) T[i] = (a0[i] * (1 - w) + a1[i] * w) * BD_TPL_SC * L->gain;
    }
    /* attack-noise scale by velocity (energy of the velocity template) */
    { float e1 = lerp_nodes(BD_EV_vel, BD_NN, 0, vel), e0 = lerp_nodes(BD_EV_vel, BD_NN, 0, 100); L->nz_gv = (e1 / e0) * (e1 / e0); }
}

static float layer_sample(bd909 *v, bd909_layer *L, float *body_out) {
    int64_t n = L->n++;
    if (n > BD909_LAT + (int64_t)(1.5 * BD909_SR)) { L->active = 0; return 0; }   /* end of the hit */
    float nz = 0, body = 0;
    if (n >= BD909_LAT) {
        float t = (float)(n - BD909_LAT) / BD909_SR;
        float f;
        if (t < 0.005f) f = L->fe + L->Vp * expf(-powf(t / L->fta, L->fk));
        else {                                   /* after 5 ms the pitch curve is slow: one update every 8 samples */
            int64_t q = (n - BD909_LAT) & ~7;
            if (q != L->fq) { float t0 = (float)q / BD909_SR, t1 = (float)(q + 8) / BD909_SR;
                L->f0q = L->fe + L->Vp * expf(-powf(t0 / L->fta, L->fk)); L->f1q = L->fe + L->Vp * expf(-powf(t1 / L->fta, L->fk)); L->fq = q; }
            f = L->f0q + (L->f1q - L->f0q) * (float)((n - BD909_LAT) - q) * 0.125f;
        }
        L->ph += f / BD909_SR;
        double ph = L->ph - floor(L->ph);
        float c1 = cosf((float)(TWO_PI * ph)), s1 = sinf((float)(TWO_PI * ph));
        /* harmonics 2..6 (fixed shape) */
        float w = c1;
        { float zr = c1, zi = s1;                      /* e^{ik phi} by rotation: cos(k phi + p) = cos p cos k phi - sin p sin k phi */
          for (int k = 2; k <= 6; k++) { float r = zr * c1 - zi * s1; zi = zr * s1 + zi * c1; zr = r;
              w += L->hkc[k - 2] * zr - L->hks[k - 2] * zi; } }
        /* envelope */
        float tm = t * 1000.0f; int m = (int)tm; float fr = tm - m;
        if (m != L->em) { L->e0 = env_at(L, m); L->e1 = env_at(L, m + 1); L->em = m; }
        float a = L->e0 * (1 - fr) + L->e1 * fr;
        float rs = L->rise > BD_MINRISE ? L->rise : BD_MINRISE;
        if (t < 30.0f * rs) a *= 1.0f - expf(-t / rs);
        float core = a * w, a3 = a * a * a;
        /* extra harmonics by complex rotation: z_k = e^{i k phi} */
        float zr = c1, zi = s1;
        int kk = 1;
        for (int h = 0; h < BD_NHX; h++) {
            int k = BD_HXK[h];
            while (kk < k) { float r = zr * c1 - zi * s1; zi = zr * s1 + zi * c1; zr = r; kk++; }
            if (k * f >= 8000.0f) continue;
            float term = L->hxr[h] * zr - L->hxi[h] * zi;      /* Re(c * z) = am*cos(k phi + pp) */
            core += term * (BD_HXP[h] == 3 ? a3 : a);
        }
#ifdef BD_NO_BODY
        body = 0;
#else
        body = L->G * L->gain * (tanhf(L->D * core) / L->tanhD + L->dcg * a * a);
#endif
#ifndef BD_NO_NOISE
        /* band noise: 256-sample segments, interpolated */
        float pos = (float)(n - BD909_LAT) / BD_NHOP - 0.5f; if (pos < 0) pos = 0;
        int f0 = (int)pos; float wf = pos - f0;
        float gs[3] = {grand(&v->rng), grand(&v->rng), grand(&v->rng)};   /* independent sources: neighbouring bands do not interfere */
        if (f0 != L->nzf) { for (int b = 0; b < BD909_NB; b++) { L->nzv0[b] = nz_var(L, b, f0, L->nz_gv) / BQ_NG[b]; L->nzv1[b] = nz_var(L, b, f0 + 1, L->nz_gv) / BQ_NG[b]; } L->nzf = f0; }
        for (int b = 0; b < BD909_NB; b++) {
            float var = L->nzv0[b] * (1 - wf) + L->nzv1[b] * wf;
            float x = gs[b % 3];
            for (int s = 0; s < 2; s++) {
                const float *q = BQ[b][s]; float *z = L->bq[b][s];
                float y = q[0] * x + z[0]; z[0] = q[1] * x - q[3] * y + z[1]; z[1] = q[2] * x - q[4] * y; x = y;
            }
            nz += x * sqrtf(var);
        }
        nz *= L->gain;
#endif
    }
    if (L->fade < 1.0f) {   /* layer fading out after a retrigger */
        float k = L->fade; L->fade -= 1.0f / FADE_N;
        if (L->fade <= 0) { L->active = 0; }
        float c = 0.5f * (1 + cosf((1 - k) * 3.14159265f));
        body *= c; nz *= c;
    }
    *body_out += body;
    return nz;
}

void bd909_render(bd909 *v, float *out, int n) {
    for (int i = 0; i < n; i++) {
        float body = 0, nz = 0;
        for (int l = 0; l < 2; l++) if (v->L[l].active) nz += layer_sample(v, &v->L[l], &body);
        /* one-pole high-pass on the body (same as the model) */
        float y = 0.5f * (1 + v->hp_a) * (body - v->hp_x1) + v->hp_a * v->hp_y1;
        v->hp_x1 = body; v->hp_y1 = y;
        float s = y + nz;
        for (int c = 0; c < 2; c++) if (v->tpl_n[c] < BD909_TPL_L && v->tpl_n[c] >= 0) s += v->tpl[c][v->tpl_n[c]++];
        out[i] += s;
    }
}
