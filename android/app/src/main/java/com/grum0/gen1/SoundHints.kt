// SPDX-License-Identifier: GPL-3.0-only
package com.grum0.gen1

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

/** 0.7.9: the style guide's suggested instrument and sound for each part of the style (android/tools/sounds, through
 *  the core's eng_sound_hint), under the style on Play: one line to tap, opening to a line per part that is on and
 *  the style's note (two synths on one part, a sound played by hand). Monologue #n and Volca FM #n are the GEN-1
 *  Styles banks' programs. Only suggestions: nothing is sent. */
@Composable
fun SoundHints(s: Store) {
    var open by remember { mutableStateOf(false) }
    val st = s.vals[F.STYLE]
    val hint = remember(st) { List(F.SH_COUNT) { Native.nSoundHint(st, it) } }
    fun on(p: Int) = s.vals[F.part(p, F.PF_ON)] == 1
    val lines = buildList {
        if (on(F.GP_DRUMS)) add("Drums" to hint[F.SH_DRUMS])
        if (on(F.GP_BASS) || on(F.GP_KICK)) add("Bass and kick" to hint[F.SH_BASS])
        if (on(F.GP_CHORD)) add("Chords" to hint[F.SH_CHORDS])
        if (on(F.GP_LEAD)) add("Lead" to hint[F.SH_LEAD])
        if (on(F.GP_ARP) || on(F.GP_RAND)) add("Arp and Marble" to hint[F.SH_ARP])
        add("Note" to hint[F.SH_NOTE])
    }.filter { it.second.isNotEmpty() }
    if (lines.isEmpty()) return
    Column(Modifier.fillMaxWidth().clickable { open = !open }.padding(vertical = 2.dp)) {
        Text(
            if (open) "Suggested sounds ▾" else "Suggested sounds ▸",
            style = MaterialTheme.typography.bodySmall,
            color = valueColor(),
        )
        if (open) {
            for ((part, txt) in lines) Text("$part: $txt", style = MaterialTheme.typography.bodySmall)
        }
    }
}
