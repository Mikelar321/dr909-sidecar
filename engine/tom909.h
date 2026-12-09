/* TR-909 low and high toms (LT, HT) (TR-1000 "909 OG"). 48 kHz mono, no dynamic memory.
   66 real hits per tom as nodes (TUNE sweep, DECAY sweep, 4x4 TUNE x DECAY grid and VEL sweep),
   each split into three components (slow transient, ~0.66 f0 partial, rest < 4 kHz). For each note the
   nearest node is taken and corrected: pitch by resampling, remaining DECAY and VEL with per-component envelopes.
   Above 4 kHz the tom is noise: it is synthesised (fixed spectrum) with the node's measured envelope.
   Retrigger: like the snare (the new hit's envelope does not fall below the previous one). */
#ifndef TOM909_H
#define TOM909_H
#include <stdint.h>
enum { TOM_LT, TOM_HT };
#define TM_LAYERS 6
#define TM_NOTES 6
typedef struct {
    int active, ghost, fade, note; long n;
    float g[3], m[3];                        /* gain per component and per-sample multiplier */
    float bst, mbst;
    float hpx, hpy;
} tm_layer;
typedef struct {
    int used; long t0; int node; float rate;
    float tune, decay, vel;
    int hm, hok; float h0, h1;              /* high-noise envelope: cache of the current ms */
} tm_note;
typedef struct {
    int kind; float tune, decay;
    tm_layer L[TM_LAYERS]; tm_note R[TM_NOTES]; int curn;
    long clock; float zs[10][2]; uint32_t rng;
} tom909;
void tom909_init(tom909 *v, int kind, uint32_t seed);
void tom909_set(tom909 *v, float tune, float decay);
void tom909_note_on(tom909 *v, float vel);
void tom909_render(tom909 *v, float *out, int n);   /* adds into out */
#endif
