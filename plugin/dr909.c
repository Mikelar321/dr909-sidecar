/* DR909 0.5.0 - Sidecar user machine (Analog Rytm MKII): the 10 TR-909 voices, modelled on a TR-1000.
   One machine; P9 TYPE selects the voice (BD SD LT HT RS HC CH OH CC RC). P1 TUNE, P2 DEC, P3 ATK (BD) / SNAP (SD).
   Data (~10 MB measured from the TR): three WAVs in the project's SAMPLES pool, rows A001, A002 and A003
   (DR909_DATA_1/2/3.wav; each: 8 calibration samples + one third of the data block).
   Real time (what hung the Sidecar in 0.1/0.2): nothing heavy inside the audio callback.
     - tables precomputed at build time (DR_PRETAB: pretab_*.h);
     - loading advances one chunk per block and the CRC is computed alongside, table-driven;
     - each voice starts its engines in small steps, one per block (DR_STAGED).
   0.5.0: +5.3 dB output (the maximum before accents hit the Sidecar's -12 dBFS ceiling; use AMP VOL 127 for the rest), per-voice level trim
   measured against the TR (HC, CH, OH, RC) and a high shelf (+2.5 dB at 8 kHz) compensating the Rytm's analog
   path roll-off above 8 kHz (measured: -2.4 dB on hats, claps and snare). */
#include "rmp_api3.h"
#include <stdint.h>
#include <string.h>
#include "bd909.h"
#include "sd909.h"
#include "tom909.h"
#include "smp909.h"
#include "dr_blob.h"

int dr_blob_bind(const uint8_t *base, uint32_t bytes);
uint32_t dr_blob_bytes(void);
uint32_t dr_blob_crc(void);
void tom909_rebind(void);
float sd909__warm_n(sd909 *v, int n);
void tom909__warm_n(tom909 *v, int n);

enum { T_BD, T_SD, T_LT, T_HT, T_RS, T_HC, T_CH, T_OH, T_CC, T_RC, T_N };
#define HDR 16u                              /* block header: 'DR09', version, bytes, crc */
#define CAL 8                                /* calibration samples at the start of each WAV */
#define NPART 3                              /* the block is split over three WAVs (rows A001..A003) */
#define ROW0 1                               /* row of the first one */
#define CHUNK 512                            /* samples read from the pool per audio block while loading */
#define LIVE_BLOCKS 16000                    /* an engine stops being computed 4 s after its last hit */
#define WARM_STEP 250                        /* noise warm-up (snare and toms): 16 steps of 250 each */
#ifndef OUT_GAIN
#define OUT_GAIN 3.70f                       /* 2.0 (0.4) x +5.3 dB: the loudest accent (BD vel 127, ATK 127) peaks at ~0.7, inside the Sidecar knee (-12 dBFS) without clipping */
#endif

/* per-voice level (dB) measured against the TR on the Rytm (0.4: HC +1.0 CH +2.3 OH +2.8; RC +9 measured in the plugin vs the TR) */
static const float VGAIN[T_N] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.12202f, 1.30317f, 1.38038f, 1.0f, 2.81838f };
/* RBJ high shelf: 8 kHz, +2.5 dB, S = 1 (48 kHz) */
static const float SH_B0 = 1.207452928e+00f, SH_B1 = -8.385951778e-01f, SH_B2 = 3.117245979e-01f,
                   SH_A1 = -5.437488747e-01f, SH_A2 = 2.243312227e-01f;

typedef struct {                             /* shared part of the slot (arena) */
    volatile int32_t state;                  /* 0 not loaded, 1 loading, 2 ready, 3 error */
    volatile int32_t busy;                   /* one voice at a time advances the load (any of them) */
    int32_t part;                            /* WAV being read (0..2) */
    uint32_t pos;                            /* samples read from that WAV */
    uint32_t words;                          /* 16-bit words already written to data */
    float scale;                             /* 32768 or 32767 depending on calibration */
    uint32_t crc;                            /* running CRC (not inverted) of the bytes after the header */
    int32_t why;                             /* error reason, for the log */
    uint8_t pad[32];
    uint8_t data[];                          /* header + block */
} dr_shared;

