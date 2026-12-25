package com.grum0.gen1

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue

/** A piece of hardware on the MIDI splitter: its profile in the generators and the channel it listens on. */
/** An instrument of the list; [out] is F.SND_MIDI, or the built-in kit that plays it (0.9.0). */
data class Instrument(val key: String, val name: String, val dev: Int, val defChan: Int, val out: Int = F.SND_MIDI)

// The instrument list and each part's default (INSTRUMENTS, DEFAULT_TARGET) are in InstrumentData.kt, generated
// from tools/profiles/instruments.tsv (0.7.7: the one list, shared with the core and the MPC plugin).

/** The first build's placeholder channels: saved channels equal to these were never set by hand, and give way to the real ones. */
val OLD_DEFAULT_CHAN = listOf(4, 8, 1, 2, 3, 6, 7, 5, 16)
private const val NOT_HELD = -2
private const val TO_ARP = -1
const val RIG_VERSION = 3

/** 0.10.0: the first ST-224-type instrument (the unit): the chop part's in a new setup. */
val ST224_INDEX = INSTRUMENTS.indexOfFirst { it.dev == F.DV_ST224 }.coerceAtLeast(0)

/** The JV-1010's placeholder channel before 0.2.1: a saved 6 on its first part was never set by hand. */
const val OLD_JV_CHAN = 6



/** The Tanzbär Lite's controllers, voice by voice (the FM-1 firmware's banks E to L). */
const val BELL_STYLE = 0   // Cowbell pitch: as the style has it (a line in the melodic-cowbell styles, else fixed)
const val BELL_FIXED = 1   //   one pitch, in the key
const val BELL_LINE = 2    //   a line on the chords, retuned before each hit (the three: the engine's BELL_*)
const val TANZ_MAX = 21     // the most CCs the Tanzbär's sound sends (the engine's ENG_TANZ_MAX)

class TanzVoice(val name: String, val knobs: List<Pair<String, Int>>)

val TANZ = listOf(
    TanzVoice("Bass drum", listOf("Tone" to 2, "Tune" to 3, "Decay" to 64)),
    TanzVoice("Snare", listOf("Tone" to 11, "Noise" to 13, "Decay" to 67)),
    TanzVoice("Claps", listOf("Filter" to 18, "Decay" to 75, "Attack" to 76, "Trigger" to 77)),
    TanzVoice("Toms", listOf("Tune" to 19, "Decay" to 20, "Pan" to 73)),
    TanzVoice("Congas", listOf("Tune" to 79, "Decay" to 78, "Pan" to 82)),
    TanzVoice("Cowbell", listOf("Tune" to 84, "Decay" to 85)),
    TanzVoice("Claves", listOf("Tune" to 86, "Decay" to 87)),
    TanzVoice("Cymbal", listOf("Tune" to 89, "Decay" to 88, "Tone" to 92)),
    TanzVoice("Hi-hats", listOf("Closed decay" to 91, "Open decay" to 90)),
)

/** Everything the screens read and change. The settings live in the native engine; `vals` mirrors them for Compose. */
class Store(ctx: Context) {
    private val app = ctx.applicationContext
    private val prefs = ctx.getSharedPreferences("gen1", Context.MODE_PRIVATE)
    private val main = Handler(Looper.getMainLooper())
    val hub = MidiHub(ctx, prefs)

    val vals = mutableStateListOf<Int>()
    val lo = IntArray(F.COUNT)
    val hi = IntArray(F.COUNT)

    val styleNames: List<String>
    val devNames: List<String>
    val partNames: List<String>
    val laneNames: List<String>
    val dsetNames: List<String>
    val modeNames: List<List<String>>
    val catNames: List<String>                  // the styles' families ("Hip-hop") and their three letters ("HIP")
    val catCodes: List<String>
    val styleCat: List<Int>                     // each style's family, and the tempos it sits at
    val styleLo: List<Int>
    val styleHi: List<Int>
    val styleTanz: List<Boolean>                // suits the Tanzbär Lite (not built on sampled breaks or a live kit)
    val styleRef: List<String>                  // the artists or scene it comes from
    var hideNonTanz by mutableStateOf(false)    // the style picker leaves out the styles that don't suit the Tanzbär
    var jvHints by mutableStateOf(true)         // show the JV-1010 part suggestions (Play, style picker; 0.3.7)
    var plainLook by mutableStateOf(false)      // 0.7.2: the plain look instead of the hardware finish (Rig)
    var tanzStyle by mutableStateOf(true)       // the Tanzbär's sound follows the style and the key (0.3.2)
    var bellMode by mutableStateOf(BELL_STYLE)  // the cowbell's pitch: the style's, fixed in the key, or a line
    var styleTempo by mutableStateOf(false)     // picking a style moves the tempo into its range
    var kickKey by mutableStateOf(false)        // Kick tune: Key (else Style: the style's own kick tune) (0.3.3)
    val version: String = runCatching { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName }.getOrNull() ?: "?"
    val buildId: String = "$version (${BuildConfig.COMMIT})"     // e.g. "0.2.2 (0695589)"
    var keepAwake by mutableStateOf(true)       // the screen stays on while the app is up

    val chan = mutableStateListOf<Int>()        // each instrument's MIDI channel, 1..16
    val target = mutableStateListOf<Int>()      // each part's instrument
    var keysTarget by mutableIntStateOf(0)      // the keyboard and the arpeggiator play this instrument
    var seqTarget by mutableIntStateOf(0)       // and the four-track sequencer this one
    var chopTarget by mutableIntStateOf(ST224_INDEX)   // 0.10.0: the chop part plays on this ST-224 (or the built-in kits)
    var keyOct by mutableIntStateOf(0)
    var ccTarget by mutableIntStateOf(0)        // the controller sliders on the Control page
    val ccVals = mutableStateMapOf<String, Int>()  // and where they were left: "instrument key:cc" -> value
    val tanz = mutableStateMapOf<Int, Int>()    // the Tanzbär's controllers: number -> value

    // what the engine is doing, polled
    var running by mutableStateOf(false)
    var bar by mutableIntStateOf(0)
    var step by mutableIntStateOf(0)
    var phraseBars by mutableIntStateOf(1)
    var beat by mutableStateOf(false)
    var heard by mutableIntStateOf(0)
    var bpm10 by mutableIntStateOf(1200)
    var clockSeen by mutableStateOf(true)
    var chordText by mutableStateOf("")
    val lanes = mutableStateListOf<Int>()
    private val st = IntArray(8)

    private var dirty = false
    private var dirtyAt = 0L

    init {
        Native.nInit()
        val r = IntArray(2)
        for (id in 0 until F.COUNT) {
            Native.nRange(id, r)
            lo[id] = r[0]
            hi[id] = r[1]
            vals.add(Native.nGet(id))
        }
        styleNames = List(Native.nCount(0)) { Native.nName(0, it) }
        devNames = List(Native.nCount(1)) { Native.nName(1, it) }
        partNames = List(Native.nCount(2)) { Native.nName(2, it) }
        laneNames = List(Native.nCount(3)) { Native.nName(3, it) }
        dsetNames = List(Native.nCount(4)) { Native.nName(4, it) }
        modeNames = List(F.NPARTS) { p -> List(Native.nModeCount(p)) { m -> Native.nName(5, (p shl 8) or m) } }
        catNames = List(F.NCATS) { Native.nName(6, it) }
        catCodes = List(F.NCATS) { Native.nName(7, it) }
        val info = IntArray(4)
        val cats = ArrayList<Int>()
        val los = ArrayList<Int>()
        val his = ArrayList<Int>()
        val tz = ArrayList<Boolean>()
        for (i in styleNames.indices) {
            Native.nStyleInfo(i, info)
            cats.add(info[0].coerceIn(0, F.NCATS - 1))
            los.add(info[1])
            his.add(info[2])
            tz.add(info[3] != 0)
        }
        styleCat = cats
        styleLo = los
        styleHi = his
        styleTanz = tz
        styleRef = List(styleNames.size) { Native.nName(8, it) }
        INSTRUMENTS.forEach { chan.add(it.defChan) }
        NEW_SETUP_TARGET.forEach { target.add(it) }        // (0.17.0: every part built in; the plugin's stay)
        repeat(F.NLANES) { lanes.add(0) }
        hub.onOutOpen = {
            main.post {                                     // (on the main thread: it moves the screen's state)
                sendTanzAll()
                applyTanzSound()
                sendProfiles()
            }
        }
    }

