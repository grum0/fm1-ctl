GEN-1 PORT TEST - MPC plugin test build (work-order items 10.1 to 10.4)
========================================================================

What it is
----------
An instrument plugin for the MPC Live II (MPC OS 3.10.1 or later). It plays GEN-1, the app's
generator, from the MPC's transport (play, stop, loop, position) out of its own MIDI ports;
MPC tracks pick those ports as MIDI input and send them to your gear. It also has a fixed
four-part test pattern (Source = Test) and tools for the timing (10.2) and CV (10.3) tests.
Unofficial route (from Open MPC): an MPC OS update can break it.

Use 0.4.1 or later for GEN-1: 0.3.0 and 0.4.0 sent every GEN-1 part on channel 1 (the ST-224).

The test goes in parts, in this order: T (test pattern: do the ports work at all?), G (GEN-1 itself),
timing, and CV (optional). T, G and the timing passed on 2026-12-08 (0.5.2-0.5.4), so now go straight
from "Set up" to part S: what came since (touchscreen pages, pads, sounds, the pattern grid). Note where
something stops working.

Before you start
----------------
1. Back up your projects. Preferences > Info: the OS must be 3.10.1 or later.
2. A plugin runs inside the MPC app: if it crashes, the MPC goes down and unsaved work is lost.
   Power off, remove the stick, restart. Use a new, empty project only. Don't turn on developer mode.

Install
-------
1. Copy the "VST2 Plugins" folder from this zip to the root of a USB stick or SD card.
   (Already have one there? Put the "grumo - VST - GEN-1 Port Test" folder inside it.)
2. On the MPC: Preferences > Enhancements (Beta): turn on Enable Enhancements and
   External Plugin Support. Restart the MPC with the stick in.

Set up (new empty project, saved as "gen1 port test")
------------------------------------------------------
1. Add a plugin track, load "GEN-1 Port Test" from External Plugins. ONE copy only.
   Leave that track's MIDI output unset. Its bank A pads control GEN-1 (part G, step G8, and the
   table under "Pads"); in part T they do nothing.
2. Preferences > MIDI / Sync, input ports: find the plugin's ports ("GEN-1 Test All",
   "GEN-1 Test A".."D"). Turn on Track for "GEN-1 Test All" only. Leave Global, Control and
   Sync off. Output ports: Track on for MPC A (and B, USB if used).
3. One MIDI track per instrument, all with MIDI input "GEN-1 Test All", output MPC A, the same
   channel in and out:
     Tanzbaer Lite   channel 4        (drums)
     MB-33           channel 12       (bass)
     JV-1010         channel 13       (chords)
     Monologue       channel 3        (lead)
   With Band = All 7 (part G), three more: Volca FM channel 2 (arp), MBase 11 channel 8
   (melodic kick), JV-1010 part 2 channel 7 (Marble).
   Monitor Merge on each: the plugin's notes and what the track has recorded both play, whichever
   track is selected (In plays only the input, Auto only the selected track). Start with the
   Tanzbaer track alone, then add the rest.
4. On the plugin page set Source = Test for part T (it starts on GEN-1).

