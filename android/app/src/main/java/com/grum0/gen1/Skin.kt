package com.grum0.gen1

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageShader
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.ShaderBrush
import androidx.compose.ui.graphics.TileMode
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/* 0.7.0: the V4 look without the V4 layout (the reskin, round 28). Colours and finishes are taken from mock-up V4's
 * stylesheet: one panel finish for every device, one accent colour per device for its strip line, LEDs and pointers,
 * hardware buttons with an LED, a green LCD and a red 7-segment tempo. All drawn in code; the fonts are Barlow
 * Condensed (labels) and Share Tech Mono (displays), both SIL OFL 1.1, bundled under res/font. */

// ---- palette (mock-up V4) ----

val DevDrums = Color(0xFFFF8A2A)
val DevBass = Color(0xFF2EC4B6)
val DevChords = Color(0xFFA98BFF)
val DevArp = Color(0xFFFFD23F)
val DevLead = Color(0xFFFF6FA8)
val DevMarble = Color(0xFF8FE3FF)
val DevTop = Color(0xFF8FE3FF)     // the top bar, and the pages that belong to no device (Song, Clock, Rig)
val DevMixer = Color(0xFFC9CDD2)   // levels and controller pages
val LedMute = Color(0xFFFF5A3C)
val LedSolo = Color(0xFFFFD23F)

val RackBg = Color(0xFF0B0C0D)
val PanelTop = Color(0xFF2B2D31)
val PanelMid = Color(0xFF232528)
val PanelBottom = Color(0xFF1D1F22)
val PanelEdge = Color(0xFF060707)
val LabelGrey = Color(0xFFA2A8AF)
val CapText = Color(0xFFD0D4D9)
val LcdGreen = Color(0xFFA6F5BF)
val SegRed = Color(0xFFFF6B4D)

/** The accent of the device panel around a control. */
val LocalAccent = staticCompositionLocalOf { DevTop }

/** 0.7.2: the plain look (Rig → Look): flat cards, chips, sliders and plain text instead of the hardware finish,
 *  for a dim room or a small screen. Every skinned control checks it. */
val LocalPlain = staticCompositionLocalOf { false }

/** Which device a section belongs to, by its title. */
fun accentFor(title: String): Color {
    val t = title.lowercase()
    return when {
        "bass" in t -> DevBass
        "chord" in t || t == "keys" -> DevChords
        "arp" in t -> DevArp
        "lead" in t -> DevLead
        "marble" in t -> DevMarble
        listOf("drum", "grid", "hats", "st-224", "chops", "tanzbär", "lane", "pattern", "kick").any { it in t } -> DevDrums
        "instrument controls" in t || "sequencer" in t -> DevMixer
        else -> DevTop
    }
}

// ---- fonts ----

val Barlow = FontFamily(
    Font(R.font.barlow_condensed_semibold, FontWeight.SemiBold),
    Font(R.font.barlow_condensed_bold, FontWeight.Bold),
)
val ShareMono = FontFamily(Font(R.font.share_tech_mono, FontWeight.Normal))

val CapLabel = TextStyle(fontFamily = Barlow, fontWeight = FontWeight.SemiBold, fontSize = 14.sp, letterSpacing = 0.6.sp)
val StripLabel = TextStyle(fontFamily = Barlow, fontWeight = FontWeight.Bold, fontSize = 15.sp, letterSpacing = 2.7.sp)

// ---- finishes ----

/** A little grain over the panels: a 64 px tile of faint light and dark specks, made once. */
private val grain: ShaderBrush by lazy {
    val n = 64
    val px = IntArray(n * n)
    var r = 0x2545F491
    for (i in px.indices) {
        r = r xor (r shl 13); r = r xor (r ushr 17); r = r xor (r shl 5)
        val a = (r ushr 24) and 0x1F            // 0..31 alpha
        px[i] = if (r and 1 == 0) (a shl 24) or 0xFFFFFF else (a shl 24)
    }
    val bmp = Bitmap.createBitmap(px, n, n, Bitmap.Config.ARGB_8888)
    ShaderBrush(ImageShader(bmp.asImageBitmap(), TileMode.Repeated, TileMode.Repeated))
}

