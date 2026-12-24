package com.grum0.gen1

import android.os.Handler
import android.os.Looper
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import java.util.Locale

/** 0.16.0: one knob of the built-in sounds' mix: its label, setting (F.SND_MIX_*), highest value and text. */
private class MixKnob(val label: String, val p: Int, val hi: Int = 127, val fmt: (Int) -> String = ::mixDb)

/** A level or a send: 100 is 0 dB, 0.4 dB a step, 0 off (snd.c mix_gain). */
fun mixDb(v: Int): String = if (v <= 0) "off" else String.format(Locale.US, "%+.1f dB", (v - 100) * 0.4)

private val ECHO_TIMES = listOf("1/16", "1/8 triplet", "1/8", "dotted 1/8", "1/4 triplet", "1/4", "dotted 1/4", "1/2")

private fun amount(v: Int) = if (v <= 0) "off" else "$v"

/** Knobs side by side (sliders in the plain look), each on a setting of the mix; double-tap a knob for its default. */
@Composable
private fun MixRow(s: Store, vararg knobs: MixKnob, perRow: Int = 3) {
    if (LocalPlain.current) {
        for (k in knobs) ValueSlider(k.label, s.mix[k.p], { s.setMix(k.p, it) }, max = k.hi, note = k.fmt(s.mix[k.p]))
        return
    }
    knobs.toList().chunked(perRow).forEach { row ->
        Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), horizontalArrangement = Arrangement.SpaceEvenly) {
            row.forEach { k ->
                Knob(k.label, s.mix[k.p], 0, k.hi, Native.nSndMixDefault(k.p), k.fmt(s.mix[k.p]), Modifier.weight(1f)) {
                    s.setMix(k.p, it)
                }
            }
            repeat(perRow - row.size) { Spacer(Modifier.weight(1f)) }
        }
    }
}

/** The kit's name on the mixer: its first instrument's, without "(built in)". */
private fun kitName(kit: Int): String =
    INSTRUMENTS.firstOrNull { it.out == kit }?.name?.removeSuffix(" (built in)") ?: "Kit $kit"

/** Rig → the built-in sounds' mix: each kit in use with its level and its sends to the room and the echo; the two
 *  buses' compressors and the duck; the room, the echo and the master. */
