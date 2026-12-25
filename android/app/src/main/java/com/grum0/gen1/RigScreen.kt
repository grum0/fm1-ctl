package com.grum0.gen1

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.res.painterResource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.material3.Button
import androidx.compose.material3.OutlinedTextField
import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalContext
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

@Composable
fun RigScreen(s: Store) {
    val hub = s.hub
    var sure by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 4.dp)) {

        Section("MIDI interface") {
            val sendDevs = hub.devices.filter { it.inputPortCount > 0 }
            val sendInfo = sendDevs.firstOrNull { hub.nameOf(it) == hub.sendName }
            Text("Notes and clock go out through", style = MaterialTheme.typography.bodySmall)
            Pick("", hub.sendName ?: "None", listOf("None") + sendDevs.map { hub.nameOf(it) }) { i ->
                hub.chooseSend(if (i == 0) null else hub.nameOf(sendDevs[i - 1]), 0)
            }
            if (sendInfo != null && sendInfo.inputPortCount > 1) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text("Output", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                    Stepper(
                        "${hub.sendPort + 1}",
                        { hub.chooseSend(hub.sendName, (hub.sendPort - 1).coerceAtLeast(0)) },
                        { hub.chooseSend(hub.sendName, (hub.sendPort + 1).coerceAtMost(sendInfo.inputPortCount - 1)) },
                    )
                }
            }
            Text(hub.sendStatus, style = MaterialTheme.typography.bodySmall, color = valueColor())

            val recvDevs = hub.devices.filter { it.outputPortCount > 0 }
            val recvInfo = recvDevs.firstOrNull { hub.nameOf(it) == hub.recvName }
            Text("The MPC's clock comes in through", Modifier.padding(top = 10.dp), style = MaterialTheme.typography.bodySmall)
            Pick("", hub.recvName ?: "None", listOf("None") + recvDevs.map { hub.nameOf(it) }) { i ->
                hub.chooseRecv(if (i == 0) null else hub.nameOf(recvDevs[i - 1]), 0)
            }
            if (recvInfo != null && recvInfo.outputPortCount > 1) {
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Text("Input", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                    Stepper(
                        "${hub.recvPort + 1}",
                        { hub.chooseRecv(hub.recvName, (hub.recvPort - 1).coerceAtLeast(0)) },
                        { hub.chooseRecv(hub.recvName, (hub.recvPort + 1).coerceAtMost(recvInfo.outputPortCount - 1)) },
                    )
                }
            }
            Text(hub.recvStatus, style = MaterialTheme.typography.bodySmall, color = valueColor())
            SmallButton("Scan again") {
                hub.refresh()
                hub.autoConnect()
            }
        }

        Section("Built-in sounds") {                         // 0.9.0
            Text(
                "The built-in instruments play on the phone (its speaker, headphones or a USB audio interface); a " +
                    "channel one of them uses plays here instead of going to MIDI out. GEN-1 drums: an analogue drum " +
                    "machine on the Tanzbär's notes and controls, tuned and timed from the Tanzbär's measurements, so " +
                    "the styles' sounds, the key and the cowbell lines work on it. GEN-1 kits: a sampler in the " +
                    "ST-224's layout, nine kits and twelve breaks of Cut-A-Dor's library (CC0), and your own breaks " +
                    "for the chop part. GEN-1 bass: a 303-style bass in the MB-33's place (accents and slides as the " +
                    "core sends them; its knobs on the Control page). GEN-1 kick: a melodic kick in the MBase's place, " +
                    "on its controllers. GEN-1 lead: a monologue-style lead on the monologue's controllers, with a third " +
                    "oscillator and a four-pole filter for the Minimoog's sounds, bending as far as the lead pitch bend " +
                    "range here. GEN-1 FM: a six-operator FM synth in the Volca FM's place, playing the " +
                    "GEN-1 Styles bank (the 32 programs of your Volca), its program following the style unless switched off " +
                    "on its page; GEN-1 FM, 2nd part, the same on the Volca's channel 2, so two parts can play FM. GEN-1 JV: two parts on the JV-1010's channels, 25 programs (the GEN-1 Keys parts' sounds " +
                    "first, then strings, pads, brass, vibes, choir, organ), following the JV suggestions. GEN-1 Hades: a dark mono " +
                    "bass with a sub and a wavefolder in the Hades' place, the mod wheel on its filter. " +
                    "Choose them on Parts (the kits also under Drums → Chops).",
                style = MaterialTheme.typography.bodySmall,
            )
            SwitchRow("Instruments follow the style", s.instFollows) { s.chooseInstFollows(it) }   // 0.17.0
            Text(
                if (s.instFollows) "At each style change (at its bar line when changes wait), after a preset slot and now, " +
                    "each part plays the built-in instrument standing in for the gear the style guide suggests (the " +
                    "Suggested sounds on Play): its drums on GEN-1 drums or kits, its bass on GEN-1 bass or Hades, " +
                    "the keys on the JV's and the FM's two parts, the lead, the kick. Parts it leaves open keep their " +
                    "built-in ones. A choice on Parts lasts until the next style. Off: your own choices on Parts, MIDI " +
                    "gear included."
                else "Off: each part plays what you chose on Parts, MIDI gear included.",
                style = MaterialTheme.typography.bodySmall,
            )
            SwitchRow("Settings follow the style", s.soundFollows) { s.chooseSoundFollows(it) }   // 0.26.0
            Text(
                if (s.soundFollows) "Picking a style also sets the knobs of the built-in lead, basses and kick (the sound " +
                    "the style's records had, as far as they go), the kit and the break, every part's Flair, and the room " +
                    "and the echo. Change any of it: it lasts until the next style. Volumes, levels, sends, compressors " +
                    "and a break of your own stay."
                else "Off: the built-in instruments' knobs, the kit, Flair, the room and the echo stay as you leave them.",
                style = MaterialTheme.typography.bodySmall,
            )
            val pickFolder = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { u ->
                if (u != null) s.sounds.chooseFolder(u)
            }
            Text(
                "Your breaks: a folder of WAV files on the phone (any rate, mono or stereo, 16-bit to float). Up to 32, " +
                    "by name; the tempo from a number in the name (\"amen_175\"), else from the sound: silence before " +
                    "the first hit or a tail after the last bar is left out (the break list then says “cut”). A break " +
                    "that could be a tempo or its double (“85 or 170”) plays at the one nearer the song's; a number in " +
                    "the name settles it. They stay in " +
                    "your folder: nothing is copied, nothing of theirs goes in the app or its repository.",
                Modifier.padding(top = 6.dp),
                style = MaterialTheme.typography.bodySmall,
            )
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                SmallButton(if (s.sounds.folderName == null) "Choose the breaks folder" else "Another folder") { pickFolder.launch(null) }
                if (s.sounds.folderName != null) {
                    SmallButton("Read again") { s.sounds.rescan() }
                    SmallButton("Forget it") { s.sounds.forgetFolder() }
                }
            }
            if (s.sounds.status.isNotEmpty()) Text(s.sounds.status, style = MaterialTheme.typography.bodySmall, color = valueColor())
            SwitchRow("Screen recording", s.recording) { s.chooseRecording(it) }   // 0.28.0
            Text(
                "Lets Android's screen recorder hear the built-in sounds, on a slower audio path. A short gap when switched " +
                    "while playing; off again when the app restarts.",
                style = MaterialTheme.typography.bodySmall,
            )
            Text("Following the MPC, the built-in sounds will probably be late against your hardware.", style = MaterialTheme.typography.bodySmall)
            Text(
                s.audioText.ifEmpty { "Not in use: no part plays a built-in instrument." },
                Modifier.padding(top = 4.dp),
                style = MaterialTheme.typography.bodySmall,
                color = valueColor(),
            )
        }

        Section("Built-in sounds: the mix") { MixSection(s) }   // 0.16.0

        Section("Instruments: the channel each one listens on") {
            Text(
                "Everything goes down one cable, so give each instrument its own channel here and on the instrument. " +
                    "Test plays a short note to check.",
                style = MaterialTheme.typography.bodySmall,
            )
            INSTRUMENTS.forEachIndexed { i, ins ->
                Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(ins.name, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium, maxLines = 2)
                    Stepper("ch ${s.chan[i]}", { s.setChan(i, s.chan[i] - 1) }, { s.setChan(i, s.chan[i] + 1) })
                    SmallButton("Test") { s.blip(i) }
                }
            }
            Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("Simmons SDS-200 (through the MPC's pads)", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium, maxLines = 2)
                Stepper(
                    if (s.vals[F.SIM_CHAN] == 0) "drums" else "ch ${s.vals[F.SIM_CHAN]}",
                    { s.set(F.SIM_CHAN, s.vals[F.SIM_CHAN] - 1) },
                    { s.set(F.SIM_CHAN, s.vals[F.SIM_CHAN] + 1) },
                )
            }
        }

        Section("Following the MPC, and the MIDI monitor") {
            StepRow(s, "Output delay after each MPC clock tick (ms)", F.OUT_DELAY)
            Text(
                "Following the MPC, everything a clock tick plays goes out this long after the tick arrives (5 ms " +
                    "as before). Raise it if the app's parts sound early against the MPC's own tracks, lower it if " +
                    "they drag. The MPC's Song Position and Continue are followed: Continue plays on from where the " +
                    "MPC was moved to.",
                style = MaterialTheme.typography.bodySmall,
            )
            MidiMonitor(s)
        }

        Section("Tuning") {
            StepRow(s, "Lead pitch bend range (semitones)", F.BEND)
            StepRow(s, "MBase kick: lowest note", F.MB_LO, { noteName(it) })
            StepRow(s, "MBase kick: transpose", F.MB_XPOSE, { if (it > 0) "+$it" else "$it" })
            StepRow(s, "MBase kick: tune CC 101 at start", F.MB_TUNE, { if (it == 0) "off" else "$it" })
        }

        Section("Preset slots") { PresetSlots(s) }

        Section("Export MIDI") {
            ExportMidi(s)
            ExportWav(s)                                    // 0.16.0
            if (s.exportNote.isNotEmpty()) Text(s.exportNote, style = MaterialTheme.typography.bodySmall)
        }

        Section("Settings") {
            SwitchRow("Keep the screen on", s.keepAwake) {
                s.keepAwake = it
                s.touch()
            }
            SwitchRow("Hide styles that don't suit the Tanzbär", s.hideNonTanz) {
                s.hideNonTanz = it
                s.touch()
            }
            Text(
                "Leaves out of the style picker the styles built on sampled breaks or a live kit, which the Tanzbär " +
                    "Lite's kit can't play convincingly. The style playing stays as it is.",
                style = MaterialTheme.typography.bodySmall,
            )
            SwitchRow("Plain look (no hardware panels, knobs or LEDs)", s.plainLook) {
                s.plainLook = it
                s.touch()
            }
            Text(
                "The same controls as flat cards, chips and sliders: for a dim room, a small screen or a slow phone.",
                style = MaterialTheme.typography.bodySmall,
            )
            SwitchRow("Show JV-1010 part suggestions", s.jvHints) {
                s.jvHints = it
                s.touch()
            }
            Text(
                "Performance GEN-1 Keys in USER:01; send jv1010_user01.syx (android/tools/jv1010 in the repository) " +
                    "to load it. Play shows which JV part suits each style's chords, Marble, arp and lead, and the " +
                    "style picker tags each style with its chords part. Pick the part on the MPC track's output " +
                    "channel: the app keeps sending on its own channels.",
                style = MaterialTheme.typography.bodySmall,
            )
            // 0.7.8: a velocity offset for each part while it plays the JV-1010 (Grumo, 2026-12-10)
            val onJv = (0 until F.NPARTS).filter { INSTRUMENTS[s.target[it]].dev == F.DV_JV1010 }
            if (onJv.isNotEmpty()) {
                Text("Velocity offset on the JV-1010", style = MaterialTheme.typography.bodyMedium)
                for (p in onJv) SliderRow(s, s.partNames[p], F.JV_VEL0 + p, { if (it > 0) "+$it" else "$it" })
            }
            SwitchRow("Tanzbär sound follows the style and key", s.tanzStyle) {
                s.tanzStyle = it
                s.touch()
                s.applyTanzSound()
            }
            Text(
                "Picking a style, changing the key and Start set the Tanzbär's tone and decays for the style and tune " +
                    "the toms, congas and claves where the style asks (and the kick, with Kick tune on Key). The Control page's " +
                    "Tanzbär sliders follow, and stay free to change until the next style or key.",
                style = MaterialTheme.typography.bodySmall,
            )
            Text("Kick tune", style = MaterialTheme.typography.bodyMedium)
            ChipGrid(listOf("Style", "Key"), { (it == 1) == s.kickKey }, 2) {
                s.kickKey = it == 1
                s.touch()
                s.applyTanzSound()
            }
            Text(
                "Style: the style's own kick pitch. Key: the kick tuned to the key's root (its fifth in C, C# and D, " +
                    "which the kick can't reach).",
                style = MaterialTheme.typography.bodySmall,
            )
            Text("Cowbell pitch", style = MaterialTheme.typography.bodyMedium)
            ChipGrid(listOf("Style", "Fixed", "Melodic"), { it == s.bellMode }, 3) {
                s.bellMode = it
                s.touch()
                s.applyTanzSound()
            }
            Text(
                "Fixed: one pitch, in the key. Melodic: the cowbell plays a line on the chords, retuned just before " +
                    "each hit, with a short decay. Style: the bell styles (Electro bell funk, Miami bass bell, Detroit bell techno, " +
                    "Afro-funk bell) play their written bell lines, the rest a fixed pitch.",
                style = MaterialTheme.typography.bodySmall,
            )
            SwitchRow("Picking a style moves the tempo into its range", s.styleTempo) {
                s.styleTempo = it
                s.touch()
            }
            Text(
                "The clock and the parts keep going with the screen off or the app in the background: see the GEN-1 " +
                    "notification. “Stop and quit” there ends it.",
                style = MaterialTheme.typography.bodySmall,
            )
            if (!sure) {
                SmallButton("Reset everything to the defaults…") { sure = true }
            } else {
                Text("This puts every setting, channel and instrument back. Sure?", style = MaterialTheme.typography.bodyMedium)
                Row {
                    SmallButton("Yes, reset") {
                        s.resetAll()
                        sure = false
                    }
                    SmallButton("No") { sure = false }
                }
            }
        }

        Section("About") {
            Image(
                painter = painterResource(R.drawable.ic_logo),
                contentDescription = "Grumo",
                colorFilter = ColorFilter.tint(Color.White),
                modifier = Modifier.padding(vertical = 6.dp).size(width = 118.dp, height = 40.dp),
            )
            Text("GEN-1 for Android", style = MaterialTheme.typography.bodyMedium)
            Text("Build ${s.buildId}", style = MaterialTheme.typography.bodySmall)
            Text(
                "Free software under the GNU General Public License, version 3 only (GPL-3.0-only).",
                Modifier.padding(top = 6.dp),
                style = MaterialTheme.typography.bodySmall,
            )
            Text("Credits", Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
            Text(
                "• CTL-1 by Charles Vestal (MPL-2.0): the clock, arpeggiator and four-track sequencer.\n" +
                    "• Cut-A-Dor by Kid Bunka (GPL-3.0-only): the drum pattern generator behind the Boom Bap, Lo-Fi, " +
                    "Funk Break, Half Time, Hip-Hop and Fast Break modes.\n" +
                    "• Mutable Instruments, Grids by Emilie Gillet (GPL-3.0-or-later): the Grids drum maps, by way of " +
                    "Hortator's C port; the Marble part follows Marbles' random generators (MIT licence, Emilie Gillet), written anew.\n" +
                    "• Cut-A-Dor's sound library by Kid Bunka (CC0 1.0): the built-in kits' sounds and breaks, from " +
                    "Sonic Pi's samples (incl. The Black Dog's), VCSL (Sam Gossner), Karoryfer's Gogodze Phu Vol. II and " +
                    "Virtuosity Drums, each CC0; the sources are listed in the app's repository (android/tools/kits).\n" +
                    "• VS Chamber Orchestra: Community Edition by Sam Gossner and Simon Dalzell, and the Versilian Community " +
                    "Sample Library by Sam Gossner (both CC0 1.0): the players in the built-in JV's orchestra hit, flute, pan " +
                    "flute, accordion, pizzicato, horns and toy bells, put together here.\n" +
                    "• Music Synthesizer for Android (Google Inc., Apache-2.0): the DX7 model the built-in FM follows " +
                    "(algorithms, envelopes, scaling and LFO tables), written anew; licence text in assets/licenses.\n" +
                    "• Freeverb by Jezar at Dreampoint (public domain): the design the built-in sounds' room follows, " +
                    "written anew.\n" +
                    "• MIDI Guide (midi.guide, Pencil Research and contributors, CC BY-SA 4.0): the controller maps " +
                    "of the Tanzbär Lite, MBase 11, Hades, Monologue, JV-1010 and Volca FM in the instrument profiles.\n" +
                    "• Fonts (SIL Open Font License 1.1): Barlow Condensed (The Barlow Project Authors) and Share Tech " +
                    "Mono (Carrois Type Design, Ralph du Carrois; Reserved Font Name \"Share\"). Licence texts in the app's " +
                    "assets/licenses.",
                style = MaterialTheme.typography.bodySmall,
            )
        }
    }
}