/** A slotted panel screw, centred at c. */
private fun DrawScope.screw(c: Offset) {
    val r = 4.5.dp.toPx()
    drawCircle(Color.Black.copy(alpha = 0.6f), r + 1.dp.toPx(), c + Offset(0f, 1.dp.toPx()))
    drawCircle(
        Brush.radialGradient(
            listOf(Color(0xFFD3D7DC), Color(0xFF7D8288), Color(0xFF34373B)),
            center = c + Offset(-r * 0.25f, -r * 0.35f),
            radius = r * 1.3f,
        ),
        r,
        c,
    )
    val s = r * 0.62f
    drawLine(Color(0xFF1A1B1D), c + Offset(-s, s * 0.35f), c + Offset(s, -s * 0.35f), strokeWidth = 1.3.dp.toPx())
}

/** One device panel: a name strip with the device's accent line and two screws, the shared panel finish, grain.
 *  The controls inside take the accent from LocalAccent. */
@Composable
fun DevicePanel(title: String, accent: Color = accentFor(title), modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    if (LocalPlain.current) {
        CompositionLocalProvider(LocalAccent provides accent) {
            Column(
                modifier
                    .fillMaxWidth()
                    .padding(vertical = 6.dp)
                    .background(Color(0xFF1D1F22), RoundedCornerShape(8.dp))
                    .padding(12.dp),
            ) {
                Text(title, style = StripLabel.copy(letterSpacing = 1.sp), color = lerp(Color(0xFFDDDDDD), accent, 0.85f))
                Spacer(Modifier.height(6.dp))
                content()
            }
        }
        return
    }
    CompositionLocalProvider(LocalAccent provides accent) {
        Column(
            modifier
                .fillMaxWidth()
                .padding(vertical = 6.dp)
                .drawBehind {
                    val rad = CornerRadius(6.dp.toPx())
                    // drop shadow
                    drawRoundRect(Color.Black.copy(alpha = 0.55f), Offset(0f, 4.dp.toPx()), size, rad)
                    drawRoundRect(Brush.verticalGradient(0f to PanelTop, 0.35f to PanelMid, 1f to PanelBottom), cornerRadius = rad)
                    drawRoundRect(grain, cornerRadius = rad, alpha = 0.55f)   // (0.7.4: not in the corners outside the panel)
                    // light on the top edge, dark at the bottom, a black outline
                    drawLine(Color.White.copy(alpha = 0.11f), Offset(rad.x, 1f), Offset(size.width - rad.x, 1f), 1.dp.toPx())
                    drawRoundRect(PanelEdge, cornerRadius = rad, style = Stroke(1.dp.toPx()))
                },
        ) {
            Box(
                Modifier
                    .fillMaxWidth()
                    .height(30.dp)
                    .drawBehind {
                        val rad = 6.dp.toPx()
                        drawRoundRect(
                            Brush.verticalGradient(listOf(Color(0xFF313439), Color(0xFF26282C))),
                            size = Size(size.width, size.height),
                            cornerRadius = CornerRadius(rad),
                        )
                        drawRect(Color(0xFF26282C), Offset(0f, size.height / 2), Size(size.width, size.height / 2))
                        drawLine(Color.White.copy(alpha = 0.08f), Offset(rad, 1f), Offset(size.width - rad, 1f), 1.dp.toPx())
                        val line = 2.dp.toPx()
                        drawRect(lerp(Color(0xFF2A2C30), accent, 0.75f), Offset(0f, size.height - line), Size(size.width, line))
                        drawLine(PanelEdge, Offset(0f, size.height), Offset(size.width, size.height), 1.dp.toPx())
                        screw(Offset(12.5.dp.toPx(), size.height / 2))
                        screw(Offset(size.width - 12.5.dp.toPx(), size.height / 2))
                    },
                contentAlignment = Alignment.CenterStart,
            ) {
                Text(
                    title.uppercase(),
                    Modifier.padding(start = 26.dp, end = 26.dp),
                    style = StripLabel,
                    color = lerp(Color(0xFFDDDDDD), accent, 0.85f),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Column(Modifier.padding(start = 12.dp, end = 12.dp, top = 10.dp, bottom = 12.dp), content = content)
        }
    }
}

/** A button cap: raised, lit from above, a dark collar around it; pressed it sits 1 dp lower. When `on`, the
 *  collar takes a little of the accent and the cap glows. */
private fun DrawScope.cap(pressed: Boolean, on: Boolean, accent: Color, radius: Dp) {
    val rad = CornerRadius(radius.toPx())
    val ring = 3.dp.toPx()
    val dy = if (pressed) 1.dp.toPx() else 0f
    if (on) {
        for (i in 3 downTo 1) {
            val g = i * 3.dp.toPx()
            drawRoundRect(
                accent.copy(alpha = 0.05f),
                Offset(-ring - g, -ring - g),
                Size(size.width + 2 * (ring + g), size.height + 2 * (ring + g)),
                CornerRadius(rad.x + ring + g),
            )
        }
    }
    // collar
    drawRoundRect(
        if (on) lerp(Color(0xFF0E0F11), accent, 0.18f) else Color(0xFF161719),
        Offset(-ring, -ring),
        Size(size.width + 2 * ring, size.height + 2 * ring),
        CornerRadius(rad.x + ring),
    )
    // shadow under the cap
    if (!pressed) drawRoundRect(Color.Black.copy(alpha = 0.7f), Offset(0f, 3.dp.toPx()), size, rad)
    // the cap
    drawRoundRect(
        Brush.radialGradient(
            0f to (if (pressed) Color(0xFF43474C) else Color(0xFF4C5056)),
            0.55f to Color(0xFF34373B),
            1f to Color(0xFF2A2C30),
            center = Offset(size.width / 2, dy),
            radius = size.width.coerceAtLeast(size.height) * 0.75f,
        ),
        Offset(0f, dy),
        size,
        rad,
    )
    // shading inside: light top edge, darker bottom
    drawRoundRect(
        Brush.verticalGradient(0.6f to Color.Transparent, 1f to Color.Black.copy(alpha = 0.35f), startY = dy, endY = size.height + dy),
        Offset(0f, dy),
        size,
        rad,
    )
    drawLine(Color.White.copy(alpha = if (pressed) 0.08f else 0.16f), Offset(rad.x, dy + 1f), Offset(size.width - rad.x, dy + 1f), 1.dp.toPx())
    drawRoundRect(Color(0xFF040405), Offset(0f, dy), size, rad, style = Stroke(1.dp.toPx()))
}

/** The plain look's button: a flat rounded box, filled with the accent when on. */
private fun DrawScope.plainFace(on: Boolean, pressed: Boolean, accent: Color) {
    val rad = CornerRadius(8.dp.toPx())
    drawRoundRect(if (on) accent.copy(alpha = 0.28f) else if (pressed) Color(0xFF34373B) else Color(0xFF26282C), cornerRadius = rad)
    drawRoundRect(if (on) accent else Color(0xFF4A4F55), cornerRadius = rad, style = Stroke(1.dp.toPx()))
}

/** An LED: a dark slot when off; lit, it glows in the accent with a hot white centre. */
@Composable
fun Led(on: Boolean, accent: Color = LocalAccent.current, modifier: Modifier = Modifier.size(16.dp, 6.dp)) {
    Box(modifier.drawBehind {
        val rad = CornerRadius(size.height / 2)
        if (on) {
            drawRoundRect(accent.copy(alpha = 0.18f), Offset(-4.dp.toPx(), -4.dp.toPx()), Size(size.width + 8.dp.toPx(), size.height + 8.dp.toPx()), CornerRadius(size.height / 2 + 4.dp.toPx()))
            drawRoundRect(accent.copy(alpha = 0.35f), Offset(-2.dp.toPx(), -2.dp.toPx()), Size(size.width + 4.dp.toPx(), size.height + 4.dp.toPx()), CornerRadius(size.height / 2 + 2.dp.toPx()))
            drawRoundRect(
                Brush.radialGradient(
                    0f to Color.White,
                    0.45f to accent,
                    1f to lerp(accent, Color.Black, 0.45f),
                    center = Offset(size.width / 2, size.height * 0.25f),
                    radius = size.width * 0.6f,
                ),
                cornerRadius = rad,
            )
        } else {
            drawRoundRect(Brush.verticalGradient(listOf(Color(0xFF2C2420), Color(0xFF191411))), cornerRadius = rad)
            drawLine(Color.White.copy(alpha = 0.08f), Offset(rad.x, size.height + 0.5f), Offset(size.width - rad.x, size.height + 0.5f), 1f)
        }
    })
}

/** A hardware button with an LED over its label: lit = on. A choice group is a row of these with one lit. */
@Composable
fun LedButton(
    text: String,
    on: Boolean,
    modifier: Modifier = Modifier,
    accent: Color = LocalAccent.current,
    minHeight: Dp = 42.dp,
    onClick: () -> Unit,
) {
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val plain = LocalPlain.current
    Box(
        modifier
            .clickable(interactionSource = src, indication = null, onClick = onClick)   // (the collar counts: 48 dp to touch)
            .padding(3.dp)
            .heightIn(min = minHeight)
            .drawBehind { if (plain) plainFace(on, pressed, accent) else cap(pressed, on, accent, 7.dp) }
            .padding(start = 6.dp, end = 6.dp, top = if (pressed && !plain) 6.dp else 5.dp, bottom = 4.dp),
        contentAlignment = if (plain) Alignment.Center else Alignment.TopCenter,
    ) {
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            if (!plain) {
                Led(on, accent)
                Spacer(Modifier.height(4.dp))
            }
            // 0.7.4: a long label wraps to a second line rather than being cut (ChipGrid evens the row's heights)
            Text(text, style = CapLabel, color = CapText, maxLines = 2, overflow = TextOverflow.Ellipsis, textAlign = TextAlign.Center, lineHeight = 15.sp)
        }
    }
}

/** A button that lights while it is held (Hold fill, Drop): reacts on touch down, even inside a scrolling page. */
@Composable
fun MomentaryLedButton(text: String, modifier: Modifier = Modifier, accent: Color = LocalAccent.current, onHeld: (Boolean) -> Unit) {
    var down by remember { mutableStateOf(false) }
    val plain = LocalPlain.current
    val held by rememberUpdatedState(onHeld)
    Box(
        modifier
            .pointerInput(Unit) {
                detectTapGestures(onPress = {
                    down = true
                    held(true)
                    // 0.7.4: let go in `finally`, so a scroll that takes the touch, or the page changing while held
                    // (a second finger on the navigation), can't leave Hold fill or Drop on
                    try {
                        tryAwaitRelease()
                    } finally {
                        down = false
                        held(false)
                    }
                })
            }
            .padding(3.dp)
            .heightIn(min = 42.dp)
            .drawBehind { if (plain) plainFace(down, down, accent) else cap(down, down, accent, 7.dp) }
            .padding(start = 6.dp, end = 6.dp, top = if (down && !plain) 6.dp else 5.dp, bottom = 4.dp),
        contentAlignment = if (plain) Alignment.Center else Alignment.TopCenter,
    ) {
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            if (!plain) {
                Led(down, accent)
                Spacer(Modifier.height(4.dp))
            }
            Text(text, style = CapLabel, color = CapText, maxLines = 1)
        }
    }
}

