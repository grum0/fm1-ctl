# Tanzbär Lite sweep: results (2026-11-18)

Analysis of Grumo's dry recording of `tanzbar_sweep_ch4.mid` (one take, 44.1 kHz / 24-bit, 12:11). All 407 hits found and matched to the cue sheet. The MPC and recorder clocks drift about 120 ms over the take (≈ −167 ppm), so each hit was measured from its own detected onset. This doc settles the "decide after the recording" items in `gen1-priorities.md` (Tanzbär sound per style and key).

Method: pitch = strongest spectral peak in a window after the onset (kick 80–330 ms, so the tail, after the pitch drop; toms 30–180 ms; congas 20–140 ms; clave 3–33 ms; cowbell: its two oscillators, which sit a fifth apart, ratio 1.50 rising to 1.53 at the top). Decay = time from peak to −40 dB, other CCs at 64. One hit per value, so treat cents as ±10.

## Tune: range and CC per note
All tune curves are S-shaped: little change at the bottom, most in the middle, nearly flat near the top. Values in between are interpolated; notes listed only where the interpolated CC lands within ±30 cents.

| Voice (CC) | Range | CC for each note |
|---|---|---|
| Kick (3) | D#1 +22c (39 Hz) to C2 −44c (64 Hz), 8.3 st; flat above ~96 | D#1 0, E1 11, F1 21, F#1 30, G1 38, G#1 47, A1 56, A#1 69, B1 90 |
| Tom (19) | B1 to A2 +26c, 10.5 st | B1 12, C2 33, C#2 45, D2 53, D#2 60, E2 66, F2 71, F#2 77, G2 84, G#2 93, A2 112 |
| Conga (79) | G#2 +46c to G3 +9c, 10.6 st | A2 25, A#2 40, B2 49, C3 56, C#3 61, D3 67, D#3 73, E3 79, F3 86, F#3 96, G3 121 |
| Cowbell (84), lower osc | F#4 −24c to E5 +50c, 10.8 st; flat above ~96, falls slightly after 104 | F#4 4, G4 9, G#4 15, A4 21, A#4 28, B4 35, C5 42, C#5 49, D5 57, D#5 67, E5 81 |
| Clave (86) | A6 to F7, 8.0 st | A6 12, A#6 37, B6 51, C7 59, C#7 66, D7 73, D#7 80, E7 93, F7 127 |
| Cymbal tune (89) | no clear pitch; metallic, small brightness change | — |

- **Kick**: Grumo heard "roughly D to C", which matches. Each sweep step of 8 is about half a semitone, and the decay at 64 is short, so it is hard to hear from hit to hit; the top quarter of the knob does almost nothing.
- **Cowbell**: 11 chromatic notes F#4–E5 (missing pitch class: F, only reachable about 50 cents flat at CC ~104). The CC was sent ~42 ms before each hit and the new pitch was always there, so per-note retuning works.

## Decision: melodic cowbell — suitable (Grumo's rule of 2026-11-18)
Grumo said: if the range suits it, go for it, after hearing the recording. Range is under an octave (a major 7th) with 11 clean semitones, so **yes**: the cowbell becomes a melodic element in styles that call for it, and new subgenres are added for it (end of the style enum). Lines fold into F#4–E5; key F uses E or F# as the anchor. Same design note as before: a CC before each cowbell hit, scheduled timestamped ahead of the note from outside the clock and note path. Which subgenres: to be agreed with Grumo.

## Decay times (to −40 dB, ms) at CC 0 / 32 / 64 / 96 / 127
- Kick decay (64): 94 / 145 / 375 / 1750 / >2000 (rings past the next hit). Kick tone (2) does not change the length.
- Snare decay (67): 66 / 77 / 101 / 138 / 177. Snare noise (13) lengthens it slightly (82 → 132).
- Clap decay (75): 108 / 122 / 150 / 262 / 392. Filter, attack and trigger barely change the length (≈145–195).
- Tom decay (20): 90 / 151 / 274 / 561 / 1265. Conga decay (78): 49 / 68 / 117 / 205 / 339.
- Cowbell decay (85): 28 / 61 / 116 / 251 / 591. Clave decay (87): 9 / 17 / 31 / 62 / 137.
- Cymbal decay (88): 106 / 158 / 279 / 667 / 2106.
- Open hat (90) and closed hat (91) decays measure the same: 20 / 46 / 96 / 272 / ~2080.

Full per-hit data: `tanzbar_sweep_analysis.csv` and `tanzbar_tune_notes.csv` (sent to Grumo 2026-11-18; scripts `cues.py`, `analyse.py`, `notetable.py` in that session's workspace, not yet in the repo).
