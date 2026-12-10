# GEN-1 as an MPC plugin

Work-order item 10 (`claude/gen1-priorities.md` in the Project). A VST2 instrument for MPC OS 3.10.1+ that plays
GEN-1's parts out of its own MIDI ports, so MPC tracks can send them to outboard gear. **Private test builds:
not for sharing** (the licence question for a GPL plugin inside the MPC app is open; see
`claude/gen1-mpc-midi-out.md`, "Licence check").

## Status

| Step | What | State |
| --- | --- | --- |
| 10.1 | Test plugin "GEN-1 Port Test": own ALSA ports, a fixed four-part pattern from the MPC's transport | built (0.1.0); passed on Grumo's Live II (0.5.2: parts T and G1-G14) |
| 10.2 | Timing: timestamped queue vs direct output, output delay, a 16ths pattern, measurements in the report | tools built (0.2.0); waits for the test |
| 10.3 | CV through the `Private` port: Watch (read-only byte counters) and a slow Ramp, off by default | tools built (0.2.0); 0.5.2 on the Live II: switching Watch on while playing restarted the MPC (fine while stopped). 0.5.3: the worker touches ALSA and `/proc` only while stopped (a play's bytes come from the reads around it); Ramp switched off |
| 10.4 | GEN-1 on the skeleton (`eng_render` from the MPC transport) | part 1 built (0.3.0): Source = GEN-1, Style / Key / Scale / Seed / Band; part 2 built (0.4.0): the Play page settings as parameters, the saved state, presets; reviewed in 0.4.1 (the rig's channels, the Tanzbaer's sound per style, a copy takes the engine over when its owner closes); hardened in 0.4.2 (ports by instrument, Panic, All Notes Off at a stop); 0.4.3: a save right after a restore made while playing keeps it, the ALSA event conversion tested; 0.4.4: the read-me as one ordered checklist (parts T, G, timing, CV); 0.4.5: crash-proofing (`test/fuzz_test.c`: a random host under ASan / UBSan; fixes below); 0.5.0: the app's presets in the preset list (`presets.c`), reviewed in 0.5.1; 0.5.2: short style names (`gen_style_short`, 12 characters at most) on the page and in the preset list; 0.5.3: the plugin track's pads A01-A03 as Hold fill, Drop and Panic (`effProcessEvents`, "Pads from" appended as the last parameter); 0.5.4: the Simmons lanes (Drum set, Simmons ch, Simmons 1 / 2 notes appended; plugin defaults channel 10, notes 0 and 1 for a CV track's pads); 0.5.5: for the skin (`gen1-mpc-skin-notes.md`): Grids X / Y / Chaos, group densities, Ghosts and the seven part switches appended (Band sets them; a state from before keeps its exact parts), Drum set All for new copies; 0.5.6: bank A pads A04-A15 (Mutate, New seed, style down / up, Solo, a part per pad; `F_PART_MUTE` / `F_PART_SOLO` while held, never saved); 0.5.7: Genre + a style picker per genre (0 = "-" outside the current genre, so any pick is a change the host sends) and an instrument per part (`INST`, checked against the app's `INSTRUMENTS` by `test/check_instruments.py`: sets the channel and `PF_DEV`); 0.5.8: the Sounds page: 16 Tanzbaer offsets (`F_TANZ_OFS0`.., a change resends its sound) and "Sounds of" + 25 slots that show the chosen instrument's profile controls (`eng_prof_*` copied at load; values kept per instrument, saved as `sound.<key>.<i>`, sent as block events on change, Start, GEN-1 on, restore, Panic, at most 48 a block); 0.5.9: the touchscreen skin (`skin/`: `params_dump.c` lists the parameters from plugin.c, `make_skin.py` writes TUI.json / Q-Links.json / artwork / previews from Akai's documented format, our own code; CI builds it on the host and build.sh copies it in) and the plugin reporting what it changes itself (`report_params`: audioMasterAutomate from the worker every 100 ms, UpdateDisplay at most once a second); 0.6.0: DRUMS and SETUP pages, `test/skin_check.py` (bindings, choice counts, images, Q-Links, uiversion) in run.sh; 0.6.1: TANZBAER and SOUNDS sub-pages on one function key (each instrument's controls with their names, shown by IndexedEnabling on "Sounds of"; names from the core's profiles via params_dump); 0.6.2: the pattern grid as parameters (Grid lane + On 1-16 / Out 1-16 view one lane's `F_LOCK_ON` / `F_LOCK_OFF` bits; the plugin's lock cache is authoritative, saved in the state, set by app presets), and a Q-Link step fix (a slow turn sends the read-back value plus 1/128; on lists of 64 or fewer a move that rounds back goes one step its way); 0.6.3: the GRID page (second page on the DRUMS key: lane tiles, On and Out rows of 16 with beat gaps, still; Q-Links On 1-16), `skin_check.py` also checks each function key's sub-pages and that the Q-Link maps match the pages; 0.6.4 (review of 0.5.5-0.6.3): `test/state_test.c` loads projects saved by 0.5.2-0.5.5 (`test/states/`, written by builds of those tags with `states/make_states.sh`) and checks every old parameter's text, every GEN-1 setting, and that parameters agree with the engine; found and fixed: a 0.5.2-0.5.3 project switched to Drum set All and the Simmons on channel 10 (parameters added since a state was saved now take the state's setting), and the 0.6.2 Q-Link step also moved on a value re-sent at 7 bits (threshold now 1/192); the read-me's part S in test order; 0.6.5 (round 49): real-time review of the audio thread, `effProcessEvents`, the worker, the new parameters and CC sends: nothing allocates, locks, logs or blocks on the audio thread (suspend / close use `out_flush_now`, host thread); the engine is only touched from the audio thread (the host's threads read names only); `snd_emit` now gathers a block's controls and inserts them with one move (was one move of the whole block per control, up to 48), tested with 57 controls spilling into a second block; 0.6.6 (round 51): the instrument list (keys, short names, devices, channels, each part's default) comes from the core (`eng_inst_*`, generated from `android/tools/profiles/instruments.tsv`, the same list as the app's), copied at load; `test/check_instruments.py` replaced by `make_profiles.py --check` in run.sh; 0.6.7 (from the first look at the pages on a Live II): the pages stretched to the full 1280 width; Q-Links.json with `Bank Direction` `Column` and the SDK's column-major numbering (13, 9, 5, 1, 14 ...: a page's slots 1-4 are a four-Q-Link MPC's first bank; 0.5.9-0.6.6 wrote rows with `Row`, which left the Live II's Q-Links empty); every button but Hold fill / Drop / Panic in a component whose touch selects its Q-Link bank (`Mouse Down` -> `Q-Link`, as the SDK's radio and toggle components); the TANZBAER / SOUNDS name pictures drawn under the controls (on top they took every touch: TANZBAER's knobs and SOUNDS' instrument buttons didn't respond), SOUNDS' messages on up to three wide lines; a held pad lights its button: the plugin reports a shown value (`shown()`: Hold fill / Drop / Panic lit, Mutate at the top, a muted or solo-excluded part off) without it becoming the value (the MPC calls setParameter back from inside audioMasterAutomate: ignored on the reporting thread, and a later write equal to a pad's light is ignored too), reported every 20 ms; `skin_check.py` also fails on a picture or text over a control, an unknown component, a touch that doesn't select its Q-Link and a bank direction other than Column; 0.6.8 (from 0.6.7 on the Live II: touch works, Q-Links still empty, HOLD FILL / DROP lit but never engaged): `qlinkBoundsData` with a rectangle per Q-Link group (its controls plus 10 px, as the SDK's generator and Akai's skins write; 0.5.9-0.6.7 wrote `[]`, the last difference from every skin known to work), groups regrouped to sit together; momentary buttons with gestureBehaviour `Hold` (`Instant` seems to end the gesture at the press, so ResetOnGestureEnd sent the value back before a block saw it) and, in the plugin, HOLD FILL / DROP latch on a tap shorter than 250 ms (a press on a latched one, or the MPC's 0 for a tap on a lit button, lets it go), PANIC counts a press shorter than a block (`touch_panic`); pad names on the page (A01-A15); TANZBAER / SOUNDS names under the values; 0.6.9 (round 52, Grumo's choices of 2026-12-10): the app's settings the plugin lacked, 67 parameters appended (`P_MODE0`.. `P_CHOPMIX`, NPAR 223, all through `EMAP` to existing `F_*` settings: each melodic part's Mode and Octave, every part's Variation and Flair, With kick, Voicing, Make room, Phrase, Marble's eight, hats, Flam, Ratchets, Pocket, sound locks, the cowbell line, Grids' Euclidean / lengths / rotations / accents / clock / open hat, the MBase kick, bend range, the ST-224's levels, hold and chops; the keyboard's Velocity, Humanize and arpeggiator, the From-keys progression, tempo, clock and the output delay stay app-only) on four sub-pages, SONG (PLAY), PART SET (PARTS), EXTRAS (DRUMS, third) and GEAR (SETUP); `plugin_test` sets each to both ends of its range and checks the setting; `state_test` also loads projects saved by 0.6.8 (`states/v0.6.8-*`), comparing a Source = Test project once GEN-1 plays (its parameters take over then, as in 0.6.8). Found by those states: the saved state took the grid's locks from the engine, which only gets them while GEN-1 plays, so a grid set with Source = Test was lost (0.6.2-0.6.8); now saved from the plugin's own locks, and such an old project's shown lane comes back from its On / Out parameters |

## Files

- `xport.c`, `xport.h`: the host's transport, block by block, as spans of song position to play (sent at the
  block's start, high-water mark, loop wraps split, jumps re-anchored). Portable C, no allocation; 10.4 reuses it.
- `testpat.c`, `testpat.h`: the 10.1 test pattern and its held notes, on a note clock that runs on across wraps.
- `bridge.c`, `bridge.h` (0.3.0): GEN-1's portable core (`app/gen.c`, `gen1_engine.c`, built with
  `GEN_STANDALONE`) on the spans: song subticks for `eng_render`, its messages placed in the block; one engine
  per process, so one copy owns it (`br_claim`).
