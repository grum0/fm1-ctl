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
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

private val KEYS = listOf("C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B")
private val CLOCKS = listOf("Send clock", "Internal", "Follow MPC")
private val PHRASES = listOf(1, 2, 4, 8)
val VOICINGS = listOf("Style", "Tight", "Wide", "Octaves")

@Composable
fun StepStrip(s: Store) {
    Row(Modifier.fillMaxWidth().padding(vertical = 8.dp, horizontal = 2.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        for (i in 0 until 16) {
            StepLed(s.running && s.step == i, i % 4 == 0, DevTop, Modifier.weight(1f).height(16.dp))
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
                if (jv.isNotEmpty()) Text(jv, style = MaterialTheme.typography.bodySmall, color = valueColor())
            }
            SoundHints(s)   // 0.7.9: every part's suggested instrument and sound, from the style guide
            Text("Key", style = MaterialTheme.typography.bodyMedium)
            ChipGrid(KEYS, { it == s.vals[F.ROOT] }, 6) { s.set(F.ROOT, it) }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                LedButton("Minor", s.vals[F.MINOR] == 1, Modifier.weight(1f)) { s.set(F.MINOR, 1) }
                LedButton("Major", s.vals[F.MINOR] == 0, Modifier.weight(1f)) { s.set(F.MINOR, 0) }
            }
            Row(Modifier.fillMaxWidth().padding(top = 6.dp), verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                Row(Modifier.weight(1f), verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                    Text("Seed", style = MaterialTheme.typography.bodyMedium)
                    // 0.7.3: the GRUMO sticker, stuck a little crooked beside the seed (Grumo: visible on opening the app)
                    if (!LocalPlain.current) GrumoSticker(Modifier.padding(start = 14.dp).rotate(-9f))
                }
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
            KnobRow(
                s,
                KnobSpec("Swing", F.SWING, { if (it == 0) "Style" else "${49 + it}%" }),
                KnobSpec("Feel", F.FEEL, { if (it == 8) "8 (as written)" else "$it" }),
                KnobSpec("Mutate", F.MUTATE),
            )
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
            Row(Modifier.fillMaxWidth(), verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
                Text("Phrase", Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                Stepper("${PHRASES[s.vals[F.PHRASE]]} bars", { s.set(F.PHRASE, s.vals[F.PHRASE] - 1) }, { s.set(F.PHRASE, s.vals[F.PHRASE] + 1) })
            }
        }

        Section("Chords") {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                LedButton("Style's progression", s.vals[F.PROG] == 0, Modifier.weight(1f)) { s.set(F.PROG, 0) }
                LedButton("From keys", s.vals[F.PROG] == 1, Modifier.weight(1f)) { s.set(F.PROG, 1) }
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
                color = if (following && !s.clockSeen) LedMute else Color.Unspecified,
            )
            SliderRow(s, if (following) "Tempo (until the clock comes)" else "Tempo", F.TEMPO, { "$it BPM" })
            val st = s.vals[F.STYLE].coerceIn(0, s.styleNames.size - 1)
            Text("${s.styleNames[st]} sits at ${s.styleLo[st]} to ${s.styleHi[st]} BPM", style = MaterialTheme.typography.bodySmall)
        }
    }
}

private val QUANT = listOf("Now", "Next bar", "Next 4 bars")
private val MACRO_TGT = listOf("Velocity", "Gate", "Filter")
/** 0.7.8: what Hold fill plays (GEN_FT_*; Grumo: a fill at once, or a drum machine's roll) */
private val FILL_TYPES = listOf("At the bar's end", "Now", "Roll")

/** 0.6.0: performance controls. Mute, solo and lock per part; Hold fill and Drop while held; when style, key and
 *  seed changes happen; a new seed; the macro knob (springs back to 0 when let go). All in the core: these only set
 *  its settings. */
@Composable
private fun Perform(s: Store) {
    Pick("Changes happen", QUANT.getOrElse(s.vals[F.QUANT]) { "?" }, QUANT) { s.set(F.QUANT, it) }
    if (s.quantWaiting) Text("A change is waiting for its bar line.", style = MaterialTheme.typography.bodySmall, color = valueColor())
    Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        MomentaryLedButton("Hold fill", Modifier.weight(1f), accent = DevDrums) { s.setHeld(F.HOLD_FILL, it) }
        MomentaryLedButton("Drop", Modifier.weight(1f), accent = DevDrums) { s.setHeld(F.DROP, it) }
        SmallButton("New seed", Modifier.weight(1f)) { s.newSeed() }
    }
    Text("Hold fill plays: the style's fill at the bar's end, from the next beat (Now), or a snare roll that grows (Roll)",
        style = MaterialTheme.typography.bodySmall)
    ChipGrid(FILL_TYPES, { it == s.vals[F.FILL_TYPE] }, 3) { s.set(F.FILL_TYPE, it) }
    Text("Mute · Solo · Lock (a locked part keeps its pattern through Mutate and new seeds)", style = MaterialTheme.typography.bodySmall)
    for (p in 0 until F.NPARTS) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(s.partNames[p], Modifier.weight(1.4f), style = MaterialTheme.typography.bodySmall)
            for ((label, id) in listOf("M" to F.PART_MUTE, "S" to F.PART_SOLO, "Lock" to F.PLOCK)) {
                LedButton(
                    label,
                    s.vals[id] shr p and 1 == 1,
                    Modifier.weight(1f),
                    accent = when (id) { F.PART_MUTE -> LedMute; F.PART_SOLO -> LedSolo; else -> accentFor(s.partNames[p]) },
                ) { s.toggleBit(id, p) }
            }
        }
    }
    Text("Macro", Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodyMedium)
    ChipGrid(MACRO_TGT, { it == s.vals[F.MACRO_TGT] }, 3) { s.set(F.MACRO_TGT, it) }
    SwitchRow("Latch (stays where let go; off: back to 0 at the next bar)", s.vals[F.MACRO_LATCH] == 1) { s.set(F.MACRO_LATCH, if (it) 1 else 0) }
    MacroKnob(s)
}
