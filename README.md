# DR909 — TR-909 voices for the Analog Rytm MKII (Sidecar)

DR909 is a **Sidecar user machine** (plugin) for the **Elektron Analog Rytm MKII**. It adds all ten TR-909 voices to the Rytm as one new machine: BD, SD, LT, HT, RS, HC, CH, OH, CC and RC.

The voices were modelled on the analog "909 OG" kit of a **Roland TR-1000**. The behaviour of each voice was measured hit by hit across its controls (TUNE, DECAY, ATTACK/SNAPPY and velocity) and recreated in plain C engines that run in real time on the Sidecar's Raspberry Pi.

> Not affiliated with, endorsed by or connected to Roland or Elektron. TR-909 and TR-1000 are trademarks of Roland Corporation; Analog Rytm is a trademark of Elektron. The names are used only to describe what this project emulates and runs on.

## What you get

- One machine, **DR909**, with a TYPE knob that selects the voice (BD SD LT HT RS HC CH OH CC RC).
- 909-style controls per voice:

| Voice | Knob A | Knob B | Knob C |
|---|---|---|---|
| BD | TUNE | DEC | ATK |
| SD | TUNE | DEC | SNAP |
| LT / HT | TUNE | DEC | — |
| RS / HC | — | — | — |
| CH / OH | — | DEC | — |
| CC / RC | TUNE | — | — |

  Knobs that do nothing for a voice are hidden.
- **Velocity is the accent**, as on the 909. Retriggers behave like the original: a soft hit right after an accent doesn't cut the accent, and the closed hat chokes the open hat.
- 48 kHz mono, no dynamic memory. Worst case ~10 µs per 12-sample block on the Sidecar's 125 µs budget, with 0 underruns measured on hardware.

## Requirements

- Analog Rytm MKII with the **Sidecar** expansion (Raspberry Pi), Sidecar 0.5.x.
- The three data files in `data/` (about 10 MB of measured tables).

## Install

1. **Plugin:** upload `release/dr909_v0.5.0.a64.rmp` to the Sidecar from its web page, the same way as any other user machine.
2. **Data:** put the three data WAVs into the **SAMPLES pool of your Rytm project**, in exactly these rows:
   - `A001` → `data/DR909_DATA_1.wav`
   - `A002` → `data/DR909_DATA_2.wav`
   - `A003` → `data/DR909_DATA_3.wav`

   The files are not audio: they are the measured tables, packed as 16-bit WAVs. Each one is under the 3.8 MB upload limit. Don't resample, trim or normalise them.
3. **Tracks:** pick the **DR909** machine on a track and set **TYPE** to the voice you want.
4. **Check the log:** on the first hit the plugin loads its data for a few seconds, then the Sidecar log shows `DR909 0.5.0: data loaded, ready`. If something is wrong it shows one of these instead:
   - `DR909_DATA_1/2/3.wav missing from rows A001-A003`
   - `wrong format`
   - `calibration mismatch`
   - `corrupted data (CRC)`

### Suggested track layout

| Track | 1 | 2 | 3 | 4 | 5 | 6 | 8 | 9 | 10 | 12 |
|---|---|---|---|---|---|---|---|---|---|---|
| Voice | BD | SD | RS | HC | RC | LT | HT | CH | OH | CC |

Put the CH and OH on tracks 9 and 10 so the choke works. Set **AMP VOL 127** on the DR909 tracks: the Sidecar limits user voices to −12 dBFS, and the plugin already outputs as much as it can without clipping accents.

### Kit that matches the TR-1000 "909 OG" defaults

Measured against the TR-1000 kit with all track gains at 0 dB:

| Voice | TUNE | DEC | ATK / SNAP |
|---|---|---|---|
| BD | 127 | 127 | 120 |
| SD | 68 | 72 | 56 |
| LT | 0 | 64 | — |
| HT | 32 | 112 | — |
| CH | — | 6 | — |
| OH | — | 80 | — |
| RC | 44 | — | — |
| CC | 24 | — | — |

The knob scales are the plugin's own (0–127), not the TR's percentages, so equal numbers don't mean equal sound. Use this table as the starting point.

## Repository layout

```
engine/     the voice engines (C, no dependencies): bd909, sd909, tom909, smp909
            + dr_math.h (libm-free math), dr_interp.h, precomputed tables pretab_*.h, gentab.c
            + kit909.c: desktop renderer of a pattern with all ten voices
plugin/     the Sidecar user machine: dr909.c, manifest.json, data binding (dr_blob.c, inc/)
            build.sh, test/harness.c (desktop host that runs the plugin code like the Rytm)
data/       DR909_DATA_1..3.wav: the measured tables for the Rytm pool
tools/      unpack_data.py (WAVs -> engine/*_data.h), make_data.py (engine/*_data.h -> WAVs + plugin binding)
release/    prebuilt plugin for the Sidecar (aarch64)
patterns/   four demo patterns as MIDI: *_RYTM.mid (notes 0–11, ch 1 = tracks 1–12) and *_TR.mid (GM drum notes, ch 10)
```

## Building

The large tables live only in `data/*.wav`. Unpack them first:

```sh
python3 tools/unpack_data.py          # needs numpy; writes engine/{bd,sd,tom,smp}_data.h
```

**Desktop renderer** (handy for listening and testing):

```sh
cd engine && cc -O2 -o kit909 kit909.c bd909.c sd909.c tom909.c smp909.c -lm
./kit909 pattern.txt out.f32         # raw 32-bit float, 48 kHz mono
```

Pattern format: the first line is the length in samples, then one line per hit: `sample voice vel p1 p2 p3` (for example `0 BD 127 64 64 64`).

**Sidecar plugin** (needs the Sidecar firmware/SDK tree and an aarch64 cross-compiler):

```sh
sh plugin/build.sh /path/to/sidecar-firmware aarch64-linux-gnu-
# -> /path/to/sidecar-firmware/plugins/dr909/dr909.a64.rmp
```

If you change the engine tables, run `python3 tools/make_data.py`. It regenerates `data/*.wav`, `plugin/dr_blob.c/.h` and `plugin/inc/`.

## How it works (short)

- **BD:** a modelled body with a pitch envelope, harmonics and band noise, plus a measured click owned by ATTACK or TUNE.
- **SD:** 17 recorded TUNE nodes of the tonal part, resampled between nodes, with DECAY/VEL envelopes per band. The snare noise is shaped white noise × measured envelope × SNAPPY.
- **Toms:** 66 measured hits per tom as nodes, each split into three components. The nearest node is corrected for pitch (resampling) and for DECAY/VEL (envelopes). The top band is synthesised noise.
- **RS, HC, CH, OH, CC, RC:** sample-based, as on the 909 itself. Each has measured envelopes (decay, velocity), TUNE nodes for the cymbals, Lanczos resampling, the hat choke measured on the TR, and eight different clap hits picked at random.
- **On the Sidecar:** no heavy work happens inside the audio callback. Tables are precomputed at build time, the 10 MB data block is loaded from the pool in chunks with a running CRC, and engines warm up in small steps.

## License

GPL-2.0-or-later (see `LICENSE`), matching the Sidecar SDK it builds against.
