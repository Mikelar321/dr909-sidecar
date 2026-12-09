#!/usr/bin/env python3
"""Rebuild the full engine tables (engine/*_data.h) from data/DR909_DATA_1..3.wav.

The repository ships the measured tables only once, as the three pool WAVs. The desktop builds
(engine/kit909.c, plugin/test/harness.c and tools/make_data.py) need the full C headers: this script
recreates them from the WAVs, plugin/inc/*_data.h (small arrays) and plugin/dr_blob.c (layout).
"""
import re, os, struct, zlib, wave
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENG, PLG, DATA = f"{ROOT}/engine", f"{ROOT}/plugin", f"{ROOT}/data"
CAL = 8

words = []
for k in range(1, 4):
    with wave.open(f"{DATA}/DR909_DATA_{k}.wav") as f:
        words.append(np.frombuffer(f.readframes(f.getnframes()), dtype='<i2')[CAL:])
data = np.concatenate(words).tobytes()
magic, ver, nbytes, crc = struct.unpack('<4sIII', data[:16])
blob = data[16:16 + nbytes]
assert magic == b'DR09' and zlib.crc32(blob) & 0xffffffff == crc, "data WAVs are damaged (CRC)"

lay = {}
for m in re.finditer(r'DRB_(\w+) = \(const (short|float) \*\)\(base \+ (\d+)u\);\s*/\* (\d+) \*/', open(f"{PLG}/dr_blob.c").read()):
    name, t, off, n = m.group(1), m.group(2), int(m.group(3)), int(m.group(4))
    lay[name] = (t, off, n)

def arr(name):
    t, off, n = lay[name]
    if t == "short":
        v = np.frombuffer(blob, '<i2', n, off); body = ",".join(str(int(x)) for x in v)
    else:
        v = np.frombuffer(blob, '<f4', n, off); body = ",".join(f"{x:.9e}f" for x in v)
    return f"static const {t} {name}[{n}]={{{body}}};\n"

for fn in ["bd_data.h", "sd_data.h", "tom_data.h", "smp_data.h"]:
    s = open(f"{PLG}/inc/{fn}").read()
    s = re.sub(r'extern const (?:short|float) \*DRB_(\w+);\n#define \w+ DRB_\w+\n', lambda m: arr(m.group(1)), s)
    open(f"{ENG}/{fn}", "w").write(s)
print(f"engine/*_data.h rebuilt ({len(lay)} arrays, {nbytes} bytes, crc {crc:08x})")