    // ------------------------------------------------------------------ settings --
    fun refreshAll() {
        for (id in 0 until F.COUNT) {
            val v = Native.nGet(id)
            if (vals[id] != v) vals[id] = v
        }
    }

    fun set(id: Int, v: Int) {
        Native.nSet(id, v)
        if (id == F.STYLE && styleTempo) Native.nSet(F.TEMPO, Native.nStyleTempo(1))   // (the rule is the engine's)
        refreshAll()
        touch()
        val waits = (id == F.STYLE || id == F.ROOT || id == F.MINOR || id == F.SEED) && Native.nQuantWhen() > 0
        if (id == F.STYLE) {
            applyStyleSettings()                            // (0.26.0: its sounds, Flair and effects)
            applyStyleInstruments()                         // (0.17.0, with the change's bar line when it waits)
            applyStylePrograms(send = false)                // (0.13.0: the built-in FM's)
            sendScene()                                     // (0.26.0: all of it heard at once, at that bar line)
        }
        if (waits) {                                        // 0.6.0: a change waiting for its bar line
            quantWaiting = true
            applyTanzSoundAtBar()
        } else if (id == F.STYLE || id == F.ROOT || id == F.MINOR || id == F.LOCKS || id == F.part(F.GP_DRUMS, F.PF_ON) || id == F.COWB_CHAN) applyTanzSound()   // (locks off: the style's sound back)
        if (id == F.TEMPO || id == F.STYLE) sendTempoAll()   // (0.5.7: a unit whose tempo follows the app's)
        if (id == F.CHOPS) applyRig()                       // (0.10.0: the chop part may open the built-in kits)
        if (id == F.BEND) INSTRUMENTS.indices.filter { INSTRUMENTS[it].out == F.SND_LEAD }.forEach { sendBendRange(it) }
    }

    // ------------------------------------------------------------------ the Tanzbär's sound per style and key --
    private fun tanzIndex() =   // (0.9.0: the drum part's, when it is the Tanzbär or the built-in drums)
        target[F.GP_DRUMS].takeIf { INSTRUMENTS[it].dev == F.DV_TANZBAR } ?: INSTRUMENTS.indexOfFirst { it.dev == F.DV_TANZBAR }

    // 0.5.6: MIDI export (not saved; Rig → Export MIDI)
    var exportBars by mutableIntStateOf(8)
    var exportFromTop by mutableStateOf(true)
    var exportNote by mutableStateOf("")

    /** Each channel's track name: the parts on it with their instrument, e.g. "Drums (Tanzbär Lite)". */
    fun exportNames(): Array<String?> = Array(16) { ch ->
        val parts = (0 until F.NPARTS).filter { vals[F.part(it, F.PF_ON)] == 1 && chan[target[it]] == ch + 1 }
        when {
            parts.isNotEmpty() -> parts.joinToString(" + ") { partNames[it] } + " (" + INSTRUMENTS[target[parts[0]]].name + ")"
            chan[seqTarget] == ch + 1 -> "Sequencer (" + INSTRUMENTS[seqTarget].name + ")"
            else -> null
        }
    }

    /** The file name for an export: style, tempo, length. */
    fun exportFileName(): String {
        val st = styleNames.getOrElse(vals[F.STYLE]) { "GEN-1" }.replace(Regex("[^A-Za-z0-9 ()+-]"), "")
        return "GEN-1 $st ${vals[F.TEMPO]} bpm ${exportBars} bars.mid"
    }

    /** The .mid's bytes, or null (stopped only). Screen side; the engine renders a copy and puts everything back. */
    fun exportMidi(): ByteArray? = if (running) null else Native.nExport(exportBars, exportFromTop, exportNames())

    // 0.16.0: the built-in sounds as a WAV (Rig → Export, beside the .mid): the same bars, rendered on a thread of its
    // own into the file the picker gave (a few seconds); only one at a time
    var wavBusy by mutableStateOf(false)
    fun exportWavName(): String = exportFileName().removeSuffix(".mid") + ".wav"
    var wavLoud by mutableIntStateOf(0)              // 0.21.0: the WAV's loudness in LUFS (WAV_LOUD), 0 as it is; saved

    // ------------------------------------------------------------------ the built-in sounds' mix (0.16.0) --
    /** Each setting of the mix (snd.h SND_MIX_*, 0..127, by number: new ones are only ever appended), saved, and sent
     *  to the sounds when the app starts and on every change (the audio side takes it up at its next block). */
    val mix = mutableStateListOf<Int>().apply { for (p in 0 until F.SND_MIX_N) add(Native.nSndMixDefault(p)) }
    fun setMix(p: Int, v: Int) {
        val c = v.coerceIn(0, 127)
        if (p !in 0 until F.SND_MIX_N || mix[p] == c) return
        mix[p] = c
        Native.nSndMix(p, c)
        touch()
    }
    fun resetMix() {
        for (p in 0 until F.SND_MIX_N) setMix(p, Native.nSndMixDefault(p))
    }
    /** The built-in kits in use, in the kits' order (the JV's two parts are one kit). */
    fun mixKits(): List<Int> = soundUsed.map { INSTRUMENTS[it].out }.distinct().sorted()

    /** The drum part's instrument is the ST-224 (0.5.5: its pads, holds and levels; the lane notes are its pads). */
    fun drumsOnSt224() = INSTRUMENTS[target[F.GP_DRUMS]].dev == F.DV_ST224


    /** The drums play on the Tanzbär (the part is on and its instrument is the Tanzbär). */
    private fun drumsOnTanz() =
        vals[F.part(F.GP_DRUMS, F.PF_ON)] == 1 && INSTRUMENTS[target[F.GP_DRUMS]].dev == F.DV_TANZBAR

    /**
     * The Tanzbär's sound per style and key, sent on a style or key change, on Start, when the output opens and after
     * a panic. From the screen's side, never from the clock. What to send (the style's values with the player's
     * offsets, the kick per Kick tune, the voices tuned to the key with the fallback, the cowbell) is worked out by
     * the engine from the Tanzbär profile (0.5.0, eng_tanz_sound); the values also move the Control page's sliders,
     * which stay free to change after.
     */
    private fun tanzMelodic() =   // (0.8.0: or the cowbell on its own channel, as pitched notes)
        (tanzStyle && drumsOnTanz() || vals[F.COWB_CHAN] > 0) && Native.nBellMelodic(bellMode) == 1

    /** 0.4.1: the offset slot of a Tanzbär CC the style sets, while the sound follows the style; else -1 (a plain
     *  knob). Tunings, pans, clap trigger and cymbal tune have no slot. */
    fun tanzSlot(cc: Int): Int {
        if (!tanzStyle || !drumsOnTanz() || vals[F.STYLE] !in styleTanz.indices) return -1
        return Native.nTanzSlot(cc)
    }

