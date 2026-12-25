#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The built-in JV's recorded leads (app 0.32.0): a flute, a pan flute, an accordion, pizzicato strings, a horn section
and toy bells, made here from two CC0-1.0 libraries, not taken from any record or sample CD:
  VS Chamber Orchestra: Community Edition (github.com/sgossner/VSCO-2-CE, Sam Gossner and Simon Dalzell, at commit
  440300901dfe9275fd84e0b7763af1f8443ae62e): the flute, the violins' and violas' pizzicato, trumpet and trombone;
  Versilian Community Sample Library (github.com/sgossner/VCSL, at c1ea7bcc3c7309650ab0da9d15c9cd1fbc4a4c7e): the ocarina
  under the pan flute, the harmonica's reeds in the accordion, the tenor saxophone, the glockenspiel.

    make_leads.py VSCO-2-CE-CLONE VCSL-CLONE [OUT-DIR]     (needs numpy and scipy)

Writes four mono 16-bit files a sound into OUT-DIR (assets/kits/) and their notes and loops into app/snd_leads.h; both are
committed, samples.tsv lists the files. The same files every time (a fixed seed)."""
import os, sys, warnings
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt, sosfiltfilt

HERE = os.path.dirname(os.path.abspath(__file__))
FLUTE = 'Woodwinds/Flute/susvib/LDFlute_susvib_%s_v1_1.wav'
OCARINA = 'Aerophones/Edge-blown Aerophones/Ocarina, Typical/Sustains/Sus/StdOcarina_Sus_%s.wav'
REED = 'Aerophones/Free Aerophones/Harmonica-Hohner-Super64/Sustains/Normal/Hohner-Super64_Normal _%s.wav'
PIZZ = 'Strings/Violin Section/Pizz/VlnEns_Pizz_%s_v2_rr%d.wav'
PIZZ_VLA = 'Strings/Viola Section/pizz/'
TRUMPET = 'Brass/Trumpet/sus/Sum_SHTrumpet_sus_%s_v3_rr1.wav'
BONE = 'Brass/Tenor Trombone/sus/tenortbn_sus_%s_v3_1.wav'
SAX = 'Aerophones/Reed Aerophones/Tenor Saxophone/Non-Vibrato/BrettTenor_NV_Main_%s_vl3_rr1.wav'
GLOCK = 'Idiophones/Struck Idiophones/Glockenspiel/glock_%s_01.wav'


def load(p):
    warnings.simplefilter('ignore')
    r, x = wavfile.read(p)
    x = x.astype(np.float64) / (32768.0 if x.dtype == np.int16 else 2147483648.0)
    return (x.mean(1) if x.ndim > 1 else x), r


def onset(x, r):
    k = max(1, int(0.004 * r))
    e = np.convolve(np.abs(x), np.ones(k) / k, 'same')
    return int(np.argmax(e > 0.08 * e.max()))


def level(x, r, a, b):          # the RMS from a to b seconds
    return np.sqrt(np.mean(x[int(a * r):int(b * r)] ** 2)) + 1e-12


def speaks(x, r, share):        # when it has reached this share of the level it holds
    k = int(0.01 * r)
    e = np.sqrt(np.convolve(x * x, np.ones(k) / k, 'same'))
    o = onset(x, r)
    return int(np.argmax(e > share * np.median(e[o + int(0.2 * r):o + int(0.9 * r)])))


def pitch(x, r, near):          # its pitch, a MIDI note, within a semitone of near: the first partials together
    N = 1 << 18
    s = np.abs(np.fft.rfft(x * np.hanning(len(x)), N))
    c = np.arange(near - 1.0, near + 1.0, 0.005)
    f = 440 * 2 ** ((c - 69) / 12)
    score = sum(np.interp(f * h * N / r, np.arange(len(s)), s) for h in (1, 2, 3, 4))
    return c[int(np.argmax(score))]


def move(x, r, semi, rate):     # to another pitch and rate, the top taken off first where it would fold
    step = r / rate * 2 ** (semi / 12)
    if step > 1:
        x = sosfiltfilt(butter(8, 0.9 / step, output='sos'), x)
    t = np.arange(int(len(x) / step) - 4) * step + 1
    i, u = t.astype(int), t % 1
    a, b, c, d = x[i - 1], x[i], x[i + 1], x[i + 2]
    return b + 0.5 * u * (c - a + u * (2 * a - 5 * b + 4 * c - d + u * (3 * (b - c) + d - a)))


def note(p, near, to, rate, secs, share=0.0, lead=0.012, seg=(0.15, 0.75)):
    """A recording as the note `to`: tuned, starting where it speaks (`share` of its level; 0: at its onset), a level of 1."""
    x, r = load(p)
    o = onset(x, r)
    err = pitch(x[o + int(seg[0] * r):o + int(seg[1] * r)], r, near)
    at = speaks(x, r, share) if share else o
    x = move(x[max(1, at - int(lead * r)):at + int((secs + 0.6) * r * 2)], r, to - err, rate)[:int((secs + 0.4) * rate)]
    n = int(lead * rate)
    x[:n] *= 0.5 - 0.5 * np.cos(np.pi * np.arange(n) / n)
    return x / level(x, rate, 0.1, 0.5)


def even(x, r, w=0.25, much=0.8):  # a player's slow swells taken out (their vibrato is quicker than this and stays)
    k = np.hanning(int(w * r))
    pad = len(k) // 2
    e = np.sqrt(np.convolve(np.pad(x * x, pad, 'reflect'), k / k.sum(), 'same')[pad:-pad]) + 1e-9
    a = int(0.12 * r)
    e[:a] = e[a]                                                     # (the start keeps its own shape)
    return x * (np.median(e) / np.maximum(e, 0.15 * np.median(e))) ** much


def band(x, r, lo, hi):
    return sosfilt(butter(2, [lo, hi], 'band', fs=r, output='sos'), x)


def loop(x, r, start, short, long, fade=0.09):
    """The best loop: from a point after `start` seconds, `short` to `long` seconds long, where the wave is nearest itself;
    the end is faded into what comes before the start. Returns the file (4 frames past the end) and the loop's two ends."""
    w, best = int(0.05 * r), (-2, 0, 0)
    for s in range(int(start * r), int((start + 0.25) * r), int(0.01 * r)):
        a = x[s - w:s]
        lo, hi = s + int(short * r) - w, min(len(x) - w - 8, s + int(long * r))
        seg = x[lo:hi + w]
        c = np.correlate(seg, a, 'valid')
        e = np.sqrt(np.convolve(seg ** 2, np.ones(w), 'valid') * np.sum(a ** 2)) + 1e-12
        q = c[:len(e)] / e * (1 - 0.6 * np.abs(np.log(np.sqrt(np.convolve(seg ** 2, np.ones(w), 'valid') / np.sum(a ** 2)) + 1e-12)))
        k = int(np.argmax(q))
        if q[k] > best[0]:
            best = (q[k], s, lo + k + w)
    q, s, e = best
    n = int(fade * r)
    y = x[:e].copy()
    t = 0.5 - 0.5 * np.cos(np.pi * np.arange(n) / n)
    y[e - n:e] = x[e - n:e] * (1 - t) + x[s - n:s] * t
    return np.concatenate([y, y[s:s + 4]]), s, e, q


