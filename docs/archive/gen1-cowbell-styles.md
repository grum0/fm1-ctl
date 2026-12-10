# GEN-1: melodic cowbell styles and Tanzbär pitch options

Added 2026-11-18 (Grumo: "design all you mentioned", after the sweep results in `gen1-tanzbar-sweep-results.md`). **Extends the style catalogue** in `fm1-build-status.md` and `gen1-style-batch-c.md`; same grid notation (`X` accent, `x` hit, `o` ghost, `.` rest). With these four the catalogue has **86 styles**.

**Status (2026-11-19): all built.** The pitch options went in with the Tanzbär sound round (Android **0.3.2**, Cowbell pitch; Kick tune in **0.3.3**); the four styles are **batch [D], built in 0.3.3** (commit 11437c9). The app now has **46 styles built**. Details and approximations: `gen1-android-app.md`, "What 0.3.3 changed".

**Placement** (Claude, 2026-11-18): the pitch options below are built **with the Tanzbär sound round** (work order item 3 in `gen1-priorities.md`), since they share its CC mechanism and the tune tables. The four styles are **batch [D]**, built right after that round's mechanism exists (each needs melodic cowbell); Grumo can move them. Same rules as every batch: new styles at the end of the style enum, new settings at the end of the `F_*` table, preview MIDI, golden fingerprints, Tanzbär CC values.

## Tanzbär pitch options

### Tune tables (measured 2026-11-18, one take)
Every key-following voice uses its CC-per-note table from `gen1-tanzbar-sweep-results.md`, stored as data in the Tanzbär instrument profile (not in `gen.c`; in the app: `android/tools/tanzbar/measured.tsv` → `TanzData.kt`).
- Cowbell (CC 84): F#4–E5, 11 notes; F only ~50 cents flat.
- Kick (CC 3): D#1–B1, 9 notes; C, C# and D missing (C2 is 44 cents flat).
- Tom (19) B1–A2, conga (79) A2–G3, clave (86) A6–F7.

### Fallback rule when the key's root is out of range (Grumo, 2026-11-18)
Same rule for every key-following voice: play the root if the table has it; otherwise the **fifth**; otherwise the **fourth**; otherwise the **third** that fits the key (major or minor). Results for the two that matter:
- Cowbell: only key F misses its root and gets C5 (CC 42).
- Kick: keys C, C# and D get their fifth: G1 (38), G#1 (47), A1 (56).

### Cowbell pitch (new setting, Tanzbär instrument) — built in 0.3.2
`Cowbell pitch`: **Style** (default) / **Fixed** / **Melodic**.
- **Style**: the four styles below play Melodic; every other cowbell style plays Fixed.
- **Fixed**: one pitch per key, sent on style or key change and on start (like the other Tanzbär CCs). The root if available, otherwise the fallback above.
- **Melodic**: the style's bell line, as scale degrees of the current key (and its progression's mode). Notes are folded by octave into F#4–E5. If a note falls on the missing F (key F's root, or F as another degree), it is replaced by its fifth, using the same rule. In styles without a written line (any style other than the four below), Melodic plays chord tones (root, fifth or third by the seed).
- **Retuning per note**: a CC 84 goes out before each cowbell note. **As built**: half a sixteenth ahead (62 ms at 120 BPM, at least 40 ms up to 187 BPM). The bell CCs are **made with the bar** in `gen_service` (`bell_line` in `gen.c`), like the parts' other CC events in the bar, not in the tick; the first hit of a bar is tuned at the end of the bar before, so bars stay a pure function of the bar. (The doc's "stop and ask" condition did not arise: the bar builder knows the whole bar ahead.)
- **Short decay in melodic styles**: cowbell decay (CC 85) about 45 ms to −40 dB by default (CC 19 by the measured curve: the "about 40" first written here would be about 70 ms), set per style from 0.3.3 (`bellmel` in `styles.tsv`; Miami bass bell 61 ms, CC 32). A CC arriving while the previous note still rings retunes its tail. With a short decay, the bell has gone quiet before the next CC at 16ths up to about 135 BPM.

