/* generates pretab_*.h: tables that used to be computed at start-up (too slow inside the Sidecar audio callback) */
#include <stdio.h>
#include "dr_interp.h"
void bd909__dump(FILE *f); void tom909__dump(FILE *f);
int main(void) {
    FILE *f = fopen("pretab_bd.h", "w"); bd909__dump(f); fclose(f);
    f = fopen("pretab_lz.h", "w"); lz__dump(f); fclose(f);
    f = fopen("pretab_kt.h", "w"); tom909__dump(f); fclose(f);
    return 0;
}
