package com.grum0.gen1

// SPDX-License-Identifier: GPL-3.0-only
// 0.6.1: preset slots. Named setups kept as JSON files in the app's own storage (files/presets/NAME.json), settings
// by name (F.NAMES, from gen_fields), so a slot saved by an older build still loads: what it lacks takes its
// default. Three kinds: "rig" (channels, instruments, clock mode, notes, the routing settings), "song" (every other
// setting) and "all". Loading goes to the core in one call (Native.nSetMany): while playing it is made at the next
// bar line (the next 4 bars with Changes happen on "next 4 bars"). The autosave goes on as before.
// 0.24.0: "all" and "song" slots keep the built-in sounds' mix too ("mix": its settings by number, F.SND_MIX_*, as the
// autosave keeps them: new ones are only ever added at the end). A slot from before leaves the mix as it is.
// 0.26.0: and the built-in instruments' own settings: "sounds" (by instrument key: "pc" its program, "follow", and its
// controllers by number, only the ones that were set) and, when the built-in drums play, "drums" (the Tanzbär knobs by
// controller). A slot from before: the pages of its style, when the settings follow the style (Rig), else as they are.
// The MPC plugin skips both.

import android.content.ContentResolver
import android.net.Uri
import android.provider.DocumentsContract
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

const val PRESET_MAX = 16
val PRESET_KINDS = listOf("all", "rig", "song")

/** The settings a "rig" slot holds; a "song" slot holds the rest (never the momentary controls). */
fun rigIds(): Set<Int> = buildSet {
    addAll(listOf(F.CLOCK, F.KEYS_CHAN, F.SEQ_CH, F.SIM_CHAN, F.OUT_DELAY, F.CHOP_CHAN, F.COWB_CHAN, F.COWB_OCT))
    for (l in 0 until F.NLANES) add(F.LANE0 + l)
    for (p in 0 until F.NPARTS) { add(F.part(p, F.PF_CHAN)); add(F.part(p, F.PF_DEV)) }
    for (t in 0 until F.NTRACKS) add(F.trk(t, F.TF_NOTE))
}
val MOMENTARY = setOf(F.HOLD_FILL, F.DROP, F.MACRO)

data class Preset(val name: String, val kind: String, val builtIn: Boolean = false)

/** Built-in templates: a few settings only, the rest left as they are. */
val TEMPLATES = mapOf(
    "Player for the MPC" to mapOf(F.CLOCK to F.CLK_EXT, F.QUANT to 1, F.OUT_DELAY to 5),
    "Back to the generator's defaults (song)" to emptyMap(),
)

class Presets(private val s: Store, dir: File) {
    private val dir = File(dir, "presets").apply { mkdirs() }
    private fun file(name: String) = File(dir, name.replace(Regex("[^A-Za-z0-9 _()+.-]"), "_").trim() + ".json")

    fun list(): List<Preset> = (dir.listFiles { f -> f.name.endsWith(".json") } ?: emptyArray())
        .mapNotNull { f -> runCatching { JSONObject(f.readText()).let { Preset(it.getString("name"), it.optString("kind", "all")) } }.getOrNull() }
        .sortedBy { it.name.lowercase() }

    fun exists(name: String) = file(name).exists()

