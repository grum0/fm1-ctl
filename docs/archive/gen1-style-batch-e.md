# GEN-1 style catalogue: batch [E]

Added 2026-11-25. **Extends the style catalogue and "Style designs (for coding)" in `fm1-build-status.md`** (and batch [C] in `gen1-style-batch-c.md`); read them together. Same grid notation and fields.

Grumo was offered five gaps on 2026-11-25 (punk-funk, acid techno, classic disco, James Brown funk, breakcore) and chose **the first three**. James Brown funk (waits for the ST-224 lanes) and breakcore (needs non-4/4 bars) are not planned. Families are Claude's placement; Grumo can move them.

**Status: built in Android 0.5.2 (round 18b, 2026-11-26).** The app has **89 styles**. Grids in `app/styles/e.grid`; a new shared mechanism, the 8-bar riff hold (`SFX_HOLD`), for Punk-funk's and Acid techno's bass. Approximations (to check by ear) are listed in `gen1-android-app.md`, "What 0.5.2 changed": Acid techno's busier accents and its melodic kick on by default (turn the melodic kick on by hand), Punk-funk's clashing interval (the bII chord against the held bass), Classic disco's held strings and its bass resting on beat 1, the breaks and kick drops (the drop fill at the fill bars).

**Build rules** (as every batch): new styles at the end of the style enum, in the order below; grids in the family's `.grid` file; a `styles.tsv` row (Tanzbär) and a `hints.tsv` row (JV-1010, planned rows below); preview MIDI; golden fingerprints for the new rows only; `gen_fields.sh` for the style count.

**No new behaviour needed**: all three can be built from existing machinery (Talkbox funk's chicken-scratch comp, Aphex acid-electro's 303 line and cutoff drift, Dancehall's riddim hold, the harp run, the drop fill). That makes this a cheap batch. (As built: Dancehall's riddim hold turned out to be an approximation, so the hold was built as `SFX_HOLD` in 0.5.2.)

## Decisions (Claude, 2026-11-26; Grumo left them to Claude)
- **Classic disco is its own style, not a Quincy variation.** Quincy's design (`fm1-controller-firmware-plan.md`, style banks) is steady 16th hats, punchy 2 and 4, a synth-bass ostinato locked to the kick and horn stabs. Disco differs in the parts that define it: off-beat open hats, the chicken-scratch comp, a free octave-jumping bass and the string run. Quincy's built table is not changed (fingerprints). If, when built, the two sound alike by ear, move disco further apart (more swing, sparser kick accents), not Quincy.
- **Classic disco: Tanzbär shown.** The four-on-the-floor pattern carries over to a drum machine (Italo did exactly that); it uses no sampled break. Grumo can flip the flag by ear.
- **Acid techno on the MB-33** (facts from `fm1-controller-firmware-plan.md`, bass device profiles: range 24–72, octave-folded; **accent = velocity above 120**, unaccented at or below 120; **slide = overlapping notes**). The 303 line already targets these. The MB-33 has a filter CV in, which Grumo does not use, and no filter CC.
- **Acid techno is played by hand** (Grumo, 2026-11-26: he tweaks the MB-33's cutoff, resonance, env mod, decay and accent by hand). The generator supplies a **steady line** and the hands do the development: the 303 line is held unchanged for 8 bars (Mutate alters it only at 8-bar boundaries, like Dancehall's riddim), so a filter or decay move is heard against the same notes. The panel's Accent knob sets how hard the velocity-above-120 notes hit.
- **The cutoff drift stays, for the Monologue and the Hades** (Grumo, 2026-11-26: "keep the filter movements for the Monologue or the Hades in case I want another flavour"). In both acid styles (the built Aphex acid-electro, unchanged, and Acid techno) the bass part keeps its cutoff drift as timestamped bar events, sent on the bass device's own filter CC: the Monologue's cutoff, the Hades through its mod-wheel CC 1. On the MB-33 it is simply not heard (no filter CC). Acid techno's drift runs over **4 bars** (Aphex acid-electro: 8). Aphex acid-electro's table and fingerprints are not touched.
- **Hades filter depth is set on the Hades** (Grumo, 2026-11-26): its mod-wheel CV is **patched to the filter permanently**, and a **trim knob sets how far the filter moves**. So CC 1 moves (acid drift, Dubstep wobble, Drum and bass Reese) use the full 0–127 range on the Hades and leave the depth to the trim; no depth scaling for the Hades in the app. The Hades profile's CC 1 is its filter-movement control.
- **Punk-funk's bass**: on by default. The cowbell and conga carry the groove, so muting the bass part leaves a complete groove for Grumo to play over; nothing extra needed.
- **JV-1010 strings**: no change to "GEN-1 Keys". Disco uses the Harp for the run and Moody Tron for held strings. If Grumo later swaps a part for a strings patch, change `perf.tsv` and `hints.tsv` together.

## FNK

