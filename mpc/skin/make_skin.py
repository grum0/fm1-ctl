#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""GEN-1 Port Test's touchscreen skin for the MPC (0.5.9), written from Akai's documented TUI.json / Q-Links.json
format (inMusic's MPC Plugin SDK, docs/ui-reference.md, MIT): our own generator, no third-party code.

usage: make_skin.py <params.json> <out dir> <version>
  params.json: the plugin's parameter list (skin/params_dump.c: key, name, options or min/max, default; list order =
               the VST parameter index)
Writes <out>/Plugin Skins/ (TUI.json, Q-Links.json, the artwork) and <out>/version.xml, which mpc/build.sh copies into
the plugin's folder, and <out>/preview/<tab>.png: an approximation of each page for checking the layout off the MPC
(the MPC draws its own knobs, sliders and live text over the artwork).

Pages (tabs on the function keys): PLAY, STYLE, PARTS, DRUMS (press again: GRID, 0.6.3), SETUP, TANZBAER (press
again: SOUNDS). The look follows the app's reskin (Skin.kt): dark panels with
an accent strip per device, LED buttons, the GRUMO cyan for the top level. Baked text uses the app's bundled Barlow
Condensed (SIL OFL 1.1); live names and values are the MPC's own font (Titillium Web).

What the MPC can't do for plugins, and what this does instead (from Open MPC's hardware notes, read only):
- its drop-down menus open empty for plugin parameters, so choices are radio groups of image buttons (a style picker
  is a genre's grid of style tiles, shown while that genre is picked: IndexedEnabling);
- it does not re-read values the plugin changes by itself: the plugin reports them (plugin.c report_params)."""
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "..", "android", "app", "src", "main", "res", "font")
W, H = 1280, 628
# 0.6.7: the pages use the whole width (Grumo: the MPC's Q-Link list only shows over the right side while a Q-Link is
# touched). The layouts below are written for x 16..1018 and stretched to 16..1264 as they are placed.
SX = (W - 16 - 16) / (1018 - 16)


def X(x):
    """A layout x (16..1018) on the screen (16..1264)."""
    return int(round(16 + (x - 16) * SX))


def XW(x, w):
    """A layout box's x and width on the screen."""
    return X(x), X(x + w) - X(x)


def XC(x, w):
    """The screen x of a fixed-width box (a knob slot, a bar) whose layout x is x: its centre follows the stretch."""
    return X(x + w / 2) - w // 2


# the SDK's Q-Link numbering for a page's 16 slots, down the columns from the top left (Q-Links 13, 9, 5, 1 is the
# first column) with "Bank Direction": "Column": slots 1-4 are the first bank of an MPC with four Q-Links, 5-8 the
# second (0.6.7; 0.5.9-0.6.6 wrote rows, which left the Live II's Q-Links empty)
QLINK_SLOTS = [13, 9, 5, 1, 14, 10, 6, 2, 15, 11, 7, 3, 16, 12, 8, 4]

# the app's colours (Skin.kt)
RACK = (0x0B, 0x0C, 0x0D)
PANEL = (0x23, 0x25, 0x28)
PANEL_TOP = (0x2B, 0x2D, 0x31)
EDGE = (0x06, 0x07, 0x07)
LABEL = (0xA2, 0xA8, 0xAF)
CAP = (0xD0, 0xD4, 0xD9)
TOP = (0x8F, 0xE3, 0xFF)
DRUMS = (0xFF, 0x8A, 0x2A)
BASS = (0x2E, 0xC4, 0xB6)
CHORDS = (0xA9, 0x8B, 0xFF)
ARP = (0xFF, 0xD2, 0x3F)
LEAD = (0xFF, 0x6F, 0xA8)
MARBLE = (0x8F, 0xE3, 0xFF)
MUTE = (0xFF, 0x5A, 0x3C)
PART_COL = {"drums": DRUMS, "chords": CHORDS, "arp": ARP, "bass": BASS, "lead": LEAD, "kick": DRUMS, "marble": MARBLE}


def argb(c, a=0xFF):
    return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])


def font(size, bold=True):
    f = "barlow_condensed_bold.ttf" if bold else "barlow_condensed_semibold.ttf"
    return ImageFont.truetype(os.path.join(FONTS, f), size)


# ---- JSON with the documented key order and the overlays' duplicate "version" keys ----------------------------------
class O(list):
    """An object as an ordered list of (key, value): keys may repeat (the overlay widgets' two "version" keys)."""


def dump(v, ind=0):
    sp = "  " * ind
    if isinstance(v, O):
        if not v:
            return "{}"
        return "{\n" + ",\n".join("%s  %s: %s" % (sp, json.dumps(k), dump(x, ind + 1)) for k, x in v) + "\n" + sp + "}"
    if isinstance(v, list):
        if not v:
            return "[]"
        return "[\n" + ",\n".join(sp + "  " + dump(x, ind + 1) for x in v) + "\n" + sp + "]"
    if isinstance(v, float):
        return "%.1f" % v
    return json.dumps(v)


def bg(colour="0", image=""):
    return O([("version", 1), ("focussed", O([("version", 1), ("colour", colour), ("image", image)])),
              ("unfocussed", O([("version", 1), ("colour", colour), ("image", image)]))])


