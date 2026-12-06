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

The test goes in four parts, in this order: T (test pattern: do the ports work at all?),
G (GEN-1 itself), timing, and CV (optional). Note where something stops working.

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
   Leave that track's MIDI output unset and don't play its pads.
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
   Monitor In on each (or arm them). Start with the Tanzbaer track alone, then add the rest.
4. On the plugin page set Source = Test for part T (it starts on GEN-1).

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
 T8. Routing = 4 ports: turn on Track for "GEN-1 Test A".."D", set each track's input to its
     part's port (A Tanzbaer, B MB-33, C Monologue, D JV-1010). Same result? Then back to 1 port.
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
 G8. Map Hold fill, Drop and Panic to pads, and Macro to a Q-Link (the plugin's parameters in the
     MPC's Q-Link / automation pages). Hold fill or Drop: hold it and the fill holds or the drums
     drop; let go and it ends. Panic: everything cuts, the song plays on.
 G9. Save the project, load another, load this one back: the plugin page and the sound come back
     as saved.
G10. The plugin's preset list (programs): each picks a style; "As saved" changes nothing. Tell me
     what the MPC shows there (names, how many).
G11. Load a second project while this one is open: the new project's plugin plays once the old
     one has closed (Status OK, not "One copy only").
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
the MPC's own panel and LED traffic. Nobody has written to it from a plugin before.
1. Watch (read-only, safe): set CV out = Watch, play for 10 s with no CV track, then add a CV track
   driving jack 1 (an LFO or a long note), play another 10 s. The report then shows whether the port
   exists on the Live II and how much the MPC sends to it. Nothing is written to the port.
2. Ramp (writes to the port): only after Watch found the port, and with NO CV track on the slot used.
   Patch the first CV jack (tip of TRS jack 1, needs a TRS to two TS cable) to something with a CV
   input, e.g. the MB-33's filter CV in, or a multimeter. CV out = Ramp, CV slot 1, CV level 25 %,
   Play: the voltage should rise and fall slowly (CV time). Stop puts it back to 0 V.
   If LEDs, pads or screen act oddly: Stop, set CV out = Off; if needed power-cycle the MPC.
   Slot 1 uses the message format seen on a Live III; slots 2..8 are guesses.

Send back
---------
The OS version; the last T and G step that worked (and what happened at the first that didn't);
DIN and/or USB results; the Status text; anything odd (timing, doubled notes at the loop point, hung
notes); the timing numbers; and the file "GEN-1 report.txt" from the plugin's folder on the stick
(Report = On, the default; stop the MPC first).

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
  CV out     Off / Watch / Ramp (see "CV"). Off unless you choose it.
  CV slot    1..8, CV level 25/50/100 %, CV time 2/4/8/16 s: the ramp's slot, height and length
  Report     On: the plugin writes "GEN-1 report.txt" into its own folder on the stick every 2 s
             (ports, timing numbers, CV findings, what the MPC did with saving and presets)
  Source     GEN-1 (the generator, the default) or Test (the fixed pattern)
  Style, Key, Scale, Seed, Band   GEN-1's, as in the app (0.5.2: styles by a short name of 12
             characters at most, e.g. "Nep. T-click" for Neptunes Tongue-click; the report uses the full ones)
  Swing .. Macro   the app's Play page: Swing (Style or 50..75 %), Feel (8 = as written), Mutate,
             Drum mode, Drums / Bass / Chord / Lead dens, Fill every, Space, Changes (Now / Next bar
             / 4 bars: when a style change comes in while playing), Hold fill and Drop (On while
             held), Macro to (Velocity / Gate / Filter) and Macro
  Drums ch .. Marble ch   GEN-1's channels: drums 4, chords 13, arp 2, bass 12, lead 3, kick 8,
             Marble 7 (the app's rig); set them if you move an instrument
  Panic      On: the app's panic (all notes off, all sound off, controllers reset except the
             Tanzbaer's and the ST-224's, pitch bend centred, on every channel). Not saved.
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
preset list.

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
