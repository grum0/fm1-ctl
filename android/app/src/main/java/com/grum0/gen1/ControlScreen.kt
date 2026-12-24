package com.grum0.gen1

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

private val ARP_MODES = listOf("Up", "Down", "Up-down", "Random", "As played")
private val ARP_RATES = listOf("1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32")

/** The controllers any synth takes, as the FM-1 firmware's banks A and B had them. */
private val COMMON_CC = listOf(
    "Cutoff" to 74, "Resonance" to 71, "Mod wheel" to 1, "Volume" to 7,
    "Attack" to 73, "Release" to 72,
)

@Composable
fun ControlScreen(s: Store) {
    val instNames = INSTRUMENTS.mapIndexed { i, ins -> "${ins.name} (ch ${s.chan[i]})" }
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 4.dp)) {

        Section("Keys") {
            Pick("Play", instNames[s.keysTarget], instNames) { s.chooseKeysTarget(it) }
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Text("Octave", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                Stepper(
                    if (s.keyOct > 0) "+${s.keyOct}" else "${s.keyOct}",
                    { s.keyOct = (s.keyOct - 1).coerceAtLeast(-2); s.touch() },
                    { s.keyOct = (s.keyOct + 1).coerceAtMost(2); s.touch() },
                )
            }
            SliderRow(s, "Velocity", F.VEL)
            Piano(48 + 12 * s.keyOct, 2, { s.keyDown(it) }, { s.keyUp(it) })
        }

        Section("Arpeggiator (on the keys above)") {
            SwitchRow("Arpeggiator", s.vals[F.ARP_ON] == 1) { s.set(F.ARP_ON, if (it) 1 else 0) }
            Pick("Order", ARP_MODES.getOrElse(s.vals[F.ARP_MODE]) { "?" }, ARP_MODES) { s.set(F.ARP_MODE, it) }
            Pick("Rate", ARP_RATES.getOrElse(s.vals[F.ARP_RATE]) { "?" }, ARP_RATES) { s.set(F.ARP_RATE, it) }
            StepRow(s, "Octaves", F.ARP_OCT)
            SwitchRow("Latch", s.vals[F.ARP_LATCH] == 1) { s.set(F.ARP_LATCH, if (it) 1 else 0) }
            SliderRow(s, "Humanize (velocity spread)", F.HUMAN)
        }

        Section("Tanzbär Lite") {
            Text(
                if (s.tanzStyle) {
                    "Sent on the Tanzbär's channel (${s.chan[0]}). The sound follows the style: a knob the style sets " +
                        "keeps your change as an offset (shown in brackets) on every style. Tunings stay on the key."
                } else {
                    "Sent on the Tanzbär's channel (${s.chan[0]}). The knobs stay where you leave them."
                },
                style = MaterialTheme.typography.bodySmall,
            )
            for (voice in TANZ) {
                Text(voice.name, Modifier.padding(top = 8.dp), style = MaterialTheme.typography.titleSmall, color = valueColor())
                for ((label, cc) in voice.knobs) {
                    val ofs = s.tanzOffset(cc)
                    ValueSlider(
                        "$label  (CC $cc)",
                        s.tanzValue(cc),
                        { s.setTanz(cc, it) },
                        note = if (ofs == 0) "" else if (ofs > 0) "(+$ofs)" else "($ofs)",
                    )
                }
            }
            if (s.tanzStyle) {
                SmallButton("Back to the style's sound (offsets to 0)") { s.resetTanzOffsets() }
            }
        }

        Section("Instrument controls") { InstrumentPage(s, instNames) }

        Section("Four-track sequencer") {
            Text(
                "Euclidean tracks, for when you want a loop beside the generators. They start muted.",
                style = MaterialTheme.typography.bodySmall,
            )
            Pick("Play", instNames[s.seqTarget], instNames) { s.chooseSeqTarget(it) }
            for (t in 0 until F.NTRACKS) {
                Text("Track ${t + 1}", Modifier.padding(top = 8.dp), style = MaterialTheme.typography.titleSmall, color = valueColor())
                SwitchRow("Playing", s.vals[F.trk(t, F.TF_MUTE)] == 0) { s.set(F.trk(t, F.TF_MUTE), if (it) 0 else 1) }
                StepRow(s, "Steps", F.trk(t, F.TF_STEPS))
                StepRow(s, "Hits", F.trk(t, F.TF_HITS))
                StepRow(s, "Rotate", F.trk(t, F.TF_ROT))
                StepRow(s, "Note", F.trk(t, F.TF_NOTE), { "$it ${noteName(it)}" })
            }
        }
    }
}

