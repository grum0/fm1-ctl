package com.grum0.gen1

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.ui.unit.sp
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.Spacer
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Brush
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.drawscope.Stroke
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
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

private val SIM2 = listOf("Snare layer", "Crash", "Percussion")
private val HATS = listOf("With the kit", "1/4", "1/8", "1/16")
private val GROUPS = listOf("Kick", "Snare clap rim", "Perc and hats")
private val VOICES = listOf("BD", "SD", "HH")
private val GRES = listOf("half speed", "normal", "double speed")
private val ST_LEVEL = listOf("Pressure (the pad's level per hit)", "Ghost-snare pad (soft snares)", "Both")
private val ST_HOLD = listOf("Each pad's own", "1/16", "1/8", "1/4", "1/2", "1 bar")
private val CHOP_LEN = listOf("1/16", "1/8", "1/4", "1/2", "1 bar")
private val FILLS = listOf("at the phrase's end", "never", "every bar", "every 2 bars", "every 4 bars", "every 8 bars", "every 16 bars")

private val COWB_OCT = listOf("-3 (C0)", "-2 (C1)", "-1 (C2)", "0 (C3)", "+1 (C4)", "+2 (C5)", "+3 (C6)")   // 0.8.0
@Composable
fun DrumsScreen(s: Store) {
    val drums = F.GP_DRUMS
    val modes = s.modeNames[drums]
    Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 4.dp)) {
        Section("Pattern grid") { PatternGrid(s) }

        Section("Drums") {
            SwitchRow("Play", s.vals[F.part(drums, F.PF_ON)] == 1) { s.set(F.part(drums, F.PF_ON), if (it) 1 else 0) }
            Pick("Mode", modes.getOrElse(s.vals[F.part(drums, F.PF_MODE)]) { "?" }, modes) { s.set(F.part(drums, F.PF_MODE), it) }
            Pick("Lanes sent", s.dsetNames.getOrElse(s.vals[F.DSET]) { "?" }, s.dsetNames) { s.set(F.DSET, it) }
            val grp: (Int) -> String = { if (it == 0) "as Density" else if (it > 0) "+$it" else "$it" }
            KnobRow(
                s,
                KnobSpec("Density", F.part(drums, F.PF_DENS)),
                KnobSpec("Ghosts", F.GHOSTS, { if (it == 0) "off" else "$it" }),
                KnobSpec("Flair", F.part(drums, F.PF_FLAIR)),
                // 0.5.3: on top of Density, in every mode (Grids: BD / SD / HH fill)
                KnobSpec(GROUPS[0], F.DENS_GRP0, grp),
                KnobSpec(GROUPS[1], F.DENS_GRP0 + 1, grp),
                KnobSpec(GROUPS[2], F.DENS_GRP0 + 2, grp),
            )
            Text("Ghosts: soft snares in the gaps. The second row adds to Density per lane group.", style = MaterialTheme.typography.bodySmall)
            Pick("Simmons lane 2", SIM2.getOrElse(s.vals[F.SIM2]) { "?" }, SIM2) { s.set(F.SIM2, it) }
            Pick(
                "Simmons channel",
                if (s.vals[F.SIM_CHAN] == 0) "same as the drums" else "ch ${s.vals[F.SIM_CHAN]}",
                listOf("same as the drums") + List(16) { "ch ${it + 1}" },
            ) { s.set(F.SIM_CHAN, it) }
            // 0.8.0 (Grumo, 2026-12-19): the cowbell to another synth or an MPC program, as pitched notes
            Pick(
                "Cowbell channel",
                if (s.vals[F.COWB_CHAN] == 0) "the drums' (the Tanzbär)" else "ch ${s.vals[F.COWB_CHAN]}",
                listOf("the drums' (the Tanzbär)") + List(16) { "ch ${it + 1}" },
            ) { s.set(F.COWB_CHAN, it) }
            if (s.vals[F.COWB_CHAN] > 0) {
                Pick(
                    "Cowbell octave",
                    COWB_OCT.getOrElse(s.vals[F.COWB_OCT] + 3) { "?" },
                    COWB_OCT,
                ) { s.set(F.COWB_OCT, it - 3) }
                Text(
                    "On its own channel the cowbell leaves the Tanzbär and plays pitched notes: the line (Cowbell pitch " +
                        "Melodic, or a bell style's own) or the key's root, from C3 (60) in octave 0.",
                    style = MaterialTheme.typography.bodySmall,
                )
            }
        }

        val kitsOnDrums = s.drumsOnSt224() && INSTRUMENTS[s.target[F.GP_DRUMS]].out == F.SND_SAMPLER
        if (s.drumsOnSt224()) Section(if (kitsOnDrums) "GEN-1 kits (the drums' instrument)" else "ST-224 (the drums' instrument)") {
            if (kitsOnDrums) {                                  // 0.10.0: the built-in sampler, in the ST-224's layout
                Text(
                    "The built-in sampler, laid out as the ST-224: pads 36–43 the kit, 44–51 percussion, each held as " +
                        "the unit's would be, at the level the poly pressure sets. Its sounds are Cut-A-Dor's library (CC0).",
                    style = MaterialTheme.typography.bodySmall,
                )
                Pick("Kit", s.kitNames.getOrElse(s.kitChoice()) { "?" }, s.kitNames) { s.setKit(it) }
            } else Text(
                "Pads: bank 1 the kit (36–43), bank 2 percussion (44–51). Each hit is held until the pad's next hit, " +
                    "at most the pad's own length; the open hat stops at the closed hat. Velocity doesn't reach the " +
                    "ST-224, so a hit's level goes out as poly pressure just before it (this sets the pad's LEVEL on the unit).",
                style = MaterialTheme.typography.bodySmall,
            )
            Pick("Hit levels by", ST_LEVEL.getOrElse(s.vals[F.ST_LEVEL]) { "?" }, ST_LEVEL) { s.set(F.ST_LEVEL, it) }
            Pick("Hold pads at most", ST_HOLD.getOrElse(s.vals[F.ST_HOLD]) { "?" }, ST_HOLD) { s.set(F.ST_HOLD, it) }
        }

        Section("Chops (ST-224 bank 3)") {
            val chopKits = INSTRUMENTS[s.chopTarget].out == F.SND_SAMPLER
            Text(
                "Bank 3's eight pads (52–59) are slices of one break, played on ${INSTRUMENTS[s.chopTarget].name}'s channel " +
                    "(${s.chan[s.chopTarget]}) with the drums. In order, the break plays straight; Rearrange swaps slices, " +
                    "stutters and leaves gaps. Each slice is held one chop length" +
                    if (chopKits) "; the built-in kits play the break at the song's tempo (its pitch moves with it)."
                    else ", with no tempo following (resample on the unit for big tempo changes).",
                style = MaterialTheme.typography.bodySmall,
            )
            val st = INSTRUMENTS.indices.filter { INSTRUMENTS[it].dev == F.DV_ST224 }
            if (st.size > 1)                                    // 0.10.0: the unit, or the built-in kits
                Pick("Chops play on", INSTRUMENTS[s.chopTarget].name, st.map { INSTRUMENTS[it].name }) { s.chooseChopTarget(st[it]) }
            SwitchRow("Chops", s.vals[F.CHOPS] == 1) { s.set(F.CHOPS, if (it) 1 else 0) }
            if (chopKits) {
                val names = s.breakNames()
                Pick("Break", names.getOrElse(s.breakChoice()) { "?" }, names) { s.setBreak(it) }
                val bars = s.breakBars()
                val fits = when (bars) { 2 -> 2; 4 -> 3; 8 -> 4; else -> -1 }   // (the chop length that plays it straight)
                if (bars > 1) Text(
                    if (fits >= 0) "This break is $bars bars: for it straight, Chop length ${CHOP_LEN[fits]}."
                    else "This break is $bars bars: each slice is $bars/8 of a bar.",
                    style = MaterialTheme.typography.bodySmall,
                    color = valueColor(),
                )
            }
            if (s.vals[F.CHOPS] == 1) {
                Text("Chop length", style = MaterialTheme.typography.bodyMedium)
                ChipGrid(CHOP_LEN, { it == s.vals[F.CHOP_LEN] }, 5) { s.set(F.CHOP_LEN, it) }
                SliderRow(s, "Rearrange", F.CHOP_MIX, { if (it == 0) "in order" else "$it" })
            }
        }

        Section("Hats, flams, fills") {
            Text("Closed hat", style = MaterialTheme.typography.bodyMedium)
            ChipGrid(HATS, { it == s.vals[F.HAT_DENS] }, 4) { s.set(F.HAT_DENS, it) }
            Pick("Fill", FILLS.getOrElse(s.vals[F.FILL_EVERY]) { "?" }, FILLS) { s.set(F.FILL_EVERY, it) }
            KnobRow(
                s,
                KnobSpec("Flam", F.FLAM, { if (it == 0) "off" else "$it" }),
                KnobSpec("Ratchets", F.RATCHET, { if (it == 0) "the style's" else "$it" }),
                KnobSpec("Space", F.SPACE, {
                    if (it < 35) "off" else if (it < 61) "the last beat" else if (it < 75) "the last beat, thinner" else "the last two beats"
                }),
                // 0.18.0: on top of each hat's own level, in every mode
                KnobSpec("Hat level", F.HAT_LEVEL, { if (it == 0) "as written" else if (it > 0) "+$it%" else "$it%" }),
            )
            Text(
                "Flam: grace notes before the snare. Ratchets: 32nd hats and snare rushes. Space: hats and percussion " +
                    "leave the phrase's end. Hat level: every hat louder or quieter.",
                style = MaterialTheme.typography.bodySmall,
            )
        }

        Section("Grids (mode Grids)") {
            SwitchRow("Euclidean mode (the fills set each voice's hits)", s.vals[F.G_EUCLID] == 1) {
                s.set(F.G_EUCLID, if (it) 1 else 0)
            }
            if (s.vals[F.G_EUCLID] == 1) {
                for (v in 0 until 3) {
                    SliderRow(s, "${VOICES[v]} length", F.G_LEN0 + v)
                    SliderRow(s, "${VOICES[v]} rotation", F.G_ROT0 + v)
                }
            } else {
                XyPad(s)
                KnobRow(s, KnobSpec("Map X", F.GX), KnobSpec("Map Y", F.GY), KnobSpec("Chaos", F.CHAOS))
            }
            Text("Fill per voice: the kick, snare and percussion density above.", style = MaterialTheme.typography.bodySmall)
            KnobRow(s, *Array(3) { v -> KnobSpec("${VOICES[v]} accent", F.G_ACC0 + v, { "+$it" }) })
            Pick("Clock", GRES.getOrElse(s.vals[F.G_RES]) { "?" }, GRES) { s.set(F.G_RES, it) }
            SwitchRow("Loudest hats to the open hat", s.vals[F.G_OHAT] == 1) { s.set(F.G_OHAT, if (it) 1 else 0) }
            SmallButton("Reset: the pattern from step 1 at the next bar") { Native.nGridsReset() }
        }

        Section("This bar, lane by lane") {
            if (s.drumsOnSt224()) Text("On the ST-224 the kit lanes play its pads (the numbers shown); the Simmons lanes keep theirs.", style = MaterialTheme.typography.bodySmall)
            for (l in 0 until F.NLANES) LaneRow(s, l)
            val builtIn = INSTRUMENTS[s.target[F.GP_DRUMS]].out != F.SND_MIDI
            SmallButton(if (builtIn) "Reset lane notes to the built-in drums'" else "Reset lane notes to the Tanzbär's") { s.resetLaneNotes() }
        }
    }
}