Part S: what's new since 0.5.4 (test this next)
-----------------------------------------------
The plugin now brings its own pages (the "Plugin Skins" folder in its folder). On the plugin's screen the
function keys show PLAY, STYLE, PARTS, DRUMS / GRID, SETUP and TANZBAER / SOUNDS instead of the plain list of
parameters (a second page on a key: press the key again).
  PLAY   Source and Scale buttons, Key and Seed knobs; Swing, Feel, Mutate, Fill every, Space knobs;
         Changes buttons; the four densities as coloured bars; HOLD FILL, DROP, PANIC; Macro and Macro to
  STYLE  a genre's button, then that genre's styles as tiles (genre first, then style)
  PARTS  each part on / off (LED buttons in the part's colour), its instrument and channel knobs; Band
  DRUMS  drum mode tiles; Grids X, Y, Chaos and Ghosts knobs; the drums' density and the kick / snare /
         percussion offsets as bars; Drum set; the Simmons' channel and notes; Fill every
  GRID   (DRUMS pressed again) the pattern grid: a lane's button, then 16 On buttons (the step always
         plays) and 16 Out buttons (it never plays). Q-Links: On 1-16
  SETUP  Routing, Timing, Delay, Blip; Status; Source, Report, CV out; the test pattern, its parts and
         channels; Pads from
  TANZBAER the Tanzbaer's 16 knobs as offsets on the style's sound (0 = the style's own)
  SOUNDS (TANZBAER pressed again) pick an instrument: its controls appear with their names, as on the
         app's Control page (the Monologue's 22, the JV-1010's 24...)
Knobs and bars: drag up and down, or double-tap for the big knob.
0.6.7, after your first look at 0.6.6: the pages fill the screen (the MPC's Q-Link list covers the right side
only while it shows); the Q-Links follow the page, four at a time: tapping a control gives the four Q-Links
its group (below), and the Q-Link button steps through a page's groups; TANZBAER's knobs and everything on
SOUNDS take a touch (a picture of their names lay over them and took it); a held pad lights what it does.
0.6.8, after your look at 0.6.7: each page tells the MPC where its Q-Link groups are (a rectangle per group,
as Akai's own skins do; 0.6.7 had none, the one difference left from every skin known to work), so the MPC
should outline the group the Q-Links drive; HOLD FILL and DROP: hold = on while held, a quick tap = on
until the next tap (0.6.7 lit them but the plugin never saw the press); a short tap on PANIC always counts;
the bank A pad that does the same is written on each button and knob (A01..A15); TANZBAER's and SOUNDS'
names sit under the values instead of on them.
Q-Link groups (four each, in Q-Link order):
  PLAY     Swing Feel Mutate Fill-every | the four densities | Key Seed Source Scale |
           Space Changes Macro Macro-to
  STYLE    Genre Style
  PARTS    instruments Drums..Lead | instruments Arp Kick Marble | channels Drums..Lead |
           channels Arp Kick Marble, Band
  DRUMS    Grids X Y Chaos Ghosts | the four density bars | Simmons channel, note 1, note 2, Fill every |
           Drum mode, Drum set, Space
  GRID     On 1-4 | On 5-8 | On 9-12 | On 13-16
  SETUP    Part A-D channels | Delay, Routing, Timing, Blip | Pads from, Pattern, Parts |
           Source, Report, CV out
  TANZBAER the knobs in fours, left to right, top row first
  SOUNDS   the shown instrument's first 16 controls in fours, the same way
  (0.6.9)  SONG     Phrase, With kick, Voicing, Make room | Spread Bias Shape Steps | Shuffle Length Rhythm Memory
           PART SET a column each: bass, chords, lead, arp (Mode, Var, Flair, Oct); drums, kick, Marble by touch
           EXTRAS   Hat straight, Flam, Ratchets, Hats | BD/SD/HH length | BD/SD/HH rotation | BD/SD/HH accent
           GEAR     MBase xpose, tune, lowest, Bend range | JV drums, bass, chords, lead | JV arp, kick, Marble |
                    Chops, Chop length, Chop ch, Rearrange (0.7.0)
Set up as above, Source = GEN-1, Band = All 7 with all seven tracks.
 S1. Load the plugin: the six function keys show PLAY .. TANZBAER, and the pages reach the screen's
     right edge. An empty page (no tabs at all) means the MPC couldn't read the skin: tell me, and delete
     "Plugin Skins" from the plugin folder meanwhile.
 S2. Open a project saved with 0.5.2-0.5.5 (your "gen1 port test"): it plays as it did, same style,
     parts, channels and Drum set. A project from 0.5.3 or earlier stays on Drum set Kit (no Simmons
     notes); new copies start on All.
 S3. PLAY: move each knob and bar, by touch and with its Q-Link. Tap Swing: the Q-Link list shows Swing,
     Feel, Mutate and Fill every (with an outline around them), and the Q-Links turn them; tap Seed: Key,
     Seed, Source and Scale. Turn a Q-Link slowly on Swing or Key: each small turn moves one step (0.6.2).
     Still empty? Three checks, in this order, and tell me what each showed:
       a) which Q-Link mode the MPC is in, and what the Q-Link list shows for GEN-1 (blank, dashes, names);
       b) a new project, GEN-1 on a new track: the same?
       c) rename "Plugin Skins" in the plugin's folder to "Plugin Skins off" and load GEN-1 again: the MPC
          shows its own pages of sliders. Do the Q-Links work there? (Rename it back after.)
     Tap Source, Scale, Changes, Macro to. HOLD FILL and DROP: hold one with a finger, it acts while held;
     tap it quickly, it stays on (lit) until you tap it again. A tap on PANIC stops every note.
 S4. STYLE: tap a genre, its styles show; tap a style, it plays. Change the style with a Q-Link: the
     tiles should follow within a moment (the plugin tells the MPC what it changed).
 S5. PARTS: turn parts off and on; tap a Band button: the LEDs follow. Turn the lead's instrument knob
     to the Volca FM: the channel knob under it jumps to 2 and the lead goes to the Volca's track.
     Turn it back to the Monologue (channel 3).
 S6. DRUMS and SETUP: each control does what its name says (the same parameters as the list). Drum
     mode Grids: Grids X and Y change the pattern, Chaos adds hits.
 S7. GRID: press DRUMS twice. Pick Snare, tap On 5 and Out 13 while playing: a snare on step 5 every
     bar, none on step 13. Tap Out 5: On 5 goes dark. Pick Kick: its own (empty) steps show; back on
     Snare, yours are still there.
 S8. TANZBAER: turn BD decay by touch: the kick gets longer or shorter, and stays so on the next style.
     Press the key again for SOUNDS: tap the Monologue, turn its filter cutoff by touch while the lead plays.
 S9. Pads (table under "Pads"): select the plugin's track, bank A. Hold A04: more variation while held.
     Press A05: a new seed (the Seed knob on PLAY follows). Press A06 / A07: the style steps down / up.
     Hold A09: the drums go quiet until you let go. Hold A08, press A10: the bass alone; let go of
     both: all back. Press A03 (Panic): every held pad lets go. While a pad is held, the page shows it
     (0.6.7): A01 lights HOLD FILL, A02 DROP, A03 PANIC, A04 turns Mutate to the top, and on PARTS a muted
     part's button goes dark (with Solo, every other part's). Let go: all as before.