typedef struct {
    bd909 bd; sd909 sd; tom909 lt, ht; smp909 sm[6];
    int32_t live[T_N];
    float p[16]; int type;
    dr_shared *sh; int voice;
    int stage;                               /* staged start-up: 0..ST_DONE */
    float z1, z2;                            /* shelf state */
    int logged;
} dr_state;
#define ST_DONE (2 + 16 + 17 + 17 + 6)

static const rmp_host *H;
static rmp_pool_info_fn pinfo; static rmp_pool_read_fn pread;
static const dr_shared *bound = 0;           /* which block the global pointers are bound to */
static uint32_t CRCT[256];

static int32_t dr_init(const rmp_host *h) {
    H = h; pinfo = rmp_pool_info_of(h); pread = rmp_pool_read_of(h);
    for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); CRCT[i] = c; }
    return (pinfo && pread) ? 0 : 1;
}
static void lg(const char *m) { if (H && H->log) H->log(m); }
static int type_of(float v) { int z = (int)v * T_N >> 7; return z < 0 ? 0 : (z >= T_N ? T_N - 1 : z); }
static uint32_t total_words(void) { return (HDR + dr_blob_bytes()) / 2u; }
static uint32_t part_words(int k) {           /* block words in WAV k (without calibration) */
    uint32_t T = total_words(), pw = (T + NPART - 1) / NPART;
    return k < NPART - 1 ? pw : T - pw * (NPART - 1);
}

static void engines_step(dr_state *s) {       /* one small step of the engine start-up */
    uint32_t sd = 1u + 977u * (uint32_t)(s->voice + 1);
    int k = s->stage;
    if (k == 0) bd909_init(&s->bd, sd);
    else if (k == 1) sd909_init(&s->sd, sd + 1);                     /* DR_STAGED: not warmed up */
    else if (k < 2 + 16) sd909__warm_n(&s->sd, WARM_STEP);
    else if (k == 18) tom909_init(&s->lt, TOM_LT, sd + 2);            /* DR_STAGED: not warmed up */
    else if (k < 35) tom909__warm_n(&s->lt, WARM_STEP);
    else if (k == 35) tom909_init(&s->ht, TOM_HT, sd + 3);
    else if (k < 52) tom909__warm_n(&s->ht, WARM_STEP);
    else if (k < ST_DONE) smp909_init(&s->sm[k - 52], k - 52, sd + 4 + (k - 52));   /* SMP_RS..SMP_RC = 0..5 */
    s->stage++;
}
static void dr_voice_init(void *st) { dr_state *s = (dr_state *)st; s->p[0] = s->p[1] = s->p[2] = 64; s->voice = 0; s->stage = 0; }
static void dr_attach(void *st, const rmp3_voice *v) {
    dr_state *s = (dr_state *)st; s->sh = (dr_shared *)v->shared; s->voice = v->voice < 0 ? 0 : v->voice;
}
static void dr_params(void *st, const float *p) {
    dr_state *s = (dr_state *)st; for (int k = 0; k < 16; k++) s->p[k] = p[k];
    s->type = type_of(p[8]);
}
static void dr_note_on(void *st, float note, float vel01) {
    (void)note; dr_state *s = (dr_state *)st;
    if (s->sh && s->sh->state == 3 && !s->logged) {   /* log from the control call (never from render) */
        static const char *msg[] = { "DR909: invalid data", "DR909: DR909_DATA_1/2/3.wav missing from rows A001-A003",
                                     "DR909: DR909_DATA_x.wav has the wrong format", "DR909: WAV calibration mismatch", "DR909: corrupted data (CRC)" };
        int w = s->sh->why; s->logged = 1; lg(msg[w >= 40 ? 4 : w >= 30 ? 3 : w >= 20 ? 2 : w >= 10 ? 1 : 0]);
    }
    if (s->sh && s->sh->state == 2 && s->stage >= ST_DONE && s->logged == 0) { s->logged = 2; lg("DR909 0.5.0: data loaded, ready"); }
    if (!s->sh || s->sh->state != 2 || s->stage < ST_DONE) return;
    float tu = s->p[0], de = s->p[1], c3 = s->p[2], vel = vel01 * 127.0f;
    if (vel < 1) vel = 1;
    int t = s->type;
    switch (t) {
    case T_BD: bd909_set(&s->bd, tu, de, c3); bd909_note_on(&s->bd, vel); break;
    case T_SD: sd909_set(&s->sd, tu, de, c3); sd909_note_on(&s->sd, vel); break;
    case T_LT: tom909_set(&s->lt, tu, de); tom909_note_on(&s->lt, vel); break;
    case T_HT: tom909_set(&s->ht, tu, de); tom909_note_on(&s->ht, vel); break;
    default: {
        int k = t - T_RS;                       /* 0..5 = RS HC CH OH CC RC */
        if (t == T_CH) smp909_choke(&s->sm[T_OH - T_RS]);   /* closed hat chokes the open one (they share a voice on the Rytm) */
        if (t == T_OH) smp909_choke(&s->sm[T_CH - T_RS]);
        smp909_set(&s->sm[k], tu, de); smp909_note_on(&s->sm[k], vel);
    } }
    s->live[t] = LIVE_BLOCKS;
}
static void dr_note_off(void *st) { (void)st; }   /* hits end on their own */

