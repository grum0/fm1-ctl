#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The GEN-1 Styles bank for the Korg Volca FM (32 DX7 voices, one or more styles each; claude/gen1-synth-presets.md in
the project), and the same voices for the app's built-in FM (app 0.13.0: app/snd.c's SND_FM kit plays them by program
change 0-31, as the Volca does). Writes gen1_styles_volcafm.syx (a DX7 32-voice bulk dump, the file Grumo loaded into
his Volca on 2026-11-22: the voice table below is that file's builder, unchanged) and app/snd_fm.h (the 32 packed
voices for C). App 0.14.0: also JV, the FM voices the built-in JV's keyboards play (its Rhodes, Wurly, vibes and piano,
and two of the bank's: the clav and the harp), written into snd_fm.h as SNDFM_JV. Run after editing the table; commit the outputs. `--check` exits 1 if either is stale.

Voices are made with op() and voice(); ops are listed OP1..OP6 and stored OP6 first, as in the DX7's bulk format."""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..', '..')
SYX = os.path.join(HERE, 'gen1_styles_volcafm.syx')
HDR = os.path.join(ROOT, 'app', 'snd_fm.h')

def op(ratio=1, fine=0, det=7, ol=99, r=(99, 50, 35, 60), l=(99, 70, 0, 0), kvs=2, rs=2,
       bp=39, ld=0, rd=0, lc=0, rc=0, ams=0):
    return dict(ratio=ratio, fine=fine, det=det, ol=ol, r=r, l=l, kvs=kvs, rs=rs, bp=bp, ld=ld, rd=rd,
                lc=lc, rc=rc, ams=ams)

OFF = op(ol=0)
EP_C = dict(r=(96, 30, 25, 67), l=(99, 80, 0, 0))             # e-piano carrier
BRASS_C = dict(r=(72, 76, 99, 71), l=(99, 88, 96, 0))         # brass carrier
BRASS_M = dict(r=(62, 51, 29, 71), l=(82, 95, 96, 0))         # brass modulator
ORG = dict(r=(99, 80, 22, 90), l=(99, 99, 97, 0))
PLUCK = dict(r=(99, 45, 30, 60), l=(99, 40, 0, 0))
BELL = dict(r=(99, 30, 22, 38), l=(99, 55, 0, 0))
STAB = dict(r=(99, 60, 40, 70), l=(99, 50, 0, 0))

def voice(name, alg, ops, fb=0, lfo=None, peg=None, transpose=24, oks=1):
    ops = list(ops) + [OFF] * (6 - len(ops))
    return dict(name=name, alg=alg, ops=ops, fb=fb, transpose=transpose, oks=oks,
                lfo=lfo or dict(speed=35, delay=0, pmd=0, amd=0, sync=0, wave=0, pms=0),
                peg=peg or dict(r=(99, 99, 99, 99), l=(50, 50, 50, 50)))

def lfo(speed, pmd=0, amd=0, delay=0, wave=0, pms=0, sync=0):
    return dict(speed=speed, delay=delay, pmd=pmd, amd=amd, sync=sync, wave=wave, pms=pms)

