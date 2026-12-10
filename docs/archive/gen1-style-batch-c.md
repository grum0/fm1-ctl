# GEN-1 style catalogue: batch [C]

Added 2026-11-18. **This extends the style catalogue and "Style designs (for coding)" in `fm1-build-status.md`**; read both together. With this batch the catalogue has **82 styles: 33 built, 49 left**. The counts in `fm1-build-status.md` and `gen1-android-app.md` (81 / 48) predate it. (Status 2026-11-19, after Android 0.3.6: with batch [D] the catalogue has 86 styles, 59 built, 27 planned; Latin freestyle is still planned.) **Status 2026-11-23: Latin freestyle built in Android 0.4.5 (round 16); all 86 styles are built.**

**Build order**: batch [C] comes after batch [B] (Claude's placement, 2026-11-18; Grumo can move it). Same rules as every batch: new style at the end of the style enum, preview MIDI, golden fingerprints, Tanzbär CC values.

Grumo was offered eight gap genres on 2026-11-18 (Latin freestyle, Japanese techno-pop / YMO, city pop, hyphy, UK steppers dub, UK funky, amapiano, Belgian new beat / EBM) and chose **only Latin freestyle for now**. The others are not planned.

**Style guides (updated 2026-11-19 to 0.3.6: all 86 styles, build status with version, Tanzbär shown/hidden column).** English: https://claude.ai/artifact/1CRgbidXwkyJmELJVdJLxE, with a "Sounds per part" tab for all 86 styles and the recommended ST-224 kit (#37c3d032-ba45). Spanish: https://claude.ai/artifact/DdVogM3m5k2WoRCvoppdUG, same main tab, no "Sounds per part" tab yet. Update both when a batch is built.

## ELC

- [C] Latin freestyle (Shannon, Lisa Lisa, Stevie B) 112-128 **built** (0.4.5): syncopated kick, gated snares, orchestra hits, Simmons zaps, emotional minor melody

### [C] ELC · Latin freestyle (Shannon, Lisa Lisa, Stevie B) · 112–128, default 118 · Tanzbär: shown
**Built in 0.4.5** (`GS_FREESTYLE`, grid in `app/styles/b2.grid`; the zap every other bar and the noise in bar 4 of every 4 through `ZAP_RULES`). Not yet built from this design: the orchestra hit on the phrase start (wide stabs from the first bar instead) and the tom fill (the electro fill: snare 16ths, toms, then the zap). See `gen1-android-app.md`, "What 0.4.5 changed".
```
         1    2    3    4
kick     X... ..x. ..X. .x..
snare    .... X... .... X...
clap     .... X... .... X...
c.hat    x.xx x.xx x.xx x.xx
o.hat    .... .... .... ..x.
zap      .... .... .... ...x   (every other bar)
noise    .... .... .... X...   (with the Simmons; bar 4 of every 4)
```
- **Tempo, swing**: swing 50 %, feel tight. Snare through the MIDIverb 4 gated reverb.
- **Chords**: an orchestra hit (JV 1) on the phrase start, then minor 7 synth-brass stabs on off-16ths, i–VI–VII. Voicing wide.
- **Bass**: syncopated 16th synth bass with octave jumps (Hades), follows the kick with 16th pickups.
- **Lead**: emotional minor saw melody (Monologue), 4-bar phrases; arp on, 16ths over one octave (Volca FM) answering it.
- **Fill**: Tanzbär tom 16ths over beat 4, then a zap on step 16.
- **Distinct from**: Miami bass (long sub locked to the kick, cowbell, straight 16th hats), Italo disco (four-on-the-floor, continuous octave bass), 808 electro (no pop melody, no orchestra hits): melodic, syncopated kick, orchestra hits and gated snares.
- **Gear fit**: Tanzbär, Simmons zap and noise, MIDIverb gated reverb, JV-1010 orchestra hit, Hades, Monologue, Volca FM.
