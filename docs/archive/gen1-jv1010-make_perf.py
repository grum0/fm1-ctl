"""Build a Roland JV-1010 User Performance (USER:01) as SysEx (.syx) and as a MIDI file.

Address map and parameter layout from the JV-1010 Owner's Manual, MIDI Implementation:
  User Performance USER:01 = 10 00 00 00
  Performance Common       = +00 00 (0x42 bytes)
  Performance Part n       = +(0x10 + n-1) 00 (0x19 bytes)
Roland DT1: F0 41 <dev> 6A 12 aa aa aa aa data.. sum F7, device ID 17 = 0x10.
"""
import struct, sys

DEV = 0x10
MODEL = 0x6A
BASE = (0x10, 0x00)  # USER:01

EXP = (2, 8)  # SR-JV80-08 in slot XP-B: group type 2, group ID 8
PR = {"A": (0, 3), "B": (0, 4), "C": (0, 5), "D": (0, 6), "E": (0, 7)}

NAME = "GEN-1 Keys"

# part: (source, patch number 1-based, name, level, pan, chorus, reverb, output)  output 0=MIX 1=EFX
PARTS = {
    1:  (EXP, 125, "Jazz Rhodes",   100, 64, 40, 30, 0),
    2:  (EXP, 141, "Vinyl Rhodes",  100, 64, 20, 25, 0),
    3:  (EXP, 155, "Grungy Wurly",  100, 64, 10, 20, 0),
    4:  (EXP, 189, "Clav1",         100, 64,  0, 15, 0),
    5:  (EXP, 208, "WahWah Clav1",  100, 64,  0, 15, 0),
    6:  (EXP,  18, "B3 Sermon",     100, 64,  0, 25, 1),
    7:  (EXP,  59, "House Organ",   100, 64,  0, 20, 1),
    8:  (EXP, 223, "Moody Tron",    100, 64, 20, 60, 0),
    9:  (EXP, 243, "Space Tron",    100, 64, 30, 60, 0),
    11: (EXP, 235, "Tron Choir",    100, 64, 20, 60, 0),
    12: (EXP, 252, "Old Lead",      100, 64, 10, 40, 0),
    13: (PR["C"], 14, "MKS-80 Brass", 100, 64, 20, 30, 0),
    14: (PR["D"], 56, "OrchestraHit", 100, 64,  0, 40, 0),
    15: (PR["C"], 50, "Harp",          95, 64, 10, 55, 0),
    16: (PR["E"], 67, "House Chord",  100, 64, 20, 30, 0),
}

EFX_SOURCE_PART = 6  # perf EFX taken from part 6's patch (rotary for the B3)


def dt1(addr, data):
    body = list(addr) + list(data)
    cs = (128 - sum(body) % 128) % 128
    msg = [0xF0, 0x41, DEV, MODEL, 0x12] + body + [cs, 0xF7]
    assert all(0 <= b <= 0x7F for b in body)
    return bytes(msg)


def common():
    d = [ord(c) for c in NAME.ljust(12)[:12]]
    efx_src = EFX_SOURCE_PART if EFX_SOURCE_PART <= 9 else EFX_SOURCE_PART - 1
    d += [efx_src, 0]  # EFX source, EFX type 01 STEREO-EQ (ignored when source is a part)
    d += [0, 15, 0, 15, 8, 0, 15, 8, 0, 15, 127, 0]  # flat EQ params
    d += [0, 127, 0, 0]  # output assign MIX, mix out, chorus send, reverb send
    d += [0, 63, 0, 63]  # EFX control sources off, depth 0
    d += [80, 8, 40, 0, 0, 0]  # chorus level, rate, depth, pre-delay, feedback, output MIX
    d += [4, 80, 70, 16, 0]  # reverb HALL1, level, time, HF damp 8kHz, delay fb
    tempo = 120
    d += [tempo >> 4, tempo & 0x0F]
    d += [0]  # keyboard range switch off
    d += [0] * 16  # voice reserve
    d += [0, 0]  # keyboard mode, clock source
    assert len(d) == 0x42, len(d)
    return dt1((BASE[0], BASE[1], 0x00, 0x00), d)


def part(n, spec):
    (gtype, gid), num, _, lvl, pan, cho, rev, out = spec
    v = num - 1
    d = [1, n - 1, gtype, gid, v >> 4, v & 0x0F, lvl, pan, 48, 50, out,
         127, cho, rev, 1, 1, 1, 0, 127, 3, 1, 1, 0, 0x08, 0x00]
    assert len(d) == 0x19
    return dt1((BASE[0], BASE[1], 0x10 + n - 1, 0x00), d)


def part10_off():
    # Rhythm part: only switch receive OFF (keeps its rhythm set) and set channel 10
    return dt1((BASE[0], BASE[1], 0x19, 0x00), [0, 9])


def smf(msgs, gap_ticks=48):
    # Format 0, 96 ppq, 120 bpm -> 48 ticks = 250 ms between messages
    def vlq(x):
        out = [x & 0x7F]
        x >>= 7
        while x:
            out.insert(0, (x & 0x7F) | 0x80)
            x >>= 7
        return bytes(out)
    trk = b""
    for i, m in enumerate(msgs):
        payload = m[1:]
        trk += vlq(0 if i == 0 else gap_ticks) + b"\xF0" + vlq(len(payload)) + payload
    trk += b"\x00\xFF\x2F\x00"
    return b"MThd" + struct.pack(">IHHH", 6, 0, 1, 96) + b"MTrk" + struct.pack(">I", len(trk)) + trk


if __name__ == "__main__":
    outdir = sys.argv[1]
    msgs = [common()] + [part(n, s) for n, s in sorted(PARTS.items())] + [part10_off()]
    with open(f"{outdir}/JV1010_USER01_GEN-1_Keys.syx", "wb") as f:
        f.write(b"".join(msgs))
    with open(f"{outdir}/JV1010_USER01_GEN-1_Keys.mid", "wb") as f:
        f.write(smf(msgs))
    for m in msgs:
        print(m.hex(" ").upper())