# Each entry: (slot name, [styles and part], cheatsheet sound, voice). ops listed OP1..OP6.
FM = [
 ("Dilla EP", "Dilla lead; Broken beat lead; Boogie arp; Jazz-funk chords", "mellow FM piano",
  voice("Dilla EP", 5, [op(1, ol=99, **EP_C, kvs=2), op(14, ol=58, r=(95, 50, 35, 78), l=(99, 0, 0, 0), kvs=6),
                        op(1, det=6, ol=97, **EP_C, kvs=2), op(1, ol=70, r=(95, 30, 25, 67), l=(99, 70, 0, 0), kvs=5),
                        op(1, det=8, ol=88, r=(95, 25, 25, 67), l=(99, 75, 0, 0), kvs=2), op(1, ol=55, r=(95, 25, 25, 67), l=(99, 70, 0, 0), kvs=4)],
        fb=4, lfo=lfo(34, amd=4, pms=1))),
 ("NJS EP", "New jack swing chords; Montreal bounce chords; Neptunes Synth-funk chords", "bright FM piano stabs",
  voice("NJS EP", 5, [op(1, ol=99, r=(98, 40, 30, 70), l=(99, 70, 0, 0), kvs=2), op(14, ol=72, r=(98, 60, 40, 80), l=(99, 0, 0, 0), kvs=5),
                      op(1, det=5, ol=96, r=(98, 40, 30, 70), l=(99, 70, 0, 0), kvs=2), op(1, ol=80, r=(98, 40, 30, 70), l=(99, 60, 0, 0), kvs=5),
                      op(2, det=9, ol=80, r=(98, 45, 30, 70), l=(99, 60, 0, 0), kvs=2), op(1, ol=72, r=(98, 45, 30, 70), l=(99, 60, 0, 0), kvs=4)],
        fb=5)),
 ("Funk Clav", "Prince NPG 90s arp; Justified chords; Neptunes Synth-funk alt", "clav",
  voice("Funk Clav", 3, [op(1, ol=99, r=(99, 55, 30, 75), l=(99, 45, 0, 0), kvs=3),
                         op(3, ol=82, r=(99, 60, 35, 80), l=(99, 20, 0, 0), kvs=6),
                         op(5, ol=70, r=(99, 70, 40, 80), l=(99, 0, 0, 0), kvs=5),
                         op(1, det=9, ol=93, r=(99, 55, 30, 75), l=(99, 45, 0, 0), kvs=3),
                         op(1, ol=78, r=(99, 60, 35, 80), l=(99, 30, 0, 0), kvs=6),
                         op(4, ol=74, r=(99, 70, 40, 80), l=(99, 0, 0, 0), kvs=5)],
        fb=6)),
 ("Muted Clav", "Talkbox funk chords; Afrobeat chords", "muted chicken-scratch clav / muted guitar",
  voice("Muted Clav", 5, [op(1, ol=99, r=(99, 75, 50, 85), l=(99, 0, 0, 0), kvs=3), op(3, ol=78, r=(99, 85, 50, 85), l=(99, 0, 0, 0), kvs=6),
                          op(2, det=9, ol=88, r=(99, 75, 50, 85), l=(99, 0, 0, 0), kvs=3), op(5, ol=65, r=(99, 85, 50, 85), l=(99, 0, 0, 0), kvs=6),
                          op(1, det=5, ol=80, r=(99, 80, 50, 85), l=(99, 0, 0, 0), kvs=3), op(1, ol=60, r=(99, 99, 50, 85), l=(99, 0, 0, 0))],
        fb=7)),
 ("Blaxp Wah", "Blaxploitation arp", "wah-like clav",
  voice("Blaxp Wah", 1, [op(1, ol=99, r=(99, 50, 30, 75), l=(99, 60, 0, 0), kvs=3),
                         op(2, ol=76, r=(60, 40, 30, 75), l=(99, 40, 0, 0), kvs=6),
                         op(1, det=9, ol=92, r=(99, 50, 30, 75), l=(99, 60, 0, 0), kvs=3),
                         op(3, ol=74, r=(55, 45, 30, 75), l=(99, 30, 0, 0), kvs=7),
                         op(1, ol=60, r=(70, 50, 30, 75), l=(99, 20, 0, 0), kvs=6),
                         op(1, ol=50, r=(99, 50, 30, 75), l=(99, 40, 0, 0))],
        fb=5)),
 ("BombSq Brs", "Bomb Squad arp", "noisy brass",
  voice("BombSq Brs", 22, [op(1, ol=99, **BRASS_C, kvs=2), op(1, ol=86, **BRASS_M, kvs=4),
                           op(1, det=10, ol=92, **BRASS_C, kvs=2), op(1, det=4, ol=92, **BRASS_C, kvs=2),
                           op(2, det=11, ol=85, **BRASS_C, kvs=2), op(9, fine=17, ol=76, r=(70, 50, 29, 71), l=(99, 90, 85, 0), kvs=3)],
        fb=7, lfo=lfo(30, pmd=4, pms=2))),
 ("BoomBp Brs", "Boom Bap lead; Native Tongues lead", "muted FM brass / muted trumpet",
  voice("BoomBp Brs", 18, [op(1, ol=99, r=(65, 70, 60, 70), l=(99, 90, 85, 0), kvs=2),
                           op(1, ol=70, r=(60, 50, 40, 70), l=(90, 80, 75, 0), kvs=4),
                           op(1, det=8, ol=65, r=(65, 55, 40, 70), l=(95, 80, 70, 0), kvs=4),
                           op(3, ol=58, r=(70, 55, 40, 70), l=(90, 70, 60, 0), kvs=3),
                           op(1, ol=60, r=(70, 55, 40, 70), l=(90, 70, 60, 0), kvs=3),
                           op(1, ol=50, r=(70, 55, 40, 70), l=(90, 70, 60, 0))],
        fb=3, lfo=lfo(33, pmd=3, delay=60, pms=2))),
 ("NeptClubBr", "Neptunes Club chords", "bright brass stabs",
  voice("NeptClubBr", 22, [op(1, ol=99, r=(80, 70, 60, 72), l=(99, 85, 0, 0), kvs=2),
                           op(1, ol=90, r=(75, 60, 50, 72), l=(99, 80, 0, 0), kvs=4),
                           op(1, det=10, ol=95, r=(80, 70, 60, 72), l=(99, 85, 0, 0), kvs=2),
                           op(1, det=4, ol=95, r=(80, 70, 60, 72), l=(99, 85, 0, 0), kvs=2),
                           op(2, ol=88, r=(80, 70, 60, 72), l=(99, 85, 0, 0), kvs=2),
                           op(1, ol=84, r=(78, 60, 50, 72), l=(99, 80, 0, 0), kvs=3)],
        fb=6)),
 ("GoGo Brass", "Go-go lead; Afro-funk bell lead", "brass riff / short brassy riff",
  voice("GoGo Brass", 22, [op(1, ol=99, **BRASS_C, kvs=2), op(1, ol=84, **BRASS_M, kvs=4),
                           op(1, det=9, ol=93, **BRASS_C, kvs=2), op(1, det=5, ol=93, **BRASS_C, kvs=2),
                           op(1, det=11, ol=84, **BRASS_C, kvs=2), op(1, ol=80, **BRASS_M, kvs=4)],
        fb=6, lfo=lfo(34, pmd=4, delay=50, pms=2))),
 ("Mpls Stab", "Minneapolis 80s chords", "brassy synth stabs",
  voice("Mpls Stab", 22, [op(1, ol=99, r=(90, 65, 45, 72), l=(99, 80, 0, 0), kvs=2),
                          op(1, ol=93, r=(85, 55, 40, 72), l=(99, 75, 0, 0), kvs=4),
                          op(1, det=12, ol=95, r=(90, 65, 45, 72), l=(99, 80, 0, 0), kvs=2),
                          op(1, det=2, ol=95, r=(90, 65, 45, 72), l=(99, 80, 0, 0), kvs=2),
                          op(2, det=8, ol=86, r=(90, 65, 45, 72), l=(99, 80, 0, 0), kvs=2),
                          op(1, ol=90, r=(85, 55, 40, 72), l=(99, 75, 0, 0), kvs=3)],
        fb=7)),
 ("GFunk Bell", "G-Funk arp; Modern boogie arp; Gated 80s pop arp; New Orleans bounce lead", "bells / bell sparkle",
  voice("GFunk Bell", 5, [op(1, ol=99, **BELL, kvs=2), op(3, fine=50, ol=74, r=(99, 35, 25, 40), l=(99, 40, 0, 0), kvs=4),
                          op(2, ol=88, **BELL, kvs=2), op(7, ol=62, r=(99, 40, 25, 40), l=(99, 30, 0, 0), kvs=4),
                          op(4, det=10, ol=70, r=(99, 45, 25, 40), l=(99, 40, 0, 0), kvs=2), op(1, fine=41, ol=60, **BELL, kvs=3)],
        fb=2)),
 ("Dark Bell", "Neptunes Dark arp; Dubstep lead; Memphis lead (bell)", "dark / eerie bell",
  voice("Dark Bell", 5, [op(1, ol=99, r=(99, 28, 20, 35), l=(99, 50, 0, 0), kvs=2), op(1, fine=41, ol=75, r=(99, 30, 20, 35), l=(99, 50, 0, 0), kvs=4),
                         op(0.5, det=10, ol=88, r=(99, 28, 20, 35), l=(99, 50, 0, 0), kvs=2), op(2, fine=71, ol=62, r=(99, 30, 20, 35), l=(99, 40, 0, 0), kvs=4),
                         op(1, det=4, ol=78, r=(99, 30, 20, 35), l=(99, 50, 0, 0), kvs=2), op(3, fine=17, ol=58, r=(99, 30, 20, 35), l=(99, 40, 0, 0), kvs=3)],
        fb=1, lfo=lfo(25, amd=6, pms=0))),
 ("Trap Pluck", "Trap lead; Reggaeton modern lead", "plucked bell / plucked hook",
  voice("Trap Pluck", 5, [op(1, ol=99, **PLUCK, kvs=2), op(3, ol=70, r=(99, 60, 40, 60), l=(99, 0, 0, 0), kvs=5),
                          op(2, det=9, ol=84, **PLUCK, kvs=2), op(5, ol=62, r=(99, 65, 40, 60), l=(99, 0, 0, 0), kvs=5),
                          op(1, det=5, ol=86, **PLUCK, kvs=2), op(1, ol=60, r=(99, 60, 40, 60), l=(99, 0, 0, 0), kvs=4)],
        fb=3)),
 ("Detrt Bell", "Detroit techno arp; Detroit bell techno arp", "bell arp / bell line",
  voice("Detrt Bell", 5, [op(1, ol=99, r=(99, 40, 30, 50), l=(99, 50, 0, 0), kvs=2), op(3, fine=50, ol=70, r=(99, 45, 30, 50), l=(99, 30, 0, 0), kvs=4),
                          op(2, det=10, ol=84, r=(99, 40, 30, 50), l=(99, 50, 0, 0), kvs=2), op(1, ol=66, r=(99, 50, 30, 50), l=(99, 40, 0, 0), kvs=4),
                          op(1, det=4, ol=80, r=(99, 40, 30, 50), l=(99, 50, 0, 0), kvs=2), op(4, ol=55, r=(99, 50, 30, 50), l=(99, 30, 0, 0), kvs=3)],
        fb=2)),
 ("Sonar Ping", "Modern electro arp", "sonar-like bell",
  voice("Sonar Ping", 5, [op(1, ol=99, r=(99, 22, 18, 30), l=(99, 40, 0, 0), kvs=2), op(1, ol=58, r=(99, 40, 20, 30), l=(99, 0, 0, 0), kvs=3),
                          op(1, det=11, ol=90, r=(99, 22, 18, 30), l=(99, 40, 0, 0), kvs=2), op(2, ol=52, r=(99, 40, 20, 30), l=(99, 0, 0, 0), kvs=3),
                          op(2, det=3, ol=60, r=(99, 25, 18, 30), l=(99, 30, 0, 0), kvs=2), OFF],
        fb=0, lfo=lfo(40, pmd=2, pms=3))),
 ("Dusty Bell", "Boards of Canada haze arp; Neptunes Tongue-click lead", "dusty / soft bell",
  voice("Dusty Bell", 5, [op(1, ol=99, r=(99, 35, 25, 45), l=(99, 55, 0, 0), kvs=2), op(4, ol=60, r=(99, 40, 25, 45), l=(99, 20, 0, 0), kvs=3),
                          op(1, det=12, ol=90, r=(99, 35, 25, 45), l=(99, 55, 0, 0), kvs=2), op(3, ol=55, r=(99, 40, 25, 45), l=(99, 20, 0, 0), kvs=3),
                          op(2, det=2, ol=70, r=(99, 35, 25, 45), l=(99, 50, 0, 0), kvs=2), op(1, ol=40, r=(99, 40, 25, 45), l=(99, 20, 0, 0))],
        fb=1, lfo=lfo(28, pmd=6, pms=3, wave=0))),
 ("Glitch FM", "Drill n bass arp; Glitch hop arp; Abstract NY arp", "glitchy / metallic FM blips",
  voice("Glitch FM", 1, [op(1, ol=99, r=(99, 70, 50, 70), l=(99, 0, 0, 0), kvs=3), op(7, fine=13, ol=82, r=(99, 75, 50, 70), l=(99, 0, 0, 0), kvs=6),
                         op(1, fine=41, ol=90, r=(99, 70, 50, 70), l=(99, 0, 0, 0), kvs=3), op(5, fine=67, ol=84, r=(99, 70, 50, 70), l=(99, 0, 0, 0), kvs=6),
                         op(3, fine=31, ol=80, r=(99, 80, 50, 70), l=(99, 0, 0, 0), kvs=5), op(11, fine=9, ol=78, r=(99, 85, 50, 70), l=(99, 0, 0, 0), kvs=5)],
        fb=7)),
 ("Madlib Org", "Madlib arp; Neptunes Tongue-click lead (organ)", "psych organ",
  voice("Madlib Org", 32, [op(1, ol=94, **ORG, kvs=1), op(2, det=8, ol=90, **ORG, kvs=1), op(3, ol=82, **ORG, kvs=1),
                           op(4, det=6, ol=78, **ORG, kvs=1), op(0.5, ol=88, **ORG, kvs=1), op(6, ol=70, r=(99, 60, 22, 90), l=(99, 0, 0, 0), kvs=2)],
        fb=4, lfo=lfo(62, pmd=5, amd=10, pms=3))),
 ("WuTang Pno", "Wu-Tang lead", "slightly detuned piano",
  voice("WuTang Pno", 5, [op(1, ol=99, r=(99, 40, 26, 60), l=(99, 60, 0, 0), kvs=3), op(1, ol=76, r=(99, 50, 30, 60), l=(99, 40, 0, 0), kvs=5),
                          op(1, det=11, ol=95, r=(99, 40, 26, 60), l=(99, 60, 0, 0), kvs=3), op(3, ol=64, r=(99, 60, 30, 60), l=(99, 0, 0, 0), kvs=5),
                          op(2, det=3, ol=80, r=(99, 45, 26, 60), l=(99, 50, 0, 0), kvs=3), op(5, ol=60, r=(99, 70, 30, 60), l=(99, 0, 0, 0), kvs=5)],
        fb=3)),
 ("Horror Pno", "Memphis lead (piano)", "horror piano",
  voice("Horror Pno", 5, [op(1, ol=99, r=(99, 32, 22, 45), l=(99, 55, 0, 0), kvs=3), op(1, fine=41, ol=72, r=(99, 40, 25, 45), l=(99, 40, 0, 0), kvs=5),
                          op(1, det=13, ol=94, r=(99, 32, 22, 45), l=(99, 55, 0, 0), kvs=3), op(3, fine=50, ol=66, r=(99, 45, 25, 45), l=(99, 20, 0, 0), kvs=5),
                          op(0.5, det=1, ol=88, r=(99, 32, 22, 45), l=(99, 55, 0, 0), kvs=3), op(1, ol=62, r=(99, 50, 25, 45), l=(99, 30, 0, 0), kvs=4)],
        fb=2, lfo=lfo(30, pmd=6, pms=3))),
 ("ElectroStb", "Electro chords; 808 electro chords; Electro bell funk chords; Neptunes Minimal chords", "robotic minor stabs",
  voice("ElectroStb", 5, [op(1, ol=99, **STAB, kvs=2), op(1, ol=86, r=(99, 70, 40, 70), l=(99, 30, 0, 0), kvs=4),
                          op(1, det=10, ol=95, **STAB, kvs=2), op(2, ol=78, r=(99, 70, 40, 70), l=(99, 30, 0, 0), kvs=4),
                          op(1, det=4, ol=92, **STAB, kvs=2), op(1, ol=84, r=(99, 70, 40, 70), l=(99, 30, 0, 0), kvs=4)],
        fb=7)),
 ("Rave Stab", "Acid house arp; Rave breaks arp; Ghetto house / juke chords", "house / rave stab",
  voice("Rave Stab", 5, [op(1, ol=99, r=(99, 55, 40, 70), l=(99, 50, 0, 0), kvs=2), op(2, ol=80, r=(99, 60, 40, 70), l=(99, 40, 0, 0), kvs=4),
                         op(2, det=9, ol=94, r=(99, 55, 40, 70), l=(99, 50, 0, 0), kvs=2), op(4, ol=72, r=(99, 60, 40, 70), l=(99, 30, 0, 0), kvs=4),
                         op(3, det=5, ol=86, r=(99, 55, 40, 70), l=(99, 50, 0, 0), kvs=2), op(1, ol=78, r=(99, 60, 40, 70), l=(99, 40, 0, 0), kvs=4)],
        fb=6)),
 ("DubTch Chd", "Dub techno chords", "minor 9 stab (into the Volante / Silver Spring)",
  voice("DubTch Chd", 5, [op(1, ol=99, r=(99, 55, 35, 55), l=(99, 40, 0, 0), kvs=2), op(1, ol=72, r=(99, 75, 40, 55), l=(99, 0, 0, 0), kvs=5),
                          op(1, det=10, ol=92, r=(99, 55, 35, 55), l=(99, 40, 0, 0), kvs=2), op(2, ol=64, r=(99, 75, 40, 55), l=(99, 0, 0, 0), kvs=5),
                          op(2, det=4, ol=70, r=(99, 55, 35, 55), l=(99, 40, 0, 0), kvs=2), OFF],
        fb=0)),
 ("Vox Chop", "Jersey club lead; UK garage 2-step lead; Detroit ghettotech lead", "chopped-vocal-like stab",
  voice("Vox Chop", 2, [op(1, ol=99, r=(90, 65, 45, 75), l=(99, 50, 0, 0), kvs=2),
                        op(3, ol=74, r=(85, 60, 45, 75), l=(99, 50, 0, 0), kvs=4),
                        op(2, ol=95, r=(90, 65, 45, 75), l=(99, 50, 0, 0), kvs=2),
                        op(5, ol=66, r=(85, 60, 45, 75), l=(99, 40, 0, 0), kvs=3),
                        op(1, ol=70, r=(85, 60, 45, 75), l=(99, 40, 0, 0), kvs=3),
                        op(4, ol=60, r=(85, 60, 45, 75), l=(99, 40, 0, 0))],
        fb=5, lfo=lfo(70, pmd=6, pms=4),
        peg=dict(r=(99, 70, 99, 99), l=(54, 50, 50, 50)))),
 ("Kraftw Arp", "Kraftwerk arp", "8th arp, metallic",
  voice("Kraftw Arp", 5, [op(1, ol=99, r=(99, 50, 35, 60), l=(99, 40, 0, 0), kvs=2), op(3, fine=50, ol=78, r=(99, 55, 35, 60), l=(99, 20, 0, 0), kvs=4),
                          op(1, det=10, ol=90, r=(99, 50, 35, 60), l=(99, 40, 0, 0), kvs=2), op(5, fine=1, ol=70, r=(99, 55, 35, 60), l=(99, 20, 0, 0), kvs=4),
                          op(2, ol=70, r=(99, 50, 35, 60), l=(99, 40, 0, 0), kvs=2), op(7, ol=60, r=(99, 55, 35, 60), l=(99, 20, 0, 0), kvs=4)],
        fb=4)),
 ("Italo Arp", "Italo disco arp; Latin freestyle arp", "bright 16th arp",
  voice("Italo Arp", 5, [op(1, ol=99, r=(99, 60, 40, 70), l=(99, 50, 0, 0), kvs=2), op(1, ol=84, r=(99, 65, 40, 70), l=(99, 40, 0, 0), kvs=4),
                         op(2, det=10, ol=90, r=(99, 60, 40, 70), l=(99, 50, 0, 0), kvs=2), op(2, ol=76, r=(99, 65, 40, 70), l=(99, 40, 0, 0), kvs=4),
                         op(1, det=4, ol=90, r=(99, 60, 40, 70), l=(99, 50, 0, 0), kvs=2), op(1, ol=82, r=(99, 65, 40, 70), l=(99, 40, 0, 0), kvs=4)],
        fb=7)),
 ("Chip Sqr", "Wonky arp; Grime chords", "chiptune square arp / square-like octave stabs",
  voice("Chip Sqr", 5, [op(1, ol=99, r=(99, 60, 40, 80), l=(99, 70, 0, 0), kvs=1), op(2, ol=82, r=(99, 60, 40, 80), l=(99, 70, 0, 0), kvs=1),
                        op(2, ol=85, r=(99, 60, 40, 80), l=(99, 70, 0, 0), kvs=1), op(4, ol=80, r=(99, 60, 40, 80), l=(99, 70, 0, 0), kvs=1),
                        OFF, OFF], fb=0)),
 ("Warp Arp", "Warp ambient techno arp; Braindance chords", "evolving 16th arp / soft triads",
  voice("Warp Arp", 5, [op(1, ol=99, r=(90, 40, 30, 55), l=(99, 65, 0, 0), kvs=2), op(1, ol=70, r=(70, 30, 25, 55), l=(99, 60, 0, 0), kvs=3, ams=2),
                        op(1, det=11, ol=88, r=(90, 40, 30, 55), l=(99, 65, 0, 0), kvs=2), op(3, ol=56, r=(70, 30, 25, 55), l=(99, 50, 0, 0), kvs=3, ams=2),
                        op(2, det=3, ol=66, r=(90, 40, 30, 55), l=(99, 60, 0, 0), kvs=2), OFF],
        fb=0, lfo=lfo(12, amd=40, pms=0, wave=0))),
 ("Timb Koto", "Timbaland lead", "exotic plucked FM",
  voice("Timb Koto", 7, [op(1, ol=99, r=(99, 50, 30, 60), l=(99, 0, 0, 0), kvs=3), op(3, ol=80, r=(99, 60, 30, 60), l=(99, 0, 0, 0), kvs=5),
                         op(2, ol=88, r=(99, 45, 30, 60), l=(99, 0, 0, 0), kvs=3), op(5, ol=66, r=(99, 60, 30, 60), l=(99, 0, 0, 0), kvs=5),
                         op(7, ol=60, r=(99, 70, 30, 60), l=(99, 0, 0, 0), kvs=4), op(1, ol=70, r=(99, 70, 30, 60), l=(99, 0, 0, 0))],
        fb=5, peg=dict(r=(99, 60, 99, 99), l=(53, 50, 50, 50)))),
 ("LA Harp", "LA beats lead", "harp-like run",
  voice("LA Harp", 5, [op(1, ol=99, r=(99, 40, 25, 50), l=(99, 40, 0, 0), kvs=3), op(2, ol=68, r=(99, 60, 30, 50), l=(99, 0, 0, 0), kvs=5),
                       op(1, det=9, ol=90, r=(99, 40, 25, 50), l=(99, 40, 0, 0), kvs=3), op(4, ol=55, r=(99, 70, 30, 50), l=(99, 0, 0, 0), kvs=5),
                       op(2, det=5, ol=70, r=(99, 40, 25, 50), l=(99, 40, 0, 0), kvs=3), OFF],
        fb=0)),
 ("Cold Glass", "Autechre machine funk chords; Drum and bass lead", "cold clusters / sparse long notes",
  voice("Cold Glass", 5, [op(1, ol=99, r=(70, 30, 25, 40), l=(99, 85, 70, 0), kvs=2), op(4, fine=50, ol=64, r=(60, 25, 25, 40), l=(99, 70, 60, 0), kvs=3),
                          op(1, det=12, ol=88, r=(70, 30, 25, 40), l=(99, 85, 70, 0), kvs=2), op(7, ol=55, r=(60, 25, 25, 40), l=(99, 70, 60, 0), kvs=3),
                          op(2, det=2, ol=74, r=(70, 30, 25, 40), l=(99, 80, 70, 0), kvs=2), op(1, fine=41, ol=50, r=(60, 25, 25, 40), l=(99, 70, 60, 0))],
        fb=2, lfo=lfo(20, pmd=3, amd=8, pms=2))),
 ("Melodica", "Dub one-drop lead; Dancehall lead", "melodica-like FM / home-keyboard tone",
  voice("Melodica", 1, [op(1, ol=99, r=(70, 60, 50, 75), l=(99, 92, 88, 0), kvs=2),
                        op(1, ol=78, r=(65, 55, 45, 75), l=(99, 90, 85, 0), kvs=3),
                        op(2, ol=78, r=(70, 60, 50, 75), l=(99, 92, 88, 0), kvs=2),
                        op(3, ol=66, r=(65, 55, 45, 75), l=(99, 90, 85, 0), kvs=3),
                        op(1, ol=60, r=(65, 55, 45, 75), l=(99, 90, 85, 0), kvs=2),
                        op(1, ol=56, r=(65, 55, 45, 75), l=(99, 90, 85, 0))],
        fb=6, lfo=lfo(36, pmd=4, delay=40, pms=3))),
]

