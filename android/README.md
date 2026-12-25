# GEN-1 for Android

The GEN-1 generators on a phone or tablet, with USB MIDI out. It compiles `app/gen.c` through the Android NDK: the
styles, the seven parts (drums, chords, arp, bass, lead, melodic kick, Marble), the seed and the instrument profiles.
Around it: a clock (the phone's own, or the MPC's), the arpeggiator, the four-track Euclidean sequencer, the Tanzbär
Lite controllers and a touch keyboard.

What differs from the firmware: a touch screen instead of four knobs; **a MIDI channel for each instrument**
(Rig page) instead of one per part; no Bluetooth MIDI; no MIDI thru. From 0.9.0 it has built-in sounds too (the
drums first, then the kits and breaks, the bass, the kick and the lead), so it can play on its own, with no MIDI
gear.

**On this branch `app/gen.c` is ahead of the firmware's** (branch `gen-1`, which is untouched until the FM-1 has
been tried). Version 0.2.0 adds:

- **Styles**: 33, picked in two steps (family, then style, each with the tempos it sits at). New: Boom Bap, seven
  Neptunes styles (Minimal, Click, Club, Synth-funk, Dark, Stomp, N.E.R.D. Funk-rock) and Dub One-drop.
- **Drum modes** Boom Bap, Lo-Fi, Funk Break, Half Time, Hip-Hop, Fast Break: Cut-A-Dor's pattern generator (two-bar
  kick figures, a pocket for each hit, hats in three levels), usable under any style. The Boom Bap style uses it.
- **Drums page**: closed-hat density (with the kit, 1/4, 1/8, 1/16), flam, how often the fill comes (phrase end,
  never, every 1 to 16 bars), ratchets (32nd hats and snare rushes), Space. **Play → Groove**: Straighten the hats
  (takes the swing off the hats only). Hats are now quieter off the beat (three levels) in every style.
- **Bass → With the kick**: free, follows the kick, or locked to it (some styles choose for themselves).
  **Chords → Voicing**: the style's, tight, wide, octaves. **Marble → Spread**.
- The clock keeps going with the screen off (a notification with *Stop and quit*); a red line says when the USB
  cable is not in MIDI mode; a wider layout on a tablet held sideways (Play stays on the left); the Grumo mark.

**0.2.1** (fixes):

- The JV-1010 defaults to channels 13 and 7. A saved 6 on its first part (the old placeholder) becomes 13.
- Channels and the instrument chosen for each part, the keys, the sequencer and the Control page are saved by
  instrument, so adding an instrument later keeps them. The Control page's *Any instrument* choice and its sliders are
  saved too, and the Tanzbär sliders are sent to it again whenever the MIDI output opens.
- No more notes left on: following the MPC, when its clock stops with no Stop (cable out), every note ends after
  300 ms; changing the clock mode stops the transport and ends the notes; the MPC's Stop ends the arpeggiator's note;
  Play after *Stop and quit* starts the background service again.

**0.2.2** (fixes, and checks for what comes next):

- Following the MPC: everything a clock tick makes is sent a fixed 5 ms after the tick arrives, so notes on the
  tick and between ticks keep their spacing; two ticks arriving together no longer throw the tick length back to
  the app's own tempo.
- The internal clock stays in step with the parts after the phone holds the app up for a moment.
- The bass's *With the kick* and the melodic kick follow the kick that Grids and Turing really play. Space in the
  Cut-A-Dor modes keeps its gaps with a hat density set.
- A note played again is no longer cut short by the safety note-off. A held key on the touch keyboard always lets
  go where it started. A MIDI device that disappears while connecting no longer leaves the app saying "Sending to…"
  with nothing going out. The background service can no longer make Android close the app if it fails to start.
- The app and the FM-1 firmware now make the same patterns (some random choices depended on the compiler).
- Build ID (version and commit) on the launch screen and in Rig → About, with complete credits.
- For each build: preview MIDI files per style (artifact `gen1-preview-midi`), golden-output checks, the
  generators' size for the FM-1.

**0.3.0** (the hip-hop batch):

- **Nine new hip-hop styles** (42 in all): Memphis, Trap, Native Tongues, Wu-Tang, Madlib, Abstract NY, Old School,
  New Orleans bounce, Chopped and screwed. In Chopped and screwed the last bar of each phrase is chopped: its second
  half replays the first, every part.
- **Style names** from the catalogue (Soulquarians, Quincy Jones, Minneapolis 80s, Prince NPG 90s, New jack swing,
  Modern electro, Detroit techno, Acid house, Drill n bass, Neptunes Tongue-click, …); the picker shows each style's
  artists or scene under its name. The patterns and saved settings are unchanged.
- **Rig → Settings → Hide styles that don't suit the Tanzbär**: leaves out of the picker the styles built on sampled
  breaks or a live kit (off by default; the style playing always stays).

**0.3.1** (playing with the MPC):

