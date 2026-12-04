GEN-1 PORT TEST (MPC plugin test build, work-order items 10.1 to 10.4 part 2)
==============================================================================

What it is
----------
An instrument plugin for the MPC Live II (MPC OS 3.10.1 or later) that plays a fixed
four-part pattern, from the MPC's transport, out of its own MIDI ports. MPC tracks can
pick those ports as MIDI input and send them to your gear. It is a test: GEN-1 itself
goes in later (item 10.4). Unofficial route (from Open MPC); an MPC OS update can break it.
It also has the tools for the timing test (10.2) and the CV test (10.3), see below.

From 0.3.0 it plays GEN-1 itself (Source = GEN-1, the default): the app's generator, following the MPC's
play, stop, loop and position, on your rig's channels as in the app:
  drums Tanzbaer 4, bass MB-33 12, chords JV-1010 13, lead Monologue 3,
  arp Volca FM 2, melodic kick MBase 11 8, Marble JV-1010 part 2 7.
Band picks which parts play (Drums / + Bass / + Chords / + Lead / All 7; default: drums, bass, chords,
lead). Style, Key, Scale and Seed as in the app. From 0.4.0 the plugin page also has the app's Play page
settings (Swing, Feel, Mutate, Drum mode, the densities, Fill every, Space, Changes, Hold fill, Drop, the
macro), and the project saves everything: the plugin page and every GEN-1 setting. The MPC's preset list
(programs) picks a style each; "As saved" changes nothing. Source = Test gives the fixed test pattern below.
Load ONE copy only: a second copy set to GEN-1 stays silent (Status: "One copy only") until the first
one closes; then it takes over, from its own settings (0.4.1).

0.4.1 (review): GEN-1's parts now play on your rig's channels (0.3.0 and 0.4.0 sent every part on
channel 1, the ST-224's: don't test GEN-1 with those). Seven new parameters at the end, Drums ch ..
Marble ch, set them if you move an instrument. And the Tanzbaer gets its sound per style and key, as
the app sends it: on Start, when GEN-1 starts, and on a style, key or scale change (10 ms before the
bar line when Changes waits for one). The melodic-cowbell styles play their cowbell line.

The pattern, per 4/4 bar, on your rig's channels (all changeable on the plugin page):
  Part A  ch 4   Tanzbaer Lite  kick (36) on every beat, closed hat (43) on every "and"
  Part B  ch 12  MB-33          8ths: 36 on the beat, 48 on the "and"  (no accents, no slides)
  Part C  ch 3   Monologue      60 on beats 2 and 4
  Part D  ch 13  JV-1010 pt 1   one note held 3 beats from beat 1: 60 in odd bars, 67 in even bars
Nothing on channel 1, so the ST-224 stays quiet. A quiet blip on the plugin's own audio at
every kick lets you hear its timing against the MPC.

Plugin page
  Blip       Off / Low / High
  Routing    "1 port": every part on the port "All"; "4 ports": part A on port "A", B on "B"...
             With GEN-1 (0.4.2), "4 ports" goes by instrument: A drums and melodic kick (Tanzbaer,
             MBase), B bass (MB-33), C chords and Marble (JV-1010), D lead and arp (Monologue,
             Volca FM); the channels stay as set
  Part A..D ch   the channel each part plays on
  Parts      All, or one part alone (the MPC's track mute does not stop a plugin's ports)
  Status     OK / Lost n (notes the port refused) / No ALSA (the ports could not be opened)
  Timing     Direct (notes leave at the start of each audio block, about 3 ms steps) or
             Queue (each note timed to its place inside the block by ALSA). Change it while stopped.
  Delay ms   0..40: sends the notes that much later, to line them up with the MPC's own tracks
  Pattern    Test (the four parts above) or 16ths (part A's kick on every 16th, for timing)
  CV out     Off / Watch / Ramp (see "CV" below). Off unless you choose it.
  CV slot    1..8, CV level 25/50/100 %, CV time 2/4/8/16 s: the ramp's slot, height and length
  Source     GEN-1 (the generator) or Test (the fixed pattern)
  Style, Key, Scale, Seed, Band   GEN-1's (see above); ignored by the test pattern
  Swing .. Macro   (0.4.0) the app's: Swing (Style or 50..75 %), Feel (8 = as written), Mutate, Drum
             mode, Drums/Bass/Chord/Lead dens, Fill every, Space, Changes (Now / Next bar / 4 bars: when
             a style change comes in while playing), Hold fill and Drop (On while held: map them to pads),
             Macro to (Velocity / Gate / Filter) and Macro (map it to a Q-Link)
  Drums ch .. Marble ch   (0.4.1) GEN-1's channels: drums 4, chords 13, arp 2, bass 12, lead 3,
             kick 8, Marble 7 (the app's rig)
  Panic      (0.4.2) On: the app's panic (all notes off, all sound off, controllers reset except the
             Tanzbaer's and the ST-224's, pitch bend centred, on every channel). Not saved
  Report     On: the plugin writes "GEN-1 report.txt" into its own folder on the stick
             every 2 s (what it saw: ports, timing numbers, CV findings). Send me that file.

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
2. Preferences > MIDI / Sync, input ports: find the plugin's ports (named like
   "GEN-1 Test All", "GEN-1 Test A".."D"). Turn on Track for "GEN-1 Test All" only.
   Leave Global, Control and Sync off. Output ports: Track on for MPC A (and B, USB if used).
