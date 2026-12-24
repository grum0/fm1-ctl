#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""GEN-1's instrument profiles (0.5.7): instruments.tsv plus the CC maps it names (MIDI Guide CSVs in midiguide/,
CC BY-SA 4.0, and ours in own/, same columns plus `kind` (cc, pc, tempo) and `options`; `usage` app: only the app shows it, 0.26.0) ->
app/src/main/cpp/profile_data.h, read by the portable core (gen1_engine.c, eng_prof_*). Run after editing any of
them; commit the output. `--check` exits 1 if an output is stale. NRPN-only rows are left out.
0.6.6 / app 0.7.7: instruments.tsv's `inst` and `parts` lines are the one instrument list: the C table in
profile_data.h (eng_inst_*, read by the MPC plugin) and the app's InstrumentData.kt (INSTRUMENTS, DEFAULT_TARGET).
App 0.9.0: an `out` line makes an instrument a built-in one (a kit of app/snd.c, SND_* in snd.h) instead of MIDI out."""
import csv, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'app', 'src', 'main', 'cpp', 'profile_data.h')
OUT_KT = os.path.join(HERE, '..', '..', 'app', 'src', 'main', 'java', 'com', 'grum0', 'gen1', 'InstrumentData.kt')
GEN_H = os.path.join(HERE, '..', '..', '..', 'app', 'gen.h')
SND_H = os.path.join(HERE, '..', '..', '..', 'app', 'snd.h')
VOICES = {'drum': 'PV_DRUM', 'mono': 'PV_MONO', 'poly': 'PV_POLY'}
KINDS = {'cc': 'PK_CC', 'pc': 'PK_PC', 'tempo': 'PK_TEMPO'}


def die(msg):
    sys.exit('make_profiles.py: ' + msg)


def cstr(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def num(s, what):
    try:
        return int(s)
    except ValueError:
        die('%s: not a number: %r' % (what, s))


def load():
    insts, renames, rig, part_keys, outs, apps, app_keys = [], {}, [], None, {}, set(), None
    for n, line in enumerate(open(os.path.join(HERE, 'instruments.tsv'), encoding='utf-8'), 1):
        line = line.rstrip('\n')
        if not line.strip() or line.startswith('#'):
            continue
        f = line.split('\t')
        if f[0] == 'rename':
            renames[(f[1], num(f[2], 'line %d' % n))] = f[3]
            continue
        if f[0] == 'inst':
            if len(f) not in (4, 6):
                die('instruments.tsv line %d: inst key short device [name channel]' % n)
            rig.append(f[1:])
            continue
        if f[0] == 'parts':
            part_keys = f[1:]
            continue
        if f[0] == 'appparts':                   # (0.17.0)
            app_keys = f[1:]
            continue
        if f[0] == 'app':                        # (0.17.0)
            if len(f) != 2 or f[1] in apps:
                die('instruments.tsv line %d: app key, once per instrument' % n)
            apps.add(f[1])
            continue
        if f[0] == 'out':
            if len(f) != 3 or f[1] in outs:
                die('instruments.tsv line %d: out key kit, once per instrument' % n)
            outs[f[1]] = f[2]
            continue
        if len(f) != 8 or f[3] not in VOICES:
            die('instruments.tsv line %d: 8 columns, voices drum / mono / poly' % n)
        insts.append(f)
    out = []
    for key, name, chan, voices, parts, src, cut, drums in insts:
        ccs = []
        if src != '-':
            path = os.path.join(HERE, src)
            if not os.path.exists(path):
                die('%s: no file %s' % (key, src))
            for r in csv.DictReader(open(path, encoding='utf-8')):
                kind = (r.get('kind') or 'cc').strip() or 'cc'
                if kind not in KINDS:
                    die('%s: kind %r' % (src, kind))
                if kind == 'cc' and not (r.get('cc_msb') or '').strip():
                    continue                         # (NRPN-only parameters: not sent by GEN-1)
                cc = num(r['cc_msb'], src) if (r.get('cc_msb') or '').strip() else 0
                lo = num(r.get('cc_min_value') or '0', src)
                hi = num(r.get('cc_max_value') or '127', src)
                de = (r.get('cc_default_value') or '').strip()
                de = num(de, src) if de else -1
                nm = renames.get((key, cc), r['parameter_name'].strip()) if kind == 'cc' else r['parameter_name'].strip()
                app = int((r.get('usage') or '').strip() == 'app')   # (0.26.0: a control only the app shows)
                ccs.append((KINDS[kind], cc, lo, hi, de, app, nm, (r.get('section') or '').strip(), (r.get('options') or '').strip()))
        dr = []
        if drums != '-':
            for d in drums.split(','):
                nm, note = d.strip().rsplit(' ', 1)
                dr.append((nm, num(note, key)))
        out.append((key, name, num(chan, key), VOICES[voices], num(parts, key), src, -1 if cut == '-' else num(cut, key), ccs, dr))
    return out, instruments(out, rig, part_keys, outs, apps, app_keys)


def instruments(profs, rig, parts, outs, apps, app_parts):
    """The list (key, name, short name, device, channel, profile index or -1, output, app-only), each part's instrument
    index in a new setup, and (0.17.0) in the app's own new setups."""
    devs = open(GEN_H, encoding='utf-8').read().split('enum { DV_GENERIC', 1)[1].split('GEN_NDEV', 1)[0]
    devs = ['DV_GENERIC'] + [d.strip() for d in devs.split(',') if d.strip()]
    kits = open(SND_H, encoding='utf-8').read().split('enum { SND_MIDI', 1)[1].split('SND_NKIT', 1)[0]
    kits = ['SND_MIDI'] + [k.strip() for k in kits.split(',') if k.strip()]
    for k, kit in outs.items():
        if kit not in kits:
            die('out %s: kit %s is not in snd.h' % (k, kit))
        if k not in [f[0] for f in rig]:
            die('out %s: not in the instrument list (an inst line)' % k)
    for k in apps:
        if k not in [f[0] for f in rig]:
            die('app %s: not in the instrument list (an inst line)' % k)
    by = {p[0]: i for i, p in enumerate(profs)}
    out, keys = [], []
    for f in rig:
        key, short, dev = f[0], f[1], f[2]
        if key in keys:
            die('inst %s twice' % key)
        if dev not in devs:
            die('inst %s: device %s is not in gen.h' % (key, dev))
        if not 0 < len(short) <= 12 or not short.isascii():
            die('inst %s: short name %r: 1-12 plain characters (the plugin page)' % (key, short))
        if key in by:
            if len(f) != 3:
                die('inst %s has a profile row: its name and channel come from there' % key)
            name, chan, prof = profs[by[key]][1], profs[by[key]][2], by[key]
        else:
            if len(f) != 5:
                die('inst %s has no profile row: give its name and channel' % key)
            name, chan, prof = f[3], num(f[4], key), -1
        if not 1 <= chan <= 16:
            die('inst %s: channel %d' % (key, chan))
        keys.append(key)
        out.append((key, name, short, dev, chan, prof, outs.get(key, 'SND_MIDI'), 1 if key in apps else 0))
    for p in profs:
        if p[0] not in keys:
            die('profile %s is not in the instrument list (an inst line)' % p[0])
    if parts is None or len(parts) != 7 or any(k not in keys or k in apps for k in parts):
        die('parts: seven instrument keys, one per part (none app-only: the plugin reads it)')
    if app_parts is None or len(app_parts) != 7 or any(k not in keys for k in app_parts):
        die('appparts: seven instrument keys, one per part')
    return out, [keys.index(k) for k in parts], [keys.index(k) for k in app_parts]