    /** The player's offset on that knob (0 when it has none or the sound doesn't follow the style). */
    fun tanzOffset(cc: Int): Int {
        val i = tanzSlot(cc)
        return if (i < 0) 0 else vals[F.TANZ_OFS0 + i]
    }

    /** "Back to the style's sound": every offset to 0, and the style's values sent again. */
    fun resetTanzOffsets() {
        for (i in 0 until F.TANZ_NOFS) Native.nSet(F.TANZ_OFS0 + i, 0)
        refreshAll()
        applyTanzSound()
    }

    fun applyTanzSound() {
        val melodic = tanzMelodic()
        if (vals[F.BELL] != (if (melodic) 1 else 0)) {
            Native.nSet(F.BELL, if (melodic) 1 else 0)
            refreshAll()
        }
        val ti = tanzIndex()
        if (!tanzStyle || !drumsOnTanz() || ti < 0) return
        val out = IntArray(2 * TANZ_MAX)
        val n = Native.nTanzSound(if (kickKey) 1 else 0, if (melodic) 1 else 0, out)
        for (k in 0 until n) {
            tanz[out[2 * k]] = out[2 * k + 1]
            sendCc(ti, out[2 * k], out[2 * k + 1])
        }
        touch()
    }

    /** 0.6.1: the preset slots (files in the app's own storage). */
    val presets by lazy { Presets(this, app.filesDir) }
    var presetNote by mutableStateOf("")

    /** What a slot holds of the built-in sounds (each null when it has none of it): the mix (0.24.0); 0.26.0 the
     *  instruments' pages (key -> "pc", "follow" or a controller -> value) and the built-in drums' knobs. */
    class SlotSound(val mix: List<Int>?, val pages: Map<String, Map<String, Int>>?, val drums: Map<Int, Int>?)

    /** After a slot is loaded: shown at once if made, else when its bar line comes (see poll). [sound]: what it holds of
     *  the built-in sounds (null: nothing to change); [styleToo]: a template that sets the style, whose own settings
     *  come too. The instruments' pages of a slot from before 0.26.0 are its style's, when the settings follow it. */
    fun afterPreset(sound: SlotSound? = null, styleToo: Boolean = false) {
        refreshAll()
        touch()
        if (styleToo) applyStyleSettings()
        sound?.mix?.forEachIndexed { p, v -> if (p < F.SND_MIX_N) mix[p] = v.coerceIn(0, 127) }
        if (sound != null) when {
            sound.pages != null -> setPages(sound.pages)
            soundFollows -> setStyleSounds(Native.nNextStyle())
        }
        applyStyleInstruments()                             // (0.17.0: the slot's style's, when they follow it)
        applyStylePrograms(send = false)
        sceneDrums = emptyMap()
        val drums = sound?.drums
        if (drums != null && INSTRUMENTS[target[F.GP_DRUMS]].out == F.SND_DRUMS) {
            val styles = IntArray(2 * TANZ_MAX)             // (the knobs the style and the key set stay theirs)
            val n = if (tanzStyle) Native.nTanzSound(if (kickKey) 1 else 0, if (tanzMelodic()) 1 else 0, styles) else 0
            val taken = List(n) { styles[2 * it] }
            sceneDrums = drums.filterKeys { cc -> cc !in taken && TANZ.any { v -> v.knobs.any { it.second == cc } } }
            tanz.putAll(sceneDrums)
        }
        sendScene()
        if (Native.nQuantWhen() > 0) quantWaiting = true else {
            applyTanzSound()
            sendTempoAll()
        }
    }

    /** 0.6.0: a style or key change waits for its bar line; the screen shows it once made (see poll). */
    var quantWaiting by mutableStateOf(false)

    /** The Tanzbär sound of the waiting style or key, sent timed 10 ms before its bar starts (the screen's side). */
    private fun applyTanzSoundAtBar() {
        val ti = tanzIndex()
        val at = Native.nQuantWhen()
        if (!tanzStyle || !drumsOnTanz() || ti < 0 || at <= 0) return
        val out = IntArray(2 * TANZ_MAX)
        val n = Native.nQuantTanz(if (kickKey) 1 else 0, if (tanzMelodic()) 1 else 0, out)
        for (k in 0 until n) {
            tanz[out[2 * k]] = out[2 * k + 1]
            Native.nSendAt(0xB0 or (chan[ti] - 1), out[2 * k], out[2 * k + 1], at - 10_000_000L)
        }
    }

    /** 0.6.0: momentary controls let go (Hold fill, Drop, the macro knob when not latched). */
    fun setHeld(id: Int, on: Boolean) = set(id, if (on) 1 else 0)

    fun toggleBit(id: Int, bit: Int) = set(id, vals[id] xor (1 shl bit))

    /** A drum lane on the grid: playing → muted → soloed → playing. */
    fun cycleLaneMute(l: Int) {
        val b = 1 shl l
        when {
            vals[F.LANE_MUTE] and b != 0 -> {
                set(F.LANE_MUTE, vals[F.LANE_MUTE] and b.inv())
                set(F.LANE_SOLO, vals[F.LANE_SOLO] or b)
            }
            vals[F.LANE_SOLO] and b != 0 -> set(F.LANE_SOLO, vals[F.LANE_SOLO] and b.inv())
            else -> set(F.LANE_MUTE, vals[F.LANE_MUTE] or b)
        }
    }

    fun touch() {
        dirty = true
        dirtyAt = SystemClock.elapsedRealtime()
    }

    /** Push each part's instrument (its channel and profile), and the keyboard's and the sequencer's channels, to the engine. */
    fun applyRig() {
        for (p in 0 until F.NPARTS) {
            val inst = INSTRUMENTS[target[p]]
            Native.nSet(F.part(p, F.PF_CHAN), chan[target[p]] - 1)
            Native.nSet(F.part(p, F.PF_DEV), inst.dev)
        }
        Native.nSet(F.KEYS_CHAN, chan[keysTarget] - 1)
        Native.nSet(F.SEQ_CH, chan[seqTarget] - 1)
        Native.nSet(F.CHOP_CHAN, chan[chopTarget] - 1)   // (the chop part: its ST-224's, 0.10.0 or the built-in kits')
        applySound()
        applyStylePrograms()
        refreshAll()
        touch()
    }

    // ------------------------------------------------------------------ the styles' own settings (0.26.0) --
    /** "Settings follow the style" (Rig, on by default; saved): picking a style also sets the built-in instruments'
     *  knobs, the kit and the break, each part's Flair, and the room and the echo, from the core's table
     *  (tools/sounds/patches.tsv). What the player set there lasts until the next style; volumes, levels, sends, the
     *  compressors and a break of the player's own stay. Off: everything stays as it was left. */
    var soundFollows by mutableStateOf(true)
        private set

    fun chooseSoundFollows(on: Boolean) {
        soundFollows = on
        touch()
        if (on) {
            applyStyleSettings()
            sendScene()
        }
    }

    private val pairBuf = IntArray(80)

    /** A built-in instrument's knobs for a style, controller to value (empty: it has none of its own); 0.31.0: the one
     *  that plays the lead (the style's, or the player's own choice) with the lead's level in that style. */
    private fun styleSound(style: Int, inst: Int): List<Pair<Int, Int>> {
        val lead = if (instFollows) Native.nStyleInst(style, F.GP_LEAD) else target[F.GP_LEAD]
        return List(Native.nStyleSound(style, inst, inst == lead, pairBuf)) { pairBuf[2 * it] to pairBuf[2 * it + 1] }
    }

