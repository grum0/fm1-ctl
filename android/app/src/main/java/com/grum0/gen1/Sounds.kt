package com.grum0.gen1

import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.provider.DocumentsContract
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.util.concurrent.Executors
import kotlin.math.roundToInt

/**
 * 0.10.0: the built-in sampler's sounds. The app's own (assets/kits: Cut-A-Dor's library, CC0) and the player's breaks
 * from a folder they choose (read in place through Android's document picker: the app keeps the permission, never a
 * copy). Read and handed to the engine on a thread of their own; the engine decodes each into a slot (app/snd.c),
 * off the audio thread, and frees a replaced one once no audio block can still hold it.
 */
class Sounds(private val app: Context, private val prefs: SharedPreferences) {
    /** A break of the player's: its name (the file's, without .wav), tempo x 10 and length in bars; cut (0.22.0): those
     *  bars are only part of the file, found by their sound; alt10 (0.23.0): twice or half the tempo when it could as
     *  well be that (it plays at the one nearer the song's), else 0. */
    data class Break(val name: String, val bpm10: Int, val bars: Int, val cut: Boolean, val alt10: Int)

    val userBreaks = mutableStateListOf<Break>()
    var folderName by mutableStateOf<String?>(null)
        private set
    var status by mutableStateOf("")
        private set
    private val worker = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())

    fun start() = worker.execute {
        loadBuiltIn()
        prefs.getString(PREF, null)?.let { loadFolder(Uri.parse(it)) }
    }

    private fun loadBuiltIn() {
        var bad = 0
        for (i in 0 until Native.nSndKits(0)) {
            val f = Native.nSndKitsName(0, i)
            val ok = try {
                app.assets.open("kits/$f").use { Native.nSndLoad(i, it.readBytes(), f) } >= 0
            } catch (e: Exception) {
                false
            }
            if (!ok) bad++
        }
        if (bad > 0) main.post { status = "$bad of the built-in sounds didn't load." }
    }

    /** The folder the document picker gave: kept (with its permission) and read now. */
    fun chooseFolder(tree: Uri) {
        try {
            app.contentResolver.takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        } catch (e: SecurityException) {
            status = "Android didn't let the app keep that folder; it is read this time only."
        }
        prefs.edit().putString(PREF, tree.toString()).apply()
        status = "Reading the folder…"
        worker.execute { loadFolder(tree) }
    }

    fun forgetFolder() {
        prefs.getString(PREF, null)?.let { u ->
            try {
                app.contentResolver.releasePersistableUriPermission(Uri.parse(u), Intent.FLAG_GRANT_READ_URI_PERMISSION)
            } catch (e: SecurityException) {
            }
        }
        prefs.edit().remove(PREF).apply()
        worker.execute {
            for (k in 0 until MAX) Native.nSndClear(F.SND_USER0 + k)
            main.post {
                userBreaks.clear()
                folderName = null
                status = ""
            }
        }
    }

    fun rescan() = prefs.getString(PREF, null)?.let { u -> worker.execute { loadFolder(Uri.parse(u)) } }

    /** Every .wav at the top of the folder, by name, the first [MAX]; the rest of the player's slots cleared. */
    private fun loadFolder(tree: Uri) {
        val cr = app.contentResolver
        val files = mutableListOf<Pair<String, String>>()
        val treeId: String
        try {
            treeId = DocumentsContract.getTreeDocumentId(tree)
            val kids = DocumentsContract.buildChildDocumentsUriUsingTree(tree, treeId)
            val cols = arrayOf(
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_SIZE,
            )
            cr.query(kids, cols, null, null, null)?.use { c ->
                while (c.moveToNext()) {
                    val name = c.getString(1) ?: continue
                    val size = if (c.isNull(2)) 0L else c.getLong(2)
                    if (name.endsWith(".wav", ignoreCase = true) && size in 44..MAX_BYTES) files.add(name to c.getString(0))
                }
            }
        } catch (e: Exception) {
            main.post { status = "The breaks folder can't be read (${e.javaClass.simpleName}). Choose it again." }
            return
        }
        files.sortBy { it.first.lowercase() }
        val got = mutableListOf<Break>()
        val info = IntArray(5)
        var skipped = 0
        for ((name, id) in files) {
            if (got.size == MAX) {
                skipped++
                continue
            }
            val bytes = try {
                cr.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id))?.use { it.readBytes() }
            } catch (e: Exception) {
                null
            }
            val slot = F.SND_USER0 + got.size
            val bpm10 = if (bytes == null) -1 else Native.nSndLoad(slot, bytes, name)
            if (bpm10 <= 0) {
                skipped++
                continue
            }
            Native.nSndInfo(slot, info)
            val bars = if (info[1] > 0) (info[0].toDouble() / info[1] * bpm10 / 10.0 / 240.0).roundToInt().coerceAtLeast(1) else 1
            got.add(Break(name.substring(0, name.length - 4), bpm10, bars, info[3] == 1, info[4]))
        }
        for (k in got.size until MAX) Native.nSndClear(F.SND_USER0 + k)
        val label = treeId.substringAfter(':').ifEmpty { treeId }
        main.post {
            userBreaks.clear()
            userBreaks.addAll(got)
            folderName = label
            status = "${got.size} breaks from “$label”" + (if (skipped > 0) ", $skipped files skipped (not a WAV, or past $MAX)" else "") + "."
        }
    }

    companion object {
        const val MAX = 32                       // the engine's player slots (SND_NSLOT - SND_USER0)
        private const val MAX_BYTES = 48L * 1024 * 1024
        private const val PREF = "breaks_uri"
    }
}