def render_kt(rig):
    insts, parts, app_parts = rig
    o = ['// Generated by tools/profiles/make_profiles.py from instruments.tsv: do not edit; run the script.',
         'package com.grum0.gen1', '',
         '/** The instruments on the MIDI splitter (0.7.7: the one list, shared with the core and the MPC plugin). Channels',
         ' *  and choices are saved by key, so the list can grow: new ones at the end, never reordered. */',
         'val INSTRUMENTS = listOf(']
    for key, name, short, dev, chan, prof, kit, app in insts:
        o.append('    Instrument("%s", "%s", F.%s, %d%s),' % (key, name.replace('\\', '\\\\').replace('"', '\\"').replace('$', '\\$'), dev, chan,
                                                       '' if kit == 'SND_MIDI' else ', F.' + kit))
    o += [')', '',
          '/** Each part\'s instrument in a new setup (drums, chords, arp, bass, lead, kick, Marble): the firmware\'s own pairing. */',
          'val DEFAULT_TARGET = listOf(%s)' % ', '.join(str(i) for i in parts), '',
          '/** 0.17.0: the app\'s own new setups: every part on its built-in instrument. */',
          'val NEW_SETUP_TARGET = listOf(%s)' % ', '.join(str(i) for i in app_parts), '']
    return '\n'.join(o)