static void fail(dr_shared *sh, int why) { sh->why = why; __atomic_store_n(&sh->state, 3, __ATOMIC_RELEASE); }

/* one chunk of the load from the pool (done by whichever voice gets there; one at a time) */
static void load_step(dr_state *s) {
    dr_shared *sh = s->sh;
    if (__atomic_exchange_n(&sh->busy, 1, __ATOMIC_ACQUIRE)) return;
    if (sh->state == 0) { sh->part = 0; sh->pos = 0; sh->words = 0; sh->crc = 0xFFFFFFFFu; sh->scale = 32768.0f; sh->why = 0; sh->state = 1; }
    if (sh->state == 1) {
        int32_t code = ROW0 + sh->part;
        uint32_t need = part_words(sh->part) + CAL;
        rmp_pool_info inf;
        int32_t r = pinfo(code, &inf);
        if (r == RMP_POOL_NOT_READY) goto out;
        if (r != RMP_POOL_OK) { fail(sh, 10 + sh->part); goto out; }
        if (inf.channels != 1 || inf.frames < need) { fail(sh, 20 + sh->part); goto out; }
        float buf[CHUNK];
        int32_t n = (int32_t)(need - sh->pos); if (n > CHUNK) n = CHUNK;
        int32_t got = pread(code, sh->pos, buf, n);
        if (got <= 0) goto out;
        int32_t i0 = 0;
        if (sh->pos == 0) {                      /* calibration of this WAV: 32767 must read back as 32767 */
            if (got < CAL) goto out;
            float a = buf[0];
            sh->scale = (a > 0.999985f) ? 32767.0f : 32768.0f;
            if (a * sh->scale < 32766.5f || buf[4] * sh->scale < 12344.5f || buf[4] * sh->scale > 12345.5f) { fail(sh, 30 + sh->part); goto out; }
            i0 = CAL;
        }
        int16_t *dst = (int16_t *)sh->data;
        uint32_t w = sh->words, c = sh->crc; float sc = sh->scale;
        for (int32_t i = i0; i < got; i++) {
            float x = buf[i] * sc; int32_t v = (int32_t)(x < 0 ? x - 0.5f : x + 0.5f);
            if (v > 32767) v = 32767; if (v < -32768) v = -32768;
            dst[w] = (int16_t)v;
            if (w >= HDR / 2u) { uint32_t u = (uint16_t)v; c = CRCT[(c ^ u) & 0xFF] ^ (c >> 8); c = CRCT[(c ^ (u >> 8)) & 0xFF] ^ (c >> 8); }
            w++;
        }
        sh->words = w; sh->crc = c; sh->pos += (uint32_t)got;
        if (sh->pos >= need) {
            sh->part++; sh->pos = 0;
            if (sh->part >= NPART) {
                const uint8_t *d = sh->data;
                uint32_t bytes = d[8] | d[9] << 8 | d[10] << 16 | (uint32_t)d[11] << 24;
                uint32_t crc = d[12] | d[13] << 8 | d[14] << 16 | (uint32_t)d[15] << 24;
                if (d[0] != 0x44 || d[1] != 0x52 || d[2] != 0x30 || d[3] != 0x39) { fail(sh, 40); goto out; }
                if (bytes != dr_blob_bytes() || crc != dr_blob_crc()) { fail(sh, 41); goto out; }
                if ((~sh->crc) != crc) { fail(sh, 42); goto out; }
                __atomic_store_n(&sh->state, 2, __ATOMIC_RELEASE);
            }
        }
    }
out:
    __atomic_store_n(&sh->busy, 0, __ATOMIC_RELEASE);
}