    /** The styles bring this instrument a sound (its page offers them; the kits' kit and break are chosen on Drums). */
    fun hasStyleSound(inst: Int) = INSTRUMENTS[inst].out.let { it != F.SND_SAMPLER && it != F.SND_FM && it != F.SND_JV } &&
        styleSound(0, inst).isNotEmpty()

    /** An instrument's page as a style has it: the one playing (or coming in), or any other. */
    fun takeStyleSound(inst: Int, style: Int = Native.nNextStyle()) {
        for ((cc, v) in styleSound(style, inst)) ccVals["${INSTRUMENTS[inst].key}:$cc"] = v
        sendScene()
        touch()
    }

    /** Every built-in instrument's page as the style has it (the values; sendScene plays them). */
    private fun setStyleSounds(style: Int) {
        for (i in INSTRUMENTS.indices) for ((cc, v) in styleSound(style, i)) {
            if (i == kitsIndex && cc == F.SND_CC_BREAK && breakChoice() >= builtInBreaks.size) continue   // (the player's own)
            ccVals["${INSTRUMENTS[i].key}:$cc"] = v
        }
    }

    /** The settings of the style chosen (the one coming in, while it waits): the instruments' pages and the effects
     *  shown at once and heard with sendScene; Flair with the style's bar line. */
    private fun applyStyleSettings() {
        if (!soundFollows) return
        val style = Native.nNextStyle()
        setStyleSounds(style)
        for (k in 0 until Native.nStyleFx(style, pairBuf)) mix[pairBuf[2 * k]] = pairBuf[2 * k + 1]
        val flair = (0 until F.NPARTS).map { F.part(it, F.PF_FLAIR) to Native.nStyleFlair(style, it) }.filter { it.second >= 0 }
        if (Native.nQuantWhen() > 0L) {
            Native.nSetMany(IntArray(flair.size) { flair[it].first }, IntArray(flair.size) { flair[it].second })
            quantWaiting = true
        } else {
            for ((id, v) in flair) Native.nSet(id, v)
            refreshAll()
        }
        touch()
    }

    /** The mix and the pages of the built-in instruments in use, all at once: now, or 5 ms before the bar line a change
     *  waits for (the gains take that long to get there), where a later one replaces it, so a knob turned while it
     *  waits sends it again. */
    private fun sendScene(when0: Long = Native.nQuantWhen()) {
        if (!audioOn) {                                     // (nothing plays here: the mix, for when something does)
            sceneWaits = false
            Native.nSndMixAt(mix.toIntArray(), 0L)
            return
        }
        sceneWaits = when0 > 0L
        val msgs = soundUsed.sorted().flatMap { pageMessages(it) }.toIntArray()
        if (!Native.nSndSceneAt(mix.toIntArray(), msgs, if (when0 > 0L) when0 - 5_000_000L else 0L)) {
            sceneWaits = false                              // (more than a scene holds: one by one, now)
            Native.nSndMixAt(mix.toIntArray(), 0L)
            sendProfiles()
        }
    }
    private var sceneWaits = false
    private var sceneDrums = emptyMap<Int, Int>()           // (a slot's knobs of the built-in drums, for its scene)

    /** A built-in instrument's page as messages: its program, then every knob, at its default when it was never set.
     *  The FM's knobs that replace its program's own values come back with the program. */
    private fun pageMessages(i: Int): List<Int> {
        val ins = INSTRUMENTS[i]
        val pre = "${ins.key}:"
        fun msg(status: Int, a: Int, b: Int) = ((status or (chan[i] - 1)) shl 16) or (a shl 8) or b.coerceIn(0, 127)
        val out = ArrayList<Int>()
        if (profCc(i, F.PK_PC) != null) out += msg(0xC0, pcValue(i).coerceIn(0, 127), 0)
        val knobs = sortedSetOf(7)
        ccVals.keys.forEach { k -> if (k.startsWith(pre)) k.removePrefix(pre).toIntOrNull()?.let { knobs += it } }
        if (ins.out != F.SND_DRUMS) profiles[i]?.ccs?.forEach { c ->
            val own = ins.out == F.SND_FM && (c.num == F.SND_F_LFORATE || c.num == F.SND_F_LFOPITCH || c.num == F.SND_F_ALGO)
            if (c.kind == F.PK_CC && !own) knobs += c.num
        } else sceneDrums.forEach { (cc, v) -> out += msg(0xB0, cc, v) }
        for (cc in knobs) if (cc in 0..119) out += msg(0xB0, cc, ccValue(i, cc))
        return out
    }

    /** What a slot keeps of the built-in instruments: each one's page (0.26.0), and the built-in drums' knobs. */
    fun slotPages(): Map<String, Map<String, Int>> = INSTRUMENTS.filter { it.out != F.SND_MIDI }.associate { ins ->
        val pre = "${ins.key}:"
        ins.key to ccVals.filterKeys { it.startsWith(pre) && it != "${pre}tempo" }.mapKeys { it.key.removePrefix(pre) }
    }
    fun slotDrums(): Map<Int, Int>? = if (INSTRUMENTS[target[F.GP_DRUMS]].out == F.SND_DRUMS) tanz.toMap() else null

    /** A slot's pages: each goes in whole (a knob it lacks to its default); an instrument it doesn't know stays. */
    private fun setPages(pages: Map<String, Map<String, Int>>) {
        for (ins in INSTRUMENTS) {
            val page = pages[ins.key] ?: continue
            if (ins.out == F.SND_MIDI) continue
            val pre = "${ins.key}:"
            ccVals.keys.filter { it.startsWith(pre) && it != "${pre}tempo" }.forEach { ccVals.remove(it) }
            for ((k, v) in page)
                if (k == "pc" || k == "follow" || (k.toIntOrNull() ?: -1) in 0..119) ccVals[pre + k] = v.coerceIn(0, 127)
        }
    }

    // ------------------------------------------------------------------ the built-in sounds (0.9.0) --
    /** The phone's audio out is open (a built-in instrument is in use), the last error opening it (0 none), and a line
     *  about it for the Rig page. */
    var audioOn by mutableStateOf(false)
        private set
    var audioErr by mutableIntStateOf(0)
        private set
    var audioText by mutableStateOf("")
        private set
    private val audioInfo = IntArray(10)
    private var audioPolled = 0L

    /** 0.28.0, Screen recording (Rig → Built-in sounds): the built-in sounds go through the system's mixer, where Android's
     *  screen recorder hears them, instead of the low-latency path beside it. Longer, so timed messages wait longer (and
     *  MIDI out with them, on the phone's own clock). Off at every start of the app and after "Stop and quit"; not saved,
     *  not in the settings or the slots. The clock thread opens the stream again. */
    var recording by mutableStateOf(false)
        private set

    fun chooseRecording(on: Boolean) {
        recording = on
        Native.nAudioRec(on)
        audioPolled = 0L
    }

    /** The built-in instruments some part, the keys, the sequencer or (while on) the chop part plays. */
    fun builtInUsed() = (target.toList() + keysTarget + seqTarget + (if (vals[F.CHOPS] == 1) listOf(chopTarget) else emptyList()) +
        keepSound).distinct().filter { INSTRUMENTS[it].out != F.SND_MIDI }

    /** 0.17.0: built-in instruments the parts leave at a waiting bar line, kept playing until it comes (see poll). */
    private var keepSound = emptyList<Int>()

