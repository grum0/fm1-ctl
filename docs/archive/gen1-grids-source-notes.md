# Grids: what the original source says (for work-order item 3, "Full Grids controls")

Read 2026-11-18 from github.com/pichenettes/eurorack/tree/master/grids (`pattern_generator.cc/.h`, `grids.cc`; GPL-3.0-or-later, Emilie Gillet), compared with `app/gen.c` on `android` at bed7738 (0.3.1). **This doc is the plan for item 3; it replaces the list in `gen1-android-app.md` → "Grids drum mode with the module's full controls".**

**Status: built in Android 0.5.3 (round 19, 2026-11-27) and aligned with this plan in 0.5.4 (round 20, 2026-11-28).** Round 19 first built from the older list; 0.5.4 put in the table, rotation, first-hit accent and the SPP reset, and hid the separate swing. Additions on top of this plan: an accent amount per voice (default as the module) and the kick / snare / percussion densities, which are also the per-voice density here. Not built yet: per-lane mute (work order item 8). Details: `gen1-android-app.md`, "What 0.5.3 changed" and "What 0.5.4 changed".

## Decisions (Grumo, 2026-11-18: "all as suggested")
- **No separate Grids swing**: Grids mode uses the global Swing. *(0.5.4: the control is hidden; `F_G_SWING` stays in the settings table, unused.)*
- **Half / double speed**: a ½× / 1× / 2× choice for the Grids part (GEN-1's own addition; the module has none over MIDI). *(Built, 0.5.3.)*
- **Euclidean rotation**: one rotation per voice, default 0 (module-faithful at 0). *(Built, 0.5.4.)*
- **Euclidean accent**: the first hit of each voice's own cycle is accented, as the module's accent outputs do. *(Built, 0.5.4.)*
- **Reset**: a button, plus automatic reset on Start and on Song Position Pointer, so the polymeter always lines up with the MPC. *(Button and Start 0.5.3; SPP and any locate 0.5.4.)*
- **Open hat**: today's "loudest hat steps go to the open hat" stays, on by default, with a switch for closed hat only (module-faithful). *(Built, 0.5.3.)*
- **Per-lane mute**: Grids / Euclidean voices on the kick, snare and closed-hat lanes; the open hat on its own lane when split. *(With item 8.)*

## To build (item 3, with the per-lane-group density pass)
- Per-voice density (BD, SD, HH), replacing the one Density in Grids mode. *(As the three group densities, added to Density.)*
- Euclidean as a Grids sub-mode: length 1–32 and fill per voice, rotation, cycle-start accent, free-running counters (step = sixteenths since reset mod length, from the bar number: patterns stay a pure function of the bar). *(Built; the module's table from 0.5.4.)*
- Speed ½× / 1× / 2×, Reset button and auto reset, the open-hat switch. *(Built.)*
- New settings at the end of the `F_*` table; keep `grids_kick` (bass coupling, melodic kick) in step, including in Euclidean mode; golden fingerprints change only for new rows (old Grids pairs unchanged with the defaults). *(Done: `grids_voice` serves the kick and, for Marble's rhythm models, the snare; all fingerprints unchanged.)*

## Already the same as the module
- Drum maps, the 5×5 node layout and the bilinear mix (`grids_level` = `ReadDrumMap`); 32 steps a bar (32nds; GEN-1 plays odd steps 12 subticks late).
- Chaos: one random offset per voice, drawn once per pattern cycle (module: at step 0; GEN-1: per bar), added to the level and clipped at 255; same range (module `randomness >> 2` × random byte >> 8, max 63; GEN-1 `chaos / 2 + 1`).
- Density threshold: module `level > ~density[i]`; GEN-1 `level > 255 - dens * 2`.
- **Accents: the module has no accent control.** An accent is fixed: level above 192, per voice. GEN-1 already does that (112 vs 84 velocity). Left: per-device accent sending (device profiles).
- **Euclidean table**: `GRIDS_EUCLID` in `app/grids_tables.h` is byte-identical to the module's `lut_res_euclidean` (1024 = 32 lengths × 32 fills; checked by script). **Used from 0.5.4.**

## Module details, for reference
- Euclidean mode: the X, Y and Chaos knobs become the three lengths (`(v >> 3) + 1`); the density knobs become fills (`d >> 3`, index into the table). Runs on 16ths only; counters zeroed only by Reset. No rotation, chaos or map.
- Swing: an option turning the Chaos knob into swing. Clock resolution (4 / 8 / 24 ppqn): how to read the clock jack only. Not relevant over MIDI: gate vs trigger mode, "output clock" mode, tap tempo.