- `out.c`, `out.h`, `ring.h`: MIDI out through the plugin's ALSA client: direct or on its own queue, output delay.
- `cv.c`, `cv.h`: the `Private` port: found by name, its byte counter from `/proc/asound`, the ramp writer (worker
  thread only).
- `presets.c` (0.5.0): the app's exported preset slots (JSON) from "GEN-1 presets" beside the plugin, read on the
  host's thread when the first copy loads; a small JSON reader that rejects anything malformed and never reads past
  the end. Picking one hands its settings to the audio thread (no parsing there), like the app's slots: at once
  while stopped, at the next bar line while playing. Settings a plugin parameter drives move the parameter; an exact
  seed past 9999 or parts no Band choice plays are kept, also across a project's reload. From 0.5.1 each copy reads the
  folder into a table of its own when it is created (new files show in any new copy), picking a preset sets the
  page at once on the host's thread (the audio thread loads the settings next), and same names are numbered.
- `test/fuzz_test.c` (0.4.5): crash-proofing. A random host drives the core through the bridge and the plugin's VST2
  shell (odd block sizes and rates, jumps, count-in, broken loops, tempos of 0 / NaN / 10^9, missing time info,
  out-of-range parameters, damaged chunks, unknown programs, copies opened and closed in any order, panic), checking
  event frames, order, ports, and that every note ends after a stop. `run.sh` runs three seeds under ASan / UBSan
  (with float-to-int conversion checks); `FUZZ_SEED`, `FUZZ_STEPS`, `FUZZ_TRACE` and `FUZZ_DEBUG` replay a failure.