    /** 0.10.0: the built-in sampler's sounds (the app's and the player's breaks folder). */
    val sounds by lazy { Sounds(app, prefs) }

    /** The built-in kits' instrument, its kit and break (its controllers 20 and 21, saved like any page's), and the
     *  break names to choose from: the built-in ones, then the player's. */
    val kitsIndex = INSTRUMENTS.indexOfFirst { it.out == F.SND_SAMPLER }
    val kitNames: List<String> by lazy { List(Native.nSndKits(1)) { Native.nSndKitsName(1, it) } }
    private val builtInBreaks: List<String> by lazy { List(Native.nSndKits(2)) { Native.nSndKitsName(2, it) } }
    fun breakNames(): List<String> =
        builtInBreaks + sounds.userBreaks.map { "${it.name} (${it.bpm10 / 10}${if (it.alt10 > 0) " or ${it.alt10 / 10}" else ""} BPM, ${it.bars} bar${if (it.bars == 1) "" else "s"}${if (it.cut) ", cut" else ""})" }
    fun kitChoice() = if (kitsIndex < 0) 0 else ccVals["${INSTRUMENTS[kitsIndex].key}:${F.SND_CC_KIT}"] ?: 0
    fun breakChoice() = if (kitsIndex < 0) 0 else ccVals["${INSTRUMENTS[kitsIndex].key}:${F.SND_CC_BREAK}"] ?: 0
    fun setKit(k: Int) { if (kitsIndex >= 0) setCc(kitsIndex, F.SND_CC_KIT, k) }
    fun setBreak(b: Int) { if (kitsIndex >= 0) setCc(kitsIndex, F.SND_CC_BREAK, b) }

    /** The bars of the break the built-in kits chop (the player's; the built-in ones are a bar each). */
    fun breakBars(): Int = sounds.userBreaks.getOrNull(breakChoice() - builtInBreaks.size)?.bars ?: 1

    /** The chop part's ST-224 (the unit, or the built-in kits). */
    fun chooseChopTarget(inst: Int) {
        chopTarget = inst
        applyRig()
    }

    /** 0.14.0: the built-in instruments in use (their channels play on the phone). One not in use gets nothing: its
     *  channel may be a unit's (the built-in JV shares the JV-1010's), so its page's values wait until it is. */
    private var soundUsed by mutableStateOf(emptySet<Int>())   // (state: the MIDI-out warning follows it)
    private fun sends(inst: Int) = INSTRUMENTS[inst].out == F.SND_MIDI || inst in soundUsed

    /** 0.15.0: something goes to MIDI out: a part that is on (or the chop part, the cowbell's or the Simmons' own
     *  channel) on a channel no built-in instrument takes, or the clock follows the MPC's. Else the warning about
     *  MIDI out is not shown: everything plays on the phone. */
    fun midiOutNeeded(): Boolean {
        val kitChans = soundUsed.map { chan[it] }.toSet()
        val chans = mutableListOf<Int>()
        for (p in 0 until F.NPARTS) if (vals[F.part(p, F.PF_ON)] == 1) chans += chan[target[p]]
        if (vals[F.CHOPS] == 1) chans += chan[chopTarget]
        if (vals[F.part(F.GP_DRUMS, F.PF_ON)] == 1) {
            if (vals[F.COWB_CHAN] > 0) chans += vals[F.COWB_CHAN]
            if (vals[F.SIM_CHAN] > 0) chans += vals[F.SIM_CHAN]
        }
        return vals[F.CLOCK] == F.CLK_EXT || chans.any { it !in kitChans }
    }

    /** Each channel's kit (a built-in instrument in use takes its channel: what goes on it plays on the phone instead
     *  of going to MIDI out), and the audio out open while one is in use. Opened, the kit starts from its defaults:
     *  the style's sound and the instrument pages' values go to it, as when a MIDI output opens. */
    private fun applySound() {
        val used = builtInUsed()
        val kit = IntArray(16)
        used.forEach { kit[chan[it] - 1] = INSTRUMENTS[it].out }
        for (ch in 0 until 16) Native.nSndChan(ch, kit[ch])
        val fresh = used.filter { it !in soundUsed }
        soundUsed = used.toSet()
        val on = used.isNotEmpty()
        if (on == audioOn) {                                // 0.14.0: one taken into use while the audio is open:
            if (fresh.any { INSTRUMENTS[it].dev == F.DV_TANZBAR }) {   // its page's values (and the Tanzbär's sound)
                sendTanzAll()
                applyTanzSound()
            }
            fresh.forEach { sendProfile(it) }
            return
        }
        audioErr = Native.nAudio(on)
        audioOn = on
        audioPolled = 0L
        if (on) {
            sendTanzAll()
            applyTanzSound()
            sendProfiles()
        }
    }

    private fun pollAudio() {
        val now = SystemClock.elapsedRealtime()
        if (now - audioPolled < 500) return
        audioPolled = now
        if (!audioOn) {
            if (audioText.isNotEmpty()) audioText = ""
            return
        }
        Native.nAudioInfo(audioInfo)
        val a = audioInfo
        val t = when {
            a[0] == 0 -> "The phone's audio out did not open (error ${a[7]}); trying again."
            else -> "Playing on the phone: ${a[1]} Hz, ${a[3]} frames of buffer" +
                (if (a[9] == 1) ", on the direct path (MMAP)" else if (a[9] == 0) ", through the system's mixer" else "") +
                (if (a[4] == 0) ", no delay added" else if (a[8] == 1 && vals[F.CLOCK] != F.CLK_EXT) ", ${a[4]} ms of delay added, MIDI out too"
                else ", ${a[4]} ms behind MIDI out") +
                (if (a[5] > 0) ", ${a[5]} underruns" else "") +
                (if (a[6] > 0) ", ${a[6]} messages dropped" else "") + "."
        }
        if (t != audioText) audioText = t
    }

    fun setChan(inst: Int, c: Int) {
        chan[inst] = c.coerceIn(1, 16)
        applyRig()
    }

    fun setTarget(part: Int, inst: Int) {
        if (part == F.GP_DRUMS && inst != target[part]) {   // 0.9.2: lanes left at the old kit's notes move to the new one's
            val was = target[part]
            for (l in 0 until F.NLANES) {
                val old = Native.nInstLane(was, l)
                if (vals[F.LANE0 + l] == old) Native.nSet(F.LANE0 + l, Native.nInstLane(inst, l))
            }
        }
        target[part] = inst
        applyRig()
    }

    fun chooseKeysTarget(inst: Int) {
        keysTarget = inst
        applyRig()
    }

    fun chooseSeqTarget(inst: Int) {
        seqTarget = inst
        applyRig()
    }

    fun newSeed() = set(F.SEED, (0..999).random())

    /** The lane notes for the drums' instrument: the Tanzbär's, or the built-in drums' (their own high tom and conga). */
    fun resetLaneNotes() {
        for (l in 0 until F.NLANES) Native.nSet(F.LANE0 + l, Native.nInstLane(target[F.GP_DRUMS], l))
        refreshAll()
        touch()
    }

    fun resetAll() {
        Native.nDefaults()
        INSTRUMENTS.forEachIndexed { i, ins -> chan[i] = ins.defChan }
        NEW_SETUP_TARGET.forEachIndexed { p, t -> target[p] = t }
        keysTarget = 0
        seqTarget = 0
        chopTarget = ST224_INDEX
        ccTarget = 0
        ccVals.clear()
        tanz.clear()
        applyStyleSettings()                                // (0.26.0)
        applyRig()
        sendScene()
    }

