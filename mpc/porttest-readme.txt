GEN-1 PORT TEST (MPC plugin test build, work-order item 10.1)
===============================================================

What it is
----------
An instrument plugin for the MPC Live II (MPC OS 3.10.1 or later) that plays a fixed
four-part pattern, from the MPC's transport, out of its own MIDI ports. MPC tracks can
pick those ports as MIDI input and send them to your gear. It is a test: GEN-1 itself
goes in later (item 10.4). Unofficial route (from Open MPC); an MPC OS update can break it.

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
  Part A..D ch   the channel each part plays on
  Parts      All, or one part alone (the MPC's track mute does not stop a plugin's ports)
  Status     OK / Lost n (notes the port refused) / No ALSA (the ports could not be opened)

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
text, and anything odd (timing, doubled notes at the loop point, hung notes).

Remove
------
Stop. Turn Track off for the plugin's ports. Delete the test tracks or the test project.
Power off, remove the stick, delete the plugin folder from it. If nothing else uses it, turn
External Plugin Support (and Enable Enhancements) off.

Licence
-------
GEN-1 Port Test, (c) 2026 grumo. GPL-3.0-only; private test build, not for sharing.
The ALSA-port route and the VST2 layout follow Open MPC's midiport.c and MIDI timing notes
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