def flute(vs, vc, rng):
    out = []
    for name, m in (('A3', 69), ('E4', 76), ('A4', 81), ('E5', 88)):
        x = note(os.path.join(vs, FLUTE % name), m, m, 24000, 2.4, 0.4, 0.02, (0.3, 1.3))
        out.append((m, 24000) + loop(even(x, 24000), 24000, 0.7, 0.55, 1.2)[:3])
    return out


def pan_flute(vs, vc, rng):
    """An ocarina is nearly a sine: the pan pipe's odd harmonics are bent into it, and the breath it needs (at the note, at
    its twelfth and wide, strongest as the note starts) is noise."""
    r, out = 24000, []
    for name, m in (('A3', 69), ('E4', 76), ('G#4', 80), ('C#5', 85)):
        x = note(os.path.join(vc, OCARINA % name), m, m, r, 2.2, 0.5, 0.012, (0.3, 1.3))
        x = even(x, r)
        x /= level(x, r, 0.1, 1.0) * np.sqrt(2)
        x = x - 0.22 * (4 * x ** 3 - 3 * x)
        f, t = 440 * 2 ** ((m - 69) / 12), np.arange(len(x)) / r
        z = rng.normal(0, 1, len(x))
        puff = 1 + 5 * np.exp(-t / 0.035)
        air = sum(g * b / np.std(b) for g, b in ((0.10, band(z, r, 0.8 * f, 1.25 * f)), (0.045, band(z, r, 2.6 * f, 3.4 * f)),
                                                 (0.035, band(z, r, 1500, 7000))))
        x = x + air * puff * np.minimum(1, t / 0.006)
        out.append((m, r) + loop(x, r, 0.6, 0.5, 1.0)[:3])
    return out