    // ------------------------------------------------------------------ transport --
    fun togglePlay() {
        // the service keeps the clock going with the screen off; after "Stop and quit" it has to come back with Play
        if (!running) ClockService.start(app)
        Native.nPlay(if (running) 0 else 1)
    }
    fun panic() {
        Native.nPanic()
        sendTanzAll()                                       // (the panic leaves the Tanzbär's controllers alone, but
        applyTanzSound()                                    // sends them again so nothing is left half set)
        sendProfiles()                                      // (and the instruments' pages, which CC 121 may have reset)
    }

    // ------------------------------------------------------------------ playing --
    // What each held key sent (-1: to the arpeggiator, else the channel 0..15), so its release goes to the same
    // place even if the arp, the keyboard's instrument or its channel changed while it was held.
    private val keySent = IntArray(128) { NOT_HELD }

    fun keyDown(note: Int) {
        val n = note and 127
        keyUp(n)
        if (vals[F.ARP_ON] == 1) {
            keySent[n] = TO_ARP
            Native.nArp(n, 1)
        } else {
            val ch = chan[keysTarget] - 1
            keySent[n] = ch
            Native.nSend(0x90 or ch, n, vals[F.VEL])
        }
    }

    fun keyUp(note: Int) {
        val n = note and 127
        when (val was = keySent[n]) {
            NOT_HELD -> return
            TO_ARP -> Native.nArp(n, 0)
            else -> Native.nSend(0x80 or was, n, 0)
        }
        keySent[n] = NOT_HELD
    }

    fun sendCc(inst: Int, cc: Int, v: Int) {
        if (sends(inst)) Native.nSend(0xB0 or (chan[inst] - 1), cc, v.coerceIn(0, 127))
    }

    fun setTanz(cc: Int, v: Int) {
        val i = tanzSlot(cc)
        if (i >= 0) {                        // 0.4.1: the knob's distance from the style's value is kept as an offset
            val id = F.TANZ_OFS0 + i
            Native.nSet(id, Native.nTanzOffset(i, Native.nTanzBase(i, if (tanzMelodic()) 1 else 0), v))
            vals[id] = Native.nGet(id)
        }
        tanz[cc] = v
        sendCc(tanzIndex(), cc, v)           // (0.9.0: the drum part's Tanzbär, or the built-in drums)
        touch()
    }

    fun tanzValue(cc: Int): Int = tanz[cc] ?: 64

    /** The Tanzbär's controllers as last left, sent again when the MIDI output opens, so the unit matches the sliders. */
    fun sendTanzAll() = tanzIndex().let { ti -> tanz.forEach { (cc, v) -> sendCc(ti, cc, v) } }

    /** 0.5.8: a step of the pattern grid: nothing → locked on → knocked out → nothing. */
    fun cycleLock(lane: Int, step: Int) {
        val b = 1 shl step
        val on = vals[F.LOCK_ON0 + lane]
        val off = vals[F.LOCK_OFF0 + lane]
        when {
            on and b != 0 -> {
                set(F.LOCK_ON0 + lane, on and b.inv())
                set(F.LOCK_OFF0 + lane, off or b)
                if (condOf(lane, step) != 0) setCond(lane, step, 0)   // (0.6.3: a condition only on a step locked on)
            }
            off and b != 0 -> set(F.LOCK_OFF0 + lane, off and b.inv())
            else -> set(F.LOCK_ON0 + lane, on or b)
        }
    }

    /** 0.6.3: a locked step's condition (0 none, F.COND_PRE, F.COND_NPRE, F.COND_AB.. F.COND_MAX: A:B). */
    fun condOf(lane: Int, step: Int) = vals[F.COND0 + lane * 4 + step / 4] shr (step % 4 * 6) and 63

    fun setCond(lane: Int, step: Int, code: Int) {
        val id = F.COND0 + lane * 4 + step / 4
        val sh = step % 4 * 6
        set(id, (vals[id] and (63 shl sh).inv()) or (code.coerceIn(0, F.COND_MAX) shl sh))
    }

    fun clearLocks() = (0 until F.NLANES).forEach {
        for (q in 0 until 4) if (vals[F.COND0 + it * 4 + q] != 0) set(F.COND0 + it * 4 + q, 0)
        if (vals[F.LOCK_ON0 + it] != 0) set(F.LOCK_ON0 + it, 0)
        if (vals[F.LOCK_OFF0 + it] != 0) set(F.LOCK_OFF0 + it, 0)
    }

    /** 0.5.7: each instrument's profile (null: none, e.g. "Other"). */
    val profiles: List<Profile?> by lazy { INSTRUMENTS.map { loadProfile(it.key) } }

    private fun profCc(inst: Int, kind: Int, cc: Int = -1) =
        profiles[inst]?.ccs?.firstOrNull { it.kind == kind && (cc < 0 || it.num == cc) }

    fun ccValue(inst: Int, cc: Int): Int = ccVals["${INSTRUMENTS[inst].key}:$cc"]
        ?: profCc(inst, F.PK_CC, cc)?.def?.takeIf { it >= 0 }
        ?: if (cc == 7) 100 else 64

    /** The program (e.g. the ST-224's effect type) last chosen on the instrument's page. */
    fun pcValue(inst: Int): Int = ccVals["${INSTRUMENTS[inst].key}:pc"] ?: profCc(inst, F.PK_PC)?.def?.takeIf { it >= 0 } ?: 0

    fun setPc(inst: Int, v: Int) {
        ccVals["${INSTRUMENTS[inst].key}:pc"] = v
        if (sends(inst)) Native.nSend(0xC0 or (chan[inst] - 1), v.coerceIn(0, 127), 0)
        if (sceneWaits) sendScene()                         // (0.26.0: the pages waiting for a bar line, with it)
        touch()
    }

    /** 0.13.0: a built-in instrument whose program follows the style (the FM: the Volca FM program the style guide
     *  names for the part it plays; 0.14.0 the JV: the JV-1010 part the suggestions name), unless switched off on its
     *  page. */
    fun followsStyleKind(inst: Int) = INSTRUMENTS[inst].out == F.SND_FM || INSTRUMENTS[inst].out == F.SND_JV
    fun progFollows(inst: Int) = followsStyleKind(inst) && ccVals["${INSTRUMENTS[inst].key}:follow"] != 0

    fun setProgFollows(inst: Int, on: Boolean) {
        ccVals["${INSTRUMENTS[inst].key}:follow"] = if (on) 1 else 0
        touch()
        if (on) applyStylePrograms()
    }

    /** The style's programs to the built-in instruments that follow it, for the parts they play (the parts playing
     *  last, so theirs win), sent now, or not ([send] false: a scene brings them, at its bar line). Only a program that
     *  differs from the one chosen (a program change sets the unit's knobs back to the program's). Screen side.
     *  (0.17.0: the style coming in, not the one still playing while the change waits.) */
    fun applyStylePrograms(send: Boolean = true) {
        val parts = (0 until F.NPARTS).sortedBy { vals[F.part(it, F.PF_ON)] }
        val style = Native.nNextStyle()
        for (p in parts) {
            val inst = target[p]
            if (!progFollows(inst)) continue
            val prog = Native.nStyleProg(style, p, INSTRUMENTS[inst].out)
            if (prog < 0 || prog == pcValue(inst)) continue
            ccVals["${INSTRUMENTS[inst].key}:pc"] = prog
            if (send && sends(inst)) Native.nSend(0xC0 or (chan[inst] - 1), prog, 0)
            touch()
        }
    }

