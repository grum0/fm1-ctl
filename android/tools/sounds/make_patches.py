#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The built-in instruments' sounds, the kit and break, the Flair and the effects of each style (app 0.26.0): patches.tsv ->
app/src/main/cpp/patch_data.h, read by the portable core (gen1_engine.c: eng_style_sound, eng_style_flair, eng_style_fx).
Run after editing patches.tsv or a built-in instrument's profile (profiles/own/gen1*.csv: a knob a sound leaves out is at
its default there); commit the output. `--check` exits 1 if it is stale. Every style of app/gen.h needs a row, every sound
must be known, every value 0-127.

Loudness: `build/snd_test trims | python3 make_patches.py --trims` (from android/host-test) measures each sound on the lines
of its styles and rewrites its `trim=`, so that the sounds of a kit play about as loud as its starting one; then run this
again without it, and again until nothing moves. Then the leads against the band, the same way: `build/snd_test leads |
python3 make_patches.py --leads` (0.31.0)."""
import csv, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..', '..')
HC = os.path.join(HERE, '..', '..', 'app', 'src', 'main', 'cpp', 'patch_data.h')
OWN = os.path.join(HERE, '..', 'profiles', 'own')

TH = lambda *names: {n: v for n, v in zip(names, (20, 64, 110))}          # a three-way switch's middles
ONOFF = {'off': 0, 'on': 127}
# each kit: its profile, and the knobs by name (controller, the words it takes, "c" for a pitch in cents)
KITS = {
    'lead': ('gen1lead', {
        'glide': 5, 'attack': 16, 'decay': 17, 'lforate': 24, 'egint': 25, 'lfoint': 26, 'drive': 28,
        'v2pitch': (35, 'c'), 'v1shape': 36, 'v2shape': 37, 'v1level': 39, 'v2level': 40, 'res': 44,
        'v2oct': (49, {'16': 16, '8': 48, '4': 80, '2': 112}), 'v1wave': (50, TH('sq', 'tri', 'saw')),
        'v2wave': (51, TH('noise', 'tri', 'saw')), 'lfotgt': (56, TH('cut', 'shape', 'pitch')),
        'lfowave': (58, TH('sq', 'tri', 'saw')), 'lfomode': (59, TH('one', 'slow', 'fast')),
        'sync': (60, TH('ring', 'off', 'sync')), 'egtype': (61, TH('gate', 'agd', 'ad')),
        'egtgt': (62, TH('cut', 'p2', 'pitch')), 'cutoff': 74, 'v3wave': (76, TH('sq', 'tri', 'saw')),
        'v3oct': (77, {'-3': 10, '-2': 32, '-1': 53, '0': 74, '1': 96, '2': 117}), 'v3pitch': (78, 'c'), 'v3level': 79,
        'poles': (80, {'2': 0, '4': 127}), 'ktrack': 81, 'glideall': (82, ONOFF), 'trim': 83}),
    'hades': ('gen1hades', {
        'depth': 2, 'glide': 5, 'env': 12, 'drive': 17, 'sub': 18, 'wave': 70, 'res': 71, 'rel': 72, 'attack': 73,
        'cutoff': 74, 'decay': 75, 'fold': 76, 'detune': 77, 'trim': 83}),
    'bass': ('gen1bass', {
        'env': 12, 'accent': 16, 'drive': 17, 'wave': 70, 'res': 71, 'cutoff': 74, 'decay': 75, 'trim': 83}),
    'kick': ('gen1kick', {
        'tune': 100, 'pitch': 101, 'decay': 102, 'harm': 103, 'pulse': 104, 'noise': 105, 'attack': 106, 'trim': 83}),
}
SKIP = {7, 117, 43, 1}           # Volume is the player's; the core's own moves of a filter (the lead's 43, the Hades' 1)
FX = {'size': None, 'room': None, 'time': ['16', '8t', '8', '8d', '4t', '4', '4d', '2'], 'fb': None, 'echo': None}
STYLE_COLS = ['lead', 'hades', 'bass', 'kick', 'kit', 'break', 'flair', 'fx', 'leadlev']
NFLAIR = 6                       # drums, chords, arp, bass, lead, kick (gen.h's part order; Marble's is its Chance)


def die(msg):
    sys.exit('make_patches.py: ' + msg)


def enum_styles():
    h = open(os.path.join(ROOT, 'app', 'gen.h'), encoding='utf-8').read()
    body = h[h.index('enum { GS_'):]
    return re.findall(r'GS_[A-Z0-9_]+', body[:body.index('GEN_NSTYLES')])


def cents(txt, where):
    m = re.fullmatch(r'(-?\d+)c', txt)
    if not m or abs(int(m.group(1))) > 1200:
        die('%s: a pitch in cents (5c, -12c) expected: %s' % (where, txt))
    c = int(m.group(1)) / 1200.0
    return max(0, min(127, round(64 + 64 * (abs(c) ** (1 / 3)) * (1 if c >= 0 else -1))))


def value(spec, txt, where):
    words = spec[1] if isinstance(spec, tuple) else None
    if words == 'c' and txt.endswith('c'):
        return cents(txt, where)
    if isinstance(words, dict):
        if txt not in words:
            die('%s: one of %s expected: %s' % (where, ' '.join(words), txt))
        return words[txt]
    if not txt.isdigit() or int(txt) > 127:
        die('%s: 0-127 expected: %s' % (where, txt))
    return int(txt)


def defaults(prof):
    out = {}
    for r in csv.DictReader(open(os.path.join(OWN, prof + '.csv'), encoding='utf-8')):
        if (r.get('kind') or 'cc') == 'cc' and r['cc_msb']:
            out[int(r['cc_msb'])] = int(r['cc_default_value'])
    return out


def jv_programs():               # the built-in JV's, by name, and which styles its hints already give a lead
    rows = list(csv.DictReader(open(os.path.join(OWN, 'gen1jv.csv'), encoding='utf-8')))
    progs = next(r for r in rows if r['kind'] == 'pc')['options'].split('|')
    hints = [l.split('\t') for l in open(os.path.join(HERE, '..', 'jv1010', 'hints.tsv'), encoding='utf-8') if l.startswith('GS_')]
    return progs, {f[0] for f in hints if f[4] != '-'}


def set_trims():
    want = {}
    for line in sys.stdin:
        m = re.match(r'trim (\w+) (\d+) (\d+) ', line)
        if m:
            want[m.group(1), int(m.group(2))] = max(0, min(127, int(m.group(3))))
    p = os.path.join(HERE, 'patches.tsv')
    out, n, moved = [], {}, 0
    for line in open(p, encoding='utf-8').read().split('\n'):
        f = line.split('\t')
        if f[0] == 'sound':
            i = n.get(f[1], 0)
            n[f[1]] = i + 1
            t = want[f[1], i]
            knobs = f[3].split() if len(f) == 4 else []
            old = next((int(x[5:]) for x in knobs if x.startswith('trim=')), 64)
            if abs(old - t) > 1:                 # (0.4 dB: leave it)
                moved += 1
                knobs = [x for x in knobs if not x.startswith('trim=')] + ['trim=%d' % t]
                line = '\t'.join(f[:3] + [' '.join(knobs)])
        out.append(line)
    open(p, 'w', encoding='utf-8').write('\n'.join(out))
    print('patches: %d trims moved' % moved)


def set_leads():
    want = {}
    for line in sys.stdin:
        m = re.match(r'lead (\d+) (-?[\d.]+) ', line)
        if m:
            want[int(m.group(1))] = float(m.group(2))
    p = os.path.join(HERE, 'patches.tsv')
    styles, out, moved = enum_styles(), [], 0
    for line in open(p, encoding='utf-8').read().split('\n'):
        f = line.split('\t')
        if f[0] in styles:
            v = want[styles.index(f[0])]
            if abs(v - float(f[-1])) > 0.5:      # (half a dB: leave it)
                moved += 1
                line = '\t'.join(f[:-1] + ['%g' % v])
        out.append(line)
    open(p, 'w', encoding='utf-8').write('\n'.join(out))
    print('patches: %d leads moved' % moved)


def main():
    if '--trims' in sys.argv[1:]:
        return set_trims()
    if '--leads' in sys.argv[1:]:
        return set_leads()
    styles = enum_styles()
    kits = {}
    for kit, (prof, knobs) in KITS.items():
        d = defaults(prof)
        ccs = {(v[0] if isinstance(v, tuple) else v): k for k, v in knobs.items()}
        if set(d) - SKIP != set(ccs):
            die('%s.csv and the knobs here differ: %s' % (prof, sorted((set(d) - SKIP) ^ set(ccs))))
        kits[kit] = dict(order=sorted(ccs), default=d, knobs=knobs, names=[], rows=[])
    fx_names, fx_rows, rows, levs, jvlead = [], [], {}, {}, {}
    progs, hinted = jv_programs()
    for n, line in enumerate(open(os.path.join(HERE, 'patches.tsv'), encoding='utf-8'), 1):
        line = line.rstrip('\n')
        if not line.strip() or line.startswith('#'):
            continue
        f = line.split('\t')
        where = 'patches.tsv line %d' % n
        if f[0] == 'sound':
            if len(f) not in (3, 4) or f[1] not in kits or f[2] in kits[f[1]]['names']:
                die(where + ': sound, a kit, a new name, knobs expected')
            k = kits[f[1]]
            v = {cc: k['default'][cc] for cc in k['order']}
            seen = set()
            for part in (f[3].split() if len(f) == 4 else []):
                name, _, txt = part.partition('=')
                if name not in k['knobs'] or name in seen:
                    die('%s: an unknown or repeated knob: %s' % (where, name))
                seen.add(name)
                spec = k['knobs'][name]
                v[spec[0] if isinstance(spec, tuple) else spec] = value(spec, txt, where)
            k['names'].append(f[2])
            k['rows'].append([v[cc] for cc in k['order']])
        elif f[0] == 'jvlead':
            if len(f) != 3 or f[1] not in styles or f[1] in jvlead or f[1] in hinted or f[2] not in progs:
                die(where + ': jvlead, a style (once, without a lead in jv1010/hints.tsv), a program of gen1jv.csv expected')
            jvlead[f[1]] = progs.index(f[2]) + 1
        elif f[0] == 'fx':
            v = dict(p.partition('=')[::2] for p in f[2].split())
            if len(f) != 3 or set(v) != set(FX) or f[1] in fx_names:
                die('%s: fx, a new name, %s expected' % (where, ' '.join(FX)))
            fx_names.append(f[1])
            fx_rows.append([FX[c].index(v[c]) if FX[c] else value(None, v[c], where) for c in FX])
        else:
            if f[0] not in styles or f[0] in rows or len(f) != 1 + len(STYLE_COLS):
                die('%s: a style of app/gen.h (once) and %d columns expected' % (where, len(STYLE_COLS)))
            r = dict(zip(STYLE_COLS, f[1:]))
            for kit in KITS:
                if r[kit] not in kits[kit]['names']:
                    die('%s: no %s sound called %s' % (where, kit, r[kit]))
            fl = [int(x) for x in r['flair'].split(',')]
            if len(fl) != NFLAIR or min(fl) < 0 or max(fl) > 127:
                die('%s: %d Flairs of 0-127 expected' % (where, NFLAIR))
            if r['fx'] not in fx_names or not 1 <= int(r['kit']) <= 9 or not 1 <= int(r['break']) <= 12:
                die(where + ': an unknown fx, kit or break')
            rows[f[0]] = [kits[k]['names'].index(r[k]) for k in KITS] + [int(r['kit']) - 1, int(r['break']) - 1] + fl + \
                [fx_names.index(r['fx'])]
            if not -12 <= float(r['leadlev']) <= 0:
                die(where + ": the lead's level is -12 to 0 dB")
            levs[f[0]] = round(float(r['leadlev']) * 32 / 6.0206)      # (steps of SND_TRIM)
    missing = [s for s in styles if s not in rows]
    if missing:
        die('no row for ' + ', '.join(missing))
    for kit in KITS:
        unused = [x for i, x in enumerate(kits[kit]['names']) if all(r[list(KITS).index(kit)] != i for r in rows.values())]
        if unused:
            die('%s sounds no style uses: %s' % (kit, ', '.join(unused)))
    h = ['/* SPDX-License-Identifier: GPL-3.0-only',
         ' * Generated by android/tools/sounds/make_patches.py from patches.tsv; do not edit.',
         ' * The built-in instruments\' sounds for each style: every knob but the volume, by controller; the sampler\'s kit',
         ' * and break, the Flair of six parts, the room and echo, the lead\'s level and its program on the built-in JV. */',
         '#pragma once', '#include "gen.h"', '',
         '_Static_assert(GEN_NSTYLES == %d, "patch_data.h: run make_patches.py");' % len(styles)]
    for kit in KITS:
        k = kits[kit]
        up = kit.upper()
        h += ['#define PATCH_%s_N %d' % (up, len(k['order'])),
              'static const uint8_t PATCH_%s_CC[PATCH_%s_N] = {%s};' % (up, up, ', '.join(map(str, k['order']))),
              'static const uint8_t PATCH_%s[%d][PATCH_%s_N] = {' % (up, len(k['rows']), up)]
        h += ['    /* %s */ {%s},' % (n, ', '.join(map(str, r))) for n, r in zip(k['names'], k['rows'])]
        h += ['};']
    h += ['/* the room\'s size and return, the echo\'s time (SND_DT_*), feedback and return */',
          'static const uint8_t PATCH_FX[%d][%d] = {' % (len(fx_rows), len(FX))]
    h += ['    /* %s */ {%s},' % (n, ', '.join(map(str, r))) for n, r in zip(fx_names, fx_rows)]
    h += ['};', '/* per style: the lead\'s, the Hades\', the bass\'s and the kick\'s sound; the kit and break; Flair of drums, chords,',
          ' * arp, bass, lead, kick; the effects */',
          'enum { PS_LEAD, PS_HADES, PS_BASS, PS_KICK, PS_KIT, PS_BREAK, PS_FLAIR, PS_FX = PS_FLAIR + %d, PS_N };' % NFLAIR,
          'static const uint8_t PATCH_STYLE[GEN_NSTYLES][PS_N] = {']
    h += ['    /* %s */ {%s},' % (s[3:], ', '.join(map(str, rows[s]))) for s in styles]
    h += ['};', '/* per style: the lead\'s level under its sound\'s own, in steps of SND_TRIM */',
          'static const int8_t PATCH_LEAD_LEV[GEN_NSTYLES] = {']
    h += ['    /* %s */ %d,' % (s[3:], levs[s]) for s in styles]
    h += ['};', '/* per style: the built-in JV\'s program for the lead, from 1, where JV_HINT names no part (0: none here either) */',
          'static const uint8_t PATCH_JV_LEAD[GEN_NSTYLES] = {']
    h += ['    [%s] = %d, /* %s */' % (s, jvlead[s], progs[jvlead[s] - 1]) for s in styles if s in jvlead]
    h += ['};', '']
    data = '\n'.join(h).encode('utf-8')
    old = open(HC, 'rb').read() if os.path.exists(HC) else None
    if old != data:
        if '--check' in sys.argv[1:]:
            print('patch_data.h is out of date: run tools/sounds/make_patches.py')
            sys.exit(1)
        open(HC, 'wb').write(data)
    print('patches: patch_data.h %s (%s, %d styles)' % ('up to date' if old == data else 'written',
          ', '.join('%d %s' % (len(kits[k]['rows']), k) for k in KITS), len(styles)))


if __name__ == '__main__':
    main()