S10. Save, load another project, load this one back: the pages, the grid's steps and the Monologue's
     cutoff come back as you left them.
S11. (0.6.9) The app's other settings, a page more on four keys (press the key again):
     PLAY -> SONG: Phrase, With kick (the bass), Voicing and Make room (the chords); Marble's Spread, Bias,
       Shape, Steps, Shuffle, Length, Rhythm and Memory.
     PARTS -> PART SET: each part's Mode, Variation, Flair (Marble: Chance) and Octave, as the app's Parts page.
     DRUMS -> GRID -> EXTRAS: Hats, Hat straight, Flam, Ratchets; Pocket, Sound locks, Bell line, Euclidean,
       Open hats, Grids clock; Grids' lengths and rotations (Euclidean mode) and accents.
     SETUP -> GEAR: the MBase kick's transpose, tune and lowest note, the lead's bend range; the ST-224's hit
       levels, pad hold and chops.
     Change a few while playing: each does what the same control does in the app. A project saved with
     0.6.8 or earlier loads as it was (the new ones take the settings it held).
S12. (0.7.0, with app 0.7.8) Three of your requests:
     Fill type, the three small buttons under HOLD FILL on PLAY: Bar end (as before: the style's fill at
       the bar's end), Now (the style's fill from the next beat, the whole bar while held), Roll (a snare
       roll from the next sixteenth: one hit a sixteenth, then two, three, four, louder as it goes; the rest
       of the drums stop while held). Let go: the groove comes back at once. Try each with A01 and by touch.
     Drums dens above 64 (Style drum mode): from 65 up, sixteenth hats in the gaps, ghost snares and kick
       pickups the style doesn't write, more toward 127. 64 and below as before. Cut-A-Dor's styles (Boom
       Bap, Lo-Fi ...) keep their own density.
     SETUP -> GEAR, the JV-1010 row: a velocity offset for each part, used only while that part plays a
       JV-1010 (by default the chords and Marble). Turn the chords' up or down while they play.
