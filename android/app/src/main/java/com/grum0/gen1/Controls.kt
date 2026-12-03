package com.grum0.gen1

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Popup
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.roundToInt
import kotlin.math.sin

/* 0.7.1, the reskin part 2: the one knob and the one fader of mock-up V4, drawn in code (no rendered images), and
 * the GRUMO sticker. Knobs for amounts and character, set in rows; faders for everything still in a slider row. */

/** 0.7.4: knobs and faders as adjustable controls for TalkBack (value, range, set by swipe), like Material's
 *  slider. `state` is what is read out; null reads the number. */
private fun Modifier.adjustable(value: Int, lo: Int, hi: Int, state: String?, set: (Int) -> Unit): Modifier =
    semantics {
        if (state != null) stateDescription = state
        progressBarRangeInfo = ProgressBarRangeInfo(value.toFloat(), lo.toFloat()..hi.toFloat(), (hi - lo - 1).coerceAtLeast(0))
        setProgress { v ->
            val n = v.roundToInt().coerceIn(lo, hi)
            if (n != value) set(n)
            true
        }
    }

private const val START_DEG = 135f   // the knob's travel: 270° clockwise from bottom left to bottom right
private const val SWEEP_DEG = 270f

private fun rad(deg: Float) = Math.toRadians(deg.toDouble())
private fun polar(c: Offset, r: Float, deg: Float) = Offset(c.x + r * cos(rad(deg)).toFloat(), c.y + r * sin(rad(deg)).toFloat())

/** The printed scale around a knob: dots over its 270°, stopping at the bottom so they never meet the label. */
private fun DrawScope.knobScale(c: Offset, r: Float) {
    for (i in 0..10) {
        val big = i == 0 || i == 5 || i == 10
        drawCircle(LabelGrey.copy(alpha = if (big) 0.75f else 0.45f), if (big) 1.6.dp.toPx() else 1.1.dp.toPx(), polar(c, r, START_DEG + i * SWEEP_DEG / 10))
    }
}

/** The knob: a knurled black skirt whose teeth turn with it, a spun-aluminium cap lit from the top left (the light
 *  stays put while the knob turns), the pointer in the device's accent. */
private fun DrawScope.knobBody(t: Float, accent: Color, touched: Boolean) {
    val c = Offset(size.width / 2, size.height / 2)
    val r = size.minDimension / 2 * 0.92f
    val ang = START_DEG + SWEEP_DEG * t.coerceIn(0f, 1f)
    // shadow
    drawCircle(Color.Black.copy(alpha = 0.55f), r * 1.02f, c + Offset(0f, 3.dp.toPx()))
    // skirt
    drawCircle(Brush.radialGradient(listOf(Color(0xFF3A3D42), Color(0xFF1A1B1E), Color(0xFF0C0D0E)), center = c + Offset(-r * 0.3f, -r * 0.4f), radius = r * 1.6f), r, c)
    val teeth = 36
    for (i in 0 until teeth) {
        val a = ang + i * 360f / teeth
        // light on the teeth facing the top left
        val lit = (cos(rad(a + 135f)).toFloat() + 1f) / 2f
        drawLine(
            lerp(Color(0xFF0A0A0B), Color(0xFF55595F), lit),
            polar(c, r * 0.80f, a),
            polar(c, r * 0.98f, a),
            strokeWidth = 1.4.dp.toPx(),
            cap = StrokeCap.Round,
        )
    }
    drawCircle(Color(0xFF050506), r, c, style = Stroke(1.dp.toPx()))
    // cap
    val rc = r * 0.68f
    drawCircle(Color.Black.copy(alpha = 0.5f), rc * 1.04f, c + Offset(0f, 1.dp.toPx()))
    drawCircle(Brush.radialGradient(listOf(Color(0xFFE2E5E9), Color(0xFF9DA2A8), Color(0xFF5E6369)), center = c + Offset(-rc * 0.35f, -rc * 0.45f), radius = rc * 1.5f), rc, c)
    for (k in 1..4) drawCircle(Color.White.copy(alpha = 0.05f), rc * k / 5f, c, style = Stroke(0.6.dp.toPx()))
    drawCircle(Color(0xFF3C4045), rc, c, style = Stroke(0.8.dp.toPx()))
    // pointer
    val glow = if (touched) 0.55f else 0.3f
    drawLine(accent.copy(alpha = glow), polar(c, rc * 0.25f, ang), polar(c, rc * 0.92f, ang), strokeWidth = 4.5.dp.toPx(), cap = StrokeCap.Round)
    drawLine(lerp(accent, Color.White, 0.2f), polar(c, rc * 0.25f, ang), polar(c, rc * 0.92f, ang), strokeWidth = 2.2.dp.toPx(), cap = StrokeCap.Round)
}