@Composable
private fun LaneRow(s: Store, lane: Int) {
    val bits = s.lanes[lane]
    val id = F.LANE0 + lane
    Column(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(s.laneNames[lane], Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
            if (s.drumsOnSt224() && lane < F.L_SIM1)
                Text("pad ${Native.nLaneNote(lane)}", style = MaterialTheme.typography.bodyMedium)
            else
                Stepper("${s.vals[id]}", { s.set(id, s.vals[id] - 1) }, { s.set(id, s.vals[id] + 1) })
        }
        val plain = LocalPlain.current
        Row(Modifier.fillMaxWidth().padding(top = 2.dp), horizontalArrangement = Arrangement.spacedBy(2.dp)) {
            for (i in 0 until 16) {
                val hit = bits shr i and 1 == 1
                val now = s.running && s.step == i
                Box(Modifier.weight(1f).height(10.dp).stepPad(hit, hit && now, false, false, i % 4 == 0, DevDrums, plain))
            }
        }
    }
}

/** 0.5.8: the bar just made, lane by lane, with the playhead (read once per display frame, never from MIDI ticks).
 *  Tap a step: locked on (always plays, white frame) → knocked out (never plays, red) → back. Locks live in the
 *  core (F.LOCK_ON0 / F.LOCK_OFF0), applied as each bar is made, in every drum mode. */
