/* Desktop test host: loads the DR909 plugin (same code as on the Pi), gives it the data WAV
   as pool, a shared arena and voices like the Rytm (track -> voice), and renders a pattern in 12-sample blocks.
   usage: harness DR909_DATA.wav pattern.txt out.f32 [scale 32768|32767]
   pattern: N, then "sample voice(0..7) type(0..9) vel(1..127) p1 p2 p3" */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "rmp_api3.h"
extern const rmp_plugin rmp_entry;
static float *POOL; static uint32_t POOLN; static int notready = 3;
static int32_t pinfo(int32_t slot, rmp_pool_info *i) { if (slot != 127) return RMP_POOL_EMPTY; if (notready-- > 0) return RMP_POOL_NOT_READY;
    i->frames = POOLN; i->channels = 1; i->rate = 48000; i->where = RMP_POOL_PSRAM; i->head_frames = POOLN; return RMP_POOL_OK; }
static int32_t pread(int32_t slot, uint32_t pos, float *buf, int32_t n) { (void)slot; int32_t k = 0; for (; k < n && pos + k < POOLN; k++) buf[k] = POOL[pos + k]; return k; }
static void lg(const char *m) { fprintf(stderr, "%s\n", m); }
int main(int argc, char **argv) {
    float scale = argc > 4 ? atof(argv[4]) : 32768.0f;
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long sz = ftell(f) - 44; fseek(f, 44, SEEK_SET);
    int16_t *w = malloc(sz); fread(w, 1, sz, f); fclose(f); POOLN = sz / 2; POOL = malloc(POOLN * 4);
    for (uint32_t i = 0; i < POOLN; i++) POOL[i] = w[i] / scale;
    rmp_host h; memset(&h, 0, sizeof h); h.api = 2; h.sample_rate = 48000; h.max_block = 12; h.log = lg;
    rmp3_host h3; memset(&h3, 0, sizeof h3); h3.magic = RMP3_MAGIC; h3.size = sizeof h3; h3.caps = RMP3_CAP_ARENA | RMP3_CAP_GUARD; h3.arena_limit = 64u << 20;
    h.reserved[RMP_H_POOL_INFO] = (void *)pinfo; h.reserved[RMP_H_POOL_READ] = (void *)pread; h.reserved[RMP_H_V3] = &h3;
    const rmp_plugin *P = &rmp_entry; const rmp3_plugin *P3 = P->reserved[RMP_P_V3];
    if (P->init(&h)) { lg("init refused"); return 1; }
    uint32_t shb = P3->shared_want; void *shared = calloc(1, shb);
    rmp3_setup su = { &h, &h3, shared, shb, 0, 8, 1 }; if (P3->setup(&su)) { lg("setup refused"); return 1; }
    void *st[8]; float pv[8][16];
    for (int v = 0; v < 8; v++) { st[v] = calloc(1, P->state_bytes); P->voice_init(st[v]); rmp3_voice vv = { shared, 0, shb, 0, 1, v, -1, RMP3_AT_VOICE }; P3->voice_attach(st[v], &vv);
        for (int k = 0; k < 16; k++) pv[v][k] = 64; pv[v][15] = 127; P->params(st[v], pv[v]); }
    FILE *pf = fopen(argv[2], "r"); long N; fscanf(pf, "%ld", &N);
    long t; int vo, ty, vel; float a, b, c; int more = fscanf(pf, "%ld %d %d %d %f %f %f", &t, &vo, &ty, &vel, &a, &b, &c) == 7;
    float *out = calloc(N + 12, 4); rmp3_transport tr; memset(&tr, 0, sizeof tr);
    /* first, load: empty blocks until the load completes (like the first seconds after assigning the slot) */
    long warm = 0; float blk[12];
    for (; warm < 20000; warm++) { float *o[2] = { blk, 0 }; rmp3_block bb; memset(&bb, 0, sizeof bb); bb.size = sizeof bb; bb.n = 12; bb.out[0] = blk; bb.transport = &tr; bb.place = RMP3_AT_VOICE;
        for (int v = 0; v < 8; v++) P3->render(st[v], &bb); (void)o; if (((int32_t *)shared)[0] >= 2) break; }
    fprintf(stderr, "carga: %ld bloques (%.2f s), estado %d\n", warm, warm * 12 / 48000.0, ((int32_t *)shared)[0]);
    for (long i = 0; i < N; i += 12) {
        while (more && t < i + 12) {           /* trig: track params and note_on (at the start of the block, like the Rytm) */
            pv[vo][0] = a; pv[vo][1] = b; pv[vo][2] = c; pv[vo][8] = ty * 128.0f / 10.0f + 1; P->params(st[vo], pv[vo]); P->note_on(st[vo], 60, vel / 127.0f);
            more = fscanf(pf, "%ld %d %d %d %f %f %f", &t, &vo, &ty, &vel, &a, &b, &c) == 7;
        }
        for (int v = 0; v < 8; v++) { rmp3_block bb; memset(&bb, 0, sizeof bb); bb.size = sizeof bb; bb.n = 12; bb.out[0] = blk; bb.transport = &tr; bb.place = RMP3_AT_VOICE;
            P3->render(st[v], &bb); for (int k = 0; k < 12 && i + k < N; k++) out[i + k] += blk[k]; }
    }
    FILE *o = fopen(argv[3], "wb"); fwrite(out, 4, N, o); fclose(o); return 0;
}