/** A hardware button without an LED (actions: New seed, Panic, Reset, +/-). */
@Composable
fun CapButton(text: String, modifier: Modifier = Modifier, minHeight: Dp = 42.dp, enabled: Boolean = true, onClick: () -> Unit) {
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val plain = LocalPlain.current
    Box(
        modifier
            .clickable(interactionSource = src, indication = null, enabled = enabled, onClick = onClick)
            .padding(3.dp)
            .heightIn(min = minHeight)
            .drawBehind { if (plain) plainFace(false, pressed, Color.Transparent) else cap(pressed, false, Color.Transparent, 6.dp) }
            .padding(horizontal = 10.dp, vertical = 6.dp)
            .padding(top = if (pressed && !plain) 1.dp else 0.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = CapLabel, color = if (enabled) CapText else CapText.copy(alpha = 0.38f), textAlign = TextAlign.Center)
    }
}

/** The green LCD window: Share Tech Mono with a faint glow, a glass sheen across the top. */
@Composable
fun Lcd(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier
            .padding(3.dp)
            .drawBehind {
                val rad = CornerRadius(4.dp.toPx())
                val ring = 3.dp.toPx()
                drawRoundRect(Color(0xFF141517), Offset(-ring, -ring), Size(size.width + 2 * ring, size.height + 2 * ring), CornerRadius(rad.x + ring))
                drawRoundRect(Brush.verticalGradient(listOf(Color(0xFF0F1A14), Color(0xFF09110D))), cornerRadius = rad)
                drawRoundRect(
                    Brush.linearGradient(0f to Color.White.copy(alpha = 0.07f), 0.38f to Color.Transparent, start = Offset.Zero, end = Offset(size.width, size.height)),
                    cornerRadius = rad,
                )
                drawRoundRect(Brush.verticalGradient(0f to Color.Black.copy(alpha = 0.7f), 0.18f to Color.Transparent), cornerRadius = rad)
                drawRoundRect(Color(0xFF020202), cornerRadius = rad, style = Stroke(1.dp.toPx()))
            }
            .padding(horizontal = 10.dp, vertical = 5.dp),
        content = content,
    )
}