# ------------------------------------------------------------------ the built-in JV's FM voices (app 0.14.0)
# After the DX7's E.PIANO 1 recipe (three carrier / modulator pairs on algorithm 5: the body, the tine's ping at
# ratio 14, a detuned second body), the Wurlitzer's reed (odd ratios, more bark), a vibraphone (ratio 4 and 10
# strikes over a held pair) and a piano. Starting points: nobody has heard them yet.
JV = [
 ("Jazz Rhodes", "the JV's Jazz Rhodes (GEN-1 Keys part 1)", "soft e-piano, the tine only when played hard",
  voice("Jazz Rhod", 5, [op(1, ol=99, r=(96, 25, 25, 67), l=(99, 75, 0, 0), kvs=2),
                         op(14, ol=50, r=(95, 50, 35, 78), l=(99, 0, 0, 0), kvs=7),
                         op(1, det=8, ol=97, **EP_C, kvs=2),
                         op(1, ol=72, r=(95, 30, 25, 67), l=(99, 65, 0, 0), kvs=6),
                         op(1, det=6, ol=82, r=(95, 25, 25, 67), l=(99, 75, 0, 0), kvs=2),
                         op(1, ol=52, r=(95, 25, 25, 67), l=(99, 70, 0, 0), kvs=4)], fb=6)),
 ("Vinyl Rhodes", "the JV's Vinyl Rhodes (part 2)", "darker e-piano",
  voice("Vinyl Rhod", 5, [op(1, ol=99, r=(94, 22, 25, 64), l=(99, 72, 0, 0), kvs=2),
                          op(14, ol=42, r=(95, 55, 35, 78), l=(99, 0, 0, 0), kvs=7),
                          op(1, det=9, ol=95, r=(94, 22, 25, 64), l=(99, 72, 0, 0), kvs=2),
                          op(1, ol=66, r=(95, 30, 25, 64), l=(99, 60, 0, 0), kvs=6),
                          op(1, det=5, ol=78, r=(94, 22, 25, 64), l=(99, 72, 0, 0), kvs=2),
                          op(1, ol=46, r=(95, 25, 25, 64), l=(99, 65, 0, 0), kvs=4)], fb=5)),
 ("Grungy Wurly", "the JV's Grungy Wurly (part 3)", "reedy, barking electric piano",
  voice("Wurly", 5, [op(1, ol=99, r=(99, 45, 30, 70), l=(99, 70, 0, 0), kvs=3),
                     op(1, ol=80, r=(99, 60, 40, 75), l=(99, 40, 0, 0), kvs=6),
                     op(1, det=9, ol=90, r=(99, 45, 30, 70), l=(99, 70, 0, 0), kvs=3),
                     op(3, ol=62, r=(99, 70, 40, 75), l=(99, 20, 0, 0), kvs=6),
                     op(2, ol=60, r=(99, 50, 30, 70), l=(99, 50, 0, 0), kvs=3),
                     op(1, ol=55, r=(99, 50, 30, 70), l=(99, 40, 0, 0), kvs=4)], fb=5)),
 ("Vibes", "a vibraphone", "struck bars, a held tone under them",
  voice("Vibes", 5, [op(1, ol=99, r=(99, 30, 24, 50), l=(99, 60, 0, 0), kvs=2),
                     op(4, ol=64, r=(99, 65, 40, 55), l=(99, 0, 0, 0), kvs=5),
                     op(1, det=9, ol=92, r=(99, 30, 24, 50), l=(99, 60, 0, 0), kvs=2),
                     op(10, ol=52, r=(99, 80, 50, 60), l=(99, 0, 0, 0), kvs=5),
                     op(4, ol=62, r=(99, 60, 40, 55), l=(99, 0, 0, 0), kvs=3),
                     OFF])),
 ("Piano", "a piano", "bright when played hard",
  voice("Piano", 5, [op(1, ol=99, r=(99, 40, 22, 55), l=(99, 72, 0, 0), kvs=3, rs=3),
                     op(1, ol=78, r=(99, 55, 30, 60), l=(99, 45, 0, 0), kvs=6, rs=3),
                     op(1, det=9, ol=94, r=(99, 40, 22, 55), l=(99, 72, 0, 0), kvs=3, rs=3),
                     op(3, ol=58, r=(99, 70, 35, 60), l=(99, 20, 0, 0), kvs=6, rs=3),
                     op(2, det=5, ol=70, r=(99, 45, 25, 55), l=(99, 60, 0, 0), kvs=3, rs=3),
                     op(1, ol=60, r=(99, 60, 30, 60), l=(99, 40, 0, 0), kvs=5, rs=3)], fb=4)),
] + [e for e in FM if e[0] in ("Funk Clav", "LA Harp")]


