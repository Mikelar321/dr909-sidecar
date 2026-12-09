/* TR-909 snare drum (TR-1000 "909 OG"). 48 kHz mono, no dynamic memory.
   Tonal part: 17 recorded TUNE nodes (low < 120 Hz and the rest separately), resampled between nodes,
   with DECAY and VEL envelopes per band. Snare noise: white -> all-pole filters (early/late)
   x measured envelope (DECAY, VEL) x SNAPPY level.
   Retrigger: the new hit restarts the waveform, but its envelope does not fall below the previous one
   (so a soft hit right after an accent does not "kill" the accent, as on the TR). */
#ifndef SD909_H
#define SD909_H
#include <stdint.h>
#define SD_LAYERS 6
#define SD_NOTES 6
typedef struct {
    int active, ghost, fade; long n;
    int node; float rate;
    float lg0, lg1, mlo, mhi, glo, ghi;     /* gains per band: current value and per-sample multiplier */
    float bst, mbst;                         /* envelope carry (>= 1) */
    float hpx, hpy;                          /* one-pole high-pass (40 Hz): separates the slow part */
    int note;                                /* associated note register */
} sd_layer;
typedef struct {                             /* parameters of a note (for the envelopes that carry over) */
    int used; long t0;                       /* start sample (voice clock) */
    int node; float rate;
    int dj, vj; float dw, vw;                /* decay and vel nodes */
    float gs;                                /* snappy log-power */
    int hm, hok; float h0, h1;               /* noise envelope: cache of the current ms */
} sd_note;
typedef struct {
    float tune, decay, snappy;
    sd_layer L[SD_LAYERS]; sd_note R[SD_NOTES]; int cur, curn;
    long clock;
    float zs[2][10][2];                      /* noise filter states */
    float ne, mne; int ncnt;                 /* noise envelope (amplitude) and its multiplier */
    uint32_t rng;
} sd909;
void sd909_init(sd909 *v, uint32_t seed);
void sd909_set(sd909 *v, float tune, float decay, float snappy);
void sd909_note_on(sd909 *v, float vel);
void sd909_render(sd909 *v, float *out, int n);   /* adds into out */
#endif