### Kick tune (new setting, Tanzbär instrument) — built in 0.3.3
`Kick tune`: **Style** (default) / **Key**.
- **Style**: the style's own CC 3 value (`ktune` in `styles.tsv`, chosen per style by Claude; 0.3.2 tuned the kick to the key always).
- **Key**: the key's root from the kick table, otherwise its fifth (or the rest of the fallback above). Sent on style or key change and on start, never per note.
- Melodic kick lines stay on the MBase (`fm1-controller-firmware-plan.md`), so the Tanzbär kick has no melodic mode.

Toms, congas and clave keep their per-style "follow key" option from the Tanzbär sound round, now using their tables and the same fallback rule.

## Batch [D]: melodic cowbell styles (built in 0.3.3)

The **bell** line under each grid gives the scale degree of each cowbell hit, in order (`1` root, `b3` minor third, `5` fifth and so on). Where a line has two bars, Mutate may change at most one note per bar and never the first. In the app the lines are `BELL_LINES` in `gen.c` (a degree per step, two bars); degrees are scale steps of the progression's mode, so `b3` and `b7` are minor in the minor keys and major in major ones. A hit the variation adds takes the degree of the written hit before it.

### [D] ELC · Electro bell funk (Bambaataa-era bell riff) · 108–124, default 114 · Tanzbär: shown
```
         1    2    3    4
kick     X... ..x. ..X. ....
snare    .... X... .... X...
clap     .... X... .... X...
c.hat    x.x. x.x. x.x. x.xo
cowbell  x..x ..x. x..x .x..
zap      .... .... .... ..x.   (bar 4 of every 4)
```
- **Bell**: bar 1 `1 1 b3 1 4 b3`, bar 2 `1 1 b3 5 4 b7`; a two-bar call. Velocity accent on the first hit of each bar.
- **Tempo, swing**: swing 52 %, feel medium.
- **Chords**: minor 7 synth stabs on the phrase start only; space for the bell. Voicing tight.
- **Bass**: syncopated 16th synth bass following the kick, root and b7 (Hades).
- **Lead**: vocoder-like held notes (Monologue), 2 bars on, 2 off, answering the bell's second bar.
- **Fill**: the cowbell plays 16ths over beat 4 walking down `5 4 b3 1`, then a zap on step 16.
- **Distinct from**: Electro (Bambaataa, built: the cowbell is percussion, not a riff) and 808 electro (Mantronix 16ths): the bell is the hook.

### [D] ELC · Miami bass bell (bell-hook bass music) · 120–135, default 128 · Tanzbär: shown
```
         1    2    3    4
kick     X... ...x ..x. ....
snare    .... X... .... X...
clap     .... X... .... X...
c.hat    xxxx xxxx xxxx xxxx
cowbell  x.x. ..x. x.x. ..x.
zap      .... .... ..x. ....   (every other bar)
```
- **Bell**: bar 1 `5 5 1 5 5 b3`, bar 2 `5 5 1 4 b3 1`: a chant-like hook around the fifth.
- **Tempo, swing**: swing 50 %, feel tight. Cowbell decay at its shortest musical value (~32, 61 ms) at this tempo.
- **Chords**: none; one minor stab every 4 bars.
- **Bass**: long 808 sub **locked to the kick**, pitched glides (MBase).
- **Lead**: off by default; the bell is the lead.
- **Fill**: snare and clap 16ths over beat 4, the bell playing the bar-1 hook at double speed over beats 3–4.
- **Distinct from**: Miami bass (the existing design: cowbell on fixed off-beats, freestyle synth riff) and Detroit ghettotech (straight four-on-the-floor, faster): the same broken kick and sub, carried by a pitched bell hook.