def accordion(vs, vc, rng):
    """Free reeds, as a harmonica's: two on the note, a little apart (the musette's beating), and one an octave down."""
    r, out = 32000, []
    for m, a, b in ((67, 'G3', 'G2'), (72, 'C4', 'C3'), (79, 'G4', 'G3'), (84, 'C5', 'C4')):
        x = note(os.path.join(vc, REED % a), m, m - 0.06, r, 1.9, 0.5, 0.006, (0.3, 1.0))
        y = note(os.path.join(vc, REED % a), m, m + 0.07, r, 1.9, 0.62, 0.006, (0.3, 1.0))
        z = note(os.path.join(vc, REED % b), m - 12, m - 12, r, 1.9, 0.5, 0.006, (0.3, 1.0))
        n = min(map(len, (x, y, z)))
        x = x[:n] + 0.9 * y[:n] + 0.55 * z[:n]
        x = sosfilt(butter(1, 6500, fs=r, output='sos'), sosfilt(butter(2, 180, 'high', fs=r, output='sos'), x))
        out.append((m, r) + loop(even(x, r), r, 0.45, 0.4, 0.9)[:3])
    return out


def pizzicato(vs, vc, rng):     # both takes of the violins together, a third player's worth between them
    r, out = 32000, []
    for m, a in ((66, 'F#3'), (72, 'C4'), (76, 'E4'), (83, 'B4')):
        y = np.zeros(int(1.0 * r))
        for k, g, at in ((1, 1.0, 0.0), (2, 0.9, 0.006), (1, 0.5, 0.013)):
            x = note(os.path.join(vs, PIZZ % (a, k)), m, m + (0.05 if g == 0.5 else 0), r, 0.9, 0, 0.002, (0.03, 0.25))
            i = int(at * r)
            n = min(len(x), len(y) - i)
            y[i:i + n] += g * x[:n]
        f = int(0.35 * r)
        y[-f:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(f) / f)
        out.append((m, r, y, 0, 0))
    return out


