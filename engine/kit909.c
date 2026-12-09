/* The 10 TR-909 voices (TR-1000 "909 OG") as one kit: example use of the engines and pattern renderer.
   usage: kit909 pattern.txt out.f32
   pattern: first line "N" (samples); then "sample voice vel p1 p2 p3"  (voice: BD SD LT HT RS HC CH OH CC RC)
     BD: p1=tune p2=decay p3=attack | SD: tune decay snappy | LT/HT: tune decay | others: tune decay
   CH chokes OH (909 choke). No mixing: each voice adds at level 1 (TRK GAIN 0 dB, level 100 on the TR). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bd909.h"
#include "sd909.h"
#include "tom909.h"
#include "smp909.h"
static bd909 bd; static sd909 sd; static tom909 lt, ht; static smp909 rs, hc, ch, oh, cc, rc;
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "r"); long N; if (!f || fscanf(f, "%ld", &N) != 1) return 1;
    bd909_init(&bd, 1); sd909_init(&sd, 2); tom909_init(&lt, TOM_LT, 3); tom909_init(&ht, TOM_HT, 4);
    smp909_init(&rs, SMP_RS, 5); smp909_init(&hc, SMP_HC, 6); smp909_init(&ch, SMP_CH, 7);
    smp909_init(&oh, SMP_OH, 8); smp909_init(&cc, SMP_CC, 9); smp909_init(&rc, SMP_RC, 10);
    float *out = calloc(N, sizeof(float));
    long t; char v[8]; float vel, a, b, c; int more = fscanf(f, "%ld %7s %f %f %f %f", &t, v, &vel, &a, &b, &c) == 6;
    for (long i = 0; i < N; i++) {
        while (more && t == i) {
            if (!strcmp(v, "BD")) { bd909_set(&bd, a, b, c); bd909_note_on(&bd, vel); }
            else if (!strcmp(v, "SD")) { sd909_set(&sd, a, b, c); sd909_note_on(&sd, vel); }
            else if (!strcmp(v, "LT")) { tom909_set(&lt, a, b); tom909_note_on(&lt, vel); }
            else if (!strcmp(v, "HT")) { tom909_set(&ht, a, b); tom909_note_on(&ht, vel); }
            else if (!strcmp(v, "RS")) { smp909_set(&rs, a, b); smp909_note_on(&rs, vel); }
            else if (!strcmp(v, "HC")) { smp909_set(&hc, a, b); smp909_note_on(&hc, vel); }
            else if (!strcmp(v, "CH")) { smp909_choke(&oh); smp909_set(&ch, a, b); smp909_note_on(&ch, vel); }
            else if (!strcmp(v, "OH")) { smp909_choke(&ch); smp909_set(&oh, a, b); smp909_note_on(&oh, vel); }
            else if (!strcmp(v, "CC")) { smp909_set(&cc, a, b); smp909_note_on(&cc, vel); }
            else if (!strcmp(v, "RC")) { smp909_set(&rc, a, b); smp909_note_on(&rc, vel); }
            more = fscanf(f, "%ld %7s %f %f %f %f", &t, v, &vel, &a, &b, &c) == 6;
        }
        float s = 0;
        bd909_render(&bd, &s, 1); sd909_render(&sd, &s, 1); tom909_render(&lt, &s, 1); tom909_render(&ht, &s, 1);
        smp909_render(&rs, &s, 1); smp909_render(&hc, &s, 1); smp909_render(&ch, &s, 1); smp909_render(&oh, &s, 1);
        smp909_render(&cc, &s, 1); smp909_render(&rc, &s, 1);
        out[i] = s;
    }
    FILE *o = fopen(argv[2], "wb"); fwrite(out, 4, N, o); fclose(o); return 0;
}