/** Grumo's logo as an off-white vinyl sticker: black print, a little gloss, a peeled corner, a drop shadow. */
@Composable
fun GrumoSticker(modifier: Modifier = Modifier) {
    Box(
        modifier
            .size(52.dp, 21.dp)
            .drawBehind {
                val w = size.width
                val h = size.height
                val cut = 6.dp.toPx()
                val body = Path().apply {
                    moveTo(0f, 0f); lineTo(w, 0f); lineTo(w, h - cut); lineTo(w - cut, h); lineTo(0f, h); close()
                }
                // shadow, a little offset
                translate(1.5.dp.toPx(), 2.dp.toPx()) { drawPath(body, Color.Black.copy(alpha = 0.45f)) }
                drawPath(body, Brush.verticalGradient(listOf(Color(0xFFF2EEE4), Color(0xFFDDD7C9))))
                // gloss across the top
                drawPath(body, Brush.linearGradient(0f to Color.White.copy(alpha = 0.35f), 0.45f to Color.Transparent, start = Offset.Zero, end = Offset(w * 0.6f, h)))
                // the peeled corner: its back, folded over, with a soft shadow under it
                val flap = Path().apply { moveTo(w, h - cut); lineTo(w - cut, h); lineTo(w - cut * 1.05f, h - cut * 1.05f); close() }
                drawPath(flap, Color.Black.copy(alpha = 0.25f))
                drawPath(flap, Brush.linearGradient(listOf(Color(0xFFC9C3B5), Color(0xFFA9A396)), start = Offset(w - cut, h - cut), end = Offset(w, h)))
                drawPath(body, Color(0xFFB8B2A4), style = Stroke(0.6.dp.toPx()))
            },
        contentAlignment = Alignment.Center,
    ) {
        Logo(Modifier.padding(end = 3.dp).size(width = 39.dp, height = 13.dp), tint = Color(0xFF151515))
    }
}

/** One knob with its name and value under it. Drag up and down (sideways first for fine steps), double-tap for
 *  the default; while touched, the value shows above it on a small LCD so the finger never hides it. */
@Composable
fun Knob(
    label: String,
    value: Int,
    lo: Int,
    hi: Int,
    default: Int?,
    text: String,
    modifier: Modifier = Modifier,
    sticker: Boolean = false,
    onRelease: (() -> Unit)? = null,
    onChange: (Int) -> Unit,
) {
    val accent = LocalAccent.current
    val current by rememberUpdatedState(value)
    val change by rememberUpdatedState(onChange)
    val release by rememberUpdatedState(onRelease)
    var touched by remember { mutableStateOf(false) }
    var acc by remember { mutableFloatStateOf(0f) }
    var sideways by remember { mutableFloatStateOf(0f) }
    val travel = with(LocalDensity.current) { 160.dp.toPx() }
    val fineAt = with(LocalDensity.current) { 40.dp.toPx() }
    val span = (hi - lo).coerceAtLeast(1)
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        Box(
            Modifier
                .size(76.dp, 62.dp)
                .adjustable(value, lo, hi, "$label $text") { change(it) }
                .pointerInput(lo, hi) {
                    detectDragGestures(
                        onDragStart = {
                            touched = true
                            acc = current.toFloat()
                            sideways = 0f
                        },
                        onDragEnd = {
                            touched = false
                            release?.invoke()
                        },
                        onDragCancel = {
                            touched = false
                            release?.invoke()
                        },
                    ) { ch, d ->
                        ch.consume()
                        sideways += d.x
                        val fine = abs(sideways) > fineAt
                        acc = (acc - d.y / travel * span * (if (fine) 0.2f else 1f)).coerceIn(lo.toFloat(), hi.toFloat())
                        val v = acc.roundToInt()
                        if (v != current) change(v)
                    }
                }
                .pointerInput(default) {
                    detectTapGestures(onDoubleTap = { if (default != null) change(default) })
                },
            contentAlignment = Alignment.Center,
        ) {
            Canvas(Modifier.matchParentSize()) { knobScale(Offset(size.width / 2, size.height / 2), 27.dp.toPx()) }
            if (sticker) GrumoSticker(Modifier.offset(x = 23.dp, y = 14.dp).rotate(12f))
            Canvas(Modifier.size(48.dp)) { knobBody((value - lo).toFloat() / span, accent, touched) }
            if (touched) {
                val up = with(LocalDensity.current) { (-44).dp.roundToPx() }
                Popup(alignment = Alignment.TopCenter, offset = IntOffset(0, up)) {
                    Lcd { Text(text, style = LcdText, fontSize = 15.sp, maxLines = 1) }
                }
            }
        }
        Text(label, style = CapLabel, fontSize = 12.sp, color = LabelGrey, maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(text, color = valueColor(), fontSize = 12.sp, maxLines = 2, textAlign = TextAlign.Center, lineHeight = 13.sp)
    }
}

