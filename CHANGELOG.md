# Changelog

## 0.5.0
- Data split into three pool WAVs (rows A001–A003), each starting with 8 calibration samples. The plugin loads them in 512-sample chunks per audio block and computes the CRC alongside; any voice can carry on the load.
- Tables precomputed at build time (bass-drum biquads, Lanczos, tom Kaiser sinc) and staged engine start-up (snare and toms warm their noise filters in 16 steps). Fixes the Sidecar hangs of 0.1–0.2.
- Log messages only from note_on, never from render.
- Output +5.3 dB (OUT_GAIN 3.70): BD at vel 127 + ATK 127 peaks at ~0.7, right at the Sidecar's soft knee (−12 dBFS voice ceiling). More gain would clip accents; use AMP VOL 127 on the Rytm.
- Per-voice level trim measured against the TR-1000: HC +1.0, CH +2.3, OH +2.8, RC +9 dB.
- High shelf +2.5 dB at 8 kHz (compensates ~2.4 dB roll-off of the Rytm's analog path).
- compatible_from 0.4.0.

## 0.4.0
- No AUTO type: TYPE starts at BD. Only the knobs that do something for the selected voice are shown.

## 0.3.0
- Fixed Sidecar hang: precomputed tables, incremental CRC, staged voice start-up.

## 0.2.x
- Data split into 3 WAVs (pool upload limit 3.8 MB).

## 0.1.0
- First version; data in a single pool row.
