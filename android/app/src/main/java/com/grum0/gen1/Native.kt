package com.grum0.gen1

import android.media.midi.MidiDevice

/** The native engine (cpp/gen1_jni.c): the firmware's generators, the clock and the MIDI output. */
object Native {
    init {
        System.loadLibrary("gen1")
    }

    external fun nInit()
    external fun nShutdown()
    external fun nOpenOut(device: MidiDevice, port: Int): Int
    external fun nCloseOut()
    external fun nMidiIn(data: ByteArray, off: Int, count: Int, ts: Long)
    external fun nGet(id: Int): Int
    external fun nSet(id: Int, v: Int)
    external fun nRange(id: Int, out: IntArray)
    external fun nPlay(on: Int)
    external fun nPanic()
    external fun nTanzOffset(slot: Int, base: Int, value: Int): Int  // 0.4.1: the offset a knob value means
    // 0.5.0: the Tanzbär's sound worked out by the engine (the screen sends what it returns)
    external fun nBellMelodic(mode: Int): Int                         // 1: the cowbell plays a line in this style
    external fun nTanzSlot(cc: Int): Int                              // the offset slot of a CC the style sets, or -1
    external fun nTanzBase(slot: Int, melodic: Int): Int              // the style's own value there
    external fun nTanzSound(kickKey: Int, melodic: Int, out: IntArray): Int   // (cc, value) pairs; returns how many
    external fun nStyleTempo(on: Int): Int                            // the tempo after a style change
    external fun nGridsReset()                                        // 0.5.3: Grids' pattern from the top at the next bar
    external fun nLaneNote(lane: Int): Int                            // 0.5.5: the note a drum lane sends (the ST-224's pad)
    external fun nSetMany(ids: IntArray, vals: IntArray)              // 0.6.1: a preset's settings together (bar line if playing)
    external fun nDefault(id: Int): Int                               // a setting's default
    external fun nQuantWhen(): Long                                   // 0.6.0: when a waiting change's bar starts (ns; 0 none)
    external fun nQuantTanz(kickKey: Int, melodic: Int, out: IntArray): Int   // the Tanzbär sound it brings
    external fun nSendAt(st: Int, d1: Int, d2: Int, whenNs: Long)     // a message from the screen, timed
    external fun nPlayStep(): Int                                     // 0.5.8: the sixteenth playing (-1 stopped), per frame
    external fun nProfFind(key: String): Int                          // 0.5.7: an instrument's profile, or -1
    external fun nProfInfo(p: Int, what: Int): Int                    // F.PI_*
    external fun nProfStr(p: Int, what: Int, i: Int): String          // F.PS_*
    external fun nSoundHint(style: Int, what: Int): String            // 0.7.9: F.SH_*, the style guide's suggested sound
    external fun nStyleProg(style: Int, part: Int, kit: Int): Int       // 0.13.0: a built-in kit's program for the style's part
    // 0.26.0, "Settings follow the style": a built-in instrument's knobs for a style ((cc, value) pairs, returns how many;
    // 0: it has none; 0.31.0: by instrument, and lead: it plays the lead, whose level in the style is in its trim), a
    // part's Flair (-1 Marble's), the mix's effects ((F.SND_MIX_*, value) pairs); room for 40 pairs
    external fun nStyleSound(style: Int, inst: Int, lead: Boolean, out: IntArray): Int
    external fun nStyleFlair(style: Int, part: Int): Int
    external fun nStyleFx(style: Int, out: IntArray): Int
    external fun nStyleInst(style: Int, part: Int): Int                 // 0.17.0: a part's built-in instrument for the style
    external fun nNextStyle(): Int                                      // 0.17.0: the style coming in at its bar line, else the one playing
    external fun nProfCc(p: Int, i: Int, what: Int): Int              // F.PC_*
    external fun nProfTempo(p: Int, bpm: Int, out: IntArray): Int     // (cc, value) pairs setting the unit's tempo
    external fun nExport(bars: Int, fromTop: Boolean, names: Array<String?>): ByteArray?   // 0.5.6: a .mid of the next bars (stopped only)
    external fun nMonOpen(on: Int)
    external fun nMonRead(since: Int, t: LongArray, b: ByteArray, res: IntArray)
    external fun nDefaults()
    external fun nSend(st: Int, d1: Int, d2: Int)
    external fun nArp(note: Int, down: Int)
    external fun nChordKey(pc: Int)
    external fun nPartOff(p: Int)
    external fun nStatus(out: IntArray)
    external fun nChordText(): String
    external fun nLaneSteps(lane: Int): Int
    external fun nName(kind: Int, idx: Int): String
    external fun nCount(kind: Int): Int
    external fun nModeCount(part: Int): Int
    external fun nStyleInfo(style: Int, out: IntArray)

    // 0.9.0: the built-in sounds: the kit that plays a channel (0 none: MIDI out), the phone's audio out opened or
    // closed (0, or an AAudio error), its state ([0] open, [1] rate, [2] burst, [3] buffer, [4] delay ms,
    // [5] underruns, [6] dropped, [7] last error)
    external fun nSndChan(ch: Int, kit: Int)

    // 0.9.2: a drum lane's note in a new setup for the instrument playing the drums (the built-in drums' own toms)
    external fun nInstLane(inst: Int, lane: Int): Int

    // 0.10.0: the built-in sampler's sounds (from a loader thread): a WAV file's bytes into a slot (its tempo x 10,
    // 0 for a hit, or -1), a slot cleared, a slot's [frames, rate, tempo x 10, 1: its bars out of
    // a longer sound (0.22.0), its other tempo x 10 or 0 (0.23.0)], the built-in table's sizes and names (what:
    // 0 sounds (their files in assets/kits), 1 kits, 2 breaks)
    external fun nSndLoad(slot: Int, data: ByteArray, name: String?): Int
    external fun nSndClear(slot: Int)
    external fun nSndInfo(slot: Int, out: IntArray)
    external fun nSndKits(what: Int): Int
    external fun nSndKitsName(what: Int, i: Int): String
    external fun nSndMix(param: Int, value: Int)                     // 0.16.0: the built-in sounds' mix (F.SND_MIX_*, 0..127)
    external fun nSndMixAt(values: IntArray, at: Long)               // 0.24.0: all of it, at a time (ns) or now (0)
    // 0.25.0: a mix (null: it stays) and messages (status shl 16 or d1 shl 8 or d2) for the built-in instruments, at a
    // time (ns) or now (0)
    external fun nSndSceneAt(values: IntArray?, msgs: IntArray, at: Long): Boolean
    external fun nSndMixDefault(param: Int): Int
    external fun nSndMixSaved(param: Int, value: Int, ver: Int): Int  // 0.31.0: a saved mix's setting (F.SND_MIX_VER: its version)
    // 0.16.0: a WAV of the built-in sounds (not on the main thread); 0.21.0: at a loudness (LUFS, 0 as it is), info
    // then its loudness before and after and the most the limiter took off (LUFS and dB, x 10)
    external fun nWavExport(bars: Int, fromTop: Boolean, fd: Int, target: Int, info: IntArray): Int
    external fun nAudio(on: Boolean): Int
    external fun nAudioInfo(out: IntArray)                           // (as many of gen1_audio_info's as out holds)
    external fun nAudioRec(on: Boolean)                              // 0.28.0: Screen recording (the stream opened again)
}
