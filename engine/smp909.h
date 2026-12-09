/* TR-909 sample voices (TR-1000 909 OG): RS, HC, CH, OH, CC, RC. No dynamic memory. 48 kHz mono. */
#ifndef SMP909_H
#define SMP909_H
#include <stdint.h>
enum { SMP_RS, SMP_HC, SMP_CH, SMP_OH, SMP_CC, SMP_RC };
typedef struct {
    int kind; float pos; float rate; float gain; float fade; int active; float xf;   /* xf: exponential cut (hat choke) */
    float env_w; int env_j;          /* hats: decay node */
    float vel_w; int vel_j;          /* rimshot: velocity node */
    int node;                        /* cymbals: tuning node; claps: chosen hit */
} smp_layer;
typedef struct { int kind; float tune, decay; smp_layer L[4]; int cur; uint32_t rng; } smp909;
void smp909_init(smp909 *v, int kind, uint32_t seed);
void smp909_set(smp909 *v, float tune, float decay);
void smp909_note_on(smp909 *v, float vel);
void smp909_choke(smp909 *v);       /* external cut: CH chokes OH (same channel on the 909) */
void smp909_render(smp909 *v, float *out, int n);
#endif