def pack_voice(v):
    b = bytearray(128)
    for i in range(6):                        # stored OP6 first
        o = v["ops"][5 - i]; p = b[i * 17:(i + 1) * 17]
        p[0:4] = bytes(o["r"]); p[4:8] = bytes(o["l"])
        p[8], p[9], p[10] = o["bp"], o["ld"], o["rd"]
        p[11] = (o["rc"] << 2) | o["lc"]
        p[12] = (o["det"] << 3) | o["rs"]
        p[13] = (o["kvs"] << 2) | o["ams"]
        p[14] = o["ol"]
        r = o["ratio"]
        if r == 0.5: coarse, fine = 0, 0
        else: coarse, fine = int(r), o["fine"]
        if o["ol"] == 0: coarse, fine = 1, 0
        p[15] = coarse << 1; p[16] = fine
        b[i * 17:(i + 1) * 17] = p
    pe = v["peg"]; b[102:106] = bytes(pe["r"]); b[106:110] = bytes(pe["l"])
    b[110] = v["alg"] - 1
    b[111] = (v["oks"] << 3) | v["fb"]
    lf = v["lfo"]
    b[112], b[113], b[114], b[115] = lf["speed"], lf["delay"], lf["pmd"], lf["amd"]
    b[116] = (lf["pms"] << 4) | (lf["wave"] << 1) | lf["sync"]
    b[117] = v["transpose"]
    nm = v["name"].encode("ascii"); assert len(nm) <= 10, v["name"]
    b[118:128] = nm.ljust(10, b" ")
    assert all(x < 128 for x in b), v["name"]
    return bytes(b)