val LcdText = TextStyle(fontFamily = ShareMono, color = LcdGreen)

/* 7-segment digits: segments a (top), b (top right), c (bottom right), d (bottom), e (bottom left), f (top left),
 * g (middle). */
private val SEGS = mapOf(
    '0' to "abcdef", '1' to "bc", '2' to "abdeg", '3' to "abcdg", '4' to "bcfg", '5' to "acdfg", '6' to "acdefg",
    '7' to "abc", '8' to "abcdefg", '9' to "abcdfg", '-' to "g", ' ' to "",
)

private fun segPath(seg: Char, x: Float, w: Float, h: Float, t: Float): Path {
    val p = Path()
    val half = h / 2
    val g = t * 0.18f // gap between segments
    fun horiz(y: Float) {
        p.moveTo(x + g + t / 2, y)
        p.lineTo(x + g + t, y - t / 2)
        p.lineTo(x + w - g - t, y - t / 2)
        p.lineTo(x + w - g - t / 2, y)
        p.lineTo(x + w - g - t, y + t / 2)
        p.lineTo(x + g + t, y + t / 2)
        p.close()
    }
    fun vert(cx: Float, y0: Float, y1: Float) {
        p.moveTo(cx, y0 + g + t / 2)
        p.lineTo(cx + t / 2, y0 + g + t)
        p.lineTo(cx + t / 2, y1 - g - t)
        p.lineTo(cx, y1 - g - t / 2)
        p.lineTo(cx - t / 2, y1 - g - t)
        p.lineTo(cx - t / 2, y0 + g + t)
        p.close()
    }
    when (seg) {
        'a' -> horiz(t / 2)
        'g' -> horiz(half)
        'd' -> horiz(h - t / 2)
        'f' -> vert(x + t / 2, t / 2, half)
        'b' -> vert(x + w - t / 2, t / 2, half)
        'e' -> vert(x + t / 2, half, h - t / 2)
        'c' -> vert(x + w - t / 2, half, h - t / 2)
    }
    return p
}