/** A knob for one engine setting, as in a KnobRow. */
class KnobSpec(val label: String, val id: Int, val fmt: (Int) -> String = { it.toString() }, val sticker: Boolean = false)

/** Knobs side by side, `perRow` to a line, each on a setting of the engine. */
@Composable
fun KnobRow(s: Store, vararg knobs: KnobSpec, perRow: Int = 3) {
    if (LocalPlain.current) {                       // the plain look: one slider row each, as before 0.7.1
        for (k in knobs) SliderRow(s, k.label, k.id, k.fmt)
        return
    }
    knobs.toList().chunked(perRow).forEach { row ->
        Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), horizontalArrangement = Arrangement.SpaceEvenly) {
            row.forEach { k ->
                val lo = s.lo[k.id]
                val hi = s.hi[k.id]
                if (hi > lo) {
                    Knob(
                        k.label, s.vals[k.id], lo, hi, Native.nDefault(k.id), k.fmt(s.vals[k.id]),
                        Modifier.weight(1f), sticker = k.sticker,
                    ) { s.set(k.id, it) }
                } else {
                    Spacer(Modifier.weight(1f))
                }
            }
            repeat(perRow - row.size) { Spacer(Modifier.weight(1f)) }
        }
    }
}

/** The fader: a dark slot with a printed scale, the accent line up to the cap, a ribbed cap with a centre line.
 *  Tap or drag anywhere to move it; double-tap for the default (when there is one). */