def horns(vs, vc, rng):
    """In unison: two trumpets, a tenor saxophone, a trombone (an octave down when the note is too high for it)."""
    r, out = 32000, []
    for m, t, b, bm, sx, sm in ((63, 'D#3', 'D#3', 63, 'E3', 64), (69, 'A#3', 'F3', 65, 'A#3', 70), (75, 'D4', 'D#3', 63, 'D4', 74),
                                (81, 'A4', 'F3', 65, 'G#4', 80)):
        tm = {'D#3': 63, 'A#3': 70, 'D4': 74, 'A4': 81}[t]
        low = m if m - bm < 6 else m - 12
        y = 0
        for p, near, to, g, at in ((os.path.join(vs, TRUMPET % t), tm, m, 1.0, 0.0), (os.path.join(vs, TRUMPET % t), tm, m + 0.09, 0.6, 0.011),
                                   (os.path.join(vc, SAX % sx), sm, m - 0.05, 0.75, 0.004), (os.path.join(vs, BONE % b), bm, low, 0.8, 0.007)):
            x = note(p, near, to, r, 2.0, 0.45, 0.012, (0.3, 1.0))
            i = int(at * r)
            x = np.concatenate([np.zeros(i), x])[:int(2.2 * r)]
            y = y + g * np.pad(x, (0, int(2.2 * r) - len(x)))
        y = np.tanh(0.35 * y) / 0.35                                 # (blown together, a little pressed)
        k = np.exp(-np.arange(len(y)) / (0.09 * r))
        y = y * (1 + 0.45 * k)                                       # (the attack stands out)
        out.append((m, r) + loop(even(y, r), r, 0.55, 0.4, 0.95)[:3])
    return out


def toy_bells(vs, vc, rng):     # a glockenspiel, an octave above the note played, as it is written
    r, out = 32000, []
    for m, a in ((79, 'medium_G4'), (84, 'medium_C5'), (91, 'medium_G5'), (96, 'loud_C6')):
        x = note(os.path.join(vc, GLOCK % a), m, m, r, 1.6, 0, 0.001, (0.1, 1.0))
        x = sosfilt(butter(2, 300, 'high', fs=r, output='sos'), x)[:int(1.5 * r)]
        f = int(0.7 * r)
        x[-f:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(f) / f)
        out.append((m - 12, r, x, 0, 0))
    return out


SETS = [('flute', 'Flute', flute), ('pan', 'Pan flute', pan_flute), ('accord', 'Accordion', accordion), ('pizz', 'Pizzicato', pizzicato),
        ('horns', 'Horns', horns), ('bells', 'Toy bells', toy_bells)]


def main():
    vs, vc = sys.argv[1:3]
    out = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, '../../app/src/main/assets/kits')
    h = ['/* SPDX-License-Identifier: GPL-3.0-only',
         ' * Generated by android/tools/kits/make_leads.py; do not edit. The built-in JV\'s recorded leads: each file\'s note and,',
         ' * where it is held, its loop (frames), in the order of samples.tsv from SNDK_LEADS. */',
         '#pragma once', '#include <stdint.h>', 'enum { ' + ', '.join('SL_' + k.upper() for k, _, _ in SETS) + ', SL_N };',
         'typedef struct { uint8_t note; uint32_t from, to; } snd_rec_t;', 'static const snd_rec_t SND_LEADS[SL_N][4] = {']
    total = 0
    for key, name, fn in SETS:
        rows = []
        for n, r, y, s, e in fn(vs, vc, np.random.default_rng(2612)):
            y = y / level(y, r, 0.02, 0.4 if e else 0.25)
            y = y * min(0.16, 0.92 / np.max(np.abs(y)))
            f = '%s_%d' % (key, n)
            wavfile.write(os.path.join(out, f + '.wav'), r, np.round(np.clip(y, -1, 1) * 32767).astype(np.int16))
            rows.append('{%d, %d, %d}' % (n, s, e))
            total += 2 * len(y)
            print('%s\t%s.wav\t%s %d\tlead\t%d\t%d' % (f, f, name, n, r, len(y)))
        h.append('    /* %s */ {%s},' % (name, ', '.join(rows)))
    h += ['};', '']
    if len(sys.argv) <= 3:
        open(os.path.join(HERE, '../../../app/snd_leads.h'), 'w', encoding='utf-8').write('\n'.join(h))
    else:
        open(os.path.join(out, 'snd_leads.h'), 'w', encoding='utf-8').write('\n'.join(h))
    print('%d bytes' % total, file=sys.stderr)


if __name__ == '__main__':
    main()