    /** 0.17.0, "Instruments follow the style" (Rig, on by default; saved): at a style change, after a slot, and when
     *  switched on, each part's instrument becomes the built-in one standing in for the unit the style guide names
     *  for it (the core's eng_style_inst; "Program follows the style" then picks its program). Off: the parts keep
     *  the player's own choices, MIDI gear included. */
    var instFollows by mutableStateOf(true)
        private set

    fun chooseInstFollows(on: Boolean) {
        instFollows = on
        touch()
        if (on) applyStyleInstruments()
    }

    /** Each part to its style's built-in instrument (the style coming in): now, or with the bar line the style (or a
     *  slot) waits for, the engine moving the parts' channels and devices then and the instruments left playing until
     *  it comes. The drums' lanes left on the old kit's notes move with it (as on Parts); the chops go to the built-in
     *  kits with built-in drums. Screen side. */
    fun applyStyleInstruments() {
        if (!instFollows) return
        val style = Native.nNextStyle()
        val want = IntArray(F.NPARTS) { p -> Native.nStyleInst(style, p).takeIf { it in INSTRUMENTS.indices } ?: target[p] }
        val chop = if (INSTRUMENTS[want[F.GP_DRUMS]].out != F.SND_MIDI && kitsIndex >= 0) kitsIndex else chopTarget
        if ((0 until F.NPARTS).all { want[it] == target[it] } && chop == chopTarget) return
        val lanes = IntArray(F.NLANES) { l ->
            val v = Native.nGet(F.LANE0 + l)
            if (v == Native.nInstLane(target[F.GP_DRUMS], l)) Native.nInstLane(want[F.GP_DRUMS], l) else v
        }
        val was = target.toList() + chopTarget
        for (p in 0 until F.NPARTS) target[p] = want[p]
        chopTarget = chop
        if (Native.nQuantWhen() > 0L) {
            val ids = ArrayList<Int>()
            val vs = ArrayList<Int>()
            for (p in 0 until F.NPARTS) {
                ids += F.part(p, F.PF_CHAN); vs += chan[want[p]] - 1
                ids += F.part(p, F.PF_DEV); vs += INSTRUMENTS[want[p]].dev
            }
            for (l in 0 until F.NLANES) { ids += F.LANE0 + l; vs += lanes[l] }
            ids += F.CHOP_CHAN; vs += chan[chopTarget] - 1
            Native.nSetMany(ids.toIntArray(), vs.toIntArray())
            keepSound = (keepSound + was).distinct()
            quantWaiting = true
            applySound()
            touch()
        } else {
            for (l in 0 until F.NLANES) Native.nSet(F.LANE0 + l, lanes[l])
            applyRig()
        }
    }

    /** The unit's own tempo follows the app's (the ST-224's effect BPM), when switched on on its page. */
    fun tempoFollows(inst: Int) =   // (0.10.0: the built-in instruments always: their breaks play at the song's tempo)
        INSTRUMENTS[inst].out != F.SND_MIDI || ccVals["${INSTRUMENTS[inst].key}:tempo"] == 1

    fun setTempoFollows(inst: Int, on: Boolean) {
        ccVals["${INSTRUMENTS[inst].key}:tempo"] = if (on) 1 else 0
        if (on) sendTempo(inst)
        touch()
    }

    private fun sendTempo(inst: Int) {
        val p = profiles[inst] ?: return
        val out = IntArray(8)
        val n = Native.nProfTempo(p.idx, vals[F.TEMPO], out)
        for (k in 0 until n step 2) sendCc(inst, out[k], out[k + 1])
    }

    fun sendTempoAll() = INSTRUMENTS.indices.filter { tempoFollows(it) }.forEach { sendTempo(it) }

    /** Everything set on the instruments' pages again (on Start, when the output opens, after a panic): the program
     *  first, then the controllers moved, then the tempo. The Tanzbär's go with its own sound. Screen side only. */
    fun sendProfiles() = INSTRUMENTS.indices.forEach { sendProfile(it) }

    private fun sendProfile(i: Int) {
        val ins = INSTRUMENTS[i]
        if (ins.dev == F.DV_TANZBAR && ins.out == F.SND_MIDI) return   // (the built-in drums: its volume)
        if (!sends(i)) return                               // (0.14.0: a built-in one not in use)
        val pre = ins.key + ":"
        // (0.14.0: a built-in one's program always, as it starts from its first)
        (ccVals["${pre}pc"] ?: if (ins.out != F.SND_MIDI) profCc(i, F.PK_PC)?.def?.takeIf { it >= 0 } else null)
            ?.let { Native.nSend(0xC0 or (chan[i] - 1), it.coerceIn(0, 127), 0) }
        ccVals.filterKeys { it.startsWith(pre) }.forEach { (k, v) -> k.removePrefix(pre).toIntOrNull()?.let { sendCc(i, it, v) } }
        if (tempoFollows(i)) sendTempo(i)
        if (ins.out == F.SND_LEAD) sendBendRange(i)
    }

    /** 0.12.0: the built-in lead's bend range, the app's lead bend range (RPN 0), so its bends land where the core
     *  meant them (a monologue's is set on the unit). */
    private fun sendBendRange(inst: Int) {
        sendCc(inst, 101, 0)
        sendCc(inst, 100, 0)
        sendCc(inst, 6, vals[F.BEND])
        sendCc(inst, 38, 0)
        sendCc(inst, 101, 127)
        sendCc(inst, 100, 127)
    }

    fun setCc(inst: Int, cc: Int, v: Int) {
        ccVals["${INSTRUMENTS[inst].key}:$cc"] = v
        sendCc(inst, cc, v)
        if (sceneWaits) sendScene()                         // (0.26.0)
        touch()
    }

    fun chooseCcTarget(inst: Int) {
        ccTarget = inst
        touch()
    }

    fun sendBend(inst: Int, v: Int) {                       // v: 0..16383, 8192 the middle
        val c = v.coerceIn(0, 16383)
        Native.nSend(0xE0 or (chan[inst] - 1), c and 127, c shr 7)
    }

    /** A short note on the instrument's channel, to hear that the wiring and the channel are right. */
    fun blip(inst: Int) {
        val ch = chan[inst] - 1
        val note = if (INSTRUMENTS[inst].dev == F.DV_TANZBAR) vals[F.LANE0 + F.L_KICK] else 48
        Native.nSend(0x90 or ch, note, 100)
        main.postDelayed({ Native.nSend(0x80 or ch, note, 0) }, 250)
    }

    // ------------------------------------------------------------------ status --
    fun poll() {
        Native.nStatus(st)
        val was = running
        running = st[0] == 1
        if (sceneWaits && !running) sendScene(0L)            // (0.24.0: stopped before its bar line: now)
        if (quantWaiting && Native.nQuantWhen() == 0L) {     // (0.6.0: the waiting change was made: show it)
            quantWaiting = false
            sceneWaits = false
            refreshAll()
            touch()
            if (keepSound.isNotEmpty()) {                    // (0.17.0: the instruments the parts left)
                keepSound = emptyList()
                applySound()
            }
            applyTanzSound()                                 // (0.6.1: after a slot; for a style change it was timed)
        }
        if (running && !was) {                              // on Start (ours or the MPC's)
            applyTanzSound()
            sendProfiles()
        }
        bar = st[1]
        step = st[2]
        phraseBars = st[3]
        beat = st[4] == 1
        heard = st[5]
        bpm10 = st[6]
        clockSeen = st[7] == 1
        chordText = Native.nChordText()
        for (l in 0 until F.NLANES) {
            val b = Native.nLaneSteps(l)
            if (lanes[l] != b) lanes[l] = b
        }
        pollAudio()
        if (dirty && SystemClock.elapsedRealtime() - dirtyAt > 1500) save()
    }