@Composable
fun Fader(value: Int, lo: Int, hi: Int, default: Int?, modifier: Modifier = Modifier, onChange: (Int) -> Unit) {
    val accent = LocalAccent.current
    val change by rememberUpdatedState(onChange)
    if (LocalPlain.current) {
        Slider(
            value = value.toFloat().coerceIn(lo.toFloat(), hi.toFloat()),
            onValueChange = { val v = it.roundToInt(); if (v != value) change(v) },
            valueRange = lo.toFloat()..hi.toFloat(),
            colors = accentSlider(),
            modifier = modifier.fillMaxWidth(),
        )
        return
    }
    val span = (hi - lo).coerceAtLeast(1)
    val capW = with(LocalDensity.current) { 16.dp.toPx() }
    fun at(x: Float, w: Float): Int {
        if (w <= capW) return value                    // (0.7.4: not laid out yet)
        val f = ((x - capW / 2) / (w - capW)).coerceIn(0f, 1f)
        return lo + (f * span).roundToInt()
    }
    Box(
        modifier
            .fillMaxWidth()
            .height(44.dp)
            .adjustable(value, lo, hi, null) { change(it) }
            .pointerInput(lo, hi) {
                detectHorizontalDragGestures(onDragStart = { change(at(it.x, size.width.toFloat())) }) { ch, _ ->
                    ch.consume()
                    change(at(ch.position.x, size.width.toFloat()))
                }
            }
            .pointerInput(lo, hi, default) {
                detectTapGestures(
                    onTap = { change(at(it.x, size.width.toFloat())) },
                    onDoubleTap = { if (default != null) change(default) },
                )
            }
            .drawBehind {
                val w = size.width
                val cy = size.height / 2
                val x0 = capW / 2
                val x1 = w - capW / 2
                val t = ((value - lo).toFloat() / span).coerceIn(0f, 1f)
                val x = x0 + (x1 - x0) * t
                // printed scale under the slot
                for (i in 0..10) {
                    val tx = x0 + (x1 - x0) * i / 10
                    val big = i % 5 == 0
                    drawLine(LabelGrey.copy(alpha = if (big) 0.6f else 0.35f), Offset(tx, cy + 7.dp.toPx()), Offset(tx, cy + (if (big) 12 else 10).dp.toPx()), 1.dp.toPx())
                }
                // the slot
                val sh = 6.dp.toPx()
                drawRoundRect(Color(0xFF070808), Offset(x0 - 2.dp.toPx(), cy - sh / 2), Size(x1 - x0 + 4.dp.toPx(), sh), CornerRadius(sh / 2))
                drawLine(Color.White.copy(alpha = 0.06f), Offset(x0, cy + sh / 2 + 0.5f), Offset(x1, cy + sh / 2 + 0.5f), 1f)
                // accent line up to the cap
                drawLine(accent.copy(alpha = 0.3f), Offset(x0, cy), Offset(x, cy), 4.dp.toPx(), cap = StrokeCap.Round)
                drawLine(accent, Offset(x0, cy), Offset(x, cy), 1.6.dp.toPx(), cap = StrokeCap.Round)
                // the cap
                val ch = 30.dp.toPx()
                val top = cy - ch / 2
                drawRoundRect(Color.Black.copy(alpha = 0.6f), Offset(x - capW / 2, top + 3.dp.toPx()), Size(capW, ch), CornerRadius(3.dp.toPx()))
                drawRoundRect(
                    Brush.horizontalGradient(listOf(Color(0xFF55595F), Color(0xFF3A3D42), Color(0xFF26282C)), startX = x - capW / 2, endX = x + capW / 2),
                    Offset(x - capW / 2, top),
                    Size(capW, ch),
                    CornerRadius(3.dp.toPx()),
                )
                for (k in -3..3) {
                    if (k == 0) continue
                    val gy = cy + k * 3.6f.dp.toPx()
                    drawLine(Color.Black.copy(alpha = 0.55f), Offset(x - capW / 2 + 2.dp.toPx(), gy), Offset(x + capW / 2 - 2.dp.toPx(), gy), 1.dp.toPx())
                    drawLine(Color.White.copy(alpha = 0.10f), Offset(x - capW / 2 + 2.dp.toPx(), gy + 1.dp.toPx()), Offset(x + capW / 2 - 2.dp.toPx(), gy + 1.dp.toPx()), 1f)
                }
                drawLine(lerp(accent, Color.White, 0.3f), Offset(x - capW / 2 + 2.dp.toPx(), cy), Offset(x + capW / 2 - 2.dp.toPx(), cy), 1.6.dp.toPx())
                drawRoundRect(Color(0xFF040405), Offset(x - capW / 2, top), Size(capW, ch), CornerRadius(3.dp.toPx()), style = Stroke(1.dp.toPx()))
            },
    )
}

/** 0.7.2: the macro (Play → Perform) as a knob, −64…63 with 0 in the middle: springs back to 0 when let go unless
 *  latched (the core's latch decides; this only sets 0 on release when unlatched). */
@Composable
fun MacroKnob(s: Store, modifier: Modifier = Modifier) {
    val v = s.vals[F.MACRO]
    if (LocalPlain.current) {
        Slider(
            value = v.toFloat(),
            onValueChange = { if (it.roundToInt() != s.vals[F.MACRO]) s.set(F.MACRO, it.roundToInt()) },
            onValueChangeFinished = { if (s.vals[F.MACRO_LATCH] == 0) s.set(F.MACRO, 0) },
            valueRange = -64f..63f,
            colors = accentSlider(),
            modifier = modifier.fillMaxWidth(),
        )
        return
    }
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.Center) {
        Knob(
            "Macro", v, -64, 63, 0, if (v == 0) "0" else if (v > 0) "+$v" else "$v",
            onRelease = { if (s.vals[F.MACRO_LATCH] == 0) s.set(F.MACRO, 0) },
        ) { s.set(F.MACRO, it) }
    }
}
