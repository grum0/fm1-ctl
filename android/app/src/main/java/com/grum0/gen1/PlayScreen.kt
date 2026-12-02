package com.grum0.gen1

import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.material3.Slider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

private val KEYS = listOf("C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B")
private val CLOCKS = listOf("Send clock", "Internal", "Follow MPC")
private val PHRASES = listOf(1, 2, 4, 8)
val VOICINGS = listOf("Style", "Tight", "Wide", "Octaves")

@Composable
fun StepStrip(s: Store) {
    Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), horizontalArrangement = Arrangement.spacedBy(3.dp)) {
        for (i in 0 until 16) {
            val lit = s.running && s.step == i
            val c = if (lit) Accent else if (i % 4 == 0) Color(0xFF3A3A44) else Color(0xFF25252C)
            Box(Modifier.weight(1f).height(18.dp).background(c, RoundedCornerShape(3.dp)))
        }
    }
}

@Composable
fun PlayScreen(s: Store) {
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 4.dp)) {
        StepStrip(s)

        Section("Song") {
            StylePicker(s)
            if (s.jvHints) {
                val jv = jvHintLine(s)
                if (jv.isNotEmpty()) Text(jv, style = MaterialTheme.typography.bodySmall, color = Mint)
            }
            Text("Key", style = MaterialTheme.typography.bodyMedium)
            ChipGrid(KEYS, { it == s.vals[F.ROOT] }, 6) { s.set(F.ROOT, it) }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                FilterChip(selected = s.vals[F.MINOR] == 1, onClick = { s.set(F.MINOR, 1) }, label = { Text("Minor") }, modifier = Modifier.weight(1f))
                FilterChip(selected = s.vals[F.MINOR] == 0, onClick = { s.set(F.MINOR, 0) }, label = { Text("Major") }, modifier = Modifier.weight(1f))
            }
            Row(Modifier.fillMaxWidth().padding(top = 6.dp), verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                Text("Seed", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                Stepper("${s.vals[F.SEED]}", { s.set(F.SEED, s.vals[F.SEED] - 1) }, { s.set(F.SEED, s.vals[F.SEED] + 1) })
                SmallButton("New") { s.newSeed() }
            }
        }

        Section("Parts") {
            ChipGrid(
                List(F.NPARTS) { p -> (if (s.heard shr p and 1 == 1) "● " else "") + s.partNames[p] },
                { s.vals[F.part(it, F.PF_ON)] == 1 },
                4,
            ) { p -> s.set(F.part(p, F.PF_ON), 1 - s.vals[F.part(p, F.PF_ON)]) }
        }

        Section("Perform") { Perform(s) }

        Section("Groove") {
            SliderRow(s, "Swing", F.SWING, { if (it == 0) "Style" else "${49 + it}%" })
            SliderRow(s, "Feel", F.FEEL, { if (it == 8) "8 (as written)" else "$it" })
            SliderRow(s, "Straighten the hats", F.HAT_STRAIGHT, { if (it == 0) "off: they swing with the kit" else if (it == 100) "straight" else "$it%" })
            SwitchRow("Cut-A-Dor's pocket on the styles' drums (by Feel)", s.vals[F.POCKET] == 1) {
                s.set(F.POCKET, if (it) 1 else 0)
            }
            SwitchRow("Sound locks on the Tanzbär (some styles)", s.vals[F.LOCKS] == 1) {
                s.set(F.LOCKS, if (it) 1 else 0)
            }
            Text(
                "Single hits get their own sound: the 808 boom on the bar's last kick (Memphis, Miami bass, Jersey club), " +
                    "looser ghost snares (Dilla, Native Tongues, Broken beat), the open hat choked in fills (French touch, " +
                    "Italo disco), the clap a little different each bar (Miami bass, Jersey club, Chicago jack, Ballroom).",
                style = MaterialTheme.typography.bodySmall,
            )
            SliderRow(s, "Mutate", F.MUTATE)
            Row(Modifier.fillMaxWidth(), verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                Text("Phrase", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                Stepper("${PHRASES[s.vals[F.PHRASE]]} bars", { s.set(F.PHRASE, s.vals[F.PHRASE] - 1) }, { s.set(F.PHRASE, s.vals[F.PHRASE] + 1) })
            }
        }

        Section("Chords") {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                FilterChip(selected = s.vals[F.PROG] == 0, onClick = { s.set(F.PROG, 0) }, label = { Text("Style's progression") }, modifier = Modifier.weight(1f))
                FilterChip(selected = s.vals[F.PROG] == 1, onClick = { s.set(F.PROG, 1) }, label = { Text("From keys") }, modifier = Modifier.weight(1f))
            }
            if (s.vals[F.PROG] == 1) {
                Text("Tap a note to set the chord", style = MaterialTheme.typography.bodySmall)
                ChipGrid(KEYS, { false }, 6) { Native.nChordKey(it) }
            }
            Text("Voicing", Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodyMedium)
            ChipGrid(VOICINGS, { it == s.vals[F.VOICE] }, 4) { s.set(F.VOICE, it) }
        }

        Section("Clock") {
            ChipGrid(CLOCKS, { it == s.vals[F.CLOCK] }, 3) { s.set(F.CLOCK, it) }
            val following = s.vals[F.CLOCK] == F.CLK_EXT
            Text(
                when {
                    !following -> "The phone is the clock" + if (s.vals[F.CLOCK] == F.CLK_INT_OUT) ", and sends it out" else ", and keeps it to itself"
                    s.clockSeen -> "Following the MPC: ${s.bpm10 / 10}.${s.bpm10 % 10} BPM"
                    else -> "Waiting for the MPC's clock…"
                },
                style = MaterialTheme.typography.bodySmall,
                color = if (following && !s.clockSeen) Accent else Color.Unspecified,
            )
            SliderRow(s, if (following) "Tempo (until the clock comes)" else "Tempo", F.TEMPO, { "$it BPM" })
            val st = s.vals[F.STYLE].coerceIn(0, s.styleNames.size - 1)
            Text("${s.styleNames[st]} sits at ${s.styleLo[st]} to ${s.styleHi[st]} BPM", style = MaterialTheme.typography.bodySmall)
        }
    }
}