    // ------------------------------------------------------------------ saving --
    fun save() {
        dirty = false
        prefs.edit()
            .putString("fields", vals.joinToString(","))
            .putString("chan_by_key", INSTRUMENTS.indices.joinToString(",") { "${INSTRUMENTS[it].key}=${chan[it]}" })
            .putString("target_keys", target.joinToString(",") { INSTRUMENTS[it].key })
            .putString("keys_key", INSTRUMENTS[keysTarget].key)
            .putString("seq_key", INSTRUMENTS[seqTarget].key)
            .putString("chop_key", INSTRUMENTS[chopTarget].key)
            .putString("cc_key", INSTRUMENTS[ccTarget].key)
            .putString("cc_vals", ccVals.entries.joinToString(",") { "${it.key}=${it.value}" })
            .putInt("keyOct", keyOct)
            .putInt("rig_version", RIG_VERSION)
            .putBoolean("keepAwake", keepAwake)
            .putBoolean("hideNonTanz", hideNonTanz)
            .putBoolean("jvHints", jvHints)
            .putBoolean("plainLook", plainLook)
            .putBoolean("tanzStyle", tanzStyle)
            .putInt("bellMode", bellMode)
            .putBoolean("styleTempo", styleTempo)
            .putBoolean("kickKey", kickKey)
            .putBoolean("instFollows", instFollows)
            .putBoolean("soundFollows", soundFollows)
            .putString("tanz", tanz.entries.joinToString(",") { "${it.key}=${it.value}" })
            .putString("mix", mix.joinToString(","))
            .putInt("mixVer", F.SND_MIX_VER)
            .putInt("wavLoud", wavLoud)
            .apply()
    }

    private fun ints(s: String): List<Int> = s.split(",").mapNotNull { it.trim().toIntOrNull() }

    private fun pairs(s: String?): List<Pair<String, String>> =
        s?.split(",")?.mapNotNull { e -> e.split("=").takeIf { it.size == 2 }?.let { it[0].trim() to it[1].trim() } } ?: emptyList()

    private fun instIndex(key: String?): Int? = INSTRUMENTS.indexOfFirst { it.key == key }.takeIf { it >= 0 }

    /** An instrument chosen somewhere: saved by key from 0.2.1, as a position in the list before it. */
    private fun loadInst(keyName: String, oldName: String): Int =
        instIndex(prefs.getString(keyName, null))
            ?: prefs.getInt(oldName, 0).coerceIn(0, INSTRUMENTS.size - 1)

    fun load() {
        sounds.start()                                      // (0.10.0: the built-in sampler's sounds, off the main thread)
        prefs.getString("fields", null)?.let { s ->
            val a = ints(s)
            // settings added since go at the end (F.HAT_DENS on): a shorter list from an older build is still good
            if (a.size in F.HAT_DENS..F.COUNT) a.forEachIndexed { id, v -> Native.nSet(id, v) }
            for (id in intArrayOf(F.HOLD_FILL, F.DROP, F.MACRO)) Native.nSet(id, 0)   // (0.6.0: momentary: never saved on)
        }
        val rigV = prefs.getInt("rig_version", 1)
        val byKey = pairs(prefs.getString("chan_by_key", null))
        if (byKey.isNotEmpty()) {
            // by key: an instrument added since keeps its default, one taken away is skipped
            for ((k, v) in byKey) {
                val i = instIndex(k) ?: continue
                v.toIntOrNull()?.let { chan[i] = it.coerceIn(1, 16) }
            }
        } else prefs.getString("chan", null)?.let { s ->
            // before 0.2.1: by position, in the list as it was then (the first instruments are in the same order)
            val a = ints(s)
            if (!(rigV < 2 && a == OLD_DEFAULT_CHAN))
                a.take(INSTRUMENTS.size).forEachIndexed { i, v -> chan[i] = v.coerceIn(1, 16) }
        }
        val jv = instIndex("jv1010")
        if (rigV < 3 && jv != null && chan[jv] == OLD_JV_CHAN) chan[jv] = INSTRUMENTS[jv].defChan
        keepAwake = prefs.getBoolean("keepAwake", true)
        hideNonTanz = prefs.getBoolean("hideNonTanz", false)
        jvHints = prefs.getBoolean("jvHints", true)
        plainLook = prefs.getBoolean("plainLook", false)
        tanzStyle = prefs.getBoolean("tanzStyle", true)
        bellMode = prefs.getInt("bellMode", BELL_STYLE).coerceIn(BELL_STYLE, BELL_LINE)
        styleTempo = prefs.getBoolean("styleTempo", false)
        kickKey = prefs.getBoolean("kickKey", false)
        instFollows = prefs.getBoolean("instFollows", true)   // (0.17.0: on by default, also for an older setup)
        val tk = prefs.getString("target_keys", null)?.split(",")
        if (tk != null && tk.size == F.NPARTS) {
            tk.forEachIndexed { p, k -> instIndex(k.trim())?.let { target[p] = it } }
        } else prefs.getString("target", null)?.let { s ->
            val a = ints(s)
            if (a.size == F.NPARTS) a.forEachIndexed { p, v -> target[p] = v.coerceIn(0, INSTRUMENTS.size - 1) }
        }
        keysTarget = loadInst("keys_key", "keysTarget")
        seqTarget = loadInst("seq_key", "seqTarget")
        chopTarget = instIndex(prefs.getString("chop_key", null))?.takeIf { INSTRUMENTS[it].dev == F.DV_ST224 } ?: ST224_INDEX
        ccTarget = instIndex(prefs.getString("cc_key", null)) ?: 0
        for ((k, v) in pairs(prefs.getString("cc_vals", null))) {
            val n = v.toIntOrNull() ?: continue
            if (instIndex(k.substringBefore(":")) != null) ccVals[k] = n.coerceIn(0, 127)
        }
        // 0.26.0: the lead's Filter cutoff is on CC 74 (43 moves around it: Filter movement)
        if (!prefs.contains("soundFollows")) ccVals.remove("gen1lead:43")?.let { ccVals["gen1lead:74"] = it }
        soundFollows = prefs.getBoolean("soundFollows", true)
        prefs.getString("mix", null)?.let { m ->          // 0.16.0 (a shorter list from an older build: the rest default)
            val ver = prefs.getInt("mixVer", 1)            // (0.31.0: what was left at an older starting value takes the new one)
            ints(m).forEachIndexed { p, v -> if (p < F.SND_MIX_N) mix[p] = Native.nSndMixSaved(p, v.coerceIn(0, 127), ver) }
        }
        if (prefs.getString("fields", null) == null) applyStyleSettings()   // (a new setup; an older one at its next style)
        mix.forEachIndexed { p, v -> Native.nSndMix(p, v) }
        keyOct = prefs.getInt("keyOct", 0).coerceIn(-2, 2)
        wavLoud = prefs.getInt("wavLoud", 0).takeIf { it in WAV_LOUD } ?: 0
        prefs.getString("tanz", null)?.split(",")?.forEach { e ->
            val kv = e.split("=")
            val k = kv.getOrNull(0)?.toIntOrNull()
            val v = kv.getOrNull(1)?.toIntOrNull()
            if (k != null && v != null) tanz[k] = v.coerceIn(0, 127)
        }
        applyRig()
        dirty = false
        if (rigV < RIG_VERSION) save()
    }
}