/** A red 7-segment display in its smoked window, unlit segments faintly visible, e.g. "092.0". */
@Composable
fun SevenSeg(text: String, modifier: Modifier = Modifier, digitHeight: Dp = 30.dp, color: Color = SegRed) {
    if (LocalPlain.current) {
        Text(text.trimStart('0').ifEmpty { "0" }, modifier.padding(horizontal = 6.dp), style = TextStyle(fontFamily = ShareMono, fontSize = 22.sp, color = Color(0xFFE6EAEF)))
        return
    }
    val digits = text.count { it != '.' }
    Box(
        modifier
            .padding(3.dp)
            .drawBehind {
                val rad = CornerRadius(4.dp.toPx())
                val ring = 3.dp.toPx()
                drawRoundRect(Color(0xFF141517), Offset(-ring, -ring), Size(size.width + 2 * ring, size.height + 2 * ring), CornerRadius(rad.x + ring))
                drawRoundRect(Brush.verticalGradient(listOf(Color(0xFF1A0D0A), Color(0xFF120806))), cornerRadius = rad)
                drawRoundRect(Color(0xFF020202), cornerRadius = rad, style = Stroke(1.dp.toPx()))
            }
            .padding(horizontal = 8.dp, vertical = 6.dp),
    ) {
        Canvas(Modifier.size(width = digitHeight * 0.62f * digits, height = digitHeight)) {
            val h = size.height
            val w = h * 0.5f
            val pitch = h * 0.62f
            val t = h * 0.11f
            var i = 0
            for ((k, ch) in text.withIndex()) {
                if (ch == '.') continue
                val x = i * pitch
                val lit = SEGS[ch] ?: ""
                for (seg in "abcdefg") {
                    val path = segPath(seg, x, w, h, t)
                    if (seg in lit) {
                        drawPath(path, color.copy(alpha = 0.35f), style = Stroke(t * 0.9f))
                        drawPath(path, color)
                    } else {
                        drawPath(path, color.copy(alpha = 0.07f))
                    }
                }
                val dotOn = k + 1 < text.length && text[k + 1] == '.'
                val dc = Offset(x + w + (pitch - w) / 2, h - t / 2)
                if (dotOn) {
                    drawCircle(color.copy(alpha = 0.35f), t * 0.9f, dc)
                    drawCircle(color, t * 0.6f, dc)
                } else {
                    drawCircle(color.copy(alpha = 0.07f), t * 0.6f, dc)
                }
                i++
            }
        }
    }
}