/** 0.5.6: the next 4, 8 or 16 bars as a .mid (a track per channel, the tempo track first), saved where the player picks.
 * Only while stopped: the engine renders the bars from a copy of its state, so nothing playing or the song position
 * moves. The bytes are made before the picker opens and written on the screen's side, never from the clock path. */
@Composable
private fun ExportMidi(s: Store) {
    val ctx = LocalContext.current
    var pending by remember { mutableStateOf<ByteArray?>(null) }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("audio/midi")) { uri ->
        // (0.7.6: the bytes are gone if Android made the screen again while the picker was open; still stopped,
        // the same bars render again)
        val bytes = pending ?: if (uri != null && !s.running) s.exportMidi() else null
        pending = null
        if (uri == null || bytes == null) return@rememberLauncherForActivityResult
        s.exportNote = try {
            ctx.contentResolver.openOutputStream(uri)?.use { it.write(bytes) }
            "Saved (${bytes.size} bytes)."
        } catch (e: Exception) {
            "Couldn't save: ${e.message}"
        }
    }
    Text(
        "One track per channel, named after its parts and instrument, at the app's tempo, ready to load into the MPC. " +
            "Only while stopped.",
        style = MaterialTheme.typography.bodySmall,
    )
    Text("Bars", style = MaterialTheme.typography.bodyMedium)
    ChipGrid(listOf("4", "8", "16"), { listOf(4, 8, 16)[it] == s.exportBars }, 3) { s.exportBars = listOf(4, 8, 16)[it] }
    Text("From", style = MaterialTheme.typography.bodyMedium)
    ChipGrid(listOf("Bar 1", "The bar the song is at"), { (it == 0) == s.exportFromTop }, 2) { s.exportFromTop = it == 0 }
    CapButton("Export .mid…", enabled = !s.running) {
        val bytes = s.exportMidi()
        if (bytes == null) {
            s.exportNote = if (s.running) "Stop first: the export renders while stopped." else "The bars didn't fit; try fewer."
        } else {
            pending = bytes
            save.launch(s.exportFileName())
        }
    }
}