def check_voice(v):
    assert 1 <= v["alg"] <= 32 and 0 <= v["fb"] <= 7 and 0 <= v["transpose"] <= 48
    for o in v["ops"]:
        assert all(0 <= x <= 99 for x in o["r"] + o["l"]) and 0 <= o["ol"] <= 99
        assert 0 <= o["det"] <= 14 and 0 <= o["kvs"] <= 7 and 0 <= o["rs"] <= 7 and 0 <= o["ams"] <= 3
        assert o["ratio"] == 0.5 or 1 <= o["ratio"] <= 31
        assert 0 <= o["fine"] <= 99
    lf = v["lfo"]
    assert all(0 <= lf[k] <= 99 for k in ("speed", "delay", "pmd", "amd")) and lf["pms"] <= 7 and lf["wave"] <= 5

def build_bank(entries):
    assert len(entries) == 32, len(entries)
    data = b"".join(pack_voice(v) for _, _, _, v in entries)
    assert len(data) == 4096
    cs = (-sum(data)) & 0x7F
    return bytes([0xF0, 0x43, 0x00, 0x09, 0x20, 0x00]) + data + bytes([cs, 0xF7])


def table(name, count, entries):
    out = ['#define %s %d' % (count, len(entries)), 'static const uint8_t %s[%s][128] = {' % (name, count)]
    for nm, _, sound, v in entries:
        b = pack_voice(v)
        out.append('    /* %-12s %s */' % (nm, sound))
        for k in range(0, 128, 16):
            out.append('    ' + ('{' if k == 0 else ' ') + ', '.join('%3d' % x for x in b[k:k + 16]) +
                       ('},' if k == 112 else ','))
    out.append('};')
    return out