private val QUANT = listOf("Now", "Next bar", "Next 4 bars")
private val MACRO_TGT = listOf("Velocity", "Gate", "Filter")

/** 0.6.0: performance controls. Mute, solo and lock per part; Hold fill and Drop while held; when style, key and
 *  seed changes happen; a new seed; the macro knob (springs back to 0 when let go). All in the core: these only set
 *  its settings. */
@Composable
private fun Perform(s: Store) {
    Pick("Changes happen", QUANT.getOrElse(s.vals[F.QUANT]) { "?" }, QUANT) { s.set(F.QUANT, it) }
    if (s.quantWaiting) Text("A change is waiting for its bar line.", style = MaterialTheme.typography.bodySmall, color = Accent)
    Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        HoldButton("Hold fill", Modifier.weight(1f)) { s.setHeld(F.HOLD_FILL, it) }
        HoldButton("Drop", Modifier.weight(1f)) { s.setHeld(F.DROP, it) }
        SmallButton("New seed", Modifier.weight(1f)) { s.newSeed() }
    }
    Text("Mute · Solo · Lock (a locked part keeps its pattern through Mutate and new seeds)", style = MaterialTheme.typography.bodySmall)
    for (p in 0 until F.NPARTS) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(s.partNames[p], Modifier.weight(1.4f), style = MaterialTheme.typography.bodySmall)
            for ((label, id) in listOf("M" to F.PART_MUTE, "S" to F.PART_SOLO, "Lock" to F.PLOCK)) {
                FilterChip(
                    selected = s.vals[id] shr p and 1 == 1,
                    onClick = { s.toggleBit(id, p) },
                    label = { Text(label, maxLines = 1) },
                    modifier = Modifier.weight(1f),
                )
            }
        }
    }
    Text("Macro", Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodyMedium)
    ChipGrid(MACRO_TGT, { it == s.vals[F.MACRO_TGT] }, 3) { s.set(F.MACRO_TGT, it) }
    SwitchRow("Latch (stays where let go; off: back to 0 at the next bar)", s.vals[F.MACRO_LATCH] == 1) { s.set(F.MACRO_LATCH, if (it) 1 else 0) }
    var m by remember { mutableFloatStateOf(0f) }
    var held by remember { mutableFloatStateOf(0f) }
    Slider(
        value = if (held > 0f) m else s.vals[F.MACRO].toFloat(),   // (latched or waiting for the bar: the core's value)
        onValueChange = {
            held = 1f
            m = it
            if (it.toInt() != s.vals[F.MACRO]) s.set(F.MACRO, it.toInt())
        },
        onValueChangeFinished = {
            held = 0f
            if (s.vals[F.MACRO_LATCH] == 0) s.set(F.MACRO, 0)
        },
        valueRange = -64f..63f,
    )
}

/** A button that is on while held (Hold fill, Drop). */
@Composable
private fun HoldButton(label: String, modifier: Modifier, onHeld: (Boolean) -> Unit) {
    var down by remember { mutableFloatStateOf(0f) }
    Box(
        modifier.height(40.dp)
            .background(if (down > 0f) Accent else Color(0xFF26262D), RoundedCornerShape(6.dp))
            .pointerInput(Unit) {
                detectTapGestures(onPress = {
                    down = 1f
                    onHeld(true)
                    tryAwaitRelease()
                    down = 0f
                    onHeld(false)
                })
            },
        contentAlignment = Alignment.Center,
    ) { Text(label, style = MaterialTheme.typography.bodyMedium) }
}
