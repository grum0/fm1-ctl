/* SPDX-License-Identifier: GPL-3.0-only */
/* The app's preset slots on the MPC (0.5.0): the JSON file the app exports (Rig -> Preset slots -> Export), read
 * from a folder on the stick. Only "name" and the "settings" object are used: GEN-1's settings by their stable names
 * ("STYLE", "PART0+13"), as the app saves them. Read on the host's thread when the plugin loads, never while
 * playing; the audio thread only reads the finished table. */
#ifndef GEN1_MPC_PRESETS_H
#define GEN1_MPC_PRESETS_H

#include <stddef.h>
#include <stdint.h>

#define UPS_MAX 32           /* slots listed (the app keeps 16) */
#define UPS_NAME 25          /* name kept, ending included */
#define UPS_VALS 512         /* settings kept per slot (the engine has fewer) */

typedef struct {
    char name[UPS_NAME];
    int n;
    int16_t id[UPS_VALS];
    int32_t val[UPS_VALS];
} ps_slot;

/* A setting's id from its stable name, -1 if unknown (the engine's eng_field_find through the bridge). */
typedef int (*ps_find_fn)(const char *name);

/* One file's text into a slot: 1 if it is a slot (an object with a "settings" object), 0 if not. Names the engine
 * doesn't know are skipped; a setting given twice keeps the last. The name is cut to fit and kept to printable
 * ASCII (the MPC's screen); a slot without one is called `fallback`. Never reads past `len`. */
int ps_parse(const char *text, size_t len, ps_find_fn find, const char *fallback, ps_slot *out);

/* The slots in `dir` (files ending in .json, not hidden ones like macOS's "._" copies), sorted by name; at most
 * `max`. Returns how many. Host's thread only (it reads files). */
int ps_scan(const char *dir, ps_find_fn find, ps_slot *slots, int max);

#endif
