package com.grum0.gen1

// SPDX-License-Identifier: GPL-3.0-only
// 0.5.7: the instrument profiles, read from the portable core (tools/profiles/ -> profile_data.h). The CC pages on
// the Control page are built from these; the values are sent from the screen's side, never from the clock path.

/** One entry of a profile's controller map: a CC (F.PK_CC), a program change with named options (F.PK_PC), or a
 *  tempo the unit takes by CC (F.PK_TEMPO). */
data class ProfCc(
    val kind: Int, val num: Int, val lo: Int, val hi: Int, val def: Int,
    val name: String, val section: String, val options: List<String>,
)

data class Profile(
    val idx: Int, val voices: Int, val parts: Int, val cutoff: Int, val source: String,
    val ccs: List<ProfCc>, val drums: List<Pair<String, Int>>,
) {
    /** The controllers from MIDI Guide (CC BY-SA 4.0), which About credits. */
    val fromMidiGuide get() = source.startsWith("midiguide/")
}

fun loadProfile(key: String): Profile? {
    val p = Native.nProfFind(key)
    if (p < 0) return null
    val ccs = List(Native.nProfInfo(p, F.PI_NCC)) { i ->
        ProfCc(
            Native.nProfCc(p, i, F.PC_KIND), Native.nProfCc(p, i, F.PC_NUM), Native.nProfCc(p, i, F.PC_LO),
            Native.nProfCc(p, i, F.PC_HI), Native.nProfCc(p, i, F.PC_DEF),
            Native.nProfStr(p, F.PS_CC_NAME, i), Native.nProfStr(p, F.PS_CC_SECTION, i),
            Native.nProfStr(p, F.PS_CC_OPTIONS, i).split('|').filter { it.isNotEmpty() },
        )
    }
    val drums = List(Native.nProfInfo(p, F.PI_NDRUM)) { i -> Native.nProfStr(p, F.PS_DRUM_NAME, i) to Native.nProfCc(p, i, F.PC_DRUM_NOTE) }
    return Profile(
        p, Native.nProfInfo(p, F.PI_VOICES), Native.nProfInfo(p, F.PI_PARTS), Native.nProfInfo(p, F.PI_CUTOFF),
        Native.nProfStr(p, F.PS_SOURCE, 0), ccs, drums,
    )
}
