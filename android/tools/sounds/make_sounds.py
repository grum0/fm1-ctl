#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Suggested sounds per style (round 54): sounds.tsv (the style guide's "Sounds per part" tab: an instrument and a
sound for each style's drums, bass and melodic kick, chords, lead, and arp / Marble, plus a note) ->
app/src/main/cpp/sound_data.h, the table the portable core hands out (eng_sound_hint), so the app and the MPC plugin
show the same text. Run after editing sounds.tsv; commit the output. `--check` exits 1 if it is stale. Styles are
matched to app/gen.h's style enum by name; a style without a row, or a row without six columns, is refused.
App 0.13.0: also, for the chords, lead and arp / Marble, the Volca FM program a cell names ("Volca FM: ... (#n ...)",
the first #n; 0 none), which the built-in FM takes when its program follows the style (eng_style_prog).
App 0.17.0, "Instruments follow the style": each part's built-in instrument (SOUND_INST, eng_style_inst): the
stand-in for the unit its column names first (the drums', the bass's but the MBase, which is the kick's; the chords',
the lead's; the arp / Marble column's for both, or as it marks them "(arp)" / "(Marble)", the part whose own
built-in it is first), each stand-in once a style
(the Volca FM's and the JV's second parts for a second part), then the parts the guide leaves open, says Off for, or
whose stand-ins were taken, on their built-in defaults (instruments.tsv appparts) or, if taken, the next free one."""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..', '..')
HC = os.path.join(HERE, '..', '..', 'app', 'src', 'main', 'cpp', 'sound_data.h')
INSTS = os.path.join(HERE, '..', 'profiles', 'instruments.tsv')
COLS = ['drums', 'bass and melodic kick', 'chords', 'lead', 'arp / Marble', 'note']
MAX_LEN = 160          # what the plugin's page and the app's line are laid out for


def enum_styles():
    h = open(os.path.join(ROOT, 'app', 'gen.h'), encoding='utf-8').read()
    body = h[h.index('enum { GS_'):]
    body = body[:body.index('GEN_NSTYLES')]
    return re.findall(r'GS_[A-Z0-9_]+', body)


def c_str(x):
    return '"' + x.replace('\\', '\\\\').replace('"', '\\"') + '"'


def fm_prog(cell):
    """The Volca FM program a cell names: the first #n after "Volca FM" (1-32), else 0."""
    i = cell.find('Volca FM')
    m = re.search(r'#(\d+)', cell[i:]) if i >= 0 else None
    n = int(m.group(1)) if m else 0
    if not 0 <= n <= 32:
        sys.exit('sounds.tsv: a Volca FM program out of 1-32: ' + cell)
    return n


# (0.17.0) the units the guide names, as they start a cell's phrases, and their built-in stand-ins (the second for
# a second part); each part's order of built-ins when the guide leaves it open (its default first)
UNITS = [('Tanzbär', ['gen1drums']), ('ST-224', ['gen1kits']), ('MB-33', ['gen1bass']), ('Hades', ['gen1hades']),
         ('MBase', ['gen1kick']), ('Monologue', ['gen1lead']), ('Volca FM', ['gen1fm', 'gen1fm2']),
         ('JV 1', ['gen1jv', 'gen1jvb']), ('JV 2', ['gen1jvb', 'gen1jv'])]
PARTS = ['drums', 'chords', 'arp', 'bass', 'lead', 'kick', 'Marble']      # (gen.h GP_*)
FALLBACK = {'drums': ['gen1kits'], 'chords': ['gen1jvb', 'gen1fm', 'gen1fm2'], 'arp': ['gen1fm2', 'gen1jvb', 'gen1jv'],
            'bass': ['gen1hades'], 'lead': ['gen1fm2', 'gen1fm'], 'kick': [], 'Marble': ['gen1jv', 'gen1fm2', 'gen1fm']}


def inst_list():
    """instruments.tsv's inst keys in order (the list's indices) and the appparts defaults."""
    keys, defaults = [], None
    for line in open(INSTS, encoding='utf-8'):
        f = line.rstrip('\n').split('\t')
        if f[0] == 'inst':
            keys.append(f[1])
        elif f[0] == 'appparts':
            defaults = f[1:]
    if not defaults or len(defaults) != len(PARTS):
        sys.exit('instruments.tsv: no appparts line')
    return keys, defaults


def units(cell):
    """The units a cell names, in order: (unit, the phrase it starts)."""
    found = []
    for name, _ in UNITS:
        for m in re.finditer(re.escape(name), cell):
            found.append((m.start(), name))
    found.sort()
    out = []
    for i, (pos, name) in enumerate(found):
        end = found[i + 1][0] if i + 1 < len(found) else len(cell)
        out.append((name, cell[pos:end]))
    return out


def style_insts(row, keys, defaults):
    """Each part's built-in instrument key for a style's row (drums, bass and kick, chords, lead, arp / Marble)."""
    stand = dict(UNITS)
    want = [None] * len(PARTS)
    first = lambda cell, skip=(): next((u for u, _ in units(cell) if u not in skip), None)
    want[0] = first(row[0], ('MB-33', 'Hades', 'MBase', 'Monologue', 'Volca FM', 'JV 1', 'JV 2'))
    want[3] = first(row[1], ('MBase',))
    want[5] = 'MBase' if any(u == 'MBase' for u, _ in units(row[1])) else None
    want[1] = first(row[2]) if not row[2].startswith('Off') else None
    want[4] = first(row[3]) if not row[3].startswith('Off') else None
    if not row[4].startswith('Off'):
        marked = {('arp' if '(arp)' in ph else 'Marble'): u for u, ph in units(row[4]) if '(arp)' in ph or '(Marble)' in ph}
        want[2] = marked.get('arp', first(row[4]) if not marked else None)
        want[6] = marked.get('Marble', first(row[4]) if not marked else None)
    taken, got = set(), [None] * len(PARTS)
    pair = [6, 2] if want[6] and stand.get(want[6], [None])[0] == defaults[6] else [2, 6]
    for p in [0, 1, 3, 4, 5] + pair:             # (the parts the guide names a unit for: its own columns first, in
        u = want[p]                              #  the part order, then the arp / Marble column's, the part whose
        for k in stand.get(u, []):               #  own instrument it names first)
            if k not in taken:
                got[p] = k
                taken.add(k)
                break
    for p in range(len(PARTS)):                  # (then the rest: their default, else the next free one)
        if got[p] is None:
            for k in [defaults[p]] + FALLBACK[PARTS[p]]:
                if k not in taken:
                    got[p] = k
                    taken.add(k)
                    break
        if got[p] is None or got[p] not in keys:
            sys.exit('sounds: no built-in instrument left for the %s (%s)' % (PARTS[p], row))
    return [keys.index(k) for k in got], got


def main():
    check = '--check' in sys.argv[1:]
    styles = enum_styles()
    rows = {}
    for n, line in enumerate(open(os.path.join(HERE, 'sounds.tsv'), encoding='utf-8'), 1):
        line = line.rstrip('\n')
        if not line.strip() or line.startswith('#'):
            continue
        cells = [c.strip() for c in line.split('\t') if not c.startswith('#')]
        if len(cells) != 1 + len(COLS) or cells[0] not in styles or cells[0] in rows:
            sys.exit(f'sounds.tsv line {n}: a style of app/gen.h (once) and {len(COLS)} columns expected')
        for c in cells[1:]:
            if not c or len(c) > MAX_LEN or any(ord(ch) < 32 or ord(ch) > 0xFFFF for ch in c):   # (JNI's UTF-8)
                sys.exit(f'sounds.tsv line {n}: an empty, too long (over {MAX_LEN}) or unprintable cell')
        rows[cells[0]] = ['' if c == '-' else c for c in cells[1:]]
    missing = [s for s in styles if s not in rows]
    if missing:
        sys.exit('sounds.tsv: no row for ' + ', '.join(missing))
    h = ['/* SPDX-License-Identifier: GPL-3.0-only',
         ' * Generated by android/tools/sounds/make_sounds.py from sounds.tsv; do not edit.',
         ' * A suggested instrument and sound for each style\'s parts (the style guide\'s "Sounds per part"): text to',
         ' * show, never sent. UTF-8. */',
         '#pragma once',
         '#include "gen.h"',
         '',
         '#define SOUND_NSTYLES %d' % len(styles),
         '_Static_assert(SOUND_NSTYLES == GEN_NSTYLES, "sound_data.h: run make_sounds.py");',
         '/* per style, in the style enum\'s order: ' + ', '.join(COLS) + ' ("" = none) */',
         'static const char *const SOUND_HINT[SOUND_NSTYLES][%d] = {' % len(COLS)]
    for s_ in styles:
        h.append('    /* %s */ {%s},' % (s_[3:], ', '.join(c_str(x) for x in rows[s_])))
    h += ['};', '',
          '/* (0.13.0) the Volca FM program (1-32, the GEN-1 Styles bank) each style names for its chords, lead and',
          ' * arp / Marble; 0 none */',
          'static const uint8_t SOUND_FMPROG[SOUND_NSTYLES][3] = {']
    for s_ in styles:
        h.append('    /* %s */ {%s},' % (s_[3:], ', '.join(str(fm_prog(rows[s_][c])) for c in (2, 3, 4))))
    keys, defaults = inst_list()
    h += ['};', '',
          '/* (0.17.0) each part\'s built-in instrument when instruments follow the style (an index into the instrument',
          ' * list, instruments.tsv), in the part order: drums, chords, arp, bass, lead, kick, Marble */',
          '#define SOUND_NINST %d' % len(keys),
          'static const uint8_t SOUND_INST[SOUND_NSTYLES][7] = {']
    for s_ in styles:
        idx, got = style_insts(rows[s_], keys, defaults)
        h.append('    /* %s */ {%s},   /* %s */' % (s_[3:], ', '.join(str(i) for i in idx), ' '.join(got)))
    h += ['};', '']
    data = '\n'.join(h).encode('utf-8')
    old = open(HC, 'rb').read() if os.path.exists(HC) else None
    if old != data:
        if check:
            print('sound_data.h is out of date: run tools/sounds/make_sounds.py')
            sys.exit(1)
        open(HC, 'wb').write(data)
    print('sounds: sound_data.h %s (%d styles)' % ('up to date' if old == data else 'written', len(styles)))


if __name__ == '__main__':
    main()