/** 0.5.7: the chosen instrument's page, built from its profile (names, sections, ranges; program changes with their
 *  names; a tempo the unit follows). Values saved by instrument key; sent on change and again on Start. */
@Composable
private fun InstrumentPage(s: Store, instNames: List<String>) {
    var bend by remember { mutableFloatStateOf(8192f) }
    val t = s.ccTarget
    val ins = INSTRUMENTS[t]
    val prof = s.profiles[t]
    Pick("Instrument", instNames[t], instNames) { s.chooseCcTarget(it) }
    if (ins.out == F.SND_SAMPLER) {                         // 0.10.0: the built-in kits
        Text(
            "The built-in kits: the kit is on the Drums page (when they play the drums), the break under Chops.",
            style = MaterialTheme.typography.bodySmall,
        )
        ValueSlider("Volume  (CC 7)", s.ccValue(t, 7), { s.setCc(t, 7, it) })
        return
    }
    if (ins.dev == F.DV_TANZBAR) {
        if (ins.out != F.SND_MIDI) {                        // 0.9.0: the built-in drums, a Tanzbär of their own
            Text(
                "The built-in drums play the Tanzbär's controls, in its section above (they follow the style).",
                style = MaterialTheme.typography.bodySmall,
            )
            ValueSlider("Volume  (CC 7)", s.ccValue(t, 7), { s.setCc(t, 7, it) })
            return
        }
        Text("The Tanzbär's controls are in its section above (they follow the style).", style = MaterialTheme.typography.bodySmall)
        return
    }
    if (prof == null || prof.ccs.isEmpty()) {
        Text(
            if (prof == null) "No profile for it: the controllers most synths take." else "No controllers known for it over MIDI: the common ones.",
            style = MaterialTheme.typography.bodySmall,
        )
        for ((label, cc) in COMMON_CC) ValueSlider("$label  (CC $cc)", s.ccValue(t, cc), { s.setCc(t, cc, it) })
    } else {
        for ((sec, items) in prof.ccs.groupBy { it.section }) {
            if (sec.isNotEmpty()) Text(sec, Modifier.padding(top = 8.dp), style = MaterialTheme.typography.titleSmall, color = valueColor())
            for (c in items) when (c.kind) {
                F.PK_PC -> {
                    Pick(c.name, c.options.getOrElse(s.pcValue(t)) { "${s.pcValue(t)}" }, c.options) { s.setPc(t, it) }
                    if (s.followsStyleKind(t)) SwitchRow("Program follows the style", s.progFollows(t)) { s.setProgFollows(t, it) }
                }
                F.PK_TEMPO -> SwitchRow("${c.name} (${s.vals[F.TEMPO]} BPM)", s.tempoFollows(t)) { s.setTempoFollows(t, it) }
                else -> ValueSlider(
                    "${c.name}  (CC ${c.num})",
                    (s.ccValue(t, c.num) - c.lo).coerceIn(0, c.hi - c.lo),
                    { s.setCc(t, c.num, it + c.lo) },
                    max = c.hi - c.lo,
                    note = if (c.lo != 0) "(+${c.lo})" else "",
                )
            }
        }
        if (s.hasStyleSound(t)) {                           // 0.26.0
            SmallButton("Back to the style's sound") { s.takeStyleSound(t) }
            Pick("Take the sound of", "another style", s.styleNames) { s.takeStyleSound(t, it) }
        }
        if (prof.fromMidiGuide) Text("Controllers from MIDI Guide (midi.guide, CC BY-SA 4.0).", Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodySmall)
    }
    if (prof != null && prof.drums.isNotEmpty()) {
        Text(
            "Notes: " + prof.drums.joinToString(", ") { "${it.first} ${it.second}" },
            Modifier.padding(top = 6.dp),
            style = MaterialTheme.typography.bodySmall,
        )
    }
    if (prof?.voices != F.PV_DRUM) {
        Text("Pitch bend", Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodyMedium)
        Slider(
            value = bend,
            onValueChange = {
                bend = it
                s.sendBend(t, it.toInt())
            },
            onValueChangeFinished = {
                bend = 8192f
                s.sendBend(t, 8192)
            },
            valueRange = 0f..16383f,
        )
    }
}
