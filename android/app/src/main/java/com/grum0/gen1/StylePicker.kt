package com.grum0.gen1

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** The style, chosen in two steps: its family (HIP, FNK, ...), then the style, each with the tempos it sits at and
 *  the artists or scene it comes from. With "Hide styles that don't suit the Tanzbär" on, those are left out (the
 *  style playing always shows). With the JV-1010 suggestions on, each row carries its chords part on the JV
 *  ("JV 1"), so styles can be browsed by sound. */
@Composable
fun StylePicker(s: Store) {
    val cur = s.vals[F.STYLE].coerceIn(0, s.styleNames.size - 1)
    var open by remember { mutableStateOf(false) }
    var cat by remember { mutableIntStateOf(s.styleCat[cur]) }
    CapButton("${s.catCodes[s.styleCat[cur]]} · ${s.styleNames[cur]} · ${s.styleLo[cur]}–${s.styleHi[cur]} BPM  ▾", Modifier.fillMaxWidth()) {
        cat = s.styleCat[cur]
        open = true
    }
    if (!open) return
    AlertDialog(
        onDismissRequest = { open = false },
        confirmButton = { CapButton("Close") { open = false } },
        title = { Text("STYLE", style = StripLabel, color = DevTop) },
        containerColor = Color(0xFF1D1F22),
        text = {
            Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState())) {
                // a family with no style left to show is left out too
                val fams = s.catCodes.indices.filter { c ->
                    s.styleNames.indices.any { s.styleCat[it] == c && (it == cur || !s.hideNonTanz || s.styleTanz[it]) }
                }
                ChipGrid(fams.map { s.catCodes[it] }, { fams[it] == cat }, 3) { cat = fams[it] }
                Text(
                    s.catNames[cat],
                    Modifier.padding(top = 10.dp, bottom = 4.dp),
                    style = MaterialTheme.typography.titleSmall,
                    color = DevTop,
                )
                val shown = s.styleNames.indices.filter { s.styleCat[it] == cat && (it == cur || !s.hideNonTanz || s.styleTanz[it]) }
                for (i in shown) {
                    run {
                        val here = i == cur
                        Row(
                            Modifier
                                .fillMaxWidth()
                                .padding(vertical = 2.dp)
                                .background(if (here) Color(0xFF2B2D31) else Color.Transparent, RoundedCornerShape(8.dp))
                                .clickable {
                                    s.set(F.STYLE, i)
                                    open = false
                                }
                                .padding(horizontal = 10.dp, vertical = 12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Column(Modifier.weight(1f)) {
                                Text(
                                    s.styleNames[i],
                                    style = MaterialTheme.typography.bodyLarge,
                                    fontWeight = if (here) FontWeight.Bold else FontWeight.Normal,
                                )
                                if (s.styleRef[i].isNotEmpty()) {
                                    Text(s.styleRef[i], style = MaterialTheme.typography.bodySmall, color = LabelGrey)
                                }
                            }
                            val jv = JvData.CHORDS.getOrElse(i) { 0 }
                            if (s.jvHints && jv > 0) {
                                Text(
                                    "JV $jv",
                                    Modifier.padding(end = 8.dp),
                                    style = MaterialTheme.typography.labelSmall,
                                    color = LabelGrey,
                                )
                            }
                            Text("${s.styleLo[i]}–${s.styleHi[i]}", style = LcdText, fontSize = 14.sp)
                        }
                    }
                }
            }
        },
    )
}