static void dr_render3(void *st, const rmp3_block *b) {
    dr_state *s = (dr_state *)st; float *out = b->out[0]; int n = b->n;
    for (int i = 0; i < n; i++) out[i] = 0;
    if (b->out[1]) for (int i = 0; i < n; i++) b->out[1][i] = 0;
    if (!s->sh) return;
    int32_t stt = __atomic_load_n(&s->sh->state, __ATOMIC_ACQUIRE);
    if (stt == 3) return;
    if (stt != 2) { load_step(s); return; }
    if (bound != s->sh) {                         /* bind the global pointers to this slot's block */
        if (dr_blob_bind(s->sh->data + HDR, dr_blob_bytes())) return;
        tom909_rebind(); bound = s->sh;
    }
    if (s->stage < ST_DONE) { engines_step(s); return; }
    float acc[16], tmp[16];
    if (n > 16) n = 16;
    for (int i = 0; i < n; i++) acc[i] = 0;
    for (int t = 0; t < T_N; t++) {
        if (s->live[t] <= 0) continue;
        s->live[t]--;
        for (int i = 0; i < n; i++) tmp[i] = 0;
        switch (t) {
        case T_BD: bd909_render(&s->bd, tmp, n); break;
        case T_SD: sd909_render(&s->sd, tmp, n); break;
        case T_LT: tom909_render(&s->lt, tmp, n); break;
        case T_HT: tom909_render(&s->ht, tmp, n); break;
        default: smp909_render(&s->sm[t - T_RS], tmp, n);
        }
        float g = VGAIN[t];
        for (int i = 0; i < n; i++) acc[i] += tmp[i] * g;
    }
    float z1 = s->z1, z2 = s->z2;
    for (int i = 0; i < n; i++) {                 /* high shelf (transposed direct form II) */
        float x = acc[i] * OUT_GAIN, y = SH_B0 * x + z1;
        z1 = SH_B1 * x - SH_A1 * y + z2; z2 = SH_B2 * x - SH_A2 * y;
        out[i] = y;
    }
    if (!(z1 == z1) || !(z2 == z2)) z1 = z2 = 0;
    s->z1 = z1; s->z2 = z2;
    if (b->out[1]) for (int i = 0; i < n; i++) b->out[1][i] = out[i];
}
static void dr_render2(void *st, float *out, int32_t n) { (void)st; for (int i = 0; i < n; i++) out[i] = 0; }  /* without API 3 there is no memory: stay silent */

static int32_t dr_setup(const rmp3_setup *su) {
    if (su->shared_bytes < sizeof(dr_shared) + HDR + dr_blob_bytes()) return 1;
    return 0;
}
static const rmp3_plugin dr_v3 = {
    .magic = RMP3_MAGIC, .size = sizeof(rmp3_plugin), .minor = RMP3_MINOR, .kind = RMP3_KIND_MACHINE,
    .needs = RMP3_CAP_ARENA, .wants = 0,
    .shared_min = DRB_BYTES + 16u + 64u + 4096u, .shared_want = DRB_BYTES + 16u + 64u + 4096u,
    .voice_min = 0, .voice_want = 0, .states = 0, .latency_frames = 0,
    .out_channels = 1, .in_channels = 0, .aux_channels = 0, .places = RMP3_AT_VOICE,
    .setup = dr_setup, .voice_attach = dr_attach, .render = dr_render3,
};
RMP_ENTRY const rmp_plugin rmp_entry = {
    .magic = RMP_PLUGIN_MAGIC, .api = 2u, .state_bytes = sizeof(dr_state), .cpu_permille = 300,
    .init = dr_init, .voice_init = dr_voice_init, .note_on = dr_note_on, .note_off = dr_note_off,
    .params = dr_params, .render = dr_render2,
    .reserved = { [RMP_P_V3] = (void *)&dr_v3 },
};
