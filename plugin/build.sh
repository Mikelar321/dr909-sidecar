#!/bin/sh
# Builds the DR909 plugin inside a Sidecar SDK tree and compiles it for the Pi (aarch64).
# usage: sh plugin/build.sh /path/to/sidecar-firmware [compiler-prefix] [extra-cflags]
# Output: <sidecar-firmware>/plugins/dr909/dr909.a64.rmp
set -e
FW=$1; PFX=${2:-aarch64-none-elf-}
D=$(cd "$(dirname "$0")" && pwd); E=$(dirname "$D")/engine; P=$FW/plugins/dr909
rm -rf "$P"; mkdir -p "$P"
cp "$E"/bd909.c "$E"/bd909.h "$E"/sd909.c "$E"/sd909.h "$E"/tom909.c "$E"/tom909.h "$E"/smp909.c "$E"/smp909.h \
   "$E"/dr_math.h "$E"/dr_interp.h "$E"/pretab_bd.h "$E"/pretab_lz.h "$E"/pretab_kt.h "$P"/
cp "$D"/inc/*.h "$D"/dr_blob.c "$D"/dr_blob.h "$D"/dr909.c "$D"/manifest.json "$P"/
cat > "$P"/Makefile <<MK
NAME := dr909
SRCS := dr909.c dr_blob.c bd909.c sd909.c tom909.c smp909.c
CFLAGS_EXTRA := -DDR_OWN_MATH -DDR_PRETAB -DDR_STAGED -fno-math-errno -Wno-unused-function \$(EXTRA)
include ../../sdk/rmp/plugin.mk
MK
cd "$P" && make a64 A64PREFIX=$PFX PY=python3 EXTRA="$3"
