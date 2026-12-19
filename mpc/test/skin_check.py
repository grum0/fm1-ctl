#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""0.6.0: checks the generated skin (skin/build_skin.sh output) against the plugin's parameter list: every bound
parameter exists, choice groups and IndexedEnabling counts equal the parameter's choices, every image exists, the
Q-Link maps name real parameters, version.xml has the UI version the MPC accepts. usage: skin_check.py <skin out dir>"""
import json
import os
import re
import sys

out = sys.argv[1]
skin = os.path.join(out, "Plugin Skins")
here = os.path.dirname(os.path.abspath(__file__))
params = json.load(open(os.path.join(here, "..", "skin", "build", "params.json")))["params"]
n = len(params)
t = open(os.path.join(skin, "TUI.json")).read()
json.loads(t)
bad = []
for i in map(int, re.findall(r"Parameter (\d+)", t)):
    if i >= n:
        bad.append("Parameter %d past the last (%d)" % (i, n - 1))
for s, k, i in (tuple(map(int, m)) for m in re.findall(r"IndexedEnabling/(\d+)/(\d+)/Parameter (\d+)", t)):
    if k != len(params[i].get("options") or []) or s >= k:
        bad.append("IndexedEnabling %d/%d on %s" % (s, k, params[i]["key"]))
doc = json.loads(t)["pageData"]
defs = {d["key"]: d["value"] for d in doc["componentDefinitions"]["localComponentDefinitions"]}
BUILTIN = {"Button", "Knob", "Slider", "Label", "Image", "Focus", "KnobOverlay"}


def rect(e):
    x, y, w, h = map(int, e["bounds"]["bounds"].split())
    return x, y, x + w, y + h


def param_of(e, handle):
    """An entry's handle as a parameter index (through its remap), or None."""
    for m in e["handle remapping"]["map"]:
        if m["key"] == handle:
            handle = m["value"]
    m = re.match(r"(?:ResetOnGestureEnd/)?Parameter (\d+)$", handle)
    return int(m.group(1)) if m else None


for tab in doc["tabs"]:
    kids = tab["componentDefinition"]["componentsData"]
    qb = tab["qlinkBoundsData"]                 # (0.6.8: a rectangle per Q-Link group, as every working skin has)
    if not qb or any(not (0 <= int(r.split()[0]) and 0 <= int(r.split()[1]) and
                          int(r.split()[0]) + int(r.split()[2]) <= 1280 and int(r.split()[1]) + int(r.split()[3]) <= 628)
                     for r in qb):
        bad.append("%s: Q-Link outlines %s" % (tab["tabName"], qb))
    touch = []                                  # (0.6.7) what a finger can reach, in paint order
    for e in kids:
        typ, data = e["componentData"]["type"], e["componentData"]["data"]
        if typ not in BUILTIN and typ not in defs:
            bad.append("%s: unknown component %r" % (tab["tabName"], typ))
            continue
        buttons = [(data, param_of(e, data["handleName"]))] if typ == "Button" else \
            [(c["componentData"]["data"], param_of(e, c["componentData"]["data"]["handleName"]))
             for c in defs.get(typ, {}).get("componentsData", []) if c["componentData"]["type"] == "Button"]
        for b, i in buttons:
            k, bid = b["numButtonsInGroup"], b["buttonId"]
            opts = params[i].get("options") or [] if i is not None else []
            if i is None or (k != 1 and k != len(opts)) or bid >= max(k, 2):
                bad.append("%s: button %d of %d on %s" % (tab["tabName"], bid, k, params[i]["key"] if i is not None else "?"))
        if typ in ("Image", "Label"):           # a picture or text over a control takes its touches (0.6.6's TANZBAER)
            r = rect(e)
            for name, q in touch:
                if r[0] < q[2] and q[0] < r[2] and r[1] < q[3] and q[1] < r[3]:
                    bad.append("%s: %s lies over %s" % (tab["tabName"], e["componentData"]["name"], name))
                    break
            if typ == "Image" and not data.get("image"):   # (0.7.2, SDK 1.2: no picture name can crash the MPC)
                bad.append("%s: %s: an Image with no picture" % (tab["tabName"], e["componentData"]["name"]))
        elif typ == "Button" or defs.get(typ, {}).get("actions"):
            touch.append((e["componentData"]["name"], rect(e)))
            r = rect(e)                         # (0.7.2: the SDK 1.2's minimum touch target, 48 x 48)
            if min(r[2] - r[0], r[3] - r[1]) < 48:
                bad.append("%s: %s is %dx%d, under 48 px" % (tab["tabName"], e["componentData"]["name"], r[2] - r[0], r[3] - r[1]))
            if typ != "Button" and not any(a["onAction"] == "Mouse Down" and a["handler"] == "Q-Link" for a in defs[typ]["actions"]):
                bad.append("%s: %s: a touch doesn't select its Q-Link" % (tab["tabName"], e["componentData"]["name"]))
for img in set(re.findall(r'"(?:image|onImage|offImage|filmStrip)": "([^"]+)"', t)):   # (0.7.5: knob strips too)
    if img and not os.path.exists(os.path.join(skin, img)):
        bad.append("missing image " + img)
for rs in json.loads(t)["pageData"]["replacementStrings"]:
    i = int(rs["key"].split()[1])
    if len(rs["value"]) != len(params[i].get("options") or []):
        bad.append("replacementStrings for " + params[i]["key"])
keys = {}                                       # (0.6.3) each function key's sub-pages: 0, 1, .. once each
for tab in json.loads(t)["pageData"]["tabs"]:
    keys.setdefault(tab["fnKeyIndex"], []).append(tab["fnKeySubIndex"])
for fn, subs in keys.items():
    if sorted(subs) != list(range(len(subs))):
        bad.append("function key %d: sub-pages %s" % (fn, subs))
if sorted(keys) != list(range(len(keys))):
    bad.append("function keys %s" % sorted(keys))
q = json.load(open(os.path.join(skin, "Q-Links.json")))
tabs = sorted((fn + 1, s + 1) for fn, subs in keys.items() for s in subs)
if sorted((m["Tab"], m["SubTab"]) for m in q["Screen Mode Q-Links"]["map"]) != tabs:
    bad.append("Q-Link maps don't match the pages")
for tab in q["Screen Mode Q-Links"]["map"]:
    if tab["Bank Direction"] != "Column":      # (0.6.7: as the SDK's and Akai's skins; "Row" left the Live II's empty)
        bad.append("tab %d.%d: Bank Direction %s" % (tab["Tab"], tab["SubTab"], tab["Bank Direction"]))
    for k, v in tab["Q-Links"].items():
        if v >= n:
            bad.append("tab %d %s -> %d" % (tab["Tab"], k, v))
if "<uiversion>0.1.0.0</uiversion>" not in open(os.path.join(out, "version.xml")).read():
    bad.append("version.xml: uiversion")
if bad:
    print("mpc skin_check:\n  " + "\n  ".join(bad))
    sys.exit(1)
print("mpc skin_check: %d tabs, all bindings fine" % len(q["Screen Mode Q-Links"]["map"]))
