#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""0.5.7: the plugin's instrument table (plugin.c INST, INST_DEFAULT) must match the app's (Store.kt INSTRUMENTS,
DEFAULT_TARGET): same keys in the same order, devices and default channels. Run by test/run.sh."""
import re
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
kt = (here / "../../android/app/src/main/java/com/grum0/gen1/Store.kt").read_text()
c = (here / "../plugin.c").read_text()
app = re.findall(r'Instrument\("([^"]+)",\s*"[^"]*",\s*F\.(DV_\w+),\s*(\d+)\)', kt)
plug = re.findall(r'\{\s*"([^"]+)",\s*"[^"]*",\s*(DV_\w+),\s*(\d+)\s*\}', c.split("INST[] = {", 1)[1].split("};", 1)[0])
tgt_app = re.search(r"DEFAULT_TARGET\s*=\s*listOf\(([^)]*)\)", kt).group(1)
tgt_plug = re.search(r"INST_DEFAULT\[GEN_NPARTS\]\s*=\s*\{([^}]*)\}", c).group(1)
nums = lambda t: [int(x) for x in re.findall(r"\d+", t)]
bad = []
if not app or app != plug:
    bad.append(f"instruments differ:\n  app    {app}\n  plugin {plug}")
if nums(tgt_app) != nums(tgt_plug):
    bad.append(f"default targets differ: app {nums(tgt_app)}, plugin {nums(tgt_plug)}")
if bad:
    print("mpc check_instruments: " + "\n".join(bad))
    sys.exit(1)
print(f"mpc check_instruments: {len(app)} instruments match the app")