@Composable
private fun PatternGrid(s: Store) {
    var head by remember { mutableIntStateOf(-1) }
    LaunchedEffect(Unit) {
        while (true) withFrameNanos { head = Native.nPlayStep() }
    }
    var condEdit by remember { mutableIntStateOf(-1) }
    val lanes = (0 until F.NLANES).filter { it < F.L_SIM1 || s.vals[F.DSET] != 0 }
    Text("Tap a step: locked on (white), knocked out (red), back; long-press a locked step for a condition. In every drum mode; Mutate and new seeds keep them. Tap a lane's name: muted (M), soloed (S), back.", style = MaterialTheme.typography.bodySmall)
    val plain = LocalPlain.current
    // the running light above the grid: the playhead, white
    Row(Modifier.fillMaxWidth().padding(top = 4.dp, bottom = 2.dp), verticalAlignment = Alignment.CenterVertically) {
        Spacer(Modifier.width(64.dp))
        for (i in 0 until 16)
            StepLed(head == i, i % 4 == 0, Color.White, Modifier.weight(1f).height(5.dp).padding(horizontal = 2.dp))
    }
    for (l in lanes) {
        val bits = s.lanes[l]
        val on = s.vals[F.LOCK_ON0 + l]
        val off = s.vals[F.LOCK_OFF0 + l]
        val muted = s.vals[F.LANE_MUTE] shr l and 1 == 1
        val solo = s.vals[F.LANE_SOLO] shr l and 1 == 1
        Row(
            Modifier.fillMaxWidth().padding(vertical = 1.dp).alpha(if (muted) 0.4f else 1f),   // a muted lane, dimmed
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                (if (muted) "M " else if (solo) "S " else "") + s.laneNames[l],
                Modifier.width(64.dp).clickable { s.cycleLaneMute(l) },
                style = MaterialTheme.typography.bodySmall,
                color = if (muted) LedMute else if (solo) LedSolo else LabelGrey,
            )
            for (i in 0 until 16) {
                val hit = bits shr i and 1 == 1
                val lockOn = on shr i and 1 == 1
                val lockOff = off shr i and 1 == 1
                Box(
                    Modifier.weight(1f).height(22.dp).padding(1.dp)
                        .stepPad(hit, hit && head == i, lockOn, lockOff, i % 4 == 0, DevDrums, plain)
                        .pointerInput(l, i) {
                            detectTapGestures(
                                onTap = { s.cycleLock(l, i) },
                                onLongPress = { if (s.vals[F.LOCK_ON0 + l] shr i and 1 == 1) condEdit = l * 16 + i },   // (0.6.3: a locked step's condition; read now, not when drawn)
                            )
                        },
                    contentAlignment = Alignment.Center,
                ) {
                    val cd = s.condOf(l, i)
                    if (lockOn && cd != 0) Text(COND_LABELS[cd], fontSize = 7.sp, color = Color.White, maxLines = 1)
                }
            }
        }
    }
    if (condEdit >= 0) {                                    // 0.6.3: long-press on a locked step
        val l = condEdit / 16
        val i = condEdit % 16
        Pick("Condition: ${s.laneNames[l]}, step ${i + 1}", COND_LABELS[s.condOf(l, i)], COND_LABELS) {
            s.setCond(l, i, it)
            condEdit = -1
        }
        Text(
            "A:B plays on the A-th of every B bars; PRE if the lane's conditional step before it played, !PRE if it " +
                "didn't. When the condition fails, the step is knocked out for that bar.",
            style = MaterialTheme.typography.bodySmall,
        )
    }
    SmallButton("Clear all locks") { s.clearLocks() }
}