def bounds(x, y, w, h, focus="No", hide=False, when=None):
    b = [("version", 2 if when else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", "Hide" if hide else "Show"),
         ("whenVisible", "Always"), ("boundsType", "Absolute"), ("bounds", "%d %d %d %d" % (x, y, w, h))]
    if when:
        b.append(("additionalInvalidatingHandles", list(when)))
    return O(b)


def entry(name, typ, data, b, remap=()):
    return O([("version", 2), ("componentData", O([("version", 1), ("name", name), ("type", typ), ("data", data)])),
              ("handle remapping", O([("version", 1), ("map", [O([("key", k), ("value", v)]) for k, v in remap])])),
              ("bounds", b)])


def component(children, actions=(), background=None, ignore=False):
    return O([("version", 2), ("actions", list(actions)), ("backgroundData", background or bg()),
              ("ignoreMousePresses", ignore), ("disableCoarseDataWheel", False), ("componentsData", list(children))])


def action(on, handler, handle="Data", extra=""):
    return O([("version", 1), ("onAction", on), ("handler", handler), ("handleName", handle), ("additionalData", extra)])


def text_style(size, colour, just="horizontallyCentred verticallyCentred", style="SemiBold", case="Upper Case"):
    return O([("version", 1), ("font", O([("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(size))])),
              ("colour", argb(colour)), ("justification", just), ("case", case)])


FOCUS = O([("version", 1), ("backgroundColour", "19ffffff"), ("outlineColour", argb(TOP)), ("backgroundInset", 2.0),
           ("outlineThickness", 1.0)])
EDIT = [action("Mouse Down", "Q-Link"), action("Double Click", "Show Overlay", "Data", "knob overlay"),
        action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]
KW, KH = 130, 132          # a knob slot: knob, value under it, name under that
KS, SKS = 76, 64           # (0.7.5) the knob pictures' sizes: knob_art.py's film strips, Moog style (Grumo, 2026-12-19)
KFRAMES = 64
FW, FH, FFRAMES = 56, 160, 48   # (0.7.6) a fader picture (knob_art.py, Grumo's "D": the part colour on the cap's line)
SW = 70                    # a slider slot's width
SKW, SKH = 116, 92         # a small knob slot (SOUNDS): knob and value; its name is baked per instrument


def film_knob(strip, frames=None):
    """(0.7.5) A FilmStrip knob (verified on a Live II by Open MPC's forks), dragged up and down as the generic one was.
    It draws no value: the slot's Value label does."""
    return O([("version", 3), ("knobType", "FilmStrip"), ("filmStrip", strip), ("numFrames", frames or KFRAMES), ("invert", False),
              ("dragOrientation", "Vertical"), ("handleName", "Data")])


def library():
    """The custom components every page uses: a knob slot, a slider slot per colour, the knob overlay."""
    knob = component([
        entry("focus", "Focus", FOCUS, O([("version", 1), ("acceptsHWFocus", "No"), ("showWhenDataModelInvalid", "Show"),
                                          ("whenVisible", "WhenFocussed"), ("boundsType", "Absolute"),
                                          ("bounds", "0 0 %d %d" % (KW, KH))])),
        entry("knob", "Knob", film_knob("knob_moog_76.png"), bounds((KW - KS) // 2, 4, KS, KS)),
        entry("value", "Label", O([("version", 1), ("textStyle", text_style(18, CAP, style="Regular", case="Original")),
                                   ("type", "Value"), ("handleName", "Data")]), bounds(0, 80, KW, 24)),
        entry("name", "Label", O([("version", 1), ("textStyle", text_style(19, LABEL)), ("type", "Name"),
                                  ("handleName", "Data")]), bounds(0, 104, KW, 26)),
    ], EDIT)
    small = component([
        entry("focus", "Focus", FOCUS, O([("version", 1), ("acceptsHWFocus", "No"), ("showWhenDataModelInvalid", "Show"),
                                          ("whenVisible", "WhenFocussed"), ("boundsType", "Absolute"),
                                          ("bounds", "0 0 %d %d" % (SKW, SKH))])),
        entry("knob", "Knob", film_knob("knob_moog_64.png"), bounds((SKW - SKS) // 2, 2, SKS, SKS)),
        entry("value", "Label", O([("version", 1), ("textStyle", text_style(17, CAP, style="Regular", case="Original")),
                                   ("type", "Value"), ("handleName", "Data")]), bounds(0, 66, SKW, 24)),
    ], EDIT)
    lib = [("knob slot", knob), ("small knob slot", small)]
    # (0.7.6: picture faders; only the colours the pages use, each a strip: knob_art.py's FADERS)
    for nm, col, bi in (("drums", DRUMS, False), ("bass", BASS, False), ("chords", CHORDS, False), ("lead", LEAD, False),
                        ("drums bi", DRUMS, True)):
        bar = component([
            entry("focus", "Focus", FOCUS, O([("version", 1), ("acceptsHWFocus", "No"), ("showWhenDataModelInvalid", "Show"),
                                              ("whenVisible", "WhenFocussed"), ("boundsType", "Absolute"),
                                              ("bounds", "0 0 %d 230" % SW)])),
            entry("bar", "Knob", film_knob("fader_%s.png" % nm.split()[0], FFRAMES), bounds((SW - FW) // 2, 6, FW, FH)),
            entry("value", "Label", O([("version", 1), ("textStyle", text_style(20, CAP, style="Regular")), ("type", "Value"),
                                       ("handleName", "Data")]), bounds(0, 168, SW, 28)),
            entry("name", "Label", O([("version", 1), ("textStyle", text_style(17, LABEL)), ("type", "Name"),
                                      ("handleName", "Data")]), bounds(0, 196, SW, 28)),
        ], EDIT)
        lib.append(("bar " + nm, bar))
    overlay = component([entry("overlay", "KnobOverlay", O([
        ("version", 2), ("version", 1), ("actions", [O([("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"),
                                                     ("handleName", "Focus Lost"), ("additionalData", "")])]),
        ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"), ("showMinusSign", True),
        ("handleName", "Data")]), bounds(0, 0, 1280, 800, focus="Yes"))], ignore=True)
    lib.append(("knob overlay", overlay))
    return lib


# ---- a page: entries over a drawn background, its Q-Links, its preview -----------------------------------------------
class Page:
    def __init__(self, sk, name, fn, sub=0):
        self.sk, self.name, self.fn, self.sub = sk, name, fn, sub
        self.kids, self.qlinks = [], []
        self.under = 0          # (0.6.7: pictures of names go under every control, so they never take a touch)
        self.rects = {}         # (0.6.8) parameter key -> the screen rectangles of its controls (Q-Link outlines)
        self.img = Image.new("RGB", (W, H), RACK)
        self.d = ImageDraw.Draw(self.img)
        self.prev_ops = []      # (what, args) to draw the MPC's own parts on the preview

    def at(self, key, x, y, w, h):
        self.rects.setdefault(key, []).append((x, y, x + w, y + h))

    def panel(self, x, y, w, h, title, col=TOP):
        x, w = XW(x, w)
        d = self.d
        d.rounded_rectangle((x, y, x + w, y + h), 10, fill=PANEL, outline=EDGE, width=2)
        d.rounded_rectangle((x + 2, y + 2, x + w - 2, y + 34), 8, fill=PANEL_TOP)
        d.rectangle((x + 2, y + 30, x + w - 2, y + 34), fill=PANEL_TOP)
        d.rectangle((x + 12, y + 33, x + w - 12, y + 35), fill=col)
        d.text((x + 16, y + 17), title.upper(), font=font(22), fill=CAP, anchor="lm")

    def pad_tag(self, key, tag):
        """0.6.8: the bank A pad that does what this control does, in its top right corner (Grumo)."""
        x0, y0, x1, y1 = self.rects[key][0]
        self.d.text((x1 - 6, y0 + 2), tag, font=font(15, False), fill=LABEL, anchor="ra")

    def note(self, xr, cy, txt, size=16):
        """Small text ending at layout x xr (a panel's title bar: which pads do what there)."""
        self.d.text((X(xr), cy), txt.upper(), font=font(size, False), fill=LABEL, anchor="rm")

    def label(self, cx, cy, txt, size=18, col=LABEL):
        self.d.text((X(cx), cy), txt.upper(), font=font(size, False), fill=col, anchor="mm")

    def knob(self, x, y, key):
        x = XC(x, KW)
        i = self.sk.idx(key)
        self.at(key, x, y, KW, KH)
        self.kids.append(entry(key, "knob slot", O([("version", 1), ("handleName", "Data")]), bounds(x, y, KW, KH, "Yes", True),
                               [("Data", "Parameter %d" % i)]))
        self.prev_ops.append(("knob", (x, y, i)))

    def readout(self, x, y, w, h, key, size=24):
        """A parameter's live text (the plugin's own display string), e.g. Status."""
        x, w = XW(x, w)
        i = self.sk.idx(key)
        self.d.rounded_rectangle((x, y, x + w, y + h), 6, fill=(0x10, 0x14, 0x12), outline=EDGE, width=2)
        self.kids.append(entry(key, "Label", O([("version", 1), ("textStyle", text_style(size, (0xA6, 0xF5, 0xBF), style="Regular",
                                                                                         case="Original")),
                                               ("type", "Value"), ("handleName", "Parameter %d" % i)]), bounds(x, y, w, h)))
        self.prev_ops.append(("readout", (x, y, w, h, i, size)))

    def small_knob(self, x, y, key, when=None):
        x = XC(x, SKW)
        i = self.sk.idx(key)
        self.at(key, x, y, SKW, SKH)
        self.kids.append(entry(key, "small knob slot", O([("version", 1), ("handleName", "Data")]),
                               bounds(x, y, SKW, SKH, "Yes", True, when), [("Data", "Parameter %d" % i)]))
        self.prev_ops.append(("sknob", (x, y, i, when)))

    def names(self, tag, items, when, wrap=SKW - 6, size=16, rows=2):
        """Names baked into a transparent picture shown with `when` (one per instrument on the SOUNDS page):
        items = [(layout cx, top y, text)], wrapped to `rows` lines of `wrap` pixels (two under each small knob).
        0.6.7: the picture goes under every control: on top it took the touches (TANZBAER's knobs didn't turn)."""
        im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        f = font(size, False)
        for cx, y, txt in items:
            words, lines = txt.split(), [""]
            for wd in words:
                t = (lines[-1] + " " + wd).strip()
                if f.getlength(t.upper()) <= wrap:
                    lines[-1] = t
                elif len(lines) < rows:
                    lines.append(wd)
                else:
                    while f.getlength((lines[-1] + "...").upper()) > wrap and len(lines[-1]) > 1:
                        lines[-1] = lines[-1][:-1]
                    lines[-1] += "..."
                    break
            for n, ln in enumerate(lines):
                d.text((X(cx), y + 9 + n * (size + 1)), ln.upper(), font=f, fill=LABEL, anchor="mm")
        path = "names_%s.png" % tag
        im.save(os.path.join(self.sk.skin_dir, path))
        self.kids.insert(self.under, entry("names " + tag, "Image", O([("version", 2), ("imageType", "Regular"), ("colour", "0"),
                                                                       ("image", path)]), bounds(0, 0, W, H, when=when)))
        self.under += 1
        self.prev_ops.append(("names", (path, when)))

    def baked(self, tag, im, when):
        """0.7.1: a transparent page-sized picture drawn by the caller, cut down to what is drawn on it and shown there
        with `when`, under every control (as names(): on top it would take the touches). Cut down because the SUGGESTED
        page holds hundreds of them: whole pages would be about 3 MB each once the MPC has decoded them."""
        box = im.getchannel("A").getbbox()
        if not box:
            return
        x0, y0, x1, y1 = max(0, box[0] - 2), max(0, box[1] - 2), min(W, box[2] + 2), min(H, box[3] + 2)
        path = "baked_%s.png" % tag
        im.crop((x0, y0, x1, y1)).save(os.path.join(self.sk.skin_dir, path), optimize=True)
        self.kids.insert(self.under, entry("baked " + tag, "Image", O([("version", 2), ("imageType", "Regular"), ("colour", "0"),
                                                                       ("image", path)]), bounds(x0, y0, x1 - x0, y1 - y0, when=when)))
        self.under += 1
        self.prev_ops.append(("baked", (path, x0, y0, when)))

    def bar(self, x, y, key, colour="top"):
        x = XC(x, SW)
        i = self.sk.idx(key)
        self.at(key, x, y, SW, 230)
        self.kids.append(entry(key, "bar " + colour, O([("version", 1), ("handleName", "Data")]), bounds(x, y, SW, 230, "Yes", True),
                               [("Data", "Parameter %d" % i)]))
        self.prev_ops.append(("bar", (x, y, i, colour)))

    def button(self, x, y, w, h, key, step, steps, text, col=TOP, momentary=False, when=None, small=False, toggle=False, tag=""):
        """One image button: a toggle (steps 2, step 1) or one of a radio group (the parameter's steps); lit = the
        parameter at `step`. Momentary: back to off when the finger lifts (ResetOnGestureEnd).
        0.6.7: the others sit in a component of their own whose touch selects the parameter's Q-Link bank (Mouse Down,
        as the SDK's radio and toggle components), so a tap brings the Q-Links to it as on other plugins.
        0.6.8: `tag`, the bank A pad that does the same, in the corner (Grumo); momentary buttons with gestureBehaviour
        Hold (Instant ended the gesture at the press, so the value went back at once: 0.6.7's HOLD FILL lit but never
        engaged)."""
        x, w = XW(x, w)
        i = self.sk.idx(key)
        self.at(key, x, y, w, h)
        on, off = self.sk.button_images(w, h, text, col, small, tag)
        n = 1 if toggle else steps
        if momentary:       # (Hold fill, Drop, Panic: as 0.5.9-0.6.6, no Q-Link of their own)
            data = O([("version", 2), ("onImage", on), ("offImage", off), ("buttonId", step), ("numButtonsInGroup", n),
                      ("handleName", "ResetOnGestureEnd/Parameter %d" % i), ("gestureBehaviour", "Hold")])
            self.kids.append(entry("%s %d" % (key, step), "Button", data, bounds(x, y, w, h, "Yes", True, when)))
        else:
            self.kids.append(entry("%s %d" % (key, step), self.sk.tap_button(on, off, step, n, w, h), O([("version", 1), ("handleName", "Data")]),
                                   bounds(x, y, w, h, "Yes", True, when), [("Data", "Parameter %d" % i)]))
        self.prev_ops.append(("button", (x, y, i, step, on, off, when)))

    def radio(self, x, y, w, h, key, cols, col=TOP, gap=8, skip=(), when=None, small=False):
        """A parameter's choices as a grid of buttons (cols across), option texts from the plugin."""
        p = self.sk.param(key)
        n = len(p["options"])
        self.sk.discrete(key)
        k = 0
        for s in range(n):
            if s in skip:
                continue
            cx, cy = x + (k % cols) * (w + gap), y + (k // cols) * (h + gap)
            self.button(cx, cy, w, h, key, s, n, p["options"][s], col, when=when, small=small)
            k += 1

    def tab(self):
        path = "page_%s.png" % self.name.lower().replace(" ", "_")
        self.img.save(os.path.join(self.sk.skin_dir, path))
        root = component(self.kids, background=bg(argb(RACK), path))
        return O([("version", 1), ("tabName", self.name), ("fnKeyIndex", self.fn), ("fnKeySubIndex", self.sub),
                  ("componentDefinition", root), ("qlinkBoundsData", self.qlink_bounds())])

    def qlink_bounds(self):
        """0.6.8: one rectangle per Q-Link group of four (slots 1-4, 5-8 ...): around its controls, 10 px out, as the
        SDK's generator and Akai's skins write them; the MPC outlines the group the Q-Links drive. 0.5.9-0.6.7 wrote
        none ([], allowed by the SDK's notes) and the Live II's Q-Links stayed empty: every skin known to work has them."""
        out = []
        for g in range(4):
            r = [q for key in self.qlinks[4 * g:4 * g + 4] if key for q in self.rects.get(key, [])]
            if not r:
                out.append(None)
                continue
            x0, y0 = max(0, min(q[0] for q in r) - 10), max(0, min(q[1] for q in r) - 10)
            x1, y1 = min(W, max(q[2] for q in r) + 10), min(H, max(q[3] for q in r) + 10)
            out.append("%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0))
        while out and out[-1] is None:
            out.pop()
        return [q or "0 0 0 0" for q in out]

    def qlink_map(self):
        q = O([("Q-Link %d" % (n + 1), -1) for n in range(16)])
        for slot, key in enumerate(self.qlinks[:16]):
            if key:
                q[QLINK_SLOTS[slot] - 1] = ("Q-Link %d" % QLINK_SLOTS[slot], self.sk.idx(key))
        return O([("Tab", self.fn + 1), ("SubTab", self.sub + 1), ("Bank Direction", "Column"), ("Q-Links", q)])

    def knob_frame(self, im, strip, size, x, y, f):
        """(0.7.5) The preview's knob: the strip's frame for value f, as the MPC picks it."""
        st = Image.open(os.path.join(self.sk.skin_dir, strip))
        k = min(KFRAMES - 1, max(0, int(round(f * (KFRAMES - 1)))))
        fr = st.crop((0, k * size, size, k * size + size))
        im.paste(fr, (x, y), fr)

    def preview(self):
        """The artwork with rough stand-ins for what the MPC draws (knobs, bars, values, lit buttons) at the defaults."""
        im = self.img.copy()
        d = ImageDraw.Draw(im)
        for what, a in self.prev_ops:
            if what == "knob":
                x, y, i = a
                cx = x + KW // 2
                self.knob_frame(im, "knob_moog_76.png", KS, x + (KW - KS) // 2, y + 4, self.sk.norm(i))
                d.text((cx, y + 92), self.sk.text(i), font=font(18, False), fill=CAP, anchor="mm")
                d.text((cx, y + 117), self.sk.params[i]["name"].upper(), font=font(17, False), fill=LABEL, anchor="mm")
            elif what == "bar":
                x, y, i, colour = a
                col = {"top": TOP, "drums": DRUMS, "bass": BASS, "chords": CHORDS, "lead": LEAD, "arp": ARP, "marble": MARBLE,
                       "drums bi": DRUMS}[colour]
                st = Image.open(os.path.join(self.sk.skin_dir, "fader_%s.png" % colour.split()[0]))
                k = min(FFRAMES - 1, max(0, int(round(self.sk.norm(i) * (FFRAMES - 1)))))
                fr = st.crop((0, k * FH, FW, k * FH + FH))
                im.paste(fr, (x + (SW - FW) // 2, y + 6), fr)
                d.text((x + SW // 2, y + 182), self.sk.text(i), font=font(18, False), fill=CAP, anchor="mm")
                d.text((x + SW // 2, y + 210), self.sk.params[i]["name"].upper(), font=font(15, False), fill=LABEL, anchor="mm")
            elif what == "sknob":
                x, y, i, when = a
                if when and not self.sk.when_ok(when):
                    continue
                cx = x + SKW // 2
                self.knob_frame(im, "knob_moog_64.png", SKS, x + (SKW - SKS) // 2, y + 2, self.sk.norm(i))
                d.text((cx, y + 78), self.sk.text(i), font=font(17, False), fill=CAP, anchor="mm")
            elif what == "names":
                path, when = a
                if self.sk.when_ok(when):
                    nm = Image.open(os.path.join(self.sk.skin_dir, path))
                    im.paste(nm, (0, 0), nm)
            elif what == "baked":
                path, x0, y0, when = a
                if self.sk.when_ok(when):
                    nm = Image.open(os.path.join(self.sk.skin_dir, path))
                    im.paste(nm, (x0, y0), nm)
            elif what == "readout":
                x, y, w, h, i, size = a
                t = "OK" if self.sk.params[i]["key"] == "status" else self.sk.text(i)   # (the plugin's text on the MPC)
                d.text((x + w // 2, y + h // 2), t, font=font(size, False), fill=(0xA6, 0xF5, 0xBF), anchor="mm")
            elif what == "button":
                x, y, i, step, on, off, when = a
                if when and not self.sk.when_ok(when):
                    continue
                lit = self.sk.value(i) == step
                im.paste(Image.open(os.path.join(self.sk.skin_dir, on if lit else off)), (x, y))
        return im


class Skin:
    def __init__(self, params, out):
        self.params = params
        self.keys = {p["key"]: i for i, p in enumerate(params)}
        self.out = out
        self.skin_dir = os.path.join(out, "Plugin Skins")
        os.makedirs(self.skin_dir, exist_ok=True)
        for art in ("knob_moog_76.png", "knob_moog_64.png", "fader_drums.png", "fader_bass.png", "fader_chords.png",
                    "fader_lead.png"):                      # (0.7.5, 0.7.6: knob_art.py's strips, committed)
            shutil.copy(os.path.join(os.path.dirname(os.path.abspath(__file__)), "art", art), self.skin_dir)
        self.images = {}
        self.taps = {}          # (0.6.7) a button component per picture, step and group size: [(name, definition)]
        self.repl = {}
        self.over = {}          # previews only: values other than the defaults

    def idx(self, key):
        if key not in self.keys:
            raise SystemExit("make_skin: no parameter %r" % key)
        return self.keys[key]

    def param(self, key):
        return self.params[self.idx(key)]

    def steps(self, i):
        p = self.params[i]
        return len(p["options"]) if p.get("options") else p["max"] + 1

    def value(self, i):
        return self.over.get(i, self.params[i].get("default", 0))

    def norm(self, i):
        n = self.steps(i)
        return self.value(i) / (n - 1) if n > 1 else 0.0

    def text(self, i):
        p = self.params[i]
        v = self.value(i)
        if p["key"].startswith("tz_"):
            return "%+d" % (v - 127)
        return str(p["options"][v]) if p.get("options") else str(v)

    def discrete(self, key):
        """A choice the MPC steps through as the plugin's options (data wheel, Q-Link, buttons)."""
        i = self.idx(key)
        self.repl[i] = self.param(key)["options"]

    def enabled(self, key, step):
        i = self.idx(key)
        self.discrete(key)
        return "IndexedEnabling/%d/%d/Parameter %d" % (step, self.steps(i), i)

    def when_ok(self, handles):
        for h in handles or ():
            _, s, n, par = h.split("/")
            i = int(par.split()[1])
            if self.value(i) != int(s):
                return False
        return True

    def tap_button(self, on, off, step, n, w, h):
        """The component of a button (0.6.7): the Button bound to Data, and a touch selecting Data's Q-Link bank."""
        k = (on, off, step, n, w, h)
        if k not in self.taps:
            data = O([("version", 2), ("onImage", on), ("offImage", off), ("buttonId", step), ("numButtonsInGroup", n),
                      ("handleName", "Data"), ("gestureBehaviour", "Instant")])
            self.taps[k] = ("button %d" % len(self.taps),
                            component([entry("button", "Button", data, bounds(0, 0, w, h))], [action("Mouse Down", "Q-Link")]))
        return self.taps[k][0]

    def button_images(self, w, h, text, col, small=False, tag=""):
        """A key cap with a lamp: off (dark lamp) and on (lit, glowing in the part colour); the text baked in; a pad's
        name (tag) in the top right corner (0.6.8). 0.7.6: black bakelite with a cream legend (Grumo's "A")."""
        k = (w, h, text, col, small, tag)
        if k in self.images:
            return self.images[k]
        n = len(self.images)
        names = ("btn%d_on.png" % n, "btn%d_off.png" % n)
        for lit, nm in zip((True, False), names):
            # (0.7.6, Grumo's "A": black bakelite, a lamp in the part colour, cream legend; drawn at 2x, then scaled down)
            z = 2
            big = Image.new("RGBA", (w * z, h * z), (0, 0, 0, 0))
            m = Image.new("L", (w * z, h * z), 0)
            ImageDraw.Draw(m).rounded_rectangle((z, z, w * z - 1 - 2 * z, h * z - 1 - 3 * z), 7 * z, fill=255)
            sh = Image.new("RGBA", big.size, (0, 0, 0, 0))
            ImageDraw.Draw(sh).rounded_rectangle((3 * z, 4 * z, w * z - 1, h * z - 1), 7 * z, fill=(0, 0, 0, 130))
            big.alpha_composite(sh)
            top_c, bot_c = ((0x38, 0x38, 0x3a), (0x16, 0x16, 0x17)) if lit else ((0x30, 0x30, 0x32), (0x11, 0x11, 0x12))
            grad = Image.new("RGBA", big.size)
            gd = ImageDraw.Draw(grad)
            for yy in range(h * z):
                t = yy / max(1, h * z - 1)
                gd.line((0, yy, w * z, yy), fill=tuple(int(a + (b - a) * t) for a, b in zip(top_c, bot_c)) + (255,))
            big.paste(grad, (0, 0), m)
            bd = ImageDraw.Draw(big)
            bd.rounded_rectangle((z, z, w * z - 1 - 2 * z, h * z - 1 - 3 * z), 7 * z, outline=(0x4a, 0x4a, 0x4d), width=z)
            ov = Image.new("RGBA", big.size, (0, 0, 0, 0))     # (blended: ImageDraw replaces pixels, alpha and all)
            ImageDraw.Draw(ov).rounded_rectangle((4 * z, 4 * z, w * z - 1 - 5 * z, int(h * z * 0.42)), 5 * z,
                                                 fill=(255, 255, 255, 12))
            big.alpha_composite(ov)
            lx, ly, lr = (11 * z, 11 * z, 4 * z) if small else (15 * z, 15 * z, 6 * z)   # the lamp, top left
            gr = 13 * z if small else 19 * z
            if lit:
                glow = Image.new("RGBA", big.size, (0, 0, 0, 0))
                gdr = ImageDraw.Draw(glow)
                for rr_ in range(gr, lr, -z):
                    a = int(210 * (1 - (rr_ - lr) / (gr - lr)) ** 2)
                    gdr.ellipse((lx - rr_, ly - rr_, lx + rr_, ly + rr_), fill=col + (a,))
                big.alpha_composite(glow)
            lamp = col if lit else tuple(int(c_ * 0.22) for c_ in col)
            bd.ellipse((lx - lr, ly - lr, lx + lr, ly + lr), fill=lamp, outline=(0, 0, 0), width=z)
            if lit:
                ov = Image.new("RGBA", big.size, (0, 0, 0, 0))
                ImageDraw.Draw(ov).ellipse((lx - lr // 2 - z, ly - lr // 2 - z, lx - z, ly - z), fill=(255, 255, 255, 140))
                big.alpha_composite(ov)
            im = big.resize((w, h), Image.LANCZOS)
            d = ImageDraw.Draw(im)
            size = 20 if small else 24
            f = font(size)
            t = text
            while f.getlength(t) > w - 12 and len(t) > 3:
                t = t[:-1]
            d.text((w / 2, h / 2 + 4), t, font=f, fill=(0xF6, 0xEC, 0xCF) if lit else (0x8E, 0x88, 0x7A), anchor="mm")
            if tag:
                d.text((w - 8, 10), tag, font=font(15, False), fill=col if lit else (0x8A, 0x85, 0x78), anchor="ra")
            im.save(os.path.join(self.skin_dir, nm))
        self.images[k] = names
        return names

    def write(self, pages, version, program_qlinks):
        tabs = [p.tab() for p in pages]
        tui = O([("pageData", O([
            ("version", 1),
            ("componentDefinitions", O([("version", 2), ("importFiles", []),
                                        ("localComponentDefinitions", [O([("key", k), ("value", v)])
                                                                       for k, v in library() + list(self.taps.values())])])),
            ("replacementStrings", [O([("key", "Parameter %d" % i), ("value", list(o))]) for i, o in sorted(self.repl.items())]),
            ("info", O([("version", 1), ("type", "CompleteDescription")])),
            ("tabs", tabs)]))])
        open(os.path.join(self.skin_dir, "TUI.json"), "w").write(dump(tui) + "\n")
        prog = O([("Q-Link %d" % (n + 1), self.idx(k) if k else -1) for n, k in enumerate(program_qlinks)])
        ql = O([("version", 4), ("info", O([("version", 1), ("type", "CompleteDescription")])),
                ("Screen Mode Q-Links", O([("version", 4), ("map", [p.qlink_map() for p in pages])])),
                ("Program Mode Q-Links", prog)])
        open(os.path.join(self.skin_dir, "Q-Links.json"), "w").write(dump(ql) + "\n")
        open(os.path.join(self.out, "version.xml"), "w").write(
            '<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n    <version>%s</version>\n'
            '    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n' % version)
        prev = os.path.join(self.out, "preview")
        os.makedirs(prev, exist_ok=True)
        for p in pages:
            p.preview().save(os.path.join(prev, "%s.png" % p.name.lower().replace(" ", "_")))


def build(params, out, version, params_extra):
    sk = Skin(params, out)
    sk.styles = params_extra["styles"]   # (0.7.1: the SUGGESTED page's text, from the core)
    pages = []

    # PLAY: the app's Play page
    pg = Page(sk, "PLAY", 0)
    pg.panel(16, 8, 300, 300, "GEN-1")
    pg.radio(30, 56, 130, 52, "source", 2)
    pg.radio(30, 120, 130, 52, "scale", 2)
    pg.knob(24, 176, "key")
    pg.knob(174, 176, "seed")
    pg.pad_tag("seed", "A05 NEW")
    pg.panel(328, 8, 690, 300, "GROOVE")
    for n, k in enumerate(("swing", "feel", "mutate", "fill_every", "space")):
        pg.knob(340 + n * 134, 50, k)
    pg.pad_tag("mutate", "A04")
    pg.label(470, 214, "changes")
    pg.radio(340, 236, 140, 56, "changes", 3)
    pg.panel(16, 318, 330, 302, "DENSITY", DRUMS)
    for n, (k, c) in enumerate((("drums_dens", "drums"), ("bass_dens", "bass"), ("chord_dens", "chords"), ("lead_dens", "lead"))):
        pg.bar(30 + n * 78, 358, k, c)
    pg.panel(358, 318, 660, 302, "PERFORM", LEAD)
    pg.button(372, 360, 200, 66, "hold_fill", 1, 2, "HOLD FILL", LEAD, momentary=True, toggle=True, tag="A01")
    pg.button(584, 360, 200, 66, "drop", 1, 2, "DROP", LEAD, momentary=True, toggle=True, tag="A02")
    pg.button(796, 360, 206, 66, "panic", 1, 2, "PANIC", MUTE, momentary=True, toggle=True, tag="A03")
    pg.radio(372, 434, 62, 48, "fill_type", 3, LEAD, gap=7, small=True)   # (0.7.0: what HOLD FILL plays)
    # (0.7.2) the MPC reports a touch and its let-go together, so on the page they are tap on, tap off (2026-12-13)
    pg.note(1004, 335, "tap: on · tap again: off · held: pads A01 A02")
    pg.knob(372, 490, "macro")
    pg.label(650, 498, "macro to")
    pg.radio(516, 522, 150, 56, "macro_to", 3)
    # (0.6.8: each group of four together on the page, so the MPC's outline around it reads)
    pg.qlinks = ["swing", "feel", "mutate", "fill_every", "drums_dens", "bass_dens", "chord_dens", "lead_dens",
                 "key", "seed", "source", "scale", "space", "changes", "macro", "macro_to"]   # (Fill type: by touch)
    pages.append(pg)

    # STYLE: genre first, then that genre's styles (Grumo, 2026-12-08)
    pg = Page(sk, "STYLE", 1)
    pg.panel(16, 8, 1002, 150, "GENRE")
    pg.radio(30, 44, 188, 48, "genre", 5, gap=8)   # (0.7.2: 48 px, the SDK 1.2's minimum touch target)
    pg.panel(16, 168, 1002, 452, "STYLE", DRUMS)
    pg.note(1004, 185, "pads: A06 style down · A07 style up")
    genres = sk.param("genre")["options"]
    # (0.10.0: every tile sets Styles, whose scale never changes; the nine genre pickers stay for old automation)
    names = sk.param("styles")["options"]
    for g in range(len(genres)):
        mine = [st for st, info in enumerate(sk.styles) if info["cat"] == g]
        assert len(mine) <= 25, "more styles in a genre than the page has room for"
        for n, st in enumerate(mine):
            pg.button(30 + n % 5 * 196, 210 + n // 5 * 82, 188, 74, "styles", st, len(names), names[st], DRUMS,
                      when=[sk.enabled("genre", g)], small=True)
    pg.qlinks = ["genre", "styles"]
    pages.append(pg)

    # STYLE's second page (0.7.1, round 54): the style guide's suggested instrument and sound for each part of the
    # style picked, with its tempo range and JV-1010 parts; one picture per style, shown while Style is on it
    pg = Page(sk, "SUGGESTED", 1, 1)
    pg.panel(16, 8, 1002, 612, "SUGGESTED SOUNDS FOR THE STYLE: STARTING POINTS TO TUNE BY EAR")
    pg.knob(30, 44, "genre")
    pg.knob(164, 44, "styles")
    pg.note(1004, 25, "pads: A06 style down · A07 style up")
    rows = [("DRUMS", DRUMS, 0), ("BASS + KICK", PART_COL["bass"], 1), ("CHORDS", PART_COL["chords"], 2),
            ("LEAD", LEAD, 3), ("ARP + MARBLE", PART_COL["arp"], 4), ("NOTE", TOP, 5)]
    jv_what = ["chords", "Marble", "arp: try", "lead: try"]

    def wrap(txt, f, width, lines_max):
        lines = [""]
        for wd in txt.split():
            t = (lines[-1] + " " + wd).strip()
            if f.getlength(t) <= width:
                lines[-1] = t
            elif len(lines) < lines_max:
                lines.append(wd)
            else:
                while f.getlength(lines[-1] + "...") > width and len(lines[-1]) > 1:
                    lines[-1] = lines[-1][:-1]
                lines[-1] += "..."
                break
        return lines
    big, mid, txt_f, lab_f = font(34), font(21, False), font(22, False), font(19)
    for k, (name, col, w) in enumerate(rows[:5]):   # (every style has these five: their names are on the page itself)
        pg.d.text((X(30), 196 + k * 68 + 2), name, font=lab_f, fill=col)

    def line(tag, xy, lines, f, col, when, step=24, label=None):
        """One picture per line of text, cut down to the text (see baked())."""
        for n, ln in enumerate(lines):
            im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
            d = ImageDraw.Draw(im)
            d.text((xy[0], xy[1] + n * step), ln, font=f, fill=col)
            if label and n == 0:
                d.text((X(30), xy[1] + 2), label[0], font=lab_f, fill=label[1])
            pg.baked("%s_%d" % (tag, n), im, when)
    for st, info in enumerate(sk.styles):
        when, tag = [sk.enabled("styles", st)], "s%02d" % st
        line(tag + "name", (X(312), 58), [info["name"]], big, TOP, when)
        lo, hi = info["bpm"]
        line(tag + "bpm", (X(312), 104), ["%d-%d BPM" % (lo, hi)], mid, LABEL, when)
        jv = ["%s %d %s" % (jv_what[k], n, nm) for k, (n, nm) in enumerate(info["jv"]) if n > 0]
        if jv:
            line(tag + "jv", (X(312), 134), wrap("JV-1010 GEN-1 Keys: " + " · ".join(jv), mid, X(1004) - X(312), 2), mid, LABEL, when)
        for k, (name, col, w) in enumerate(rows):
            t = info["sounds"][w]
            if t:
                line(tag + "r%d" % k, (X(196), 196 + k * 68), wrap(t, txt_f, X(1004) - X(196), 2), txt_f, (0xE6, 0xE8, 0xEA), when,
                     step=26, label=(name, col) if k == 5 else None)
    pg.qlinks = ["genre", "styles"]
    pages.append(pg)

    # PARTS: each part on / off, its instrument and channel; Band as the shortcut
    pg = Page(sk, "PARTS", 2)
    pg.panel(16, 8, 1002, 612, "PARTS")
    pg.note(1004, 25, "pads A09-A15: muted while held · A08 held too: solo")
    parts = [("drums", "Drums"), ("bass", "Bass"), ("chords", "Chords"), ("lead", "Lead"), ("arp", "Arp"), ("kick", "Kick"),
             ("marble", "Marble")]
    ch = {"drums": "drums_ch", "bass": "bass_ch", "chords": "chords_ch", "lead": "lead_ch", "arp": "arp_ch", "kick": "kick_ch",
          "marble": "marble_ch"}
    for n, (p, name) in enumerate(parts):
        x = 30 + n * 140
        pg.button(x, 52, 128, 70, p + "_on", 1, 2, name, PART_COL[p], toggle=True, tag="A%02d" % (9 + n))
        pg.knob(x - 1, 136, p + "_inst")
        pg.knob(x - 1, 276, ch[p])
    pg.label(110, 448, "band")
    pg.radio(30, 470, 182, 56, "band", 5)
    pg.qlinks = [p + "_inst" for p, _ in parts[:4]] + [p + "_inst" for p, _ in parts[4:]] + [None] + \
        [ch[p] for p, _ in parts[:4]] + [ch[p] for p, _ in parts[4:]] + ["band"]
    pages.append(pg)

    # DRUMS: the app's Drums page (Grids X and Y as two knobs, Grumo 2026-12-08)
    pg = Page(sk, "DRUMS", 3)
    pg.panel(16, 8, 430, 300, "DRUM MODE", DRUMS)
    pg.radio(30, 52, 132, 72, "drum_mode", 3, DRUMS, small=True)
    pg.panel(458, 8, 560, 300, "GRIDS", DRUMS)
    for n, k in enumerate(("grids_x", "grids_y", "chaos", "ghosts")):
        pg.knob(472 + n * 134, 60, k)
    pg.label(737, 228, "Grids X / Y / Chaos: drum mode Grids. Ghosts: soft snares in the gaps", 17)
    pg.label(737, 262, "Step locks: press this key again (GRID)", 17)
    pg.panel(16, 318, 430, 302, "DENSITY", DRUMS)
    pg.bar(30, 358, "drums_dens", "drums")
    for n, k in enumerate(("kick_dens", "snare_dens", "perc_dens")):
        pg.bar(130 + n * 100, 358, k, "drums bi")
    pg.panel(458, 318, 560, 302, "DRUM SET / SIMMONS", DRUMS)
    pg.radio(472, 360, 100, 56, "drum_set", 5, DRUMS, small=True)
    for n, k in enumerate(("simmons_ch", "simmons_1", "simmons_2")):
        pg.knob(472 + n * 134, 440, k)
    pg.knob(874, 440, "fill_every")
    pg.qlinks = ["grids_x", "grids_y", "chaos", "ghosts", "drums_dens", "kick_dens", "snare_dens", "perc_dens",
                 "simmons_ch", "simmons_1", "simmons_2", "fill_every", "drum_mode", "drum_set", "space", None]
    pages.append(pg)

    # GRID (0.6.3): the app's pattern grid for one drum lane (plugin 0.6.2's Grid lane, On 1-16, Out 1-16), the second
    # page on the DRUMS key; still (no running light: the MPC's screen thread pays for animation)
    pg = Page(sk, "GRID", 3, 1)
    pg.panel(16, 8, 1002, 170, "GRID LANE", DRUMS)
    pg.radio(30, 52, 114, 50, "grid_lane", 8, DRUMS, small=True)
    pg.panel(16, 188, 1002, 432, "STEPS", DRUMS)
    sw, sg, beat = 52, 6, 16                    # step width, gap, extra gap between beats
    x0g = 16 + (1002 - (16 * sw + 15 * sg + 3 * beat)) // 2
    pg.label(517, 230, "On: the step always plays", 18)
    pg.label(517, 390, "Out: the step never plays", 18)
    for st in range(16):
        x = x0g + st * (sw + sg) + (st // 4) * beat
        pg.button(x, 248, sw, 110, "on_%d" % (st + 1), 1, 2, str(st + 1), DRUMS, toggle=True)
        pg.button(x, 408, sw, 110, "out_%d" % (st + 1), 1, 2, str(st + 1), MUTE, toggle=True)
    pg.label(517, 552, "One lane at a time; each lane keeps its own steps. A step is On, Out or neither.", 17)
    pg.label(517, 580, "Conditions (A:B, PRE) stay in the app. Q-Links: On 1-16", 17)
    pg.qlinks = ["on_%d" % (st + 1) for st in range(16)]
    pages.append(pg)

    # SETUP: output, the test pattern, pads, report, CV
    pg = Page(sk, "SETUP", 4)
    pg.panel(16, 8, 500, 300, "OUTPUT")
    pg.label(110, 56, "routing")
    pg.radio(30, 74, 100, 52, "routing", 3, small=True)   # (0.8.0: 1 port, 4 ports, Per part)
    pg.label(110, 146, "timing")
    pg.radio(30, 164, 150, 52, "timing", 2)
    pg.knob(366, 60, "delay_ms")
    pg.label(110, 236, "blip")
    pg.radio(30, 252, 100, 48, "blip", 3, small=True)
    pg.panel(528, 8, 490, 300, "STATUS")
    pg.readout(546, 56, 454, 60, "status", 30)
    pg.label(660, 146, "source")
    pg.radio(546, 164, 110, 52, "source", 2, small=True)
    pg.label(900, 146, "report")
    pg.radio(800, 164, 96, 52, "report", 2, small=True)
    pg.label(773, 236, "cv out (Watch only reads while stopped)", 16)
    pg.radio(546, 252, 146, 48, "cv_out", 3, small=True)
    pg.panel(16, 318, 1002, 302, "TEST PATTERN AND PADS")
    pg.label(100, 362, "pattern")
    pg.radio(30, 380, 130, 52, "pattern", 2)
    pg.label(185, 452, "parts")
    pg.radio(30, 470, 64, 52, "parts", 5, small=True)
    for n, k in enumerate(("part_a_ch", "part_b_ch", "part_c_ch", "part_d_ch")):
        pg.knob(362 + n * 134, 360, k)
    pg.knob(882, 360, "pads_from")
    pg.qlinks = ["part_a_ch", "part_b_ch", "part_c_ch", "part_d_ch", "delay_ms", "routing", "timing", "blip",
                 "pads_from", "pattern", "parts", None, "source", "report", "cv_out", None]
    pages.append(pg)

    # TANZBAER and SOUNDS (0.6.1): the app's Control page on one function key, two sub-pages (press it again): the
    # Tanzbaer's offsets on its style sound, then any instrument's controls with their names
    sounds = params_extra["sounds"]
    cols, x0, dy = 8, 34, 128         # (0.6.8: rows 6 px further apart, the names under the values, not on them)

    def grid(pg, y0, keys, names, when, tag):
        if len(keys) > 3 * cols:
            raise SystemExit("make_skin: %s: %d controls, a page shows 24" % (tag, len(keys)))
        items = []
        for c, (k, nm) in enumerate(zip(keys, names)):
            x, y = x0 + (c % cols) * (SKW + 8), y0 + (c // cols) * dy
            pg.small_knob(x, y, k, when)
            items.append((x + SKW // 2, y + SKH + 1, nm))
        pg.names(tag, items, when, wrap=int((SKW + 8) * SX) - 10)

    tz = [p["key"] for p in params if p["key"].startswith("tz_")]
    pg = Page(sk, "TANZBAER", 5, 0)
    pg.panel(16, 8, 1002, 612, "TANZBAER: OFFSETS ON THE STYLE'S SOUND", DRUMS)
    pg.label(517, 60, "0 = the style's own sound. Tunings follow the key. Other instruments: press this key again", 18)
    grid(pg, 110, tz, [sk.param(k)["name"][3:] for k in tz], None, "tanzbar")
    pg.qlinks = tz[:16]
    pages.append(pg)

    pg = Page(sk, "SOUNDS", 5, 1)
    pg.panel(16, 8, 1002, 140, "SOUNDS OF", TOP)
    pg.radio(30, 44, 188, 48, "sounds_of", 5, gap=6, small=True)   # (0.7.2: 48 px)
    pg.panel(16, 156, 1002, 464, "CONTROLS", TOP)
    for inst, snd in enumerate(sounds):
        when = [sk.enabled("sounds_of", inst)]
        if inst == 0:
            pg.names("i0", [(517, 370, "The Tanzbaer's knobs are on the TANZBAER page (press the key again)")], when,
                     wrap=900, size=22, rows=3)
        elif snd["controls"]:
            grid(pg, 196, ["sound_%d" % (c + 1) for c in range(len(snd["controls"]))], snd["controls"], when, "i%d" % inst)
        else:
            pg.names("i%d" % inst, [(517, 370, "No controls for %s: it is played by hand" % snd["name"])], when,
                     wrap=900, size=22, rows=3)
    pg.qlinks = ["sound_%d" % (c + 1) for c in range(16)]
    pages.append(pg)

    program = ["styles", "key", "scale", "seed", "swing", "feel", "mutate", "macro",
               "drums_dens", "bass_dens", "chord_dens", "lead_dens", "fill_every", "space", "band", "changes"]
    # 0.6.9: the app's other settings (Grumo, 2026-12-10), a page more on four keys
    pg = Page(sk, "SONG", 0, 1)
    pg.panel(16, 8, 1002, 300, "SONG AND PARTS")
    for n, k in enumerate(("phrase", "with_kick", "voicing", "make_room")):
        pg.knob(30 + n * 150, 52, k)
    pg.label(800, 110, "With kick: the bass", 17)
    pg.label(800, 140, "Voicing, Make room: the chords", 17)
    pg.label(800, 170, "Phrase: bars per phrase", 17)
    pg.panel(16, 318, 1002, 302, "MARBLE", MARBLE)
    for n, k in enumerate(("spread", "bias", "shape", "steps", "shuffle", "length")):
        pg.knob(30 + n * 134, 362, k)
    pg.button(850, 360, 152, 60, "memory", 1, 2, "MEMORY", MARBLE, toggle=True)
    pg.radio(850, 432, 152, 52, "rhythm", 1, MARBLE, small=True)
    pg.qlinks = ["phrase", "with_kick", "voicing", "make_room", "spread", "bias", "shape", "steps",
                 "shuffle", "length", "rhythm", "memory"]
    pages.append(pg)

    pg = Page(sk, "PART SET", 2, 1)
    pg.panel(16, 8, 1002, 612, "PART SETTINGS")
    pg.note(1004, 25, "drum mode: DRUMS page")
    cols = [("drums", None), ("bass", "bass"), ("chords", "chords"), ("lead", "lead"), ("arp", "arp"), ("kick", "kick"),
            ("marble", "marble")]
    for n, (p, k) in enumerate(cols):
        x = 30 + n * 140 - 1
        if k:
            pg.knob(x, 52, k + "_mode")
        pg.knob(x, 190, p + "_var")
        pg.knob(x, 328, "chance" if p == "marble" else p + "_flair")
        if k:
            pg.knob(x, 466, k + "_oct")
    pg.qlinks = [q for p in ("bass", "chords", "lead", "arp") for q in (p + "_mode", p + "_var", p + "_flair", p + "_oct")]
    pages.append(pg)

    pg = Page(sk, "EXTRAS", 3, 2)
    pg.panel(16, 8, 600, 300, "HATS AND HITS", DRUMS)
    pg.label(100, 56, "hats")
    pg.radio(30, 72, 136, 52, "hats", 4, DRUMS, small=True)
    for n, k in enumerate(("hat_straight", "flam", "ratchets", "hat_level")):   # (0.9.0: Hat level)
        pg.knob(30 + n * 146, 150, k)
    pg.panel(628, 8, 390, 300, "SWITCHES", DRUMS)
    for n, (k, t) in enumerate((("pocket", "POCKET"), ("sound_locks", "SOUND LOCKS"), ("bell_line", "BELL LINE"),
                                ("euclidean", "EUCLIDEAN"), ("open_hats", "OPEN HATS"))):
        pg.button(642 + (n % 2) * 184, 52 + (n // 2) * 64, 176, 56, k, 1, 2, t, DRUMS, toggle=True, small=True)
    pg.label(823, 244, "grids clock", 16)
    pg.radio(642, 256, 118, 48, "grids_clock", 3, DRUMS, small=True)   # (0.7.2: 48 px)
    pg.panel(16, 318, 1002, 302, "GRIDS: LENGTH AND ROTATION (EUCLIDEAN), ACCENT", DRUMS)
    grids = ["bd_length", "sd_length", "hh_length", "bd_rotation", "sd_rotation", "hh_rotation", "bd_accent", "sd_accent",
             "hh_accent"]
    for n, k in enumerate(grids):
        pg.knob(26 + n * 104 + (n // 3) * 16, 368, k)
    pg.label(517, 540, "Pocket: Cut-A-Dor's pocket on the styles' drums, by Feel. Sound locks: the Tanzbaer, some styles", 16)
    pg.label(517, 568, "Bell line on: the cowbell plays a line in every style (off: as the style has it). Open hats: loudest hats open", 16)
    pg.qlinks = ["hat_straight", "flam", "ratchets", "hats"] + grids[0:3] + ["hat_level"] + grids[3:6] + [None] + grids[6:9] + [None]
    pages.append(pg)

    # DRUMS' fourth page (0.7.3, Grumo 2026-12-19): the note each drum lane sends, as on the app's Drums page
    pg = Page(sk, "NOTES", 3, 3)
    pg.panel(16, 8, 1002, 612, "DRUM NOTES: THE NOTE EACH LANE SENDS (C-2 = 0)", DRUMS)
    lanes = ["kick_note", "snare_note", "rim_note", "clap_note", "ch_hat_note", "oh_hat_note", "lo_tom_note",
             "hi_tom_note", "lo_conga_nt", "hi_conga_nt", "cowbell_note", "claves_note", "cymbal_note",
             "simmons_1", "simmons_2"]   # (parameter names: 12 characters at most)
    lanes += ["cowbell_ch", "cowbell_oct"]   # (0.7.4: the cowbell to its own channel, as pitched notes)
    for n, k in enumerate(lanes):
        pg.knob(26 + (n % 6) * 166, 52 + (n // 6) * 172, k)
    pg.label(517, 562, "On the ST-224 the kit lanes play its pads; the Simmons keep their notes. Defaults: the Tanzbaer's", 16)
    pg.label(517, 588, "Cowbell ch: off the Tanzbaer to that channel, as pitched notes (Bell line's, or the key's root)", 16)
    pg.qlinks = lanes[0:4] + lanes[4:8] + lanes[8:12] + [lanes[12], "cowbell_ch", "cowbell_oct", None]   # (Simmons: DRUMS)
    pages.append(pg)

    pg = Page(sk, "GEAR", 4, 1)
    pg.panel(16, 8, 1002, 180, "MBASE KICK AND THE LEAD'S BEND")
    for n, k in enumerate(("mbase_xpose", "mbase_tune", "mbase_lowest", "bend_range")):
        pg.knob(30 + n * 150, 44, k)
    pg.label(830, 90, "MBase tune: CC 101 at start", 17)
    pg.label(830, 120, "Bend range: as the lead's patch", 17)
    # (0.7.0) a velocity offset for each part, only while it plays the JV-1010 (Grumo)
    pg.panel(16, 196, 1002, 180, "JV-1010: VELOCITY OFFSET OF EACH PART WHILE IT PLAYS THE JV")
    jv = [("drums", "jv_drums"), ("bass", "jv_bass"), ("chords", "jv_chords"), ("lead", "jv_lead"), ("arp", "jv_arp"),
          ("kick", "jv_kick"), ("marble", "jv_marble")]
    for n, (_, k) in enumerate(jv):
        pg.knob(30 + n * 140 - 1, 232, k)
    pg.panel(16, 384, 1002, 236, "ST-224: HIT LEVELS, PAD HOLD, CHOPS", DRUMS)
    pg.radio(30, 424, 130, 48, "st_levels", 3, DRUMS, small=True)
    pg.button(470, 424, 150, 48, "chops", 1, 2, "CHOPS", DRUMS, toggle=True, small=True)
    pg.radio(30, 484, 100, 48, "st_hold", 6, DRUMS, small=True)
    pg.label(736, 508, "pad hold", 16)
    pg.radio(30, 544, 100, 48, "chop_length", 5, DRUMS, small=True)
    pg.label(628, 568, "chop length", 16)
    pg.knob(800, 422, "chop_ch")
    pg.knob(910, 422, "rearrange")
    pg.qlinks = ["mbase_xpose", "mbase_tune", "mbase_lowest", "bend_range"] + [k for _, k in jv[:4]] + \
        [k for _, k in jv[4:]] + [None] + ["chops", "chop_length", "chop_ch", "rearrange"]
    pages.append(pg)

    pages.sort(key=lambda p: (p.fn, p.sub))
    sk.write(pages, version, program)
    # a second SOUNDS preview: the Monologue's controls
    sk.over = {sk.idx("sounds_of"): 4}
    pages[-1].preview().save(os.path.join(out, "preview", "sounds_monologue.png"))
    sk.over = {sk.idx("sounds_of"): 5}
    pages[-1].preview().save(os.path.join(out, "preview", "sounds_jv1010.png"))
    # a GRID example: the snare lane with steps forced and silenced
    grid_pg = next(p for p in pages if p.name == "GRID")
    sk.over = {sk.idx("grid_lane"): 1, sk.idx("on_5"): 1, sk.idx("on_13"): 1, sk.idx("on_16"): 1, sk.idx("out_12"): 1}
    grid_pg.preview().save(os.path.join(out, "preview", "grid_snare.png"))
    sk.over = {}
    # (0.7.1) the SUGGESTED page for a style with a note: Dubstep
    sug_pg = next(p for p in pages if p.name == "SUGGESTED")
    sk.over = {sk.idx("styles"): next(n for n, st in enumerate(sk.styles) if st["name"] == "Dubstep")}
    sug_pg.preview().save(os.path.join(out, "preview", "suggested_dubstep.png"))
    return pages


if __name__ == "__main__":
    extra = json.load(open(sys.argv[1]))
    params = extra["params"]
    out = sys.argv[2]
    pages = build(params, out, sys.argv[3], extra)
    print("skin: %d pages -> %s" % (len(pages), out))