S13. (0.7.1) STYLE, pressed again: SUGGESTED, the style guide's sounds for the style picked: an instrument and a
     sound for the drums, bass and melodic kick, chords, lead, arp and Marble (Monologue #n and Volca FM #n are
     the GEN-1 Styles banks' programs), the tempo range, the JV-1010 parts, and a note where a part goes to two
     synths or a sound is played by hand (Dubstep, Drum and bass, Jungle). Nothing is sent.
     a. Turn Style (Q-Link, the knob, or A06 / A07): the text follows at once.
     b. Is the page slow to open, or the plugin slower to load than 0.7.0? The page has 715 small pictures
        (one per line of text per style); if so, say so and they become fewer.
Send photos of anything that looks wrong; the pages were drawn without an MPC to look at.

Part T: the test pattern (Source = Test)
----------------------------------------
Per 4/4 bar, on your rig's channels (changeable with Part A..D ch):
  Part A  ch 4   Tanzbaer Lite  kick (36) on every beat, closed hat (43) on every "and"
  Part B  ch 12  MB-33          8ths: 36 on the beat, 48 on the "and"  (no accents, no slides)
  Part C  ch 3   Monologue      60 on beats 2 and 4
  Part D  ch 13  JV-1010 pt 1   one note held 3 beats from beat 1: 60 in odd bars, 67 in even bars
Nothing on channel 1, so the ST-224 stays quiet. A quiet blip on the plugin's own audio at every
kick lets you hear its timing against the MPC.
 T1. The plugin loads; with Play you hear the blip in time with the MPC.
 T2. The five ports are listed in Preferences.
 T3. The Tanzbaer plays kick and hats from its track.
 T4. Each instrument plays only its own part (one port, split by channel on the tracks).
 T5. Stop: everything stops, no hung notes (listen to the JV's long note).
 T6. Start in the middle of a bar; loop 2 bars; jump around while playing; change the tempo
     while playing. No doubled or missing notes, nothing left hanging.
 T7. Record 2 bars on the Tanzbaer track: 8 notes per bar on the grid. Note any offset.
 T8. On the plugin page set Routing = 4 ports. In Preferences turn on Track for "GEN-1 Test A".."D",
     set each track's input to its part's port (A Tanzbaer, B MB-33, C Monologue, D JV-1010). Same
     result? Then Routing back to 1 port and the tracks back to "All".
 T9. If you have a USB-MIDI synth: send one track to it.
T10. Status on the plugin page: OK, Lost n (notes the port refused) or No ALSA (the ports could
     not be opened). It may only refresh when you reopen the page.
T11. Panic (last parameter) while playing: the notes stop, the pattern goes on.

Part G: GEN-1 (Source = GEN-1, after part T works)
--------------------------------------------------
Same tracks. Band picks the parts (Drums / + Bass / + Chords / + Lead / All 7; default up to Lead).
 G1. Play: the style sounds like the app's with the same style, key and seed (drums, bass, chords,
     lead). The Tanzbaer gets the style's sound (its kick, snare etc. change with the style).
 G2. Change Style, Key, Seed and Band while playing: the change comes in.
 G3. Stop: nothing hangs (each part's channel also gets All Notes Off). Loop 4 bars: the loop
     repeats the same bars. Start mid-song: the parts come in at the right bar.
 G4. Record a few bars on the MPC tracks: the notes sit on the grid like the test pattern's.
 G5. Change Swing, Feel, a density and Drum mode while playing: each comes in.
 G6. Changes = Next bar, then change the style while playing: the new style and the Tanzbaer's new
     sound come in together on the next bar, not before.
 G7. A melodic-cowbell style (on the page: Electro bell, Miami bell, Detroit bell, Afro bell): the
     cowbell plays a line.
 G8. Pads (0.5.3): select the plugin's track, pad bank A. Hold pad A01: the fill holds until you let
     go. Hold A02: the drums drop; let go and they come back at the next bar. Press A03: Panic,
     everything cuts, the song plays on. Nothing happens? Turn Report on, press pad A01 once, and
     look at the report's "pads:" line: it names the note pad A01 sent. Set "Pads from" (the
     plugin's last parameter) to that note; A02 and A03 must be the next two notes (the track's
     Pad Perform on Chromatic). Then map Macro to a Q-Link (the plugin's parameters are in the
     MPC's Q-Link pages); Hold fill, Drop and Panic can be Q-Links too. The rest of bank A: part S, S9.
 G9. Save the project, load another, load this one back: the plugin page and the sound come back
     as saved.
G10. The plugin's preset list (programs): each picks a style; "As saved" changes nothing. Tell me
     what the MPC shows there (names, how many).
G11. Two copies in one project (the MPC opens one project at a time): add a second plugin track
     with GEN-1 Port Test while the first plays. The second stays silent (Status: One copy only).
     Delete the first copy's track: the second takes over with its own settings
     (Status OK), and nothing hangs. Then delete the second track, add the first back or reload the
     saved project.
G12. Routing = 4 ports (ports by instrument: A drums and melodic kick, B bass, C chords and Marble,
     D lead and arp): point each track at its instrument's port instead of "All", same channel.
     Use whichever works better.
G13. Band = All 7 with the three extra tracks: arp, melodic kick and Marble play too.
G14. The report's "time spent per block" (worst): tell me the number; above a few ms the MPC may
     crackle.
G15. App presets (0.5.0, needs app 0.7.5): in the app, Rig > Preset slots, save a slot and press Export
     (or "Export all to a folder" with the stick plugged into the phone). Put the .json file in
     "GEN-1 presets" inside the plugin's folder on the stick. Reopen the project (or load the plugin
     again): the slot is in the plugin's preset list after the built-in ones, and the page shows its
     style, seed etc. as soon as you pick it. Pick it: it should sound like the
     app with that slot (style, seed, parts, densities...). Save the project, load it again: same
     sound, and the preset list shows the slot's name.

G16. Simmons (0.5.4): add a CV track for the SDS-200's trigger outs, MIDI input "GEN-1 Test All"
     (with Routing = 4 ports: "GEN-1 Test A"), channel 10, Monitor Merge. On the plugin page set
     Drum set = All and Style = Electro: a zap (pad A01) on the "and" of beat 4 in bars 1 to 3, and a
     laser answer in bar 4. Drum set = Simmons plays it alone (the Tanzbaer rests). The second lane
     (pad A02) plays in "Gated 80s" and "Freestyle". If the CV track's pads aren't notes 0 and 1,
     set Simmons 1 and Simmons 2 to its notes; another channel: Simmons ch.

Timing (10.2, after parts T and G)
-----------------------------------
Source = Test, Pattern = 16ths, Parts = All, Delay 0. On the Tanzbaer track (input ch 4), record
2 bars four times:
  a) Timing Direct     b) Timing Queue     c) Queue with a Delay you like by ear     d) Direct, same Delay