- **Panic** (Play's top bar) now also sends All Sound Off, Reset All Controllers and pitch bend centred on every
  channel, besides All Notes Off. The transport keeps going.
- **Song Position and Continue** when following the MPC: move the MPC's playhead while stopped and press Play
  (Continue): the parts play on from there, bar count, fills and the sequencer included. Start still begins at the
  top.
- **Rig → Following the MPC → Output delay** (0–40 ms, default 5): how long after each MPC clock tick the app's
  notes go out. Raise it if the app sounds early against the MPC's own tracks, lower it if it drags.
- **Rig → MIDI monitor**: every message going out and coming in, with its time; Pause, Clear, Hide clock ticks.
  Following the MPC, it shows the MPC clock's tempo and how much its ticks wander (jitter). It only records while
  it is on screen.

**0.3.2** (the Tanzbär's sound per style):

- **Rig → Tanzbär sound follows the style and key** (on by default): picking a style, changing the key and Start
  send the Tanzbär Lite its tone and decay settings for the style, and tune its kick to the key (toms, congas and
  claves too in the styles that ask). The values come from Grumo's sweep recording of the unit
  (`android/tools/tanzbar/`: `measured.tsv`, `styles.tsv`, made into `TanzData.kt` by `make_tanz.py`). The Control
  page's Tanzbär sliders follow and stay free to change. Only when the drums play on the Tanzbär.
- **Cowbell pitch**: Style, Fixed (one pitch in the key) or Melodic (a line on the chords, the cowbell retuned half
  a sixteenth before each hit, with a short decay).
- **Picking a style moves the tempo into its range** (off by default; not while following the MPC).
- **Panic** no longer sends Reset All Controllers to the Tanzbär, and sends its sound again afterwards.

**0.3.3** (batch [D], the bell styles):

- **Four melodic-cowbell styles** (46 in all): Electro bell funk, Miami bass bell, Detroit bell techno, Afro-funk
  bell. With Rig → Cowbell pitch on **Style** (the default) and the drums on the Tanzbär, the cowbell plays each
  style's written bell line, retuned before every hit; Mutate changes at most one note a bar, never the first.
  Detroit bell techno's loop slowly moves one note every 4th bar; Afro-funk bell ends every 4th bar on the flat 7th.
- **Rig → Kick tune**: Style (each style's own kick pitch, the default) or Key (tuned to the key, as 0.3.2 did).
- The cowbell's decay while it plays a line is now per style (Miami bass bell a little longer).

**0.3.4** (the funk batch, the pocket):

- **Four funk styles** (50 in all): Talkbox funk, Modern boogie, Go-go, Blaxploitation.
- **Play → Groove → Cut-A-Dor's pocket on the styles' drums** (off by default): the per-position pocket of
  Cut-A-Dor's Boom Bap (off-beat kicks a little late, the backbeat late, ghost snares early, hats pushed and pulled)
  on every style's own drums, scaled by Feel (8: as Cut-A-Dor ships it; higher: more).

**0.3.5** (the R&B and electro batches):

- **Five styles** (55 in all): Timbaland and Gated 80s pop (RNB); Kraftwerk, Italo disco and Miami bass (ELC).
- **The Simmons zap** in Electro (a laser answer every 4th bar), 808 electro and Modern electro, and in the new
  electro styles; Gated 80s pop's noise snare every 4th bar. Only with the Simmons in the drum set (Drums → drum
  set), so with the default kit these styles play as before.

**0.3.6** (the breaks and beats batch):

- **Four styles** (59 in all): LA beats and Trip-hop (hidden in the Tanzbär picker), Broken beat and Montreal
  bounce.
- **The pump** in LA beats: the chord part's expression (CC 11) dips on every kick and swells back by the next 8th,
  the sidechain sound on the pads without a compressor. Leaving the style puts CC 11 back to full.
- **The harp run** in LA beats: on the first beat of each phrase the arp part plays a quick 32nd run up two octaves
  of the chord.

**0.5.4** (the Marble upgrade, chords make room, Grids as agreed):

- **Marble, after Mutable Instruments' Marbles** (Parts → Marble): Bias and Shape (where in the Spread the notes
  fall: one note, a bell around Bias, even as before, or the edges), Steps (from the root only to the whole pool,
  the range kept), Memory (a fresh note stays in the loop), Shuffle, Length (1–16 steps, drifting against the bar),
  and Rhythm: Coin as before, Answer (plays in the drums' gaps) or Markov (echoes, avoids the kick and snare). Every
  default plays as before.
- **Chords make room for the lead** (Parts → Chords): off, shorten (a chord note ends where a lead note starts) or
  drop (chord notes under a lead note are left out).
- **Grids, as agreed** (`gen1-grids-source-notes.md`): Euclidean mode uses the module's own table, a rotation per
  voice, the accent on each cycle's first hit, Reset also cleared by a Song Position Pointer; no separate Grids
  swing (it follows the global Swing).

**0.5.5** (the Zoom ST-224 and its chop part):

- **The ST-224 as an instrument** (Rig: "Zoom ST-224", channel 1, as the unit comes up at power-on). With the drum
  part on it, the kit lanes play Grumo's pad layout (bank 1 the kit 36–43, bank 2 percussion 44–51), whatever the
  lane-note settings say. The pads play only while a note is held, so each hit is held until that pad's next hit, at
  most the pad's own length (Drums → ST-224 → Hold pads at most); the open hat stops at the next closed hat.
- **Hit levels**: the ST-224 ignores velocity, so a hit's level goes out as poly pressure (note 60 + pad, 0–99) just
  before it, when it changes and on each pad's first hit in a bar; or soft snares go to the ghost-snare pad (43), or
  both. The pressure sets the pad's LEVEL on the unit.
- **The chop part** (Drums → Chops): bank 3's eight slices of one break (52–59) on the ST-224's channel, each held
  one chop length (1/16 to 1 bar). In order the break plays straight; Rearrange swaps slices, stutters, plays the
  other half of the break or leaves a gap, from the seed and the bar (Mutate changes it as it does the other parts).
- **Panic** no longer sends Reset All Controllers to the ST-224's channel: on the unit it sets every pad's level to
  49, its pan to the middle and turns the effect and reverse off.

**0.5.6** (MIDI export):

- **Rig → Export MIDI**: 4, 8 or 16 bars from bar 1 or from the bar the song is at, saved as a standard MIDI file
  (type 1, 96 ticks a quarter note) where you pick (Android's "Save as"). A tempo track (the app's tempo, 4/4), then
  one track per channel used, named after its parts and instrument ("Drums (Tanzbär Lite)"), each on its own
  channel, so the MPC's tracks can take them as they are. Every note ends by the last bar.
- **Only while stopped.** The engine renders the bars from a saved copy of its state and puts it back, so the song
  position, the next Start or Continue and anything else are as before. While playing the button is off: rendering
  while playing would hold the engine's lock (and so the clock thread) for the whole render.

**0.5.7** (instrument profiles and their CC pages):

- **Instrument profiles** in the portable core (`tools/profiles/`: `instruments.tsv` plus the CC maps it names,
  `make_profiles.py` → `profile_data.h`): name, default channel, voices (drum / mono / poly), multitimbral parts,
  the cutoff CC, the controllers (names, sections, ranges), program changes with their names, a tempo the unit
  takes by CC, and the drum note map. From MIDI Guide where it covers the gear (Tanzbär Lite, MBase 11, Hades,
  Monologue, JV-1010, Volca FM); the ST-224's from its manual; the MB-33 has none over MIDI. The Hades' CC 1 is
  named for what it does on Grumo's unit (the filter, through the mod wheel's CV; depth on its trim knob).
- **Control → Instrument controls**: pick an instrument and its page shows its controllers by section, with their
  own ranges, its drum notes, and pitch bend (not for drum machines). The ST-224's page is its effect: the effect type
  (program change, by name), on/off, its two parameters (0–100), sync, and "Effect BPM follows the tempo" (CC 14 / 15,
  sent when the tempo or style changes). The Tanzbär keeps its own section. Without a profile, the common
  controllers as before.
- Values are saved by instrument key, sent when moved, and again on Start, when the output opens and after a panic
  (the program first, then the controllers moved, then the tempo), always from the screen's side.

**0.5.8** (the playing surface, for the phone screen):

- **Drums → Pattern grid**: the bar just made, lane by lane, 16 steps, with a playhead read once per display frame.
  Tap a step to lock it on (white frame: it always plays, velocity 100), again to knock it out (red: it never plays,
  flams and ratchets on it included), again to free it. Locks work in every drum mode and survive Mutate and new
  seeds; they are settings (two 16-bit masks per lane at the end of the table), saved like the rest. "Clear all
  locks" frees them all. The bass coupling and the melodic kick keep following the generated kick.
- **Grids as an XY pad** (Drums → Grids, not in Euclidean mode): one finger moves Map X and Y, a second finger's
  height sets Chaos.
- Not built yet: conditions on locked steps (A:B, PRE, !PRE by long-press) and multitouch faders.

**0.6.0** (performance controls; Play → Perform, and the grid's lane names):

- **Mute, solo and lock per part.** Muted parts are still made, just not sent, so they come back in place. A
  locked part keeps the seed and Mutate epoch it had when locked: new seeds and Mutate leave its pattern, while
  style and key changes still apply.
- **Lane mute and solo** on the drums: tap a lane's name on the pattern grid (muted, soloed, back). The bass and
  melodic kick keep following the generated kick.
- **Hold fill** (every bar a fill bar while held) and **Drop** (while held: no kick, bass or melodic kick, closed
  hats in every 16th with 32nds between; let go, everything is back at the next bar line).
- **Changes happen**: now, at the next bar, or at the next 4 bars, for style, key and seed (New seed button). The
  change is made in the last beat before its bar line, the bar playing staying as it was; the Tanzbär's sound for
  it is sent from the screen side, timed 10 ms before that bar.
- **The macro knob**: velocity (accents pushed), gate (staccato to legato) or filter (each part's cutoff CC, from
  its device, moved from its rest value once a bar); springs back to 0 when let go.
- Hold fill, Drop and the macro knob are never saved on.

**0.6.1** (preset slots; Rig → Preset slots):

- **Named setups**: Save as (or save over), Load, Rename, Delete; up to 16 slots, kept as JSON files in the app's own
  storage. A slot holds **all**, the **rig** (instruments' channels, which instrument each part plays, the keyboard's
  and sequencer's, clock mode, output delay, lane and track notes) or the **song** (every other setting).
- Settings are stored **by name**, so a slot made by an older build still loads: settings added since take their
  defaults. Loading goes to the engine in one call; while playing it comes in at the next bar line (the next 4 bars
  with Changes happen on "next 4 bars"); the instruments' channels change at once.
- **Templates**: "Player for the MPC" (Follow MPC, changes at the next bar, 5 ms output delay) and "Back to the
  generator's defaults (song)". The autosave goes on as before. MIDI ports aren't kept in slots.

**0.6.2** (a review of 0.5.0–0.6.1; nothing changes with the defaults):

- **Marble, closer to Marbles**: Bias now counts in every Shape (the even draw is tilted by it, and at Shape 127
  it picks the edge, as Marbles' far end does); the shapes join up (one note, a bell, even, the edges) and a bell
  is folded back at the range's ends instead of piling notes on them. **Shuffle** now makes the loop jump to
  another step and go on from there, as Marbles' Déjà vu does, instead of swapping single notes; with Memory it
  replays the remembered notes.
- **Grids with Chaos**: the snare and hats Marble's rhythm models listen to are now the ones that play.
- **A locked part coupled to the kick** (the bass, the melodic kick) follows the kick that plays.
- **The macro's velocity** reaches the ST-224's levels.
- **Waiting changes**: each keeps its own bar line (letting go of Drop no longer pulls a change set for the next 4
  bars forward), a change made since replaces a slot's waiting value, and the Tanzbär's timed sound lands on the
  bar line while following the MPC (its tempo is read from its clock).

**0.6.3** (the last of the performance items):

- **Conditions on locked steps** (after Elektron's): long-press a step locked on (white) in the pattern grid and
  pick **A:B** (plays on the A-th of every B bars, from the song start; 1:2 to 8:8), **PRE** (plays if the lane's
  conditional step before it played) or **!PRE** (if it didn't), or None. The PRE chain carries across the bar
  line. When a condition fails, the step is knocked out for that bar. The cell shows its condition.
- **The macro knob's latch** (Play → Perform): latched, the knob stays where you let go; unlatched, it goes back to
  0 at the next bar line (at once when stopped).
- **Multitouch faders**: nothing to build; each finger moves the slider under it (Compose routes every pointer to
  its own slider), so two can be moved together. To check on the phone.

**0.7.0** (the new look, part 1; nothing else changes):

- The look of mock-up V4 on the existing pages: every section is a hardware panel with a name strip, two screws
  and a line in its device's colour (Drums orange, Bass teal, Chords violet, Arp yellow, Lead pink, Marble and the
  top bar light blue, controller pages grey). Choices and on/off settings are buttons with an LED (lit = on; Mute
  red, Solo yellow, Lock in the part's colour; Hold fill and Drop light while held); actions are hardware caps.
- Top bar: Play / Stop with its LED, the chord and bar on a green LCD, the tempo on a red 7-segment display
  (`---.-` while waiting for the MPC's clock), the beat LED, Panic.
- Fonts: Barlow Condensed and Share Tech Mono (SIL OFL 1.1, see the credits).

**0.7.1** (the new look, part 2):

- **Knobs** for amounts: Swing, Feel and Mutate (Play → Groove); Density and Flair on every part, Marble's Spread,
  Bias, Shape, Steps, Shuffle and Length (Parts); the drums' Density, Ghosts, Flair and the three lane-group
  densities, Flam, Ratchets and Space, Grids' Map X / Y, Chaos and accents (Drums). **Drag up or down**; move
  sideways first for fine steps; **double-tap for the default**. While you turn one, its value shows above it.
  The knob's teeth turn with it; the light stays put.
- **Faders** for every other slider: tap or drag anywhere on it, double-tap for the default.
- **The GRUMO sticker**, a little crooked, under the Chords' Density knob (Parts; from 0.7.3 beside the seed on Play).

**0.7.4** (review of the new look):

- **Hold fill and Drop can no longer stay on** if the touch is taken by a scroll or the page changes while one is
  held (a second finger on the navigation): they let go whatever ends the touch. (The same could happen before 0.7.)
- LED button labels wrap to a second line instead of being cut, and a row's buttons keep one height.
- Knobs and faders work with TalkBack (value read out, swipe to change), like the old sliders.
- The panels' grain no longer shows in the corners outside them.

**0.7.3**: the GRUMO sticker moved to the Play page, beside the seed (under the Chords' Density knob the knob
hid it on a phone in portrait).

**0.7.2** (the new look on every page):

- **Rig → Plain look**: the same controls as flat cards, chips and sliders, without the hardware finish (for a
  dim room, a small screen or a slow phone).
- **Pattern grid** as V4's step pads: silicone pads that light from the middle in the drums' orange (white-hot
  under the playhead), a running white light above the grid, a white frame on a locked step, dark red with a red
  frame on a knocked-out one, a muted lane dimmed (its name red; a soloed lane's yellow). The Grids XY pad and the
  lane strips match.
- **The macro** (Play → Perform) is a knob now, springing back to 0 when let go unless latched.
- The style picker, the touch keyboard (keys light in the panel's colour), Rig's buttons and the remaining
  headings in the new look.
- **Touch sizes**: every LED button and cap is 48 dp to touch, faders 44 dp tall. **Contrast**: every text colour
  on its background is 5.7:1 or better (body text 12.7:1).

**0.7.5** (slots for the MPC plugin): Rig → Preset slots → **Export** (one slot, through Android's Save as) and
**Export all to a folder…** (pick a folder such as "GEN-1 presets" beside the plugin on the MPC's stick; files of the
same name are replaced). The plugin (0.5.0 on) lists them after its own presets.

**0.7.6** (three small fixes from the review of 0.7.5):

- An export (a slot or a .mid) no longer leaves an empty file when Android makes the screen again while its Save as
  is open (when the phone is short of memory).
- A slot file with a value that isn't a number loads with the default for it instead of stopping the app.
- A MIDI-in packet longer than 256 bytes is read to the end (the rest was dropped).

**0.7.7** (one instrument list; nothing you see changes): the Rig's instruments (key, name, device, channel) and
each part's instrument in a new setup now come from `tools/profiles/instruments.tsv`, the same list the core and
the MPC plugin read. `make_profiles.py` writes `InstrumentData.kt` (replacing the list in `Store.kt`) and the C
table in `profile_data.h`; `check.sh` fails if either is stale. A new instrument: an `inst` line at the end (a
profile row too if it has one), `ENG_NINST` in `gen1_engine.h`, then the script.

**0.32.0** (2026-12-25, "give each style its own program"):

- **Eight styles' leads have a sound of their own on the built-in JV.** They play it because the style guide gives their lead to
  the JV-1010, but the JV's *GEN-1 Keys* performance has no part for them (`jv1010/hints.tsv`, unchanged: that is the real unit's), so
  "Program follows the style" left whatever was last chosen there, a Rhodes in a new setup. Now, from the guide's own words: Madlib
  *Vibes*, Blaxploitation *Flute*, Jungle *Horn Stab*, Braindance *Toy Bells*, Afrobeat *Horn Section*, Grime *Pizzicato*, Tribal
  guarachero *Pan Flute*, Cumbia *Accordion* (`jvlead` lines in `patches.tsv`, read by `eng_style_prog`). No style is left with a lead on
  the built-in FM or JV and no program.
- **Seven new JV programs, 25-31, from recordings** (after the orchestra hit, a new kind of voice, `JK_REC`): four notes each of a
  flute, a pan flute (an ocarina with a pan pipe's odd harmonics and breath added), an accordion (a harmonica's free reeds: two a
  little apart and one an octave down), pizzicato violins, horns in unison (two trumpets, tenor saxophone, trombone; the stab is the
  same players cut short, falling in and driven) and a glockenspiel. A held note goes round a loop made without a seam. All CC0, put
  together by `tools/kits/make_leads.py`, which writes the files (1.9 MB, slots 129-152) and `app/snd_leads.h`; none from a record or a
  sample CD.
- Their levels against the band measured again, Grime's over 16 bars (its lead comes in at the ninth and measured as silent).
- Tests: `test_jv_leads` (C4 to C7 in tune, held notes steady round the loop, no click where it turns, plucked ones end, silent
  without their files), `test_lead_programs`. No pattern and no MIDI out changed (the program changes go to the built-in JV only); the
  MPC plugin is as it was.

**0.31.0** (2026-12-25, Grumo's picks and notes on the before / after snippets of the basses):

- **The built-in Hades' Waveform no longer cancels the note's own pitch** in the middle of its range: the saw and the square were
  in opposite phase (at 42 the fundamental was 41 dB down), so the saw's sign is turned round, on Detune's oscillator too. It
  changes nearly every style's Hades: the played note comes up and the sub stands back, at the same loudness (`HADES_GAIN` and
  the trims measured again, within 0.3 dB). P-Funk's hardly changes (0.4 dB off its model, 0.7 before); Jazz-funk's was fitted
  again (0.9 dB off over the whole line, 0.8 before; followed through time 2.7, 4.5 before).
- **Drier drums**: the starting mix sends 9.6 dB less of the built-in drums and kits to the room, in every style ("excessive on
  all examples").
- **The lead stands lower in every style** ("always too loud"). Measured against the rest of the band it was between 2.5 dB over
  it (P-Funk) and 12 dB under. Each style now has a level for its lead (`leadlev` in `patches.tsv`, 0 to -9 dB, 4.5 in the
  middle), which brings it to 6 to 10 dB under the rest (the ones further down stay), whichever built-in instrument plays it. It goes on that instrument's
  Level trim, new on the FM's and the JV's pages (CC 83, per channel; the app only). Measured by `build/snd_test leads |
  python3 make_patches.py --leads`.
- A saved mix, and the mix in a slot, from before (`mixVer`): the drums' room moves to the new start where it was still at the old
  one; a value of your own stays. The basses and the lead change at the next style change; a slot from before keeps the
  instruments' settings it was saved with, the louder lead too, and its Hades sounds through the new Waveform.
- Tests: `test_lead_level`, the saved mixes in `test_mix`; the wheel's test on the Hades measures the level above 700 Hz (its
  share fell with the louder fundamental). No pattern and no MIDI out changed; the MPC plugin is as it was.

**0.30.0** (2026-12-25, two basses Grumo asked for, picked from before / after snippets):

- **P-Funk's Hades** (`rubber`) is after "Flash Light", **Jazz-funk's** (`odyssey`, new) after "Chameleon". Each recipe was
  modelled as the synth it describes (Syntorial's pages; the octave layer from Reverb's Minimoog patch; an early ARP Odyssey's
  two-pole filter) and the Hades fitted to the model on GEN-1's own lines: third-octave bands over the whole line within 1 dB
  (they were 3.6 and 2.6 off). What the percentages of the recipes stand for is an assumption: a cutoff of 45% was taken as
  450 Hz, 40% as 320 Hz (20 Hz to 20 kHz). Prince NPG 90s keeps `jazz`, the sound Jazz-funk had.
- **Detune** on the built-in Hades (CC 77; Control page, under Fold; the app only): a second oscillator of the same wave, 0 to 25
  cents sharp, for P-Funk's (5 cents). At 0, where every other sound has it, the Hades is bit for bit as before. Its notes start
  both oscillators together. A slot from before loads with it at 0.
- What the Hades still can't do: a pulse width of its own (a mix of saw and square), a two-pole filter (it is four), noise.
- Tests: `test_hades_detune`. No pattern changed; the MPC plugin is as it was.

**0.29.0** (2026-12-25, from a report on funk synth vibrato Grumo sent; he heard both as before / after snippets in G-Funk and
P-Funk: "Keep all changes"):

- **Vibrato by the phrase** (`sing_vib` in `gen.c`), wherever the lead sings (0.27.0): the notes the line comes to rest on (six
  sixteenths or more, and the last long one of every second bar) get it nearly always; long notes on the way seldom, and
  shallower. It comes in two fifths into the note (three sixteenths at most), swells as an S and eases off before the note ends:
  up to twelve steps of CC 1 a note, where it was five up and a drop.
- **A phrase ends on a held note**: in the phrase's last bar the last note on steps 7-11 is held to the end, the short ones
  after it left out, no turn on it. With the lead's Flair at 0 the line is the plain one, as before.
- **The built-in lead glides at a steady speed**, as a Minimoog's (`lead_go` in `snd.c`), in every style: half the Glide time for
  each semitone, the very end rounded off. It took the same time over any interval before, fast at first and settling. From about
  a fifth on a slide takes no longer (3.2 times the Glide time), so that an octave still arrives on a short note: the Minimoog
  has no such limit.
- Tests: `test_phrase_0290`, the glide's times in `snd_test`. Fingerprints: the eleven singing styles only.

**0.28.0** (2026-12-24, Grumo: Android's screen recorder, with internal sound on, gets no audio from the built-in sounds):

- **Screen recording** (Rig → Built-in sounds): a switch, off at every start of the app (and after "Stop and quit"), not
  saved, not in the settings or the slots. On, the AAudio stream is opened again without the low-latency mode, so it goes
  through the system's mixer, which is where the recorder takes its sound (`AudioPlaybackCapture`). A low-latency stream can be
  MMAP, which goes to the hardware beside that mixer; AAudio only uses MMAP for low latency. Nothing else in the app blocks the
  capture: usage *media*, shared, no capture policy set, target SDK 35 with no `allowAudioPlaybackCapture="false"`.
  **Confirmed on a Pixel 6 Pro: with the switch on, the recorder gets the sound.** The line under the switch now says which path the stream got: "on the
  direct path (MMAP)" or "through the system's mixer".
- **The delay.** The mixer's path is longer than the 30 ms the engine works ahead, so the built-in sounds are held back by what
  is missing, as they were before on a slow path; the same line shows it. **New**: while the switch is on and the clock is the
  phone's, MIDI out (its clock too) is held back by the same amount, so hardware and built-in parts stay together; until now MIDI
  out went ahead of them ("ms behind MIDI out"), and it still does with the switch off (Bluetooth) or following the MPC, whose
  own gear can't wait: there the built-in sounds will probably be late.
- **Opened again while playing** (`gen1_audio_poll`, the clock thread, as after a lost stream): a short gap. Held notes go on
  and end where they should; notes stamped while no stream ran are left out (`snd_resume`) instead of being played in a bunch,
  and no longer count as late, which would have left the delay longer for good (a lost stream had that fault too).
- **Fixed**, with any delay: a part switched off (or a stop) right after a note was made sent the note-off at once, ahead of
  the note-on still held back, and the note stayed. The engine's own messages now keep their order (`align_push`).
- The timing's arithmetic is in `gen1_align.h`, pure functions the host test runs (`snd_test`: `test_align`, `test_align_full`):
  paths of 40 to 390 ms, a switch at every point of a note, and 400 ms of delay (the limit) under all 92 styles.

**0.27.0** (2026-12-24, Grumo, on the G-Funk lead: "I'm missing overlapping legato notes and 'mod wheel to vibrato' style
flairs"):

- **Singing leads** (`lead_sing`, `RM_SING` in `gen.c`), in G-Funk, P-Funk, Talkbox, Chopped & screwed, Boogie, Modern boogie,
  Jazz-funk, Blaxploitation, Trip-hop, Wonky and Neptunes Tongue-click, and in any style with the lead's Mode on *Whine*:
  - **legato**: most notes are held over into the next, however long, and over the bar line, so they glide;
  - **vibrato on the mod wheel** (CC 1): it comes up once a long note stands and goes back down as it ends;
  - **ornaments**: a short note a step below (or above) that slides into the real one, and on long notes a turn to the step
    above and back, all of it overlapping;
  - the filter moves of Flair are smaller there, so a dark lead stays dark.

  The lead's **Flair** sets how much; at 0 the line is plain. CC 1 goes to the instruments whose mod wheel is a vibrato (not the
  Hades, whose wheel is its filter; MIDI Guide lists no such controller for the monologue, so a real one may ignore it).
- **The built-in lead has a mod wheel**: a vibrato of its own, 5.6 Hz, up to 70 cents either way. The styles' sounds that had
  a constant one (Boogie, Modern boogie, Chopped & screwed, Trip-hop) leave it to the wheel. G-Funk's glide is a little longer.
- **Fixed**: in Chopped & screwed's chop a filter move or bend cut off at the half bar stayed where it was until the next one.
- Tests: `test_sing_0270`, the vibrato in `snd_test`. Fingerprints: these eleven styles only.

**0.26.0** (2026-12-24, Grumo: "I would like for the styles to also change the built in instrument controls, flair and other
relevant settings when selecting them"):

- **Settings follow the style** (Rig → Built-in sounds, on by default). Picking a style also sets the knobs of the built-in
  lead, Hades, bass and kick, the kits' kit and break, the Flair of every part (not Marble's Chance), and the room and the
  echo. While playing, all of it is heard at the style's bar line, together (`snd_scene_at`). A change of yours lasts until
  the next style; volumes, levels, sends, compressors, the master and a break from your own folder are never touched. Off:
  everything stays as you leave it. A new setup starts with its style's settings; an existing one gets them at its next
  style. The table is `tools/sounds/patches.tsv` (58 lead, 27 Hades, 6 bass and 9 kick sounds, 10 effect settings, a row a
  style), made into `patch_data.h` by `make_patches.py` (checked by `check.sh`). The sounds of a kit are brought to the same
  loudness on their own styles' lines: `build/snd_test trims | python3 make_patches.py --trims`.
- **The built-in lead can be a Minimoog**: a third oscillator, a four-pole ladder (Filter slope), key tracking, glide on
  every note, and a Level trim (on the Hades, bass and kick too). The G-Funk style's lead is within 0.5 dB, in thirds of an
  octave, of the Minimoog model Grumo picked; P-Funk, Chopped & screwed, Boogie, Modern boogie, Disco, Jazz-funk,
  Blaxploitation, Broken beat, James Brown funk, Go-go, Talkbox, Kraftwerk and the Dilla family have sounds of the same kind.
  **Filter cutoff** moved to CC 74; CC 43, where Flair, the macro and the wobble work, is now *Filter movement* around it (they used to
  overwrite the cutoff). A cutoff you had set is carried over.
- On an instrument's page (Control): **Back to the style's sound**, and **Take the sound of** any other style.
- **The preset slots keep the built-in instruments' own settings** ("all" and "song" slots): `"sounds"` in the file, each
  instrument's program and controllers, and `"drums"`, the built-in drums' knobs. They come in with the mix at the bar line.
  A slot from an older version takes its style's sounds (or, with the switch off, leaves them as they are) and says so. The
  MPC plugin skips both. The template "Back to the generator's defaults" brings the style's settings, room and echo too.
- Under the hood: a profile's control can be marked `app` (only the app shows it), so the MPC plugin's lists don't move.
- Fingerprints: unchanged (no pattern changed).

**0.25.0** (2026-12-24, three styles from the melodic reports in `gen1-style-accuracy.md`):

- **Miami bass**: the kick on 1, 7, 11 (it was 1, 8, 11); the locked bass follows it. Miami bass bell is as it was.
- **Soulquarians, in Major**: a new progression, I, bVII, v7, IV9, a bar each (mixolydian; `PROG_MAJ` 15), in place of
  I-iii-IV-iv in this style only. The Minor scale's progressions are as they were.
- **Jazz-funk**: in Minor, i7-IV7 dorian a bar each (`PROG_MIN` 34) in place of two bars each, in this style only. And a bass
  line of its own while the bass's Mode is *Style* (`jazz_riff`): the root on every downbeat; the chord's root, fifth or
  seventh on the tresillo's other two hits (4 and 7), a pair for each bar of a two-bar riff; a few notes in the second half,
  different from bar to bar (Mutate turns the phrase's last bar); then two to four sixteenths rising by semitones into the
  next bar's root. The pair of bars *Chameleon* itself plays is never drawn. Mode *Herbie* is the old line, unchanged, as it
  is in Native Tongues and Flat Beat.
- Test: `test_melodic_0250` (200 seeds of Jazz-funk). Fingerprints: these styles only.

**0.24.0** (2026-12-24, Grumo):

- **The preset slots keep the mix**: an "all" or "song" slot (Rig → Preset slots) now holds every setting of the built-in
  sounds' mix, levels, room, echo, compressors, duck and master. It comes in with the slot's other settings, at their bar
  line while playing; a mix knob turned meanwhile keeps its new value. "Rig" slots don't hold it, and a slot saved by an
  older version leaves the mix as it is (save over it to add one). The template "Back to the generator's defaults" doesn't
  touch the mix: *Back to the starting mix* does. In the file: `"mix"`, the settings by number; the MPC plugin skips it.
- The mix's levels, sends and returns now take 5 ms to a new value instead of jumping, so a slot (or a knob) can't click.
- **A real orchestra hit** ("sounds nothing like it's supposed to"): the built-in JV's *OrchestraHit*, four sawtooths and
  noise until now, plays recorded players: strings, brass and woodwinds in four octaves, short, in a hall, on a little tape
  saturation; under each chord once, below its lowest note, basses, tuba, timpani, bass drum and cymbals. Put together by
  `tools/kits/make_orch.py` from VS Chamber Orchestra: Community Edition (CC0), not taken from any record or sample CD; four
  files, 0.3 MB. One key plays octaves, as on the sound modules' own; the style's chord brings the harmony. A short gate
  shortens its tail; cutoff, resonance, release and the bend work on it. Measured against three open General MIDI ones at
  middle C: each octave from 60 Hz to 4 kHz within about 4 dB of their average, a similar tail. Twenty styles ask for it:
  Bomb Squad, Electro, 808 electro, Miami bass, Baile funk, Grime, Ballroom, Latin freestyle, Old School and others
  (`tools/jv1010/hints.tsv`, 14).

**0.23.0** (2026-12-24, the leftovers that needed no listening):

- **A control moved while it plays no longer doubles or drops notes.** Any setting that shapes the patterns makes the bar
  playing again. When that fell in the bar's first eighth of a beat, the new bar began again from its top, so a knob
  turned over a bar line fired the downbeat again, every part's, with every step of it (in the test, 61,271 notes for
  37,881); later in the bar, a hit that swing or lateness moved past the bar's place could play twice or not at all. Now
  each hit is looked up in the bar as it was (`join_bar` in `gen.c`) and has one turn. Test: `test_join_0230` (every
  style, five controls, over every bar line; the core as it was fails it 571 times).
- **A break that could be 85 or 170 plays at the one nearer the song's tempo.** When the sound can't settle it, the other
  reading is kept too (`alt10`), the break list says "85 or 170", and a 170 break no longer plays at double speed in a 170
  song. All 22 loops of the 278 that were read at half or double carry the right one. A tempo in the name still settles it.
- **The built-in Hades' wavefolder and drive, cleaner when high**: they run at four times the rate, the folder by its mean
  between two points, then a low-pass. What came back as tones off the note is 17 to 27 dB lower; the sound itself is the
  same to 0.1 dB in every octave, at the defaults and high. The voice costs about half as much again.

**0.22.0** (2026-12-23, from `gen1-ideas-from-aukan.md`, item 4): **your own breaks no longer need trimming**. A break with
no tempo in its file name was taken as 1, 2, 4 or 8 whole bars by its length alone; now its sound is looked at (`app/beat.c`,
a new core file, on the loader's thread): the first hit, the tempo (65 to 184 BPM), and the bars, so silence before the
first hit, a tail or an odd bar at the end are left out, and the break list says "cut". A file that is whole bars long as it
is plays as before. A tempo in the name still wins, and then all of the file plays. Nothing sure in the sound (steady noise,
a pad): the guess from the length, as before.

- Tried on 278 loops of known tempo, each as it is and untrimmed two ways: the ten breaks from records and the twelve
  built-in ones right, with the first hit to a few ms and the tempo to 0.4% (untrimmed, the Winstons' four bars read 1.5%
  fast: the drummer speeds up in them); on trimmed files nothing got worse and 40 more
  come out right (mostly Amens at 160 to 175 BPM, which the length alone made half of that).
- **Its limit**: a beat of quarters at 170 and one of eighths at 85 can sound the same. When in doubt above 150 it takes the
  half; put the tempo in the name if that is wrong.
- The first hit is taken as the bar's first beat: a loop that starts on a pick-up starts its bars there.
- Tests: `test_break_fit` (the built-in breaks as they are and untrimmed, and 400 odd sounds under the sanitizers).

**0.21.0** (2026-12-23, from `gen1-ideas-from-aukan.md`, item 3): **the WAV export to a loudness**. Rig → Export MIDI has
Loudness for the .wav: As it is (the same file as before), -14 LUFS or -10 LUFS; the choice is saved. The bars are rendered,
measured (BS.1770, as streaming services do), and turned up or down to the target through a look-ahead limiter whose peaks,
between the samples too, stay under -1 dB, so nothing clips; the file keeps its length and its timing. A whole band is at
-10 to -13 already and gets there with 1 to 5 dB of limiting. Bare drums can't get to -10 without being squashed: the
limiter takes 9 dB off a peak at most, the export stops there, and the note under the button says what it reached. The
meter, the limiter and the search for the gain are `app/loud.c` (a new core file, in `CMakeLists.txt`); the export itself
moved from the JNI file to `snd_export` in `snd.c`, so the host test writes the same files (`test_loud`,
`test_export_file`). The loudness only touches the file, never what you hear.

**0.20.0** (2026-12-23, from `gen1-ideas-from-aukan.md`, item 1): **the built-in FM's and JV's programs at about one
level**. They were up to 23 dB (FM) and 14 dB (JV) apart, so with "Program follows the style" the level jumped with the
style. Each program has a trim in dB (`FM_TRIM` and `JV_TRIM` in `snd.c`), set from its loudest 200 ms, the plucks left a
little quieter by measure and none so far that its peaks overload the mix. The Muted Clav stays the quietest: it is a click,
and more level would only clip it. To be finished by ear. Only the app's own sounds: the Volca FM's bank (`.syx`) and what
goes to MIDI out are the same, and so are the golden fingerprints. Test: `test_trims` in `snd_test.c`.

**0.19.0** (2026-12-23, the style accuracy round, part B: batch [F]; with MPC plugin 0.10.0): **three new styles**, 92 in
all, after Classic disco; the designs are in `fm1-build-status.md`:

- **James Brown funk** (FNK, 95-115 BPM, straight; hidden for the Tanzbär), measured from the "Funky Drummer" break: the
  kick on 1, 3, 11 and 14 and in about a third of the bars 9, the snare's ghosts on 8, 10 and 16, 16th hats accented on 7
  and 15 and open on 8 and 14. The bass accents every 1. Its fill (`FILL_STOP`) is a snare on 13 and a kick on 14,
  then nothing, and the other parts stop with it (`SFX_STOP`, `band_stop`), so the One lands alone.
- **New jazz** (FNK, 75-100 BPM; hidden for the Tanzbär): eight bars straight, eight in Dilla time (the snare 7 subticks
  early, the kick 3 late, a swing of its own on every beat: `nj_loose`, `drum_sw`), over a bass that stays on the grid.
  No reliable grid of the real thing exists: **the pattern is our own design**.
- **Old School B** (HIP, 95-115 BPM, straight; a drum-machine style), measured from "Sucker M.C.'s": kick 1, 2, 11,
  snare 5, 8, 13, soft claps 3, 6, 9, 12, no hats and no cowbell. Old School stays as it was.
- **Written dynamics** (`LEVELS` in `gen.c`): a lane can carry a level per step, in tenths of a full hit, as the measured
  patterns need (the weights only know full, light and ghost). Used by the two measured styles and Punk-funk's cowbell.
- From Grumo's listening to 0.18.0: **Punk-funk's cowbell** softer (velocity about 70, was about 90), the **open hat of the
  built-in kits** 3 to 4 dB down, **Dilla's kick** never on the sixteenth before a snare (with the snare rushed it came
  out as a flam) and, in the live fill, together with the snare.
- Grids: the digits 1-6 in a `.grid` file are hits that play only now and then.
- Golden fingerprints: 30 new; changed only Dilla (the kick) and Punk-funk (the cowbell).

**0.18.0** (2026-12-23, the style accuracy round, part A; Grumo's list, from `gen1-style-accuracy.md`; with MPC plugin
0.9.0):

- **Corrected styles.** Jersey club: the kick on 1, 5, 9, 12 and 15 of the sixteenths (its last three were triplets).
  Ballroom: the crash on 13 only. Dilla: the snare and claps early (`ls` -10, it was 3 late), the hats on the grid, the
  claps in pairs (the second 4 subticks later, at 80 %), and a kick that doesn't repeat for 16 bars (`dilla_kick`: each
  half bar comes back to the song's own figure a little under half the time, else takes another; seed and bar only).
  Soulquarians: the snare on the grid, the bass and the chords 6 late (`style_drag`, this style only; the lazy bass mode
  the others share is as it was). Punk-funk: swing 3. Detroit techno and Acid house: four on the floor (Detroit with
  a pickup on 15 now and then). Tempo ranges: Broken beat 115-130, Halftime 160-175.
- **Pocket** leaves the snare and the clap of Dilla and Soulquarians where the style puts them.
- **The hats**, everywhere they come from (the styles, Cut-A-Dor, Grids, Euclid, Turing, Hat density, the hits above
  Density 64, Braindance's loops, the live fill, Drop, a locked step): quieter, and less stiff. One function
  (`hat_vel`) sets them: a full hat about 80 on the beat, 66 on the "and", 44 between, an open hat about 80, softer ones
  down in proportion, none louder than before; each hit up to 8 either way over a contour of up to 6 that is different in
  every bar. The drum-machine styles (`SFX_MACH`, 47 of them) move by 3 only, with no contour. Ratchets stay under
  the hat they repeat (68 to 82 % of it). All a pure function of seed, bar and place.
- **Hat level** (Drums → Hats, flams, fills): -50 to +50 % on every hat, 0 as written. The last setting in the list.
- **The built-in kits**: their hats, crash and shaker follow a hit's level less steeply and darken less when soft (they
  were made steep in 0.15.1 for hats that hardly moved; with the new levels the soft ones were lost).
- **A drum hit now knows the sixteenth it is written on** (`gev_t.st`), wherever lateness puts it. The lane strips and
  the grid, Ghosts, the chop, the locks, Hold fill's cut, the polymeter, the bell lines and Jungle's break edits read
  that, not the time, so a snare 10 early is still on its own step. (Marble's rhythm always asked the pattern by step.)
  Jungle changes by it: a hit the jitter put a hair early used to go with the beat before when a beat was moved.
- Removed: `SFX_TRIP` and its `kick_triplets`, which only Jersey club used.
- Golden fingerprints: every style with hats, by their velocities; other notes only in the seven styles above and
  Jungle (checked event by event against 0.17.0).
- Saved projects keep their tempo: the ranges are used only when a style is picked with "Picking a style moves the
  tempo" on, and in the texts.

**0.17.0** (2026-12-21, standalone round 9, a scheduled run; Grumo, 2026-12-20: "once all is built, I want the app to
default to all internal sounds; if the styles could select which instruments to use on each part, that would be
ideal; only for the app"):

- **A second built-in FM part**, "GEN-1 FM, 2nd part (built in)", on channel 2 (the Volca FM's): the built-in FM is
  multitimbral now, like the JV (each channel its own program, controllers, LFO and bend; eight voices shared, six
  before), so two parts can both play FM programs. Its page and "Program follows the style" work as the first's.
  An app-only instrument (instruments.tsv `app` line): the MPC plugin's list leaves it out, so its choices stay.
- **Instruments follow the style** (Rig → Built-in sounds, on by default; off keeps your own choices on Parts, MIDI
  gear included): at a style change (with its bar line when changes wait), after a preset slot, and when switched
  on, each part takes the built-in instrument standing in for the unit the style guide names first for it
  (`sounds.tsv`: Tanzbär → GEN-1 drums, ST-224 → kits, MB-33 → bass, Hades → Hades, MBase → kick, monologue →
  lead, Volca FM → FM then its 2nd part, JV 1 / JV 2 → JV / its 2nd part; the arp / Marble column to the part whose
  own instrument it names, then the other). Each stand-in once a style; the parts the guide leaves open, says Off for
  or whose stand-in was taken keep their built-in defaults (or the next free one). With built-in drums, the chops
  play on the built-in kits. Generated core data (`make_sounds.py` → `sound_data.h` `SOUND_INST`, `eng_style_inst`);
  the app applies it (a waiting change: the parts' channels and devices go with the bar line through
  `eng_set_many`, the instruments they leave keep playing until it). "Program follows the style" then picks the
  programs, now for the style coming in (`eng_next_style`; before, a waiting change looked up the style still playing).
- **New setups start all built-in** (instruments.tsv `appparts`, the app's own; the `parts` line the plugin reads stays).
  An existing setup keeps its instruments until the first style change after updating: with the switch on, the parts
  move to the built-ins then. Turn it off on Rig to keep your gear.
- Tests: `engine_test` checks every style's mapping (each part a built-in, each once, drums on a drum kit, the kick
  on the kick; G-funk's and Dilla's in full; the bass's units), and the style coming in; `snd_test` two FM parts
  (their own programs, knobs, notes, bend, in tune, all notes off per part); the plugin test that its list leaves the
  app's own out.

**0.16.0** (2026-12-20, standalone round 6, a scheduled run): **the built-in sounds' mix**, Rig → *Built-in sounds:
the mix*, and **the built-in sounds as a WAV**, Rig → *Export MIDI* → *Export .wav…*.

- *The mix*: each built-in instrument in use has a level and two sends (after its level), to **the room** (a stereo
  reverb after Freeverb's design: eight combs and four all-passes a side, a high-pass before it so the lows stay dry;
  size and return) and **the echo** (a ping-pong delay on the song's tempo, the app's or the MPC's clock: 1/16 to
  1/2, dotted and triplets; left first, then right, each repeat darker; feedback and return). The drums, the kits and
  the kick make **the drum bus**, through a compressor (3 ms attack: a hit's front through, its body held; one
  *amount* knob sets the threshold, ratio up to 4:1 and make-up together); the bass and the Hades-style bass make
  **the bass bus**, through its own and **ducked at every kick**, on the kick's own frame, not by a detector: the
  built-in drums' bass drum, the kits' two kick pads, the kick's notes; the depth follows the kick's velocity (18 dB
  at most), back in half a beat. Then the master and the soft clip, as before. Levels and returns are 0.4 dB a step,
  100 = 0 dB (where they were before the mixer). Saved with the app; *Back to the starting mix* restores the defaults.
- *The starting mix*, from measuring the styles' demos (0.31.0: after Grumo's first notes): every kit at 0 dB but the
  Hades-style bass, 4 dB down (it measured 4 dB hotter than the 303-style bass in the same styles); a touch of room on
  the drums and the kits, more on the keys; echoes on the lead and the FM; the drum bus a little held, the bass a
  little, ducked 6 dB; the master at 0 dB. The band demos come out at the same loudness as before (EBU R128 within
  half a dB). The whole band's peaks still go about 5 dB into the soft clip, as they did: the master takes it out.
- *The WAV*: the bars the .mid would hold (4, 8 or 16, from bar 1 or where the song is), played offline through a
  silent copy of the built-in sounds as they are (their settings, programs, kits and the mix: the audio thread copies
  them between two blocks), as a 24-bit stereo WAV at the output's rate, then the tail until it has ended (4 s at
  most, faded). Only the built-in instruments are in it. It renders on a thread of its own after the Save as closes
  (a few seconds) and writes straight into the file, so nothing playing moves and nothing big is held in memory.
- All in `app/snd.c`, preallocated in `snd_t` (no allocation, locks or I/O on the audio thread; the settings are
  atomic bytes the audio side takes up at its next block). The core gains `eng_export_events` (the MIDI export's
  events alone, now with each one's ns from its tick, so the WAV keeps the timing finer than a tick) and
  `eng_tempo10` (the delay's tempo). `snd_test`: levels and the master in dB, both compressors narrowing a 12 dB
  difference, the duck (18 dB at each kind of kick, less at a soft one, none at a snare, back in half a beat), the
  reverb (a room after a clap, longer when bigger, then resting), the delay (echoes left, right, left, quieter, on
  the beat at several tempos and times, at 44.1 and 96 kHz), the same every time, the cost, and the WAV export (the
  engine's events through a copy of the sounds: every event played, the same twice, the loudness as played, the WAV
  bytes). The styles' demos now play through the starting mix.

**0.15.1** (2026-12-20, from Grumo's listening: the Break Pit's hats "rigid in velocity, very mechanical", Dusty
Room's much better): the built-in kits' pads vary with their level and from hit to hit. A recorded hit played at
every level only got louder or quieter; now a softer hit is also darker (a one-pole low-pass from about 1.5 kHz at
the softest, open at the loudest), the metal (closed and open hat, crash / ride, shaker) is also shorter when soft
and follows its level more steeply (level squared), and every hit is a few cents (22 on the metal, 8 elsewhere) and
up to half a dB off the last, from a sequence of its own (renders stay the same every time). Dusty Room's closed
hat is a soft, short recording (Gogodze's second velocity layer), the other kits' are harder ones: this brings them
closer to it. `snd_test`: a soft closed hat darker and shorter than a loud one, two hits at one level not the same.

**0.15.0** (2026-12-20, standalone round 7, a scheduled run; with MPC plugin 0.7.13): **a built-in Hades**, *GEN-1
Hades (built in)*, channel 9 (the Hades' own: none spare), in the Dreadbox Hades' place (`DV_HADES`: notes 24-84, no
velocity, glide on legato, a 3-semitone bend, the core's moves and accents on the mod wheel). A dark mono bass: a
saw-to-square oscillator with a square sub an octave down, a wavefolder, a resonant 4-pole low-pass swept by its
envelope and by the mod wheel (CC 1, with a depth trim as on Grumo's Hades), drive after it; last-note priority.
Its knobs are its own controllers (`own/gen1hades.csv`: waveform 70, sub 18, fold 76, detune 77 (0.30.0), glide 5, filter movement 1,
wheel depth 2, cutoff 74, resonance 71, env amount 12, decay 75, attack 73, release 72, drive 17, volume 7). With it
every unit of the rig has a built-in stand-in. Also:
- **Cut-A-Dor's expansion** ("The Extra Crate", 48 more recorded hits, every one CC0: Karoryfer Gogodze Phu Vol. II,
  Virtuosity Drums and VCSL, at the revisions the first 77 came from; checked against its manifest's hashes) in the
  built-in sounds, and **three new kits** from its banks: Dusty Room, Velvet Cut and Break Pit (37 of the hits; the
  other 11 wait in the library). The sampler's slots grew to 192 (the player's breaks now from slot 160; a saved
  break choice is unchanged).
- **The red "MIDI out is not connected" line is hidden when nothing needs MIDI out**: every part that is on (and the
  chop part, the cowbell's and the Simmons' own channels when used) plays a built-in instrument, and the clock does
  not follow the MPC.
`snd_test`: the Hades-style bass in tune, its sub an octave down, the wheel opening the filter, no velocity, glide
and last note, the bend, the same every time; the engine playing G-funk, Dilla and halftime on it; the three new kits.

**0.14.0** (2026-12-20, standalone round 5, part 2; with MPC plugin 0.7.12): **a built-in JV**, two instruments
for its two parts, *GEN-1 JV (built in)* on channel 13 and *GEN-1 JV, 2nd part (built in)* on 7 (the JV-1010's
channels: no spare one was left, and a part plays the built-in JV or the unit, not both), in the JV-1010's place
(`DV_JV1010`: notes 24-108, eight voices, the core's filter moves on CC 74). One multitimbral kit: a part per channel,
sixteen voices between them. **32 programs** (program change 0-31, on its page by name; 25-31 from 0.32.0): 0-15 are the sounds of the
"GEN-1 Keys" performance's parts 1-16 (Jazz Rhodes, Vinyl Rhodes, Grungy Wurly, Clav1, WahWah Clav1, B3 Sermon,
House Organ, Moody Tron, Space Tron, a piano where part 10 is off, Tron Choir, Old Lead, MKS-80 Brass,
OrchestraHit, Harp, House Chord), so the JV suggestions (`jv1010/hints.tsv`) name them as they name the JV's parts;
then Strings, Slow Pad, Synth Brass, Brass Section, Vibes, Choir Pad, Poly Synth, Jazz Organ and Dark Pad; then the
recorded leads (0.32.0): Flute, Pan Flute, Accordion, Pizzicato, Horn Section, Horn Stab and Toy Bells. Three
kinds of voice: subtractive (up to four oscillators, a noise burst and a falling pitch for the orchestra hit, a
resonant low- or band-pass with its envelope, or two vowel formants for the choirs), a drawbar organ (nine sines,
percussion on a key alone, key click, a rotary that speeds up with the mod wheel) and FM (the e-pianos, clav, vibes,
piano and harp: DX7 voices of their own in `snd_fm.h`, from `make_volcafm.py`), with drive, vibrato and tremolo.
Its page (`own/gen1jv.csv`, both instruments): the program; cutoff, resonance, attack and release as offsets from
64; the mod wheel (vibrato, an organ's rotary fast from 64); pan, expression, volume; the hold pedal and RPN 0's bend
range work too. **Program follows the style** as on the FM: each part takes the JV part the suggestions name for
the GEN-1 part it plays (chords, Marble, arp, lead). Also: a built-in instrument not in use no longer sends its
page's values to its channel (its channel can be a unit's), and one taken into use while the phone's audio is
already open gets them then (before 0.14.0 only when the audio opened). `snd_test`: every program sounds and ends,
two parts with their own programs, in tune, the bend range, sixteen voices, the hold pedal, the pages' program names
the same as the engine's, the same every time; the engine playing Dilla, G-funk, Bomb Squad, Prince NPG and
Detroit chords and Marble on it. `wav` writes `gen1-jv-programs.wav`.

**0.13.0** (2026-12-20, standalone round 5, part 1, moved forward by Grumo; with MPC plugin 0.7.11): **a built-in
FM**, *GEN-1 FM (built in)*, channel 6 (the last spare one), in the Volca FM's place (`DV_VOLCAFM`: notes 24-96,
the chords cut to three notes, the core's flourishes on the mod wheel). A six-operator FM synth playing DX7 voices,
after Music Synthesizer for Android's model of the DX7 (as Dexed uses it): the 32 algorithms, feedback, the
operators' envelopes with rate and level scaling, velocity, ratio and fixed frequencies, detune, the pitch envelope
and the LFO (six waves, delay, pitch and amplitude depth). Its programs are **the GEN-1 Styles bank**, the 32 voices
on Grumo's Volca FM: `tools/volcafm/make_volcafm.py` holds that bank's builder unchanged and writes both the bank
(`gen1_styles_volcafm.syx`, now in the repository) and `app/snd_fm.h`; `check.sh` fails if either is stale. Program
change 0-31 picks one, as on the Volca. Its page (`own/gen1fm.csv`): the program by name; the Volca's controllers:
transpose (CC 40), the modulators' and carriers' attack and decay (42-45; 64 the program's own, higher slower or
longer), the algorithm (48), LFO rate (46) and pitch depth (47), the last three replacing the program's until
another program is chosen; the mod wheel (CC 1) adds vibrato, as the pajen firmware's default; volume 7. Six voices
(the Volca has three; the rest let notes ring on as they fall), a seventh note taking the quietest one let go.
**Program follows the style** (on its page, on by default): with a style change (at its bar line when changes wait
for one), after a preset slot, and when it is picked for a part, the FM takes the Volca FM program the style guide
names for the part it plays (`sounds.tsv` "#n", now also a table in `sound_data.h`; the core's `eng_style_prog`),
or keeps its own where the guide names none. `snd_test`: all 32 programs sound and end, operators in tune (ratio,
fixed, transposed), velocity, six voices, program change and the algorithm knob, the same every time; the engine
playing G-funk and Detroit arps and new jack swing and electro chords on it with their programs.

**0.12.0** (2026-12-20, standalone round 4, a scheduled run; with MPC plugin 0.7.10): **a built-in lead**, *GEN-1
lead (built in)*, channel 5, in the Korg monologue's place (`DV_MONOLOGUE`: notes 24-96, accent at velocity 122,
glide on legato, the core's filter moves on CC 43). On the monologue's own controllers (`own/gen1lead.csv`): VCO 1
square / triangle / saw with its shape (pulse width, fold, a second saw), VCO 2 noise / triangle / saw with its
octave (16' to 2'), pitch (±1 octave, fine near the middle), shape and level, ring / off / sync; a resonant 2-pole
low-pass with half key tracking; drive; one envelope (gate, A/G/D or A/D) on the cutoff, VCO 2's pitch or both;
an LFO (one-shot, slow, fast; square / triangle / saw) on the cutoff, the shape or the pitch; a glide time of its
own on CC 5; volume CC 7. Last-note priority (let go, back to the note still held, gliding). Its bend range is the
app's lead pitch bend range, sent to it as RPN 0 when the audio opens and when the setting changes. `snd_test`: in
tune, VCO 2's octave, the glide and last note, the three envelope types, the bend range, the same every time; the
engine playing electro, G-funk, synth-funk and Minneapolis with the whole built-in band.

**0.11.0** (2026-12-20, standalone round 3, a scheduled run while Grumo slept; with MPC plugin 0.7.9): **a built-in
bass and kick**. Two new instruments at the end of the list:
- *GEN-1 bass (built in)*, channel 14, in the MB-33's place (`DV_MB33`, so the core sends it as one: velocity above
  120 an accent, overlapping notes a slide). A 303-style voice: a saw or square (PolyBLEP), a resonant 4-pole
  ladder (zero-delay feedback, saturating) swept by its envelope, the accent louder, brighter and shorter with a
  sweep that builds over accents in a row, a 45 ms slide that keeps the envelopes going, a drive after the filter.
  Its knobs are controllers of its own, on the Control page (`own/gen1bass.csv`: Cutoff 74, Resonance 71, Env mod
  12, Decay 75, Accent 16, Drive 17, Waveform 70, Volume 7); Cutoff is the profile's filter, so the macro moves it.
- *GEN-1 kick (built in)*, channel 15, in the MBase 11's place (`DV_MBASE`): each note its pitch, on the MBase's
  controllers (`own/gen1kick.csv`: Tune the sweep 100, Pitch a fine tune of up to a semitone 101, Decay 102,
  Harmonics 103, Pulse 104, Noise 105, Attack 106, Volume 117).
- Channels 14 and 15 are spare ones, so the built-ins don't take the MB-33's or the MBase's channel.
- `snd_test`: the bass in tune, its slide (gliding, the envelope going on), accent, gate, the same every time; the
  kick's pitch from the note, its fine tune and decay; the engine playing acid techno, electro, G-funk and
  Neptunes synth-funk with the built-in drums, bass and kick (`wav` mode writes them).

**0.10.0** (Grumo, 2026-12-20, standalone round 2, with MPC plugin 0.7.8): **built-in kits and breaks**. A new
instrument at the end of the list, *GEN-1 kits (built in)*, channel 11: a sampler laid out as the Zoom ST-224, so
the core's ST-224 support drives it unchanged (pads 36-51 a kit, 52-59 the chop part's eight slices; each pad held
as the unit's would be, at the level poly pressure sets; soft snares to the ghost-snare pad). Its sounds are
Cut-A-Dor's factory library (Kid Bunka; every sound CC0, from Sonic Pi, VCSL, Karoryfer's Gogodze Phu Vol. II and
Virtuosity Drums, sources in `tools/kits/samples.tsv`): 65 hits in six kits (Dusty, Studio, Vintage, Electro, Club,
Heavy; `tools/kits/kits.tsv`) and Cut-A-Dor's 12 original breaks, in `app/src/main/assets/kits/` (1.9 MB).

- Drums page: as the drums' instrument it shows *Kit*; under Chops, *Chops play on* (the ST-224 or the built-in
  kits) and, on the kits, *Break*. The kits play a break's slices at the song's tempo (the tempo goes to them as to
  the ST-224, CC 14 / 15; the pitch moves with it), and say which chop length plays a 2-, 4- or 8-bar break straight.
- **Your own breaks**: Rig → Built-in sounds → *Choose the breaks folder* (Android's folder picker; the app keeps
  the permission and reads the files where they are, copying nothing). Up to 32 WAVs, by name, any rate, mono or
  stereo, 8- to 32-bit or float; the tempo from a number in the name ("amen_175"), else from the sound (0.22.0). The
  commercial breaks (CHOPPAH's classics) and Cyberworm's Amens (edits of the Winstons' record) go here: they are
  not in the app or the repository.
- `app/snd.c`: the sampler (24 pad voices, linear interpolation, a 1 ms fade in and 3 ms out so a slice doesn't
  click), a WAV decoder (PCM 8/16/24/32-bit, float 32/64, any channels to mono, WAVE_FORMAT_EXTENSIBLE; bounds
  checked, fuzzed in the test), sample slots the loader fills off the audio thread; a sound replaced while it plays
  is stopped at the next block and freed once the engine's epoch has moved by two (`gen1_audio.c`).
- `tools/kits/make_kits.py` writes `app/snd_kits.h` from `samples.tsv` and `kits.tsv` and checks every file against
  its line (`check.sh`). `Sounds.kt` loads the sounds and the folder; `snd_test` checks every kit's pads, levels,
  the gate, slices at the tempo, replacing, the decoder, and the engine playing the ST-224's part with chops.

**0.9.2** (Grumo, 2026-12-20): four more sounds in the built-in drums. **A high tom and a high conga** of the kit's
own, on notes 48 and 49: a fourth above the tom and a fifth above the conga (in key wherever the style tunes them),
on the same tune, decay and pan controllers (the pan sets the pair a little apart). **The Simmons lanes' sounds**
on notes 0 and 1, as the SDS-200 on the MPC: a zap tom bent down from 1.2 kHz to 110 Hz, and a noisy snare. The core
gives each instrument its lane notes (`eng_inst_lane`: the Tanzbär's, but 48 / 49 for the high tom and conga of the
built-in drums); changing the drums' instrument moves the lanes still on the old one's notes to the new one's, and
the Drums page's reset button gives the drums' instrument's ("Reset lane notes to the built-in drums'"). Set before
0.9.2 with the built-in drums already chosen: press that button once.

**0.9.1** (Grumo, 2026-12-20: "the closed hats are playing a woodblock / rimshot-like sound"): the built-in hats
hold full level for a fifth of their length (3 to 10 ms) before falling to -40 dB at the measured length (a plain
exponential put nearly all of a short closed hat into its first few ms: a tick), their filters lower (band-pass
8 kHz, high-pass 6 kHz, from 10 and 7.5: two thirds of the energy was above 10 kHz, where a phone speaker gives
little), and louder in the mix. Nothing else changes.

**0.9.0** (Grumo, 2026-12-20, with MPC plugin 0.7.7): **built-in drums**, the first of the standalone app's sounds.
A new instrument at the end of the list, *GEN-1 drums (built in)*, channel 10: choose it as the drums' instrument
(Parts) and the drums play on the phone (speaker, headphones or a USB audio interface) instead of going to MIDI out.
It is an analogue drum machine on the Tanzbär Lite's notes and controllers, modelled on the 808 and 909 circuits (a
swept sine kick with a click, two tuned bodies and noise for the snare, six square waves through band-passes for the
hats, cymbal and cowbell, noise bursts for the clap, sine toms, conga and claves), with its tunings and lengths taken
from the curves measured from Grumo's Tanzbär (`tools/tanzbar/measured.tsv`, written by `make_tanz.py` into
`app/snd_tanz.h`): the core treats it as a Tanzbär (`DV_TANZBAR`), so the styles' sounds, the key tunings, sound
locks, the Tanzbär section's knobs and the melodic cowbell work on it unchanged. Control page: its Volume (CC 7).
Rig → Built-in sounds says whether the phone's audio is open, at what rate and buffer, and how far behind MIDI out it
plays. How it works:

- `app/snd.c` / `snd.h` (portable C, float, no allocation, no locks): the kits, and a queue the output sink fills
  with each message and its time; the audio callback places each one on its frame. A channel a built-in instrument
  uses (one a part, the keys or the sequencer plays) is taken by its kit: what goes on it plays on the phone and no
  longer goes to MIDI out (`instruments.tsv`'s new `out` line; `II_OUT` in the core's list; `Instrument.out`).
- `android/app/src/main/cpp/gen1_audio.c` (its timing in `gen1_align.h`): an AAudio stream (low latency, or through the
  system's mixer with Screen recording on, 0.28.0; float, stereo), opened while a built-in
  instrument is in use and opened again if the device goes (headphones pulled, a USB card unplugged); a burst more
  of buffer after an underrun. If the phone's audio path is slower than the engine's 30 ms look-ahead (Bluetooth,
  some USB cards), every timed note is delayed by the same amount, so the timing stays steady: Rig shows it.
- `host-test/snd_test.c` (in `run.sh`): each voice sounds, stays in range and ends; every measured tune point plays
  its note within 2 %; the kick's length follows its decay as measured; renders are the same every time; the queue
  (a timed note on its frame, now-messages at once, late ones counted, stale notes dropped, full queue); the
  routing, the hats' choke, all notes off; then the engine playing seven styles into the kit.
  `build/snd_test wav DIR` writes them (and every voice alone) as WAV files to listen to.
- Goldens unchanged. On the MPC plugin the new instrument sends the Tanzbär's MIDI on channel 10 for now.

**0.8.0** (Grumo, 2026-12-19, with MPC plugin 0.7.4): **the cowbell on a channel of its own**, for another synth or
an MPC program. Drums page, under the Simmons channel: "Cowbell channel" (the drums', as before, or 1-16) and, when
set, "Cowbell octave". There the cowbell leaves the Tanzbär (no hit, no retune CCs) and plays pitched notes: the line
(Cowbell pitch Melodic, or a bell style's own line) or else the key's root, from C3 (60) in octave 0, folded into one
octave as on the Tanzbär. In the core (`F_COWB_CHAN`, `F_COWB_OCT`; `cowb_notes()` last in the drums' pass), so the
plugin does the same; both are saved with "rig" presets. Defaults change nothing (goldens unchanged).

**0.7.9** (round 54, with MPC plugin 0.7.1): **suggested sounds for every instrument**. The style guide's "Sounds per
part" tab (an instrument and a sound for each style's drums, bass and melodic kick, chords, lead, and arp / Marble,
with the Monologue and Volca FM programs of the GEN-1 Styles banks, and a note where a part goes to two synths or a
sound is played by hand) is now data in the repository (`android/tools/sounds/sounds.tsv`, generated into the core's
`sound_data.h` by `make_sounds.py`, checked by `tools/check.sh`). On Play, "Suggested sounds" under the style opens
to a line per part that is on. Punk-funk, Acid techno and Classic disco came after the guide; their rows are written
from the styles themselves. Nothing is sent: these are starting points to tune by ear.

**0.7.8** (Grumo's choices of 2026-12-10, with MPC plugin 0.7.0):

- **Hold fill plays** (Play, under Hold fill): *At the bar's end* (as before), *Now* (the style's fill from the next
  beat, the whole bar while held) or *Roll* (a snare roll from the next sixteenth, one hit a sixteenth, then two,
  three and four, louder as it goes; the pattern stops while held). Let go: the groove at once. A new setting at the
  end (`F_FILL_TYPE`); where the hold began is kept in the core with it.
- **Drum density above 64** (Style mode) adds hits the style doesn't write: sixteenth hats in its gaps, ghost snares
  off the beat, kick pickups before its kicks, more toward 127. 64 and below as before, so the goldens stand.
  Cut-A-Dor's styles keep their own density.
- **A velocity offset per part on the JV-1010** (Rig, under the JV-1010's suggestions: a slider for each part that
  plays either JV-1010 instrument), -64..+63, only while the part plays the JV-1010 (`F_JV_VEL0`..).

**0.5.3** (full Grids controls, density per lane group, Ghosts):

- **Density per lane group** (Drums): kick, snare / clap / rim, and percussion and hats, each on top of Density, in
  every drum mode (Cut-A-Dor's fixed patterns can only get thinner). In Grids mode they are the module's BD / SD / HH
  fill. The bass and melodic kick follow the kick that plays.
- **Ghosts** (Drums): soft snares, now and then the rim, in the sixteenths the pattern leaves empty and not next to a
  kick or snare; 0 is off.
- **Grids, the module's controls**: an accent level per voice, Euclidean mode (a length of 1–32 per voice, the fills
  setting the hits, the loop's first step accented), its own swing, half / normal / double clock, the open-hat
  switch, and Reset (the pattern from step 1 at the next bar).
- Nothing changes until you move one of them: every default plays as before.

**0.5.2** (batch [E]):

- **Three styles** (89 in all): Punk-funk (a stiff kit under cowbell and conga, the bass riff held for 8 bars,
  thin scratchy stabs), Acid techno (a hard four on the floor and a 303 line held for 8 bars so your hands on the
  MB-33 make the changes; the cutoff drifts over 4 bars on a bass synth with a filter CC, the Monologue or the Hades)
  and Classic disco (a swung four on the floor, off-beat open hats, chicken-scratch on i9–iv9, the harp run as the
  strings going up at each phrase).

**0.5.1** (sound locks, Cumbia's bass):

- **Sound locks** (Play → Groove, off by default): with the drums on the Tanzbär, single hits get their own sound,
  sent as timestamped CCs just before the hit and set back before the next one: the 808 boom on the bar's last kick
  (Memphis, Miami bass, Jersey club), looser ghost snares (Dilla, Native Tongues, Broken beat), the open hat choked in
  fill bars (French touch, Italo disco), the clap's decay a little different each bar (Miami bass, Jersey club,
  Chicago jack, Ballroom / vogue). They follow the style's sound and your Control-page offsets.
- **Cumbia's bass** as designed: the root on 1, a pickup on the "and" of 2, the fifth on 3 (a new bass mode,
  "Cumbia", free of the kick). Cumbia's preview and fingerprints change on purpose; nothing else does.

**0.5.0** (the portable core; nothing should sound different):

- **The engine is ready for other homes** (an MPC plugin or a VST later). Everything that decides what is sent now
  lives in the portable C core: the Tanzbär's sound per style and key (the key fallback, Kick tune, the Control
  page's offsets, the cowbell's line decay) and "Picking a style moves the tempo". The app only sends what the core
  returns, from the screen's side as before.
- **Host-driven render**: one entry point, "the events for these subticks at this song position", as a plugin host
  drives it; a jump lands on the next sixteenth. The app's own clock now plays through the same code, and a test
  checks the two give identical output, jumps included.
- The Tanzbär profile and the JV-1010 hints are generated as C headers (`tanz_data.h`, `jv_data.h`); `TanzData.kt`
  is gone. The cowbell's tune table is set by the engine itself, so a full reset to defaults no longer loses it.

**0.4.5** (batch [B], part 2, and Latin freestyle; every planned style is now built):

- **Four styles** (86 in all): Tribal guarachero (conga rolls and the 2-3 clave over a steady four on the floor),
  Detroit ghettotech (straight and fast with the 808 cowbell), Cumbia (the güira scrape on the closed hat, the bass on
  1 and 3, accordion off-beats in i–iv–V7) and Latin freestyle (the syncopated kick, synth-brass stabs, a sad lead
  over a 16th arp).
- **Latin freestyle's Simmons**: with the Simmons in the drum set, the zap plays every other bar and the noise pad in
  bar 4 of every 4; the fills of it and Detroit ghettotech end on a zap.

**0.4.4** (batch [B], part 1):

- **Four styles** (82 in all): Ballroom / vogue (the Ha-dance clap and off-beat crashes), Jersey club, Gqom (no kick
  on the 1, no hats, the low tom and congas carry it over a minor drone) and Kuduro (four on the floor, frantic toms,
  off-beat cowbell, a rave riff).
- **Jersey club's bounce**: the bar's last three kicks play as 8th-note triplets. The bass locked to the kick keeps
  the straight steps. (Until 0.18.0: straight sixteenths since.)

**0.4.3** (batch [A], part 2):

- **Four IDM styles** (78 in all): Aphex acid-electro (a 303 line whose cutoff drifts over 8 bars), Boards of Canada
  haze, Autechre machine funk, Warp ambient techno (the arp in 16ths).
- **Warble** (Boards of Canada): the chords' and lead's pitch drifts up to 25 cents like worn tape, slowly and never
  quite the same twice. Leaving the style centres the pitch bend again.
- **Drift** (Autechre, Style drum mode): the drums play the Grids map at a position that glides somewhere new every
  8 bars, so the groove keeps morphing and never comes back; the bass follows the drifting kick. Your own Grids
  settings are left as they are.

**0.4.2** (batch [A], part 1):

- **Four styles** (74 in all): Grime, Drum and bass (hidden in the Tanzbär picker), Chicago jack, Ghetto house / juke.
- **Grime's sections**: every 16 bars split in two halves; the first plays the square-wave bass and stabs with the
  drums, the second drops them for the lead, and each half ends on a kick-and-clap stop.
- **Drum and bass's Reese**: the bass synth's filter sweeps slowly over two bars (the wobble's slow rate).

**0.4.1** (Tanzbär knobs as offsets):

- With "Tanzbär sound follows the style and key" on, the Control page's Tanzbär knobs that a style sets (kick decay
  and tone; snare tone, noise and decay; clap filter, decay and attack; tom, conga, cowbell and clave decays; cymbal
  tone and decay; hat decays) become **offsets on every style's value**: turn the cowbell's decay up once and it rings
  longer on every style. The knob shows the value sent, with the offset in brackets, e.g. "52 (+21)".
- Tunings have no offset, so the drums stay in key. "Back to the style's sound (offsets to 0)" under the knobs clears
  them. With the follow switch off the knobs are plain values, as before (the offsets are kept for later).

**0.4.0** (Caribbean and world; the original style plan done):

- **Five styles** (70 in all), all suiting the Tanzbär: Dancehall (snare on 2 and 4, an off-beat organ skank, a
  reggae bass riff), Reggaeton classic (four on the floor under the dembow snare), Reggaeton modern (kick on 1 and 3,
  a soft dembow, a sliding 808), Afrobeat (clave and cowbell against each other, congas, a 16th arp ostinato) and
  Baile funk (the tamborzão on kick, tom and conga, no hats).
- Every style of the 2026-11-15 plan is now built, apart from those moved into batches [A] and [B].

**0.3.9** (IDM):

- **Braindance** (Rephlex; 65 styles in all) with **polymeter**: the kick and snare keep a 16-step bar while the closed
  hat, tom and claves each loop at their own length (the seed picks it: hat 10–14 steps, tom 9–11, claves 5–7), so
  the groove keeps shifting and comes back together at the start of every phrase. Style drum mode only.

**0.3.8** (the UK bass batch):

- **Three styles** (64 in all): Jungle (hidden in the Tanzbär picker), UK garage 2-step and Dubstep.
- **Break edits** in Jungle: in every bar but a phrase's first, one or two beats of the break are replaced by another
  beat of the bar, by a rising snare roll, or by the beat played backwards.
- **The wobble** in Dubstep: the bass part's cutoff (its synth's filter CC, 74 if it has none) rides an LFO whose rate
  changes bar by bar (quarter, 8th, 8th triplet, 16th). Leaving the style puts the filter back.

**0.3.7** (the house and techno batch, and the JV-1010 part suggestions):

- **Two styles** (61 in all): French touch and Dub techno.
- **The filter sweep** in both: the chord part's cutoff (CC 74, or the chord instrument's own filter CC) closes and
  opens again over 16 bars, darkest at the phrase boundary. Dub techno's is narrower and wanders a little bar to bar.
  Leaving the style opens the filter back to its resting value.
- **JV-1010 part suggestions** (see below).

## Getting the app

On GitHub: **Actions → Android APK → Run workflow** (branch `android`), then open the run and download the
artifact `gen1-debug-apk`. It is a zip with `app-debug.apk` in it. Open the APK on the phone and allow installing
from that source when Android asks. Needs Android 10 or newer.

From 0.2.0 every build is signed with the same debug key (`android/debug.keystore`), so a new APK installs over the
last and keeps its settings. Builds before 0.2.0 were each signed differently: **uninstall the old app once** before
installing 0.2.0 (its settings go with it; the channels now default to the real ones).

## JV-1010 part suggestions

The JV-1010 can hold a 15-part performance, **"GEN-1 Keys" in USER:01** (Rhodes, Wurlitzer, clavinets, organs,
Mellotrons, a lead, brass, an orchestra hit, a harp and a house chord, mostly from the SR-JV80-08 board). Part *n*
listens on channel *n*; part 10 (rhythm) is off. For every style the app suggests which part suits its chords,
Marble, arp and lead:

- **Play**: a line under the style name, e.g. `JV  chords 1 Jazz Rhodes · Marble 3 Grungy Wurly`, only for the
  parts that are on. The arp and lead belong to the Volca FM and the Monologue, so theirs read "try JV 15 Harp".
- **Style picker**: each style shows its chords part as a tag ("JV 1"), so styles can be browsed by sound.
- **Every instrument** (0.7.9): "Suggested sounds" on Play, from `android/tools/sounds/sounds.tsv`: the instrument
  and sound for each part, Monologue and Volca FM program numbers included.
- **Rig → Settings**: "Show JV-1010 part suggestions" (on by default).

These are suggestions only: the app keeps sending each part on its own channel, and you pick the JV part on the
MPC track's output channel. Nothing is sent to the JV by the app.

**Loading the performance** (once): put the JV-1010 in Performance mode, then send
`android/tools/jv1010/jv1010_user01.syx` to its MIDI IN from a computer with a SysEx tool (SysEx Librarian on a Mac,
MIDI-OX on Windows) through a USB-MIDI interface. It writes USER:01. To call it up: Bank Select 80/0 and Program
Change 1 on the Performance Control Channel. If the expansion board's sounds come up wrong, the board's group ID in
`make_jv.py` (8, assumed) is the one value to change.

The sounds and suggestions live in `android/tools/jv1010/` (`perf.tsv`, `hints.tsv`); `make_jv.py` writes both
`JvData.kt` and the `.syx` from them, so the app and the JV always agree. Change a sound in both tables together.

## Wiring

A class-compliant USB MIDI interface on the phone's USB-C port (through an OTG adapter if the interface has USB-A).

```
phone ── USB ── interface OUT ── splitter ─┬─ Tanzbär Lite   (channel 4)
                                           ├─ MB-33, Hades, Monologue, JV-1010, Volca FM, MBase 11 ...
                                           └─ MPC MIDI IN    (only if the MPC should record what the phone plays)
MPC MIDI OUT ── interface IN                (only for Follow MPC)
```

Everything shares one cable, so each instrument must listen on its own channel; set the same numbers on the
instruments and on the Rig page. A splitter only copies: if an instrument already gets the MPC's MIDI on its input,
it needs a merger to get the phone's too, or the phone's notes can go through the MPC (phone into the MPC's MIDI IN,
a MPC track per instrument, as with the FM-1).

## First run

1. **Rig**: pick the interface under *Notes and clock go out through* (one USB interface is picked for you). Pick the
   same one under *The MPC's clock comes in through* if you will follow the MPC.
2. **Rig → Instruments**: each instrument's channel. **Test** plays a short note on it. The defaults are the rig's:
   Volca FM 2, Monologue 3, Tanzbär Lite 4, MBase 11 8, Hades 9, MB-33 12, JV-1010 13 (first part) and 7 (second).
3. **Play → Clock**: *Follow MPC* (starts and stops with the MPC, or with Play here) or *Internal* (the phone keeps
   time; *Send clock* also sends it out).
4. **Parts**: switch parts on, give each its instrument. **Play** to start.

## Timing

Each message is sent with the time it should sound, so the phone's MIDI service releases it on time even when the
app's thread wakes late (the internal clock is made 30 ms ahead). Following the MPC, a note is as steady as the MPC's
clock reaching the phone over USB; the three subticks between two clock ticks are spread over the last tick's length.
A foreground service (the GEN-1 notification) keeps the app and the processor running with the screen off or
another app in front; *Keep the screen on* (Rig → Settings) is on by default all the same.

The built-in sounds (0.9.0) use the same stamps: the audio callback works out when each block will be heard (the
stream's timestamp) and places every note on its frame. When the phone's audio path is longer than the 30 ms
look-ahead, all timed notes are delayed by the same amount instead of some being late (Rig → Built-in sounds shows
the delay); keys, pads and sliders play at once. Wired headphones or a USB audio interface are best; Bluetooth adds
a delay of a few hundred milliseconds that the app can't remove.

Plugged straight into the MPC (the phone as a USB MIDI device), Android must be told *Use USB for: MIDI*, and it
forgets after a replug or a lock: the app shows a red line when the cable is in but not in MIDI mode.

## Building and testing

- CI (`.github/workflows/android.yml`) runs the engine's host test and the golden check, writes the preview MIDI
  files (artifact `gen1-preview-midi`), prints the generators' size for a microcontroller, runs
  `android/tools/check.sh`, then Gradle (artifact `gen1-debug-apk`).
- `sh android/host-test/run.sh` builds the engine with a virtual clock and checks the clock spacing, transport,
  channels, arpeggiator, sequencer, the settings' ranges, and that a part played alone is the part played in the
  band, event for event; then `render golden` compares every style under every drum mode (seed 1234, four bars at
  120 BPM, all parts on) with the fingerprints in `host-test/golden.txt`. When a style is changed on purpose:
  `android/host-test/build/render golden --update`, and say so in the commit.
- `render preview DIR`: one MIDI file per style (eight bars at the middle of its tempo range, one track per part,
  on the default channels: Tanzbär 4, JV-1010 13 and 7, Volca FM 2, MB-33 12, Monologue 3, MBase 11 8), to
  audition on the MPC before installing an APK. `render dump STYLE MODE` prints every message, for diffs.
- `sh android/tools/gen_size.sh`: Flash and RAM of `app/gen.c` compiled for a 32-bit microcontroller (Cortex-M3;
  the FM-1's JieLi chip needs the firmware builder's toolchain, so this is an estimate; RAM carries over closely).
- Versions are tagged in git (`v0.2.1`, `v0.2.2`, `v0.3.0`, … `v0.9.0`, then `app-v0.9.0`, `app-v0.9.1`, …: the
  original CTL-1 firmware's repository already has `v0.9.1`, `v0.9.2` and `v1.0`-`v1.0.3`; the CI `tag` job makes
  them, with the `TAG_TOKEN` repository secret): CI artifacts expire after 90 days. The build ID (version and
  commit) is on the launch screen and in Rig → About.
- `android/tools/gen_fields.sh` rewrites `Fields.kt` after `gen1_engine.h` changes.
- `python3 android/tools/tanzbar/make_tanz.py` rewrites `TanzData.kt` (the Tanzbär profile) after its `.tsv` files
  change; `android/tools/check.sh` fails if it is stale.
- `python3 android/tools/jv1010/make_jv.py` rewrites `JvData.kt` and `jv1010_user01.syx` after `perf.tsv` or
  `hints.tsv` change; it refuses a style without a `hints.tsv` row, and `android/tools/check.sh` fails if either
  output is stale.
- Style drums are written as grids (`app/styles/*.grid`: `X` accent, `x` hit, `o` ghost, `r` a hit ratchets may
  double, `.` rest); `python3 app/styles/make_grids.py` turns them into `app/style_grids.h` (committed;
  `android/tools/check.sh` fails if it is stale).

## Licence and credits

The app as a whole is under **GPL-3.0-only**: `app/gen_cad.h` is the drum pattern generator of
[Cut-A-Dor](https://github.com/kidbee85-beep/cut-a-dor-release) by Kid Bunka (GPL-3.0-only), without its sounds and
effects. The rest of the generators (`app/gen.c`) and of the app is GPL-3.0-or-later. Credits (also in Rig → About):

- **CTL-1** by Charles Vestal (MPL-2.0): the clock, arpeggiator and four-track sequencer in `gen1_engine.c`, ported
  from CTL-1's `engine.c`.
- **Cut-A-Dor** by Kid Bunka (GPL-3.0-only): the drum pattern generator (`app/gen_cad.h`).
- **Mutable Instruments**: the Grids drum maps by Emilie Gillet (GPL-3.0-or-later), by way of Hortator's C port
  (`app/grids_tables.h`); the Marble part follows Marbles' random generators
  (Bias, Shape, Steps, Déjà vu, the rhythm models; MIT licence, Emilie Gillet), written anew in `app/gen.c` from
  0.5.4.
- **Music Synthesizer for Android** (Google Inc., Apache-2.0): the built-in FM (from 0.13.0) follows its model of
  the DX7 (the algorithms' routing, the envelopes, the output level, velocity, key scaling, pitch envelope and LFO
  tables), written anew in `app/snd.c`; the licence text ships in the APK under `assets/licenses/`.
- **Freeverb** by Jezar at Dreampoint (public domain): the built-in sounds' reverb (from 0.16.0) follows its design
  (the comb and all-pass lengths, the damping, the room size), written anew in `app/snd.c`.
- **VS Chamber Orchestra: Community Edition** by Sam Gossner and Simon Dalzell (CC0 1.0,
  https://github.com/sgossner/VSCO-2-CE): the players in the built-in JV's orchestra hit (from 0.24.0), put together by
  `tools/kits/make_orch.py`, and in its flute, pizzicato and horns (from 0.32.0, `tools/kits/make_leads.py`).
- **Versilian Community Sample Library** by Sam Gossner and contributors (CC0 1.0, https://github.com/sgossner/VCSL): the
  ocarina in the built-in JV's pan flute, the harmonica in its accordion, the tenor saxophone in its horns and the glockenspiel in
  its toy bells (from 0.32.0, `tools/kits/make_leads.py`).
- **MIDI Guide** (https://midi.guide, Pencil Research and contributors, CC BY-SA 4.0): the controller maps of the
  Tanzbär Lite, MBase 11, Hades, Monologue, JV-1010 and Volca FM, copied unchanged in
  `tools/profiles/midiguide/` (with the licence) and turned into the instrument profiles from 0.5.7.
- **Fonts** (from 0.7.0, SIL Open Font License 1.1, unchanged, in `app/src/main/res/font/`; the licence texts ship
  in the APK under `assets/licenses/`): **Barlow Condensed** (Copyright 2017 The Barlow Project Authors,
  https://github.com/jpt/barlow) for labels and **Share Tech Mono** (Copyright 2012 Carrois Type Design, Ralph du
  Carrois, Reserved Font Name "Share") for the displays.
- **The look** (from 0.7.0): our own design after mock-up V4 (panels, LEDs, LCD and the 7-segment tempo are drawn in
  code); no third-party artwork.