/** 0.6.3: the conditions' names, in the core's order (gen.h GEN_COND_*: none, PRE, !PRE, then 1:2 2:2 1:3 … 8:8). */
val COND_LABELS: List<String> = listOf("None", "PRE", "!PRE") + (2..8).flatMap { b -> (1..b).map { a -> "$a:$b" } }

/** 0.5.8: Grids' map as an XY pad: one finger moves Map X (across) and Y (up); a second finger sets Chaos by its
 *  height. Values go through the usual settings, only when they change. */
@Composable
private fun XyPad(s: Store) {
    Text("Map: one finger for X and Y, a second finger's height for Chaos.", style = MaterialTheme.typography.bodySmall)
    Box(
        Modifier.fillMaxWidth().aspectRatio(1.8f).padding(vertical = 4.dp)
            .background(Brush.verticalGradient(listOf(Color(0xFF101112), Color(0xFF0B0C0D))), RoundedCornerShape(6.dp))
            .pointerInput(Unit) {
                awaitPointerEventScope {
                    while (true) {
                        val ev = awaitPointerEvent()
                        val down = ev.changes.filter { it.pressed }
                        if (down.isEmpty()) continue
                        fun v(f: Float, size: Int) = (f / size.coerceAtLeast(1) * 127f).toInt().coerceIn(0, 127)
                        val x = v(down[0].position.x, size.width)
                        val y = 127 - v(down[0].position.y, size.height)
                        if (x != s.vals[F.GX]) s.set(F.GX, x)
                        if (y != s.vals[F.GY]) s.set(F.GY, y)
                        if (down.size > 1) {
                            val c = 127 - v(down[1].position.y, size.height)
                            if (c != s.vals[F.CHAOS]) s.set(F.CHAOS, c)
                        }
                        ev.changes.forEach { it.consume() }
                    }
                }
            },
    ) {
        Canvas(Modifier.fillMaxSize()) {
            val p = Offset(s.vals[F.GX] / 127f * size.width, (1f - s.vals[F.GY] / 127f) * size.height)
            for (k in 1..3) {                                     // a printed grid
                drawLine(Color(0xFF26282C), Offset(size.width * k / 4, 0f), Offset(size.width * k / 4, size.height))
                drawLine(Color(0xFF26282C), Offset(0f, size.height * k / 4), Offset(size.width, size.height * k / 4))
            }
            drawLine(DevDrums.copy(alpha = 0.35f), Offset(p.x, 0f), Offset(p.x, size.height))
            drawLine(DevDrums.copy(alpha = 0.35f), Offset(0f, p.y), Offset(size.width, p.y))
            drawCircle(DevDrums.copy(alpha = 0.35f), radius = 10f + s.vals[F.CHAOS] / 127f * size.height * 0.4f, center = p, style = Stroke(2f))
            drawCircle(DevDrums.copy(alpha = 0.25f), radius = 18f, center = p)
            drawCircle(DevDrums, radius = 10f, center = p)
            drawCircle(Color.White, radius = 4f, center = p)
        }
    }
}