Each time, open the recorded notes in the MPC's list / step edit and note how far the notes sit off the
16th grid (in ticks: the MPC counts 960 per beat, so at 120 BPM one tick is about 0.5 ms), the earliest
and the latest. Also say which one sounds tightest against an MPC drum track playing 16ths.
For the ear test, the blip on the plugin's own audio marks where each beat was meant to be.

CV (10.3, optional, only if you want to try it; nothing here is needed for MIDI)
--------------------------------------------------------------------------------
The Live II's CV jacks are fed through an internal MPC port called "Private". The same port carries
the MPC's own panel and LED traffic.
In 0.5.2, switching CV out to Watch while the MPC played made it restart (black screen). From 0.5.3
Watch looks at the port only while the MPC is stopped and nothing at all while it plays; Ramp is
switched off (the page shows "Ramp (n/a)") until we know more. Save your project before trying.
1. Watch: STOPPED, set CV out = Watch and Report = On, wait 3 s. Play 30 s with no CV track, Stop,
   wait 3 s. Add a CV track driving jack 1 (an LFO or a long note), play 30 s, Stop, wait 3 s.
   The report then shows whether the port exists and how many bytes a second the MPC sent to it
   during each of the last four plays, and while stopped. Nothing is written to the port.
   Anything odd: Stop, set CV out = Off, and tell me.