@Composable
fun MixSection(s: Store) {
    Text(
        "Each built-in instrument's level, and how much of it goes to the room (a reverb) and the echo (a ping-pong " +
            "delay on the song's tempo, left then right). The drums, the kits and the kick go through the drum bus's " +
            "compressor, the two basses through the bass bus's, ducked at every kick. Levels: 0 dB is where they were " +
            "before the mixer; the starting mix comes from measuring the styles' demos. Double-tap a knob for its " +
            "starting value. The preset slots keep it (all and song). The room and the echo follow the style, unless " +
            "switched off on Rig (Settings follow the style).",
        style = MaterialTheme.typography.bodySmall,
    )
    val kits = s.mixKits()
    if (kits.isEmpty()) {
        Text(
            "No part plays a built-in instrument: the levels appear here for the ones in use.",
            Modifier.padding(top = 4.dp),
            style = MaterialTheme.typography.bodySmall,
            color = valueColor(),
        )
    }
    for (k in kits) {
        Text(kitName(k), Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodyMedium)
        MixRow(
            s,
            MixKnob("Level", F.SND_MIX_LEVEL + k),
            MixKnob("Room", F.SND_MIX_REV + k),
            MixKnob("Echo", F.SND_MIX_DLY + k),
        )
    }
    Text("Buses", Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
    MixRow(
        s,
        MixKnob("Drum comp", F.SND_MIX_DCOMP, fmt = ::amount),
        MixKnob("Bass comp", F.SND_MIX_BCOMP, fmt = ::amount),
        MixKnob("Duck", F.SND_MIX_DUCK, fmt = { if (it <= 0) "off" else String.format(Locale.US, "-%.1f dB", 18.0 * it / 127) }),
    )
    Text("Room and echo", Modifier.padding(top = 8.dp), style = MaterialTheme.typography.bodyMedium)
    MixRow(
        s,
        MixKnob("Room size", F.SND_MIX_RSIZE, fmt = { "$it" }),
        MixKnob("Room level", F.SND_MIX_RLEVEL),
        MixKnob("Echo time", F.SND_MIX_DTIME, hi = F.SND_DT_N - 1, fmt = { ECHO_TIMES.getOrElse(it) { "?" } }),
        MixKnob("Feedback", F.SND_MIX_DFB, fmt = { "${85 * it / 127}%" }),
        MixKnob("Echo level", F.SND_MIX_DLEVEL),
        MixKnob("Master", F.SND_MIX_MASTER),
    )
    Text(
        "The drum comp takes the hits' bodies down and lets their fronts through; the duck dips the basses at each " +
            "kick (the built-in drums' bass drum, the kits' two kicks, the kick's notes) and brings them back in half " +
            "a beat. The master goes into a soft clip, as before: turn it down for a cleaner, quieter sound.",
        Modifier.padding(top = 4.dp),
        style = MaterialTheme.typography.bodySmall,
    )
    SmallButton("Back to the starting mix") { s.resetMix() }
}

/** 0.16.0: the same bars as the .mid, played by the built-in sounds as they are now (their settings, programs and the
 *  mix) into a 24-bit stereo WAV, then the sound's tail until it has ended (4 s at most). Rendered after the picker
 *  closes, on a thread of its own: the engine renders a copy of itself and of the sounds, so nothing playing moves.
 *  Parts that go to MIDI out aren't in it. */
@Composable
fun ExportWav(s: Store) {
    val ctx = LocalContext.current
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("audio/wav")) { uri ->
        if (uri == null || s.wavBusy) return@rememberLauncherForActivityResult
        if (s.running) {
            s.exportNote = "Stop first: the export renders while stopped."
            return@rememberLauncherForActivityResult
        }
        val bars = s.exportBars
        val fromTop = s.exportFromTop
        val target = s.wavLoud
        val loud = IntArray(3)
        val info = IntArray(8)
        Native.nAudioInfo(info)
        val rate = if (info[1] > 0) info[1] else 48000
        val main = Handler(Looper.getMainLooper())
        val cr = ctx.applicationContext.contentResolver
        s.wavBusy = true
        s.exportNote = "Rendering the WAV…"
        Thread {
            val r = try {
                cr.openFileDescriptor(uri, "w")?.use { pfd -> Native.nWavExport(bars, fromTop, pfd.fd, target, loud) } ?: WAV_WRITE
            } catch (e: Exception) {
                WAV_WRITE
            }
            main.post {
                s.wavBusy = false
                s.exportNote = when {
                    r > 0 -> String.format(Locale.US, "Saved the WAV (%.1f s, %d Hz, 24-bit).", r.toDouble() / rate, rate) +
                        if (target == 0) "" else loudNote(target, loud)
                    r == -1 -> "Stop first: the export renders while stopped."
                    r == -2 -> "The bars didn't fit; try fewer."
                    r == -11 -> "The phone's sound output didn't answer; try again."
                    r == -10 -> "Not enough memory for the WAV; try fewer bars."
                    else -> "Couldn't write the WAV."
                }
            }
        }.start()
    }
    Text(
        "The same bars played by the built-in instruments, through the mix, as a 24-bit WAV (then the sound's tail, " +
            "up to 4 s) to sample or drop into the MPC. Parts going to MIDI out aren't in it.",
        Modifier.padding(top = 8.dp),
        style = MaterialTheme.typography.bodySmall,
    )
    Text("Loudness", style = MaterialTheme.typography.bodyMedium)
    ChipGrid(WAV_LOUD.map { if (it == 0) "As it is" else "$it LUFS" }, { WAV_LOUD[it] == s.wavLoud }, WAV_LOUD.size) {
        s.wavLoud = WAV_LOUD[it]
        s.touch()
    }
    Text(
        "As it is: the mix at the level you hear. -14 is what streaming services play at, -10 a loud master. The bars " +
            "are measured and turned up or down to it, with a limiter that keeps the peaks under -1 dB.",
        style = MaterialTheme.typography.bodySmall,
    )
    val none = s.mixKits().isEmpty()
    CapButton(
        if (s.wavBusy) "Rendering…" else "Export .wav…",
        enabled = !s.running && !s.wavBusy && !none,
    ) { save.launch(s.exportWavName()) }
    if (none) Text("No part plays a built-in instrument.", style = MaterialTheme.typography.bodySmall)
}

private const val WAV_WRITE = -12

/** 0.21.0: the WAV's loudness targets, LUFS (0: as it is) */
val WAV_LOUD = listOf(0, -14, -10)

/** What a target did (nWavExport's info: the loudness before and after, the most the limiter took off, x 10) */
private fun loudNote(target: Int, v: IntArray): String {
    if (v[0] <= -990) return " It is silent: no loudness to set."
    val s = String.format(Locale.US, " %.1f LUFS, was %.1f; the limiter took %.1f dB off the highest peak.", v[1] / 10.0, v[0] / 10.0, v[2] / 10.0)
    return if (v[1] < target * 10 - 3) "$s Nearer to $target would squash it." else s
}
