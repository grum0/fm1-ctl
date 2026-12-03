package com.grum0.gen1

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Typography
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

val Accent = DevDrums
val Mint = Color(0xFF7FD6C2)
val Panel = PanelMid

@Composable
fun Gen1Theme(content: @Composable () -> Unit) {
    val base = Typography()
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = DevTop,
            secondary = Mint,
            background = RackBg,
            surface = Color(0xFF1D1F22),
            surfaceVariant = PanelMid,
            onBackground = Color(0xFFE6EAEF),
            onSurface = Color(0xFFE6EAEF),
            onPrimary = Color(0xFF0B0C0D),
            secondaryContainer = Color(0xFF26343A),
            onSecondaryContainer = DevTop,
            surfaceContainerLowest = Color(0xFF0B0C0D),
            surfaceContainerLow = Color(0xFF141517),
            surfaceContainer = Color(0xFF1A1B1E),
            surfaceContainerHigh = Color(0xFF232528),
            surfaceContainerHighest = Color(0xFF2B2D31),
            surfaceTint = Color.Transparent,
            outline = Color(0xFF4A4F55),
            outlineVariant = Color(0xFF34373B),
        ),
        typography = base.copy(
            titleSmall = base.titleSmall.copy(fontFamily = Barlow, fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp),
            labelLarge = base.labelLarge.copy(fontFamily = Barlow, fontWeight = FontWeight.SemiBold, letterSpacing = 0.8.sp),
            labelMedium = base.labelMedium.copy(fontFamily = Barlow, fontWeight = FontWeight.SemiBold, letterSpacing = 0.8.sp),
            labelSmall = base.labelSmall.copy(fontFamily = Barlow, fontWeight = FontWeight.SemiBold, letterSpacing = 0.8.sp),
        ),
        content = content,
    )
}

/** A section of a page: a device panel in the V4 finish, its accent chosen by its title (see Skin.kt). */
@Composable
fun Section(title: String, accent: Color = accentFor(title), content: @Composable ColumnScope.() -> Unit) {
    DevicePanel(title, accent, content = content)
}

/** The colour a value is printed in, inside the current device: its accent, a little lighter. */
@Composable
fun valueColor(): Color = lerp(LocalAccent.current, Color.White, 0.25f)

@Composable
fun accentSlider() = SliderDefaults.colors(
    thumbColor = lerp(LocalAccent.current, Color.White, 0.15f),
    activeTrackColor = LocalAccent.current,
    inactiveTrackColor = Color(0xFF34373B),
    activeTickColor = Color.Transparent,
    inactiveTickColor = Color.Transparent,
)

/** A setting from the engine as a slider with its value on the right. */
@Composable
fun SliderRow(
    s: Store,
    label: String,
    id: Int,
    fmt: (Int) -> String = { it.toString() },
    lo: Int = s.lo[id],
    hi: Int = s.hi[id],
) {
    if (hi <= lo) return
    val v = s.vals[id]
    Column(Modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, style = MaterialTheme.typography.bodyMedium)
            Text(fmt(v), style = MaterialTheme.typography.bodyMedium, color = valueColor())
        }
        Slider(
            value = v.toFloat().coerceIn(lo.toFloat(), hi.toFloat()),
            onValueChange = { s.set(id, it.roundToInt()) },
            valueRange = lo.toFloat()..hi.toFloat(),
            colors = accentSlider(),
        )
    }
}

/** A controller slider: not a setting, a number sent straight out. */
@Composable
fun ValueSlider(label: String, value: Int, onChange: (Int) -> Unit, max: Int = 127, note: String = "") {
    Column(Modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, style = MaterialTheme.typography.bodyMedium)
            Text(
                if (note.isEmpty()) value.toString() else "$value  $note",
                style = MaterialTheme.typography.bodyMedium,
                color = valueColor(),
            )
        }
        Slider(
            value = value.toFloat(),
            onValueChange = { onChange(it.roundToInt().coerceIn(0, max)) },
            valueRange = 0f..max.toFloat(),
            colors = accentSlider(),
        )
    }
}

/** A setting with minus and plus. */
@Composable
fun StepRow(
    s: Store,
    label: String,
    id: Int,
    fmt: (Int) -> String = { it.toString() },
) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(label, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
        Stepper(fmt(s.vals[id]), { s.set(id, s.vals[id] - 1) }, { s.set(id, s.vals[id] + 1) })
    }
}

@Composable
fun Stepper(text: String, onMinus: () -> Unit, onPlus: () -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        CapButton("−", Modifier.width(46.dp), minHeight = 36.dp, onClick = onMinus)
        Text(
            text,
            Modifier.width(64.dp),
            color = valueColor(),
            style = MaterialTheme.typography.bodyMedium,
            textAlign = androidx.compose.ui.text.style.TextAlign.Center,
        )
        CapButton("+", Modifier.width(46.dp), minHeight = 36.dp, onClick = onPlus)
    }
}

/** An on/off setting: a button with an LED, lit = on. */
@Composable
fun SwitchRow(label: String, on: Boolean, onChange: (Boolean) -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .padding(vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(label, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
        LedButton(if (on) "On" else "Off", on, Modifier.width(64.dp)) { onChange(!on) }
    }
}

/** A button that opens a list. */
@Composable
fun Pick(label: String, current: String, options: List<String>, modifier: Modifier = Modifier, onPick: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box(modifier) {
        CapButton(if (label.isEmpty()) "$current  ▾" else "$label: $current  ▾", Modifier.fillMaxWidth()) { open = true }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            options.forEachIndexed { i, name ->
                DropdownMenuItem(text = { Text(name) }, onClick = {
                    open = false
                    onPick(i)
                })
            }
        }
    }
}

/** A setting's choices as a row of LED buttons, one lit, in lines of perRow. */
@Composable
fun ChipGrid(items: List<String>, selected: (Int) -> Boolean, perRow: Int, onClick: (Int) -> Unit) {
    items.indices.chunked(perRow).forEach { row ->
        Row(Modifier.fillMaxWidth().padding(vertical = 2.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            row.forEach { i ->
                LedButton(items[i], selected(i), Modifier.weight(1f)) { onClick(i) }
            }
            repeat(perRow - row.size) { Spacer(Modifier.weight(1f)) }
        }
    }
}

@Composable
fun BigButton(text: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    CapButton(text, modifier, minHeight = 48.dp, onClick = onClick)
}

@Composable
fun SmallButton(text: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    CapButton(text, modifier, onClick = onClick)
}

fun chanText(c: Int) = "ch $c"
