#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The plugin's knob artwork (0.7.5, Grumo 2026-12-19: "Moog style knobs"): a black knurled skirt, a brushed
aluminium cap and a white pointer, drawn here (no third-party artwork), as vertical film strips the MPC's FilmStrip
knob steps through: frame 0 the minimum, 64 angles over 270 degrees (Open MPC renders knobs at 64 angles; strips
stay far under the 12288 px reported safe on the Live II). The light stays put while the knob turns: the cap's shine
and the shadow are fixed, the knurls and the pointer turn.

Run by hand after a change (needs cairocffi: pip install cairocffi); the PNGs in art/ are committed, so building the
skin (here and in CI) needs only Pillow.  usage: python3 mpc/skin/knob_art.py"""
import math
import os

import cairocffi as cairo

HERE = os.path.dirname(os.path.abspath(__file__))
FRAMES = 64
SWEEP = 270.0                      # degrees, centred on 12 o'clock, as the MPC's own knob
SIZES = {"knob_moog_76.png": 76, "knob_moog_64.png": 64}   # the knob slot's and the small slot's


def frame(cr, s, f):
    """One frame, s x s, at value f (0..1)."""
    cx = cy = s / 2.0
    r = s * 0.46                                       # the skirt's radius (room for the shadow)
    rc = r * 0.56                                      # the cap's
    a = math.radians(-SWEEP / 2 + SWEEP * f)           # 0 = up, clockwise
    # shadow, below right (fixed)
    g = cairo.RadialGradient(cx + s * 0.03, cy + s * 0.05, r * 0.7, cx + s * 0.03, cy + s * 0.05, r * 1.08)
    g.add_color_stop_rgba(0, 0, 0, 0, 0.55)
    g.add_color_stop_rgba(1, 0, 0, 0, 0)
    cr.set_source(g)
    cr.arc(cx + s * 0.03, cy + s * 0.05, r * 1.08, 0, 2 * math.pi)
    cr.fill()
    # skirt: black, a little lighter at the top left (fixed light)
    g = cairo.RadialGradient(cx - r * 0.35, cy - r * 0.45, r * 0.1, cx, cy, r)
    g.add_color_stop_rgb(0, 0.22, 0.22, 0.23)
    g.add_color_stop_rgb(1, 0.05, 0.05, 0.055)
    cr.set_source(g)
    cr.arc(cx, cy, r, 0, 2 * math.pi)
    cr.fill()
    # knurls round the rim, turning with the knob
    n = 40
    cr.set_line_width(max(0.8, s / 95.0))
    for k in range(n):
        t = a + 2 * math.pi * k / n
        lit = 0.5 + 0.5 * math.cos(t + math.radians(135))   # brighter where the light falls (top left)
        cr.set_source_rgba(0.50, 0.51, 0.53, 0.06 + 0.22 * lit)
        cr.move_to(cx + math.sin(t) * r * 0.88, cy - math.cos(t) * r * 0.88)
        cr.line_to(cx + math.sin(t) * r * 0.985, cy - math.cos(t) * r * 0.985)
        cr.stroke()
    # the skirt's edge
    cr.set_source_rgba(0, 0, 0, 0.9)
    cr.set_line_width(max(1.0, s / 64.0))
    cr.arc(cx, cy, r, 0, 2 * math.pi)
    cr.stroke()
    # a dark ring under the cap
    cr.set_source_rgb(0.02, 0.02, 0.02)
    cr.arc(cx, cy, rc * 1.08, 0, 2 * math.pi)
    cr.fill()
    # the cap: brushed aluminium, fixed shine
    g = cairo.LinearGradient(cx - rc, cy - rc, cx + rc, cy + rc)
    g.add_color_stop_rgb(0.0, 0.93, 0.94, 0.95)
    g.add_color_stop_rgb(0.45, 0.70, 0.71, 0.73)
    g.add_color_stop_rgb(0.55, 0.62, 0.63, 0.65)
    g.add_color_stop_rgb(1.0, 0.82, 0.83, 0.85)
    cr.set_source(g)
    cr.arc(cx, cy, rc, 0, 2 * math.pi)
    cr.fill()
    cr.set_line_width(max(0.4, s / 300.0))             # fine concentric brushing, barely there
    for k in range(1, 18):
        if k % 2:
            cr.set_source_rgba(1, 1, 1, 0.05)
        else:
            cr.set_source_rgba(0, 0, 0, 0.035)
        cr.arc(cx, cy, rc * k / 18.0, 0, 2 * math.pi)
        cr.stroke()
    g = cairo.RadialGradient(cx - rc * 0.35, cy - rc * 0.4, 0, cx - rc * 0.35, cy - rc * 0.4, rc * 0.8)
    g.add_color_stop_rgba(0, 1, 1, 1, 0.45)            # a soft highlight
    g.add_color_stop_rgba(1, 1, 1, 1, 0)
    cr.set_source(g)
    cr.arc(cx, cy, rc, 0, 2 * math.pi)
    cr.fill()
    cr.set_source_rgba(0, 0, 0, 0.5)
    cr.set_line_width(max(1.0, s / 90.0))
    cr.arc(cx, cy, rc, 0, 2 * math.pi)
    cr.stroke()
    # the pointer: a white line on the skirt, and a dark engraved line on the cap
    dx, dy = math.sin(a), -math.cos(a)
    cr.set_line_cap(cairo.LINE_CAP_ROUND)
    cr.set_source_rgb(0.97, 0.97, 0.95)
    cr.set_line_width(max(2.0, s / 22.0))
    cr.move_to(cx + dx * rc * 1.18, cy + dy * rc * 1.18)
    cr.line_to(cx + dx * r * 0.93, cy + dy * r * 0.93)
    cr.stroke()
    cr.set_source_rgba(0.08, 0.08, 0.09, 0.85)
    cr.set_line_width(max(1.5, s / 34.0))
    cr.move_to(cx + dx * rc * 0.25, cy + dy * rc * 0.25)
    cr.line_to(cx + dx * rc * 0.88, cy + dy * rc * 0.88)
    cr.stroke()


def strip(name, s):
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, s, s * FRAMES)
    cr = cairo.Context(surf)
    for i in range(FRAMES):
        cr.save()
        cr.translate(0, s * i)
        cr.rectangle(0, 0, s, s)
        cr.clip()
        frame(cr, s, i / (FRAMES - 1.0))
        cr.restore()
    os.makedirs(os.path.join(HERE, "art"), exist_ok=True)
    surf.write_to_png(os.path.join(HERE, "art", name))


if __name__ == "__main__":
    for nm, sz in SIZES.items():
        strip(nm, sz)
        print("knob_art: art/%s (%d x %d, %d frames)" % (nm, sz, sz * FRAMES, FRAMES))
