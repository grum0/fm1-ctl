#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The built-in JV's orchestra hit (app 0.24.0): a whole orchestra's staccato, put together here from VS Chamber
Orchestra: Community Edition (github.com/sgossner/VSCO-2-CE by Sam Gossner and Simon Dalzell, CC0-1.0, at commit
440300901dfe9275fd84e0b7763af1f8443ae62e), not taken from any record or sample CD.

    make_orch.py VSCO-2-CE-CLONE [OUT-DIR]      (needs numpy and scipy; writes OUT-DIR, else assets/kits/)

Four mono 16-bit 32 kHz files, committed; samples.tsv lists them. Three hold the players in octaves around a note (E3,
C4, G#4: the voice engine takes the nearest and moves it a few semitones), one what a chord has once, however many
notes it has: the basses and tuba two octaves down, timpani, bass drum and cymbals. In octaves only: a style's chords
bring the harmony. The same files every time (a fixed seed)."""
import os, re, sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, fftconvolve, sosfilt

RATE = 32000
HERE = os.path.dirname(os.path.abspath(__file__))
NN = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
SECT = {   # a section: its folder, the takes to use (the loud ones)
    'basses': ('Strings/Solo Contrabass/Spic', r'_v3'), 'cellos': ('Strings/Cello Section/spic', r'_v2'),
    'violas': ('Strings/Viola Section/spic', r'_v2'), 'violins': ('Strings/Violin Section/Spic', r'_v2'),
    'tuba': ('Brass/Tuba/stac', r'_v2'), 'trombone': ('Brass/Tenor Trombone/stac', r'_v4'),
    'horn': ('Brass/F Horn/stac', r'_v3'), 'trumpet': ('Brass/Trumpet/stac', r'_v3'),
    'bassoon': ('Woodwinds/Bassoon/stac', r'_v2'), 'clarinet': ('Woodwinds/Clarinet/stac', r'_v3'),
    'oboe': ('Woodwinds/Oboe/Stacc', r'_v3'), 'flute': ('Woodwinds/Flute/stac', r'_v3'),
    'piccolo': ('Woodwinds/Piccolo/Stac', r'staccato'),
}
# who plays which octave of the note (semitones, section, players, level dB)
BODY = [(-12, 'trombone', 2, 0), (-12, 'cellos', 2, 0), (-12, 'horn', 1, -3), (-12, 'bassoon', 1, -6),
        (0, 'trombone', 1, -1), (0, 'trumpet', 2, 0), (0, 'horn', 2, -1), (0, 'violas', 2, 0), (0, 'cellos', 1, -2),
        (0, 'clarinet', 1, -7), (12, 'trumpet', 2, -1), (12, 'violins', 2, 1), (12, 'violas', 1, -1), (12, 'oboe', 1, -6),
        (12, 'flute', 1, -7), (24, 'violins', 2, -2), (24, 'flute', 1, -7), (24, 'piccolo', 1, -9)]
LOW = [(-12, 'tuba', 1, 0), (-12, 'basses', 2, 0), (-12, 'cellos', 2, -1), (-12, 'trombone', 1, -2), (-24, 'tuba', 2, 1),
       (-24, 'basses', 2, 1)]
# percussion of the low file (file, level dB, start ms, its pitch in Hz: tuned to the note's octave; - none)
PERC = [('Percussion/Timpani/Timpani1_Hit_v3_rr1_Sum.wav', 3, 0, 89.7), ('Percussion/BDrumNewhit_v7_rr1_Sum.wav', 3, 0, 0),
        ('Percussion/cymbal-crash1_ff_rr1.wav', -7, 2, 0), ('Percussion/susCymb1-hit_f_rr1.wav', -12, 4, 0)]


def load(p):
    r, x = wavfile.read(p)
    x = x.astype(np.float64) / (32768.0 if x.dtype == np.int16 else 2147483648.0)
    return (x.mean(1) if x.ndim > 1 else x), r


def onset(x, r):
    k = max(1, int(0.002 * r))
    e = np.convolve(np.abs(x), np.ones(k) / k, 'same')
    return int(np.argmax(e > 0.08 * e.max()))


def speaks(x, r):               # when it has nearly reached its level
    k = int(0.008 * r)
    e = np.sqrt(np.convolve(x * x, np.ones(k) / k, 'same'))
    return int(np.argmax(e > 0.45 * e.max()))


def pitch_error(x, r, midi):    # cents: the first partials' weighted distance from the note
    n = 1 << 17
    s = np.abs(np.fft.rfft(x * np.hanning(len(x)), n))
    best = (-1.0, 0)
    for c in range(-70, 71, 2):
        f = 440.0 * 2 ** ((midi - 69 + c / 100) / 12)
        v = sum(s[int(round(h * f * n / r))] / h ** 0.3 for h in range(1, 7) if h * f < 0.45 * r)
        best = max(best, (v, c))
    return best[1]


def move(x, r, semi):           # to RATE, semi semitones up (linear phase enough at these sizes: band-limited by FFT)
    step = r / RATE * 2 ** (semi / 12)
    if step > 1:
        x = sosfilt(butter(8, 0.92 / step, output='sos'), x)
    t = np.arange(int(len(x) / step) - 2) * step
    return np.interp(t, np.arange(len(x)), x)


class Lib:
    def __init__(self, root):
        self.root, self.sec = root, {}
        for k, (d, take) in SECT.items():
            for f in sorted(os.listdir(os.path.join(root, d))):
                m = re.search(r'_([A-G]#?)(\d)(?:_|\.)', f)
                if m and f.endswith('.wav') and re.search(take, f):     # (their octave 1 is MIDI's 36)
                    note = NN[m[1][0]] + ('#' in m[1]) + 12 * int(m[2]) + 24
                    self.sec.setdefault(k, []).append((note, os.path.join(root, d, f)))

    def play(self, k, note, player, rng):
        c = sorted(self.sec[k], key=lambda s: (abs(s[0] - note), s[1]))
        near = [s for s in c if abs(s[0] - note) <= abs(c[0][0] - note) + 2.5]     # (another take, or a neighbour's)
        n0, p = near[player % len(near)]
        x, r = load(p)
        o = onset(x, r)
        err = pitch_error(x[o + int(0.03 * r):o + int(0.3 * r)], r, n0)
        x = x[max(0, speaks(x, r) - int(0.006 * r)):]               # (one that speaks slowly starts sooner: all together)
        x = move(x, r, note - n0 - err / 100 + rng.normal(0, 0.045))
        x[:64] *= np.linspace(0, 1, 64)
        return x / (np.sqrt(np.mean(x[:int(0.2 * RATE)] ** 2)) + 1e-9)


def add(y, x, at, gain):
    n = min(len(x), len(y) - at)
    y[at:at + n] += gain * x[:n]


def hall(rng, secs=1.5):        # a hall: noise dying away, the top sooner, after a few early reflections
    n = int(secs * RATE)
    t = np.arange(n) / RATE
    y = np.zeros(n)
    for lo, hi, rt in ((60, 400, 1.7), (400, 2500, 1.5), (2500, 9000, 0.9)):
        y += sosfilt(butter(2, [lo, hi], 'band', fs=RATE, output='sos'), rng.normal(0, 1, n)) * 10 ** (-3 * t / rt)
    y *= np.minimum(1, t / 0.02)
    for ms in (11, 17, 23, 31, 41):
        y[int(ms * RATE / 1000)] += 6 * rng.choice([-1, 1]) * 0.85 ** (ms / 11)
    return y / np.sqrt(np.sum(y ** 2))


def finish(y, wet, drive, rng, secs, punch, fall):
    t = np.arange(len(y)) / RATE
    y = y * (1 + punch * np.exp(-t / 0.035)) * 10 ** (-fall * t / 20)
    y = y + wet * fftconvolve(y, hall(rng))[:len(y)]
    y = sosfilt(butter(2, 28, 'high', fs=RATE, output='sos'), y)
    y /= np.sqrt(np.mean(y[:int(0.25 * RATE)] ** 2))                # the loud part at the tape's level, then the tape
    y = np.tanh(drive * y) / np.tanh(drive)
    n = int(secs * RATE)
    y = y[:n]
    f = int(0.35 * secs * RATE)
    y[-f:] *= 0.5 + 0.5 * np.cos(np.linspace(0, np.pi, f))
    return y


def main():
    lib, out = Lib(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '../../app/src/main/assets/kits')
    done = []
    for name, note, parts in (('orch_e3', 52, BODY), ('orch_c4', 60, BODY), ('orch_gs4', 68, BODY), ('orch_low', 52, LOW)):
        rng = np.random.default_rng(1910 + note + len(parts))
        y = np.zeros(2 * RATE)
        for semi, k, players, db in parts:
            for p in range(players):
                add(y, lib.play(k, note + semi, p, rng), int(rng.uniform(0, 0.007) * RATE), 10 ** (db / 20) / players ** 0.5)
        if parts is LOW:
            y /= np.sqrt(np.mean(y[:int(0.25 * RATE)] ** 2))
            for f, db, ms, hz in PERC:
                x, r = load(os.path.join(sys.argv[1], f))
                x = move(x[max(0, onset(x, r) - int(0.002 * r)):], r, note - 12 - 69 - 12 * np.log2(hz / 440) if hz else 0)
                add(y, x / np.sqrt(np.mean(x[:int(0.2 * RATE)] ** 2)), int(ms * RATE / 1000), 0.5 * 10 ** (db / 20))
        y = finish(y, *((0.5, 0.6, rng, 1.2, 1.0, 6) if parts is BODY else (0.35, 0.6, rng, 1.1, 0.4, 20)))
        done.append((name, y))
    for name, y in done:
        q = np.round(y * 0.97 / np.abs(y).max() * 32767).astype(np.int16)
        wavfile.write(os.path.join(out, name + '.wav'), RATE, q)
        print('%s.wav: %d frames, rms of the first 250 ms %.1f dB' %
              (name, len(q), 20 * np.log10(np.sqrt(np.mean((q[:RATE // 4] / 32768.0) ** 2)))))


main()