    /** Saves the setup as it is now (refused past PRESET_MAX slots, unless it replaces one). */
    fun save(name: String, kind: String): String {
        if (name.isBlank()) return "Give it a name."
        if (!exists(name) && list().size >= PRESET_MAX) return "All $PRESET_MAX slots are used: delete one first."
        val rig = rigIds()
        val st = JSONObject()
        for (id in 0 until F.COUNT) {
            if (id in MOMENTARY) continue
            if (kind == "rig" && id !in rig || kind == "song" && id in rig) continue
            st.put(F.NAMES[id], s.vals[id])
        }
        val o = JSONObject().put("name", name.trim()).put("kind", kind).put("app", s.version).put("settings", st)
        if (kind != "song") {
            o.put("chan", JSONObject().apply { INSTRUMENTS.forEachIndexed { i, ins -> put(ins.key, s.chan[i]) } })
            o.put("target", JSONObject().apply { for (p in 0 until F.NPARTS) put("$p", INSTRUMENTS[s.target[p]].key) })
            o.put("keys", INSTRUMENTS[s.keysTarget].key).put("seq", INSTRUMENTS[s.seqTarget].key)
                .put("chop", INSTRUMENTS[s.chopTarget].key)
        }
        if (kind != "rig") {
            o.put("mix", JSONArray(s.mix.toList())).put("mixVer", F.SND_MIX_VER)
            o.put("sounds", JSONObject().apply { for ((k, page) in s.slotPages()) put(k, JSONObject(page)) })
            s.slotDrums()?.let { d -> o.put("drums", JSONObject().apply { for ((cc, v) in d) put("$cc", v) }) }
        }
        return runCatching { file(name).writeText(o.toString(2)); "Saved \"${name.trim()}\"." }.getOrElse { "Couldn't save: ${it.message}" }
    }

    /** Loads a slot: the rig part now (channels and instruments), the settings together through the core. */
    fun load(name: String): String {
        val o = runCatching { JSONObject(file(name).readText()) }.getOrElse { return "Couldn't read it: ${it.message}" }
        val kind = o.optString("kind", "all")
        val st = o.optJSONObject("settings") ?: JSONObject()
        val rig = rigIds()
        if (kind != "song") {
            o.optJSONObject("chan")?.let { c -> INSTRUMENTS.forEachIndexed { i, ins -> s.chan[i] = c.optInt(ins.key, s.chan[i]).coerceIn(1, 16) } }
            o.optJSONObject("target")?.let { t ->
                for (p in 0 until F.NPARTS) INSTRUMENTS.indexOfFirst { it.key == t.optString("$p") }.takeIf { it >= 0 }?.let { s.target[p] = it }
            }
            INSTRUMENTS.indexOfFirst { it.key == o.optString("keys") }.takeIf { it >= 0 }?.let { s.keysTarget = it }
            INSTRUMENTS.indexOfFirst { it.key == o.optString("seq") }.takeIf { it >= 0 }?.let { s.seqTarget = it }
            INSTRUMENTS.indexOfFirst { it.key == o.optString("chop") && it.dev == F.DV_ST224 }.takeIf { it >= 0 }?.let { s.chopTarget = it }
            s.applyRig()
        }
        val routed = (0 until F.NPARTS).flatMap { listOf(F.part(it, F.PF_CHAN), F.part(it, F.PF_DEV)) }.toSet()
        val ids = ArrayList<Int>()
        val vs = ArrayList<Int>()
        for (id in 0 until F.COUNT) {
            if (id in MOMENTARY) continue
            if (kind == "rig" && id !in rig || kind == "song" && id in rig) continue
            if (kind != "song" && id in routed) continue               // (the parts' channels and devices: applyRig)
            ids.add(id)
            val v = st.optInt(F.NAMES[id], Int.MIN_VALUE)                // (0.7.6: no getInt, which threw on a non-number)
            vs.add(if (v != Int.MIN_VALUE) v else Native.nDefault(id))   // (newer than the slot, or not a number: default)
        }
        if (kind == "rig") return finish(ids, vs, name)
        val ver = o.optInt("mixVer", 1)                              // (0.31.0: as the saved mix, Store.kt)
        val mix = o.optJSONArray("mix")?.let { m ->
            List(F.SND_MIX_N) { p ->                                 // (newer than the slot, or not a number: default)
                m.optInt(p, -1).takeIf { it in 0..127 }?.let { Native.nSndMixSaved(p, it, ver) } ?: Native.nSndMixDefault(p)
            }
        }
        val pages = o.optJSONObject("sounds")?.let { all ->
            all.keys().asSequence().mapNotNull { k -> all.optJSONObject(k)?.let { k to values(it) } }.toMap()
        }
        val drums = o.optJSONObject("drums")?.let { d ->
            values(d).mapNotNull { (k, v) -> k.toIntOrNull()?.let { it to v } }.toMap()
        }
        val note = finish(ids, vs, name, Store.SlotSound(mix, pages, drums))
        return when {
            mix == null -> "$note It has no mix (saved before 0.24.0), so the mix stays as it is: save over it to add one."
            pages == null && s.soundFollows ->
                "$note It has no instrument settings (saved before 0.26.0), so they are the style's: save over it to add yours."
            pages == null -> "$note It has no instrument settings (saved before 0.26.0), so they stay as they are."
            else -> note
        }
    }