Send back
---------
Part S: the last S step that worked, what happened at the first that didn't, photos of the pages.
Parts T and G: the OS version; the last T and G step that worked (and what happened at the first that didn't);
DIN and/or USB results; the Status text; anything odd (timing, doubled notes at the loop point, hung
notes); the timing numbers; and the file "GEN-1 report.txt" from the plugin's folder on the stick
(Report = On, the default; stop the MPC first).

Pads (bank A of the plugin's own track, from "Pads from" up)
--------------------------------------------------------------
  A13 Arp       A14 Kick        A15 Marble      A16 (none)    (muted while held)
  A09 Drums     A10 Bass        A11 Chords      A12 Lead      (muted while held)
  A05 New seed  A06 Style down  A07 Style up    A08 Solo      (A08 held: a part pad solos instead)
  A01 Hold fill A02 Drop        A03 Panic       A04 Mutate
Kick is the melodic kick (MBase 11); A16 does nothing.
Hold fill, Drop, Mutate (the most variation), Solo and the part pads act while held; New seed (0-999,
as the app's button), the style steps and Panic act on the press. Panic also lets go of every pad.
Style steps follow Changes (Now / Next bar / 4 bars). Mutes and solos are not saved.

Plugin page
-----------
  Blip       Off / Low / High: a quiet click on the plugin's own audio on every beat
  Routing    "1 port": everything on the port "All". "4 ports": the test pattern's part A on port
             "A", B on "B"...; GEN-1 by instrument: A drums and melodic kick, B bass, C chords and
             Marble, D lead and arp. The channels stay as set.
  Part A..D ch   the test pattern's channel for each part
  Parts      the test pattern: All, or one part alone (the MPC's track mute does not stop a
             plugin's ports)
  Status     OK / Lost n / No ALSA (see T10); "One copy only" for a second copy set to GEN-1
  Timing     Direct (notes leave at the start of each audio block, about 3 ms steps) or
             Queue (each note timed to its place inside the block by ALSA). Change it while stopped.
  Delay ms   0..40: sends the notes that much later, to line them up with the MPC's own tracks
  Pattern    Test (the four parts above) or 16ths (part A's kick on every 16th, for timing)
  CV out     Off / Watch / Ramp (see "CV"). Off unless you choose it. 0.5.3: Watch only reads while
             stopped; Ramp is switched off ("Ramp (n/a)" works as Watch).
  CV slot    1..8, CV level 25/50/100 %, CV time 2/4/8/16 s: the ramp's slot, height and length
             (unused while Ramp is off)
  Report     On: the plugin writes "GEN-1 report.txt" into its own folder on the stick every 2 s
             (ports, timing numbers, CV findings, what the MPC did with saving and presets)
  Source     GEN-1 (the generator, the default) or Test (the fixed pattern)
  Style, Key, Scale, Seed, Band   GEN-1's, as in the app (0.5.2: styles by a short name of 12
             characters at most, e.g. "Nep. T-click" for Neptunes Tongue-click; the report uses the full ones).
             0.5.5: Band is a shortcut that sets the seven "... on" switches below; it then shows the
             nearest choice
  Swing .. Macro   the app's Play page: Swing (Style or 50..75 %), Feel (8 = as written), Mutate,
             Drum mode, Drums / Bass / Chord / Lead dens, Fill every, Space, Changes (Now / Next bar
             / 4 bars: when a style change comes in while playing), Hold fill and Drop (On while
             held), Macro to (Velocity / Gate / Filter) and Macro
  Drums ch .. Marble ch   GEN-1's channels: drums 4, chords 13, arp 2, bass 12, lead 3, kick 8,
             Marble 7 (the app's rig); set them if you move an instrument
  Panic      On: the app's panic (all notes off, all sound off, controllers reset except the
             Tanzbaer's and the ST-224's, pitch bend centred, on every channel). Not saved.
  Drum set   (0.5.4) which drum lanes play: All (the default from 0.5.5), Kit (the Tanzbaer's
             lanes, no Simmons), Simmons (the Simmons alone), Kick, No kick
  Simmons ch (0.5.4) the Simmons lanes' channel: Drums (the drums' channel) or 1..16, 10 by default.
             With Routing = 4 ports it goes to port A with the drums.
  Simmons 1, Simmons 2   (0.5.4) the notes of the zap lane and the second Simmons lane: 0 and 1 by
             default (pads A01 and A02 of a CV track)
  Grids X, Grids Y, Chaos   (0.5.5) the Grids map position and its randomness (drum mode Grids),
             0..127, as in the app's Drums page
  Kick dens, Snare dens, Perc dens   (0.5.5) the app's per-group density offsets, -64..+63
  Ghosts     (0.5.5) soft snares in the gaps, 0..127
  Drums on .. Marble on   (0.5.5) each part on or off; a project saved before 0.5.5 keeps its parts
  Genre, Style HIP .. Style WLD   (0.5.7) the style by genre, as the app's picker: Genre shows a
             genre, its "Style ..." picker lists that genre's styles ("-" in the others). Picking one
             sets Style; Style, a program, a preset or the style pads move the pickers too
  Drums inst .. Marble inst   (0.5.7) the instrument each part plays, from the app's list (Tanzbaer,
             MBase 11, MB-33, Hades, Monologue, JV-1010, JV-1010 pt 2, Volca FM, Other, ST-224): it
             sets the part's channel to that instrument's and GEN-1 writes for it (range, accents,
             slides), as in the app. Change the channel afterwards if yours differs
  Tz BD decay .. Tz OH decay   (0.5.8) the Tanzbaer's knobs as offsets on the style's sound (-127..+127,
             0 = the style's own), as the app's Control page keeps them; tunings stay on the key. A
             change sends the Tanzbaer's sound again
  Sounds of, Sound 1 .. Sound 25   (0.5.8) an instrument's controls from the app's profiles (the
             app's Control page): pick the instrument in "Sounds of" and the slots become its
             controls (the Monologue's 22, the JV-1010's 24, the MBase's 16, the Volca FM's 11, the
             ST-224's effect page; the MB-33 and "Other" have none; the Tanzbaer uses the Tz offsets).
             A control is sent when you move it, on Start, when GEN-1 starts, after a project loads
             and after Panic, on the channel of the part that plays that instrument. Each instrument
             keeps its own values; a control you never moved is never sent. The skin will name them;
             until then the report's "sounds:" line and the app's Control page say which is which
  Grid lane, On 1 .. On 16, Out 1 .. Out 16   (0.6.2) the app's pattern grid for one drum lane
             at a time: pick the lane (Kick .. the Simmons), then On forces a step to play and Out
             keeps it silent, on every bar, whatever the style writes (a step is On, Out or neither;
             setting one clears the other). The switches show the lane picked; each lane keeps its
             own steps. Saved with the project; app presets with a grid set it. A project from
             before 0.6.2 has no steps locked
  Pads from  (0.5.3) the note of pad A01 on the plugin's track, C0 (24) by default; the 15 notes
             from it are the pads in "Pads". Any channel; other notes are ignored. The report's
             "pads:" line shows the last note the plugin heard.
The project saves the whole plugin page and every GEN-1 setting (Hold fill, Drop, Macro and Panic
excepted).

App presets (0.5.0): slots exported from the app (app 0.7.5: Rig > Preset slots > Export) go in the
folder "GEN-1 presets" inside the plugin's folder on the stick ("VST2 Plugins/grumo - VST - GEN-1 Port
Test/GEN-1 presets"). Each copy of the plugin reads the folder when it is created (0.5.1: reopen the
project or load the plugin again to see new files) and lists them after its built-in presets, sorted by
name; two with the same name get " 2", " 3".
Picking one sets what the slot holds, like the app (at the next bar line while playing); everything else
stays as it is. Its style, key, seed, parts, densities and channels show on the plugin page; parts no Band
choice plays exactly stay as the slot has them until you move Band. Seeds above 9999 play exactly but the
page shows the last four digits. Load ONE copy only: a second copy set to GEN-1 stays silent until the first one closes,
then takes over with its own settings.

Versions
--------
0.1.0 ports and test pattern; 0.2.0 timing and CV tools, report; 0.3.0 GEN-1 (wrong channel, don't
use); 0.4.0 GEN-1's settings, saving, presets (wrong channel, don't use); 0.4.1 rig channels, the
Tanzbaer's sound per style, takeover by a second copy; 0.4.2 ports by instrument, Panic, All Notes
Off at a stop; 0.4.3 saving right after a load while playing; 0.4.4 this read-me in test order;
0.4.5 crash-proofing: odd host values ignored, notes always ended on the port they went to;
0.5.0 the app's presets in the preset list; 0.5.1 presets reviewed (new files in any new copy, the
page shows a picked preset at once, same names numbered); 0.5.2 short style names on the page and in the
preset list; 0.5.3 pads A01-A03 (Hold fill, Drop, Panic) and "Pads from", CV Watch only while stopped
(it restarted the MPC while playing) and no Ramp, read-me fixes (Merge, T8, G8, G11); 0.5.4 the Simmons: Drum set, Simmons ch, Simmons 1 and 2; only the playing copy writes the report;
0.5.5 Drum set starts on All, Grids X / Y / Chaos, the three group densities, Ghosts, each part on / off
(Band sets them), for the coming touchscreen page; 0.5.6 the rest of bank A: Mutate, New seed, style
down / up, Solo, a part muted or soloed per pad; 0.5.7 Genre and a style picker per genre, an
instrument per part; 0.5.8 the Sounds page: the Tanzbaer's offsets, each instrument's controls.
0.5.9 the first touchscreen pages (PLAY, STYLE, PARTS); the page follows what the plugin changes itself;
0.6.0 DRUMS and SETUP pages, a check of the skin's bindings in the tests; 0.6.1 TANZBAER and SOUNDS pages;
0.6.2 the pattern grid as parameters (Grid lane, On and Out per step), a slow Q-Link turn moves a
short list one step (it could get stuck on the same choice); 0.6.3 the GRID page (DRUMS key, twice);
0.6.4 review: projects from 0.5.2-0.5.3 keep Drum set Kit and the Simmons on the drums' channel (0.5.5-0.6.3
switched them to All and channel 10), a re-sent value never moves a step (only a Q-Link's turn does), this
read-me's part S in test order; 0.6.5 a real-time review of the audio thread, the pads and the worker: the
instruments' controls go into a block with one move (a Start or Panic with many set cost up to 48 moves of
the whole block); 0.6.6 the instruments from the same list as the app's (nothing on the page changes);
0.6.7 from the first look at the pages on the Live II: they fill the screen, the Q-Links follow the page in
groups of four (0.5.9-0.6.6 grouped them in rows, which left the Live II's Q-Links empty) and a tap picks
a control's group, TANZBAER's knobs and SOUNDS take a touch, SOUNDS' notes aren't cut off, a held pad lights
its button; 0.6.8 a rectangle per Q-Link group on every page (the MPC's outline), each group together on the
page, HOLD FILL and DROP held or tapped on, a short PANIC tap counts, the pads' names on the page;
0.6.9 the app's other settings on four new pages (SONG, PART SET, EXTRAS, GEAR), and a grid set while Source =
Test is saved (0.6.2-0.6.8 lost it; such a project's shown lane comes back from its step buttons); 0.7.0 Fill
type (Bar end, Now, Roll), busier drums above density 64, a JV-1010 velocity offset per part; 0.7.1 the SUGGESTED
page (STYLE pressed again): the style guide's sounds for every part of the style picked.

Remove
------
Stop. Turn Track off for the plugin's ports. Delete the test tracks or the test project.
Power off, remove the stick, delete the plugin folder from it. If nothing else uses it, turn
External Plugin Support (and Enable Enhancements) off.

Licence
-------
GEN-1 Port Test, (c) 2026 grumo. GPL-3.0-only; private test build, not for sharing. From 0.3.0 it holds
GEN-1's generator, with Cut-A-Dor's drum generator (Kid Bunka, GPL-3.0-only), Grids' maps (Emilie Gillet,
GPL-3.0-or-later), parts after CTL-1 (Charles Vestal, MPL-2.0) and after Mutable Instruments' Marbles
(MIT): see the app's About for the full credits.
The ALSA-port route, the VST2 layout and the CV message format follow Open MPC's midiport.c,
MIDI timing notes and CV notes
(open-mpc/mpc-vst-plugins), MIT licence, Copyright (c) 2026 sd88me:
  Permission is hereby granted, free of charge, to any person obtaining a copy of this software
  and associated documentation files (the "Software"), to deal in the Software without
  restriction, including without limitation the rights to use, copy, modify, merge, publish,
  distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
  Software is furnished to do so, subject to the following conditions: The above copyright
  notice and this permission notice shall be included in all copies or substantial portions of
  the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
  PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
  LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
  OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
  DEALINGS IN THE SOFTWARE.
Uses alsa-lib (LGPL-2.1-or-later), the MPC's own copy.