/** A row of step LEDs (the Play page's step strip): the running step lit. */
@Composable
fun StepLed(lit: Boolean, beat: Boolean, accent: Color, modifier: Modifier) {
    Box(
        modifier
            .background(if (beat) Color(0xFF2C2E33) else Color(0xFF202226), RoundedCornerShape(3.dp))
            .drawBehind {
                val rad = CornerRadius(3.dp.toPx())
                if (lit) {
                    drawRoundRect(accent.copy(alpha = 0.25f), Offset(-3.dp.toPx(), -3.dp.toPx()), Size(size.width + 6.dp.toPx(), size.height + 6.dp.toPx()), CornerRadius(rad.x + 3.dp.toPx()))
                    drawRoundRect(
                        Brush.radialGradient(0f to Color.White, 0.5f to accent, 1f to lerp(accent, Color.Black, 0.3f), radius = size.maxDimension * 0.7f),
                        cornerRadius = rad,
                    )
                } else {
                    drawRoundRect(Color.Black.copy(alpha = 0.5f), size = Size(size.width, 2.dp.toPx()), cornerRadius = rad)
                }
                drawRoundRect(Color(0xFF060707), cornerRadius = rad, style = Stroke(1.dp.toPx()))
            },
    )
}

/** 0.7.2: a step pad of the pattern grid, as on mock-up V4: a square silicone pad that lights from the middle in
 *  the drums' colour when the step plays (white-hot under the playhead), a thin white frame when locked on, dark
 *  red with a red frame when knocked out. Downbeat columns a touch lighter. */
fun Modifier.stepPad(hit: Boolean, hot: Boolean, lockOn: Boolean, lockOff: Boolean, downbeat: Boolean, accent: Color, plain: Boolean): Modifier =
    drawBehind {
        val rad = CornerRadius(3.dp.toPx())
        if (plain) {
            val c = when {
                hit && hot -> Color.White
                hit -> accent
                lockOff -> Color(0xFF3A1E22)
                downbeat -> Color(0xFF34343C)
                else -> Color(0xFF25252C)
            }
            drawRoundRect(c, cornerRadius = rad)
        } else {
            val base = when {
                lockOff -> listOf(Color(0xFF3A1E22), Color(0xFF241316))
                downbeat -> listOf(Color(0xFF34373B), Color(0xFF26282C))
                else -> listOf(Color(0xFF2A2C30), Color(0xFF1E2023))
            }
            drawRoundRect(Brush.verticalGradient(base), cornerRadius = rad)
            if (hit) {
                val inner = 2.dp.toPx()
                drawRoundRect(
                    Brush.radialGradient(
                        0f to Color.White,
                        (if (hot) 0.55f else 0.25f) to (if (hot) lerp(accent, Color.White, 0.5f) else accent),
                        1f to lerp(accent, Color.Black, 0.35f),
                        radius = size.maxDimension * 0.75f,
                    ),
                    Offset(inner, inner),
                    Size(size.width - 2 * inner, size.height - 2 * inner),
                    CornerRadius(2.dp.toPx()),
                )
                if (hot) drawRoundRect(accent.copy(alpha = 0.35f), Offset(-2.dp.toPx(), -2.dp.toPx()), Size(size.width + 4.dp.toPx(), size.height + 4.dp.toPx()), CornerRadius(rad.x + 2.dp.toPx()))
            }
            drawLine(Color.White.copy(alpha = 0.07f), Offset(rad.x, 1f), Offset(size.width - rad.x, 1f), 1f)
            drawRoundRect(Color(0xFF0A0B0C), cornerRadius = rad, style = Stroke(1.dp.toPx()))
        }
        val frame = if (lockOn) Color.White else if (lockOff) Color(0xFFE0505A) else Color.Transparent
        if (frame != Color.Transparent) drawRoundRect(frame, cornerRadius = rad, style = Stroke(1.5.dp.toPx()))
    }