### [D] HSE · Detroit bell techno (looping bell melody) · 125–135, default 130 · Tanzbär: shown
```
         1    2    3    4
kick     X... X... X... X...
clap     .... X... .... X...
c.hat    ..o. ..o. ..o. ..o.
o.hat    ..x. ..x. ..x. ..x.
cowbell  x..x ..x. x..x ..x.   (3+3+2, twice)
```
- **Bell**: one bar, `1 b3 5 4 b3 1`, minor pentatonic. Every 4th bar one note moves (the seed picks it), so the loop evolves. Velocity follows a slow 8-bar swell. (As built: each move lasts until a later move takes that note; the last four moves stand, so the loop is still a pure function of the bar; the first note never moves.)
- **Tempo, swing**: swing 50 %, feel tight.
- **Chords**: Detroit strings: minor 9 / minor 11 pads held 2 bars, cutoff (CC 74) opening slowly over 16 bars. Voicing wide.
- **Bass**: 8th off-beat sub, root only (Hades).
- **Lead**: off; the arp (Volca FM) plays the bell line an octave down, every other 8 bars.
- **Fill**: none; the kick drops for one bar in every 16 while the bell keeps going.
- **Distinct from**: Detroit techno (string melody, no bell riff) and Dub techno (one chord stab into delay): a hypnotic 3+3+2 bell melody over the pads.

### [D] FNK · Afro-funk bell (Afrobeat bell over a funk groove) · 100–118, default 108 · Tanzbär: shown
```
         1    2    3    4
kick     X..x ..x. X... .x..
snare    .... X..o .o.. X...
c.hat    x.x. x.x. x.x. x.x.
conga    ..x. .xx. ..x. .x.x
cowbell  x.x. xx.x .x.x x.x.   (the 16th form of the 12/8 bell)
```
- **Bell**: two pitches like a double bell: `1` on the strong hits (steps 1, 5, 9, 13), `5` on the rest; every 4th bar the last hit is `b7`. **Fixed** mode falls back to the root for all hits.
- **Tempo, swing**: swing 56 %, feel medium.
- **Chords**: dorian i7 to IV7 vamp, Rhodes or organ (JV), 2 bars each; horn stabs (JV part 2) on the "and" of 4 every other bar. Voicing tight.
- **Bass**: busy funk line, 16th syncopation, octave pops (Hades).
- **Lead**: short pentatonic horn riff, 2 bars on, 2 off.
- **Fill**: conga 16ths over beat 4; the bell holds its pattern.
- **Distinct from**: Afrobeat (WLD design: longer cycles, slower build) and P-Funk (built: no bell): funk tempo and bass with the double bell, the pattern that keeps time.

### Approximations in 0.3.3 (to check by ear)
- **Fills**: the existing fill types stand in (Electro bell funk: the electro fill; Miami bass bell: snare 16ths; Detroit bell techno: none; Afro-funk bell: the live fill). Not built: Electro bell funk's cowbell walk-down `5 4 b3 1` with the closing zap, Miami bass bell's double-speed bell hook, Detroit bell techno's kick drop every 16 bars, Afro-funk bell's conga fill.
- **Not built either**: the first-hit velocity accent (Electro bell funk), Detroit's 8-bar velocity swell and the arp doubling the bell an octave down, the cutoff opening, the horn stabs on JV part 2, "lead off" (the lead plays a sparse held note instead). Chords, bass and lead use the nearest existing modes and progressions.
- **Zap**: on the grid's step, only every 4th bar (Electro bell funk) or every other bar (Miami bass bell), and only with the Simmons in the drum set.
- **Tanzbär sound** for the four: chosen by Claude (`styles.tsv`), like the other 42.

## MBase 11 sweep
Grumo asked on 2026-11-18 so he doesn't have to check MBase pitches by ear. `mbase_sweep_ch8.mid` (Type 1: track 1 tempo and markers, track 2 the MBase on channel 8) plus a Type 0 copy and a cue sheet `mbase_sweep_cues.csv` (288 hits, 129 bars, about 8.6 min at 60 BPM). Sections:
- **Notes 24–72** chromatic, with pitch CC 101 at 64.
- **Notes 24/36/48/60/72 at CC 101 = 0, 32, 96, 127**: does CC 101 shift every note by the same amount?
- **CC 101 pitch** 0–127 in steps of 4, on note 36.
- **One section each** for CC 100, 102, 103, 104, 105, 106, 107, 113, 114, 115 (steps of 8).
- **Velocity** 7–127.

Pitch sections run with decay at 100 and tune sweep at 0. Every section sets the other CCs to 64, with volume at 110 and the LFO off. The analysis answers the melodic-kick plan's open question (a constant offset, or a correction table per note) and gives a CC 101 → note table (results: `gen1-mbase-sweep-results.md`). Generator `mbase_sweep.py` is in that session's workspace, not yet in the repo.