- `plugin.c`: the VST2 shell (hand-written ABI declarations, no Steinberg header), parameters, blip, measurements,
  and a worker thread for CV and the report file (`GEN-1 report.txt` in the plugin's folder). From 0.4.0: GEN-1's
  Play page settings as parameters (ranges from `eng_range`), the saved state as a text chunk (`effGetChunk` /
  `effSetChunk`: every parameter by name and every GEN-1 setting by its stable name, so later versions load older
  projects; restored settings reach the engine on the audio thread), and programs that pick a style. From 0.4.1:
  the parts' channels as parameters (defaults: the app's rig), and the Tanzbaer's sound per style and key sent as
  the app sends it (`br_tanz`, with the app's default options; 10 ms before the bar line of a waiting change). From
  0.4.2: Routing = 4 ports sends GEN-1 by instrument (`br_route`: A drums and kick, B bass, C chords and Marble, D
  lead and arp), a Panic parameter (`br_panic`, the app's panic, then the Tanzbaer's sound again), and All Notes
  Off on each part's channel after a stop's note-offs.
- `test/`: host tests (`sh mpc/test/run.sh`, gcc or `CC=clang`; needs `libasound2-dev`); `bridge_test` checks that
  GEN-1 through the plugin's blocks gives the same messages at the same song times as one render.
- `build.sh`: the Live II build and the plugin folder, run by CI in `arm32v7/gcc:12-bookworm`
  (`.github/workflows/mpc.yml`); the artifact `gen1-mpc-plugin-<version>` is ready to copy to a stick.
- `porttest-readme.txt`: install and test steps, shipped in the artifact.

## Real-time rules

`processReplacing` never allocates, locks, logs or does file I/O. ALSA is opened non-blocking, so a full buffer
drops an event (counted in the Status parameter) instead of blocking the MPC's audio thread. Parameters are
atomics, read once per block. The MPC calls `open` twice and nudges parameter 0 at each prepare: both harmless.
File I/O, `/proc` reads and the CV port live on the worker thread. Parameters are only ever added at the end (the
MPC saves them by index).

## Credits and licences

GPL-3.0-only, like the app. The ALSA-port route, the VST2 layout and the timing rules come from
[Open MPC](https://github.com/open-mpc/mpc-vst-plugins) (`poc/midiport.c`, `docs/MIDI_TIMING.md`), MIT,
Copyright (c) 2026 sd88me; the full MIT notice ships in the artifact's read-me. The host contract and folder format
are from Akai's [MPC Plugin Builder SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk) (MIT); no SDK
code is used. Links alsa-lib (LGPL-2.1-or-later), the MPC's own copy. From 0.3.0 the plugin holds GEN-1's
generator and so its third-party GPL code (Cut-A-Dor, GPL-3.0-only; Grids' maps, GPL-3.0-or-later): one more
reason it stays private (`claude/gen1-mpc-midi-out.md`, "Licence check").