3. One MIDI track per instrument, all with MIDI input "GEN-1 Test All":
     Tanzbaer: input channel 4  -> output MPC A, channel 4
     MB-33:    input channel 12 -> output channel 12
     Monologue: input channel 3 -> output channel 3
     JV-1010:  input channel 13 -> output channel 13
   Monitor In on each (or arm them). Start with the Tanzbaer track alone, then add the rest.

Check (note where it stops working)
-----------------------------------
 1. The plugin loads; with Play you hear the blip in time with the MPC.
 2. The five ports are listed in Preferences.
 3. The Tanzbaer plays kick and hats from its track.
 4. Each instrument plays only its own part (one port, split by channel on the tracks).
 5. Stop: everything stops, no hung notes (listen to the JV's long note).
 6. Start in the middle of a bar; loop 2 bars; jump around while playing; change the tempo
    while playing. No doubled or missing notes, nothing left hanging.
 7. Record 2 bars on the Tanzbaer track: 8 notes per bar on the grid. Note any offset.
 8. Routing = 4 ports: turn on Track for "GEN-1 Test A".."D", set each track's input to its
    part's port. Same result?
 9. If you have a USB-MIDI synth: send one track to it.
10. Status on the plugin page (it may only refresh when you reopen the page).

Send back: the OS version, the last step that worked, DIN and/or USB results, the Status
text, anything odd (timing, doubled notes at the loop point, hung notes), and the file
"GEN-1 report.txt" from the plugin's folder on the stick (stop the MPC first).

GEN-1 (10.4, after the checks above pass with Source = Test)
-------------------------------------------------------------
Source = GEN-1. One MIDI track per instrument as above, input "GEN-1 Test All" with the instrument's
channel, output MPC A on the same channel (drums 4, bass 12, chords 13, lead 3). Play:
 1. The style sounds like the app's (same style, key and seed): drums, bass, chords, lead.
 2. Change Style, Key, Seed and Band while playing: the change comes in.
 3. Stop: nothing hangs. Loop 4 bars: the loop repeats the same bars. Start mid-song: the parts come in
    at the right bar.
 4. Record a few bars on the MPC tracks: the notes sit on the grid like the test pattern's.
 5. The report's "time spent per block" (worst): tell me the number; above a few ms the MPC may crackle.
State and settings (0.4.0):
 6. Change Swing, Feel, a density and Drum mode while playing: each comes in (style-wide ones at the next
    bar when Changes = Next bar).
 7. Map Hold fill or Drop to a pad (the plugin's parameters in the MPC's Q-Link / automation pages): hold
    it and the fill holds or the drums drop; let go and it ends.
 8. Save the project, load another, load it back: the plugin page and the sound come back as saved.
    Projects saved with 0.3.0 may come back with the plugin at its defaults: that's expected.
 9. Pick a preset (program) in the plugin's preset list: the style changes. Pick "As saved": nothing
    changes. Tell me what the MPC shows for the preset list (names, how many).
10. (0.4.1) Change the style: the Tanzbaer's kick, snare and the rest change sound with it. Set Changes
    to Next bar and change the style while playing: the new sound comes in with the new style's first
    bar, not before. Try a melodic-cowbell style (Electro bell funk, Miami bass bell, Detroit bell
    techno, Afro-funk bell): the cowbell plays a line.
11. (0.4.1) Load a second project while one with the plugin is open: the new project's plugin plays
    once the old one has closed (Status OK, not "One copy only").
12. (0.4.2) Routing = 4 ports with GEN-1: point each MPC track at its instrument's port (above)
    instead of "All", with the same channel. Use whichever works better on the Live II.
13. (0.4.2) Panic (last parameter, map it to a pad): every note off on every channel, then the
    Tanzbaer's sound again; the song plays on. Stop the MPC: besides the note-offs, each part's
    channel gets All Notes Off, so nothing hangs.

Timing (10.2, after the checks above pass)
------------------------------------------
Pattern = 16ths, Parts = All, Delay 0. On the Tanzbaer track (input ch 4), record 2 bars four times:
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
