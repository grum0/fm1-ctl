# Archive: historical project notes

These files are copies of planning notes and design docs from the claude.ai Project behind GEN-1, moved here on
2026-12-10 when the Project was cleaned up (the last one on 2026-12-24). **They are historical**: they record what was decided, measured and
designed at the time, and the build status they quote is from the day they were written. Nothing here is current
guidance. The code, `android/README.md`, `mpc/README.md`, `mpc/porttest-readme.txt`, git and the version tags
(`v*` for the app, `mpc-v*` for the plugin) are the record of what was built.

| File | What it was | Where it lives on |
|---|---|---|
| `gen1-tanzbar-sweep-results.md` | Analysis of the Tanzbär Lite sweep recording (2026-11-18): tune tables, decay times, the melodic-cowbell decision | The tune and decay tables are `android/tools/tanzbar/measured.tsv` (the same values; the kick's ">2000 ms" at CC 127 is written 3000) |
| `gen1-jv1010-make_perf.py` | The chat builder for the JV-1010 performance "GEN-1 Keys" (USER:01) | `android/tools/jv1010/make_jv.py` with `perf.tsv` writes the same `.syx` byte for byte (630 bytes, checked 2026-12-10). It doesn't write this script's `.mid` copy of the SysEx |
| `gen1-grids-source-notes.md` | What Mutable Instruments' Grids source does, and the plan for the full Grids controls (built 0.5.3, aligned 0.5.4) | `app/gen.c`, `app/grids_tables.h` |
| `gen1-cowbell-styles.md` | Tanzbär pitch options and the four melodic-cowbell styles, batch [D] (built 0.3.2-0.3.3) | Their "not built" items are in the Project's `fm1-build-status.md` |
| `gen1-style-batch-c.md`, `gen1-style-batch-e.md` | Designs of Latin freestyle (built 0.4.5) and Punk-funk, Acid techno, Classic disco (built 0.5.2) | Their "not built" items are in the Project's `fm1-build-status.md` |
| `gen1-skeuo-asset-sources.md` | Sources, licences and the Blender first pass for the V4 look's control images | The reskin (app 0.7.0-0.7.4) drew everything in code; this is still the reference if rendered images are wanted |
| `gen1-priorities-2026-12-09.md` | The work order and every decision, round by round, as of 2026-12-09 | Rewritten short in the Project (decisions that still apply) |
| `gen1-round-plan-2026-12-09.md` | When each round ran, the Full reset plan, the rounds table with commits and runs | Rewritten short in the Project (the operating rules) |
| `gen1-android-app-2026-12-09.md` | The Android app's status doc up to 0.7.7: what each version changed and why, decisions, the ST-224's facts, the tablet roadmap, the review's findings (archived 2026-12-24) | Rewritten short in the Project (the parts still in use); versions from 0.2.1 on in `android/README.md` |