def header(entries, jv):
    out = ['/* SPDX-License-Identifier: GPL-3.0-only',
           ' * Generated by android/tools/volcafm/make_volcafm.py; do not edit.',
           ' * The GEN-1 Styles bank (the Volca FM\'s 32 programs, DX7 packed voices of 128 bytes) for the built-in FM;',
           ' * then the built-in JV\'s FM voices (0.14.0). */',
           '#pragma once', '#include <stdint.h>', '']
    out += table('SNDFM_BANK', 'SNDFM_NVOICE', entries) + ['']
    out += table('SNDFM_JV', 'SNDFM_NJV', jv)
    return '\n'.join(out) + '\n'


def main():
    for v in FM + JV:
        check_voice(v[3])
    names = [v[0] for v in FM]
    assert len(set(names)) == len(names)
    want = {SYX: build_bank(FM), HDR: header(FM, JV).encode()}
    if '--check' in sys.argv[1:]:
        stale = [p for p, d in want.items() if not os.path.exists(p) or open(p, 'rb').read() != d]
        for p in stale:
            print('Volca FM: %s is out of date: run tools/volcafm/make_volcafm.py' % os.path.relpath(p, ROOT))
        if not stale:
            print('Volca FM: gen1_styles_volcafm.syx and snd_fm.h up to date (%d voices)' % len(FM))
        sys.exit(1 if stale else 0)
    for p, d in want.items():
        with open(p, 'wb') as f:
            f.write(d)
    print(len(FM), 'voices')


if __name__ == '__main__':
    main()