### [E] FNK · Punk-funk (ESG, Liquid Liquid, A Certain Ratio) · 105–125, default 116 · Tanzbär: shown · **built 0.5.2**
```
         1    2    3    4
kick     X... ..x. X... .x..
snare    .... X... .... X..o
c.hat    x... x... x... x...
o.hat    ..x. ..x. ..x. ..x.
cowbell  x.xx .x.x x.xx .x.x
conga    .... ..x. .x.. ..x.
```
- **Tempo, swing**: swing 50 %, feel medium (the kit tight, percussion a little loose). Straight 8th hats with off-beat opens, cowbell and conga in 16ths: hand percussion over a stiff machine.
- **Chords**: angular, scratchy guitar-like stabs: short muted 16ths on one chord per 2 bars, phrygian or dorian, with a clashing interval (minor 2nd or tritone) added. Voicing octaves (thin, no lush voicings).
- **Bass**: **the song**: a 1-bar ostinato of 5–7 notes, dorian, repeated unchanged through the phrase (Mutate alters it only every 8 bars, like Dancehall's riddim); free. Syncopated, octave pops, ends on a 16th pickup. On by default; muting it leaves a full groove (see Decisions).
- **Lead**: off by default (the vocal is shouted, not sung); when on, a 2-note melodica-like call, 1 bar on, 3 off.
- **Fill**: breakdown: kick and snare out for beats 3–4 of the last bar, bass, cowbell and conga carry on (the existing drop fill stands in if it keeps the bass).
- **Distinct from**: Go-go (swing 62, cowbell keeps time with no hats, horn stabs), Blaxploitation (continuous 16th hats, wah and strings, swing 54), Minneapolis 80s (synth funk, slick), Italo disco (four on the floor, octave 16th bass): straight, raw, dissonant, bass-led, cowbell and conga over a stiff kit.
- **JV-1010 hint**: chords 4 Clav1 · Marble 3 Grungy Wurly · arp – · lead –.

## HSE

### [E] HSE · Acid techno (Liberator, Hardfloor) · 135–150, default 142 · Tanzbär: shown · **built 0.5.2**
```
         1    2    3    4
kick     X... X... X... X...
clap     .... X... .... X...
rim      .... ...x .... .x..
c.hat    xx.x xx.x xx.x xx.x
o.hat    ..X. ..X. ..X. ..X.
```
- **Tempo, swing**: swing 50 %, feel tight. Hard, driving, no ghost notes.
- **Kick**: the melodic kick part on by default (MBase 11, locked to the kick lane), meant to go through the Mojo Mojo for a distorted kick; the Tanzbär kick layered under it.
- **Chords**: off by default; when on, one short minor stab per 4 bars. Voicing octaves.
- **Bass**: **303 line** (Aphex acid-electro's mode) for the MB-33, busier: 16ths with more accents (velocity above 120) and slides (overlapping notes) from the seed, phrygian or minor, notes folded into 24–72. **Held unchanged for 8 bars** (Mutate only at 8-bar boundaries) so Grumo's hand moves on cutoff, resonance, env mod, decay and accent are the development. **Cutoff drift over 4 bars** on the bass device's filter CC: heard on the Monologue, or the Hades (CC 1, full range, depth on its trim knob); not heard on the MB-33. Free. On the MB-33: through the RAT clone and the Lust delay.
- **Lead**: off by default; when on, a one-note stab repeated in the rim's rhythm.
- **Fill**: none; the kick drops for the last bar of every 16 (the existing drop fill at the fill bars stands in).
- **Distinct from**: Acid house (120–140, swing, house hats, chords, softer), Aphex acid-electro (electro beat, sad pads, 120), Detroit ghettotech (cowbell, chant hook, 808), Chicago jack (one-chord vamp, jacking hats): fast, hard four on the floor with a distorted kick and a steady 303 line worked by hand.
- **JV-1010 hint**: chords 16 House Chord · Marble 9 Space Tron · arp – · lead –.

## RNB

### [E] RNB · Classic disco (Chic, Philadelphia) · 110–125, default 116 · Tanzbär: shown · **built 0.5.2**
```
         1    2    3    4
kick     X... X... X... X...
snare    .... X... .... X...
c.hat    x..x x..x x..x x..x
o.hat    ..x. ..x. ..x. ..x.
conga    .x.. ...x .x.. ..x.
```
- **Tempo, swing**: swing 54 %, feel medium (a drummer, not a machine: the most human four on the floor in the catalogue).
- **Chords**: **chicken-scratch** (Nile Rodgers): muted 16th comp with accents, as Talkbox funk's comp but busier; i9–iv9, 2 bars each (not French touch's one-bar i7–IV7 loop). Voicing tight.
- **Strings**: the **harp run** (`SFX_HARP`) at each phrase start as the string run up (arp part), then held strings on the chord changes (Marble or a second chord device).
- **Bass**: free, Bernard Edwards style: syncopated 16ths with octave jumps and ghost notes, resting on beat 1 now and then (not Italo's continuous octave 16ths, not Quincy's ostinato locked to the kick).
- **Lead**: off by default (the vocal's place); when on, a brass stab riff, 1 bar on, 1 off.
- **Fill**: the disco break: chords and bass drop for the last 2 bars of every 16, kick, hats and conga continue (the existing drop fill at the fill bars stands in).
- **Distinct from**: Italo disco (machine-tight, octave 16th bass, zaps, swing 50), Boogie (80s synth post-disco), French touch (filtered one-bar loop), Quincy Jones (16th hats, locked bass ostinato, horn stabs): swung live four on the floor, off-beat open hats, chicken-scratch and string runs.
- **JV-1010 hint**: chords 4 Clav1 · Marble 8 Moody Tron · arp 15 Harp · lead 13 MKS-80 Brass.