def render(profs, rig):
    o = ['/* Generated by android/tools/profiles/make_profiles.py from instruments.tsv and the CC maps it names',
         ' * (midiguide/: MIDI Guide, https://midi.guide, CC BY-SA 4.0; own/: ours). Do not edit; run the script. */',
         '#ifndef PROFILE_DATA_H', '#define PROFILE_DATA_H', '',
         'static const prof_cc_t PROF_CC[] = {']
    cc0, dr0, rows = 0, 0, []
    for key, name, chan, voices, parts, src, cut, ccs, dr in profs:
        for kind, cc, lo, hi, de, app, nm, sec, opts in ccs:
            o.append('    {%s, %s, %s, %s, %d, %d, %d, %d, %d},' % (cstr(nm), cstr(sec), cstr(opts), kind, cc, lo, hi, de, app))
        rows.append((key, name, chan, voices, parts, src, cut, cc0, len(ccs), dr0, len(dr)))
        cc0 += len(ccs)
        dr0 += len(dr)
    if cc0 == 0:
        o.append('    {"", "", "", PK_CC, 0, 0, 0, 0, 0},')
    o += ['};', 'static const prof_drum_t PROF_DRUM[] = {']
    for p in profs:
        for nm, note in p[8]:
            o.append('    {%s, %d},' % (cstr(nm), note))
    o += ['};', 'static const prof_t PROF[] = {']
    for key, name, chan, voices, parts, src, cut, c0, nc, d0, nd in rows:
        o.append('    {%s, %s, %s, %d, %s, %d, %d, %d, %d, %d, %d},' % (cstr(key), cstr(name), cstr(src), chan, voices, parts, cut, c0, nc, d0, nd))
    o += ['};', '#define PROF_N %d' % len(rows), '']
    insts, parts, app_parts = rig
    o += ['/* The instrument list: key, name, short name (the plugin page), device, default channel, profile (-1 none),',
          ' * output (SND_MIDI, or a built-in kit), only the app\'s (0.17.0: the MPC plugin leaves it out). */',
          'static const inst_t INST_DATA[] = {']
    for key, name, short, dev, chan, prof, kit, app in insts:
        o.append('    {%s, %s, %s, %s, %d, %d, %s, %d},' % (cstr(key), cstr(name), cstr(short), dev, chan, prof, kit, app))
    o += ['};', '#define INST_N %d' % len(insts), '#define INST_N_PLUGIN %d' % sum(1 for i in insts if not i[7]),
          '/* Each part\'s instrument in a new setup, in the engine\'s part order (an index into INST_DATA). */',
          'static const uint8_t INST_PART_DEFAULT[] = {%s};' % ', '.join(str(i) for i in parts), '', '#endif', '']
    return '\n'.join(o)


def main():
    profs, rig = load()
    outs = [(OUT, render(profs, rig)), (OUT_KT, render_kt(rig))]
    if '--check' in sys.argv:
        stale = [os.path.basename(p) for p, t in outs if not os.path.exists(p) or open(p, encoding='utf-8').read() != t]
        if stale:
            print('%s out of date: run tools/profiles/make_profiles.py' % ', '.join(stale))
            sys.exit(1)
        print('profiles: profile_data.h and InstrumentData.kt up to date (%d instruments)' % len(rig[0]))
        return
    for p, t in outs:
        open(p, 'w', encoding='utf-8').write(t)
        print('profiles: wrote %s' % os.path.relpath(p))


main()
