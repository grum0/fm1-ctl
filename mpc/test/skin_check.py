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
for m in re.finditer(r'"buttonId": (\d+),\s*"numButtonsInGroup": (\d+),\s*"handleName": "(?:ResetOnGestureEnd/)?Parameter (\d+)"', t):
    b, k, i = map(int, m.groups())
    opts = params[i].get("options") or []
    if (k != 1 and k != len(opts)) or b >= max(k, 2):
        bad.append("button %d of %d on %s (%d choices)" % (b, k, params[i]["key"], len(opts)))
for img in set(re.findall(r'"(?:image|onImage|offImage)": "([^"]+)"', t)):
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
    for k, v in tab["Q-Links"].items():
        if v >= n:
            bad.append("tab %d %s -> %d" % (tab["Tab"], k, v))
if "<uiversion>0.1.0.0</uiversion>" not in open(os.path.join(out, "version.xml")).read():
    bad.append("version.xml: uiversion")
if bad:
    print("mpc skin_check:\n  " + "\n  ".join(bad))
    sys.exit(1)
print("mpc skin_check: %d tabs, all bindings fine" % len(q["Screen Mode Q-Links"]["map"]))