    /** A JSON object's numbers from 0 to 127, by name. */
    private fun values(o: JSONObject): Map<String, Int> =
        o.keys().asSequence().mapNotNull { k -> o.optInt(k, -1).takeIf { it in 0..127 }?.let { k to it } }.toMap()

    /** A built-in template: its few settings, or every song setting to its default. */
    fun loadTemplate(name: String): String {
        val t = TEMPLATES[name] ?: return "No such template."
        val rig = rigIds()
        val pairs = if (t.isEmpty()) (0 until F.COUNT).filter { it !in rig && it !in MOMENTARY }.map { it to Native.nDefault(it) } else t.toList()
        return finish(pairs.map { it.first }, pairs.map { it.second }, name, styleToo = t.isEmpty())
    }

    private fun finish(
        ids: List<Int>, vs: List<Int>, name: String, sound: Store.SlotSound? = null, styleToo: Boolean = false,
    ): String {
        Native.nSetMany(ids.toIntArray(), vs.toIntArray())
        s.afterPreset(sound, styleToo)
        return if (s.quantWaiting) "\"$name\" comes in at the bar line." else "Loaded \"$name\"."
    }

    fun rename(old: String, new: String): String {
        if (new.isBlank()) return "Give it a name."
        if (exists(new)) return "\"$new\" exists already."
        val o = runCatching { JSONObject(file(old).readText()) }.getOrElse { return "Couldn't read it." }
        o.put("name", new.trim())
        file(new).writeText(o.toString(2))
        file(old).delete()
        return "Renamed."
    }

    fun delete(name: String): String = if (file(name).delete()) "Deleted \"$name\"." else "Couldn't delete it."

    // 0.7.5: export for the MPC plugin (plugin 0.5.0 lists these files in its preset list). The file is the slot
    // exactly as kept here; the plugin reads its name and settings by name and skips what it doesn't know.

    /** The file name a slot is exported as. */
    fun exportName(name: String): String = file(name).name

    /** The slot's file as kept, or null if it can't be read. */
    fun exportBytes(name: String): ByteArray? = runCatching { file(name).readBytes() }.getOrNull()

    /** Every slot into a folder the player picked (e.g. "GEN-1 presets" beside the plugin on a stick plugged into
     *  the phone), replacing files of the same name there. */
    fun exportAll(cr: ContentResolver, tree: Uri): String {
        val names = list().map { it.name }
        if (names.isEmpty()) return "No slots to export."
        return runCatching {
            val parent = DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree))
            val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree))
            val existing = HashMap<String, String>()
            cr.query(children, arrayOf(DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_DOCUMENT_ID), null, null, null)?.use { c ->
                while (c.moveToNext()) existing[c.getString(0)] = c.getString(1)
            }
            var done = 0
            for (n in names) {
                val bytes = exportBytes(n) ?: continue
                val fileName = exportName(n)
                existing[fileName]?.let { DocumentsContract.deleteDocument(cr, DocumentsContract.buildDocumentUriUsingTree(tree, it)) }
                val doc = DocumentsContract.createDocument(cr, parent, "application/json", fileName) ?: continue
                cr.openOutputStream(doc)?.use { it.write(bytes) } ?: continue
                done++
            }
            "Exported $done of ${names.size} slots."
        }.getOrElse { "Couldn't export: ${it.message}" }
    }
}