/** 0.6.1: named setups. Save the setup as a slot (all, rig or song), load one (at the next bar line while playing),
 *  rename or delete it; two built-in templates. Up to PRESET_MAX slots; the autosave goes on as before. */
@Composable
private fun PresetSlots(s: Store) {
    val ctx = LocalContext.current
    var exporting by rememberSaveable { mutableStateOf<String?>(null) }   // (0.7.6: kept if the screen is made again)
    val exportOne = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        val n = exporting
        exporting = null
        if (uri == null || n == null) return@rememberLauncherForActivityResult
        val bytes = s.presets.exportBytes(n)
        s.presetNote = if (bytes == null) "Couldn't read \"$n\"." else try {
            ctx.contentResolver.openOutputStream(uri)?.use { it.write(bytes) }
            "Exported \"$n\"."
        } catch (e: Exception) {
            "Couldn't export: ${e.message}"
        }
    }
    val exportAll = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { tree ->
        if (tree != null) s.presetNote = s.presets.exportAll(ctx.contentResolver, tree)
    }
    var name by remember { mutableStateOf("") }
    var kind by remember { mutableStateOf("all") }
    var renaming by remember { mutableStateOf<String?>(null) }
    var newName by remember { mutableStateOf("") }
    var list by remember { mutableStateOf(s.presets.list()) }
    fun done(msg: String) {
        s.presetNote = msg
        list = s.presets.list()
    }
    Text(
        "A slot keeps the whole setup (all), only the rig (channels, instruments, clock mode, notes) or only the song " +
            "(every other setting, the built-in sounds' mix and the built-in instruments' own knobs). Loading while " +
            "playing comes in at the next bar line.",
        style = MaterialTheme.typography.bodySmall,
    )
    OutlinedTextField(name, { name = it.take(40) }, Modifier.fillMaxWidth(), label = { Text("Name") }, singleLine = true)
    ChipGrid(PRESET_KINDS, { PRESET_KINDS[it] == kind }, 3) { kind = PRESET_KINDS[it] }
    CapButton(if (s.presets.exists(name)) "Save over \"$name\"" else "Save as", enabled = name.isNotBlank()) {
        done(s.presets.save(name, kind))
        name = ""
    }
    for (p in list) {
        Text("${p.name}  (${p.kind})", Modifier.padding(top = 4.dp), style = MaterialTheme.typography.bodyMedium)
        Row(Modifier.fillMaxWidth().padding(bottom = 2.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            SmallButton("Load") { done(s.presets.load(p.name)) }
            SmallButton("Rename") {
                renaming = p.name
                newName = p.name
            }
            SmallButton("Delete") { done(s.presets.delete(p.name)) }
            SmallButton("Export") {
                exporting = p.name
                exportOne.launch(s.presets.exportName(p.name))
            }
        }
        if (renaming == p.name) {
            OutlinedTextField(newName, { newName = it.take(40) }, Modifier.fillMaxWidth(), label = { Text("New name") }, singleLine = true)
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                SmallButton("OK") {
                    done(s.presets.rename(p.name, newName))
                    renaming = null
                }
                SmallButton("Cancel") { renaming = null }
            }
        }
    }
    Text(
        "For the MPC plugin (GEN-1 Port Test 0.5.0 or later): put exported slots in the folder \"GEN-1 presets\" beside " +
            "the plugin on the stick. They appear in its preset list, after the built-in ones, next time the plugin loads.",
        Modifier.padding(top = 6.dp),
        style = MaterialTheme.typography.bodySmall,
    )
    CapButton("Export all to a folder…", enabled = list.isNotEmpty()) { exportAll.launch(null) }
    Text("Templates", Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
    for (t in TEMPLATES.keys) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(t, Modifier.weight(1f), style = MaterialTheme.typography.bodySmall)
            SmallButton("Load") { done(s.presets.loadTemplate(t)) }
        }
    }
    if (s.presetNote.isNotEmpty()) Text(s.presetNote, style = MaterialTheme.typography.bodySmall)
}
