# GEN-1 skeuomorphic look (V4): control images, sources, textures and fonts

Researched 2026-11-18 (Grumo asked). Goes with the tablet roadmap's item 6 in `gen1-android-app.md` (work order item 8 in `gen1-priorities.md`; hybrid build: knob skirt and cap, fader cap and button caps as rendered images, everything else drawn in code). **Read this doc when the V4 round starts.**

## Mock-up V5 (2026-11-18)
Artboard "V5" on the mock-up canvas (https://claude.ai/artifact/8AypcCHjV4FDdJUDo4swiR, file `project/Main-v5.dc.html`, to the right of V4 and the Rig page). V4's Play page with the **Blender control images** (uploaded to the canvas as assets: knob, fader cap, the three button caps up and pressed, used as 9-slice images) and the Play-page items decided or built since V4:
- Top bar: **Panic** button (built in 0.3.1), **Changes at** NOW / 1 BAR / 4 BAR (quantised style and key changes, planned).
- Drums: **Cowbell pitch** STYLE / FIXED / MELODY (0.3.2, today a Rig setting; shown on the panel as a suggestion), **per-lane-group density knobs** Kick / Snare / Perc beside Density (planned with full Grids controls), the Tanzbär channel in the name strip.
- Mixer: a **LOCK** button per part (lock a part, planned); faders a little shorter to fit.
- Not on it (Rig or later pages): Grids per-voice and Euclidean controls, Marble upgrade controls, the tempo-follows-style switch, output delay.
- Still a static knob image: the turning-teeth filmstrip and rubber skirt wait for the V4 round (below).

## To do in the V4 round (Grumo, 2026-11-18; not before)
- **Knob teeth must turn with the knob.** Replace the static `ctl_knob` with a **filmstrip**: the knob rotated in Blender across its 270° travel, one frame per step (suggest 64–128 frames; the app picks the frame for the value). Light and shadow stay fixed in the scene, so the cap's brushed highlights stay with the light while the knurl moves, as on a real knob. The pointer stays drawn in code (accent colour) on top. Check memory: frames × size² × 4 bytes per density (64 × 216² px at hdpi ≈ 12 MB uncompressed; consider fewer frames, a smaller crop of only the turning part, or one density loaded).
- **Rubber skirt** ("always welcome"): the knurled skirt in soft black rubber (matte, rough, no coat, slightly rounded teeth) instead of the current glossy plastic.
- Then commit scripts to `android/tools/render_controls/` and drawables to `android/app/src/main/res/`.

## Control images: first pass made (2026-11-18)
Grumo said to use Blender or any tool. Rendered in **Blender 5.3** (`pip install bpy` works in the sandbox) with our own geometry and procedural materials: no third-party art, so the images are under the app's licence (GPL-3.0-only) and need no extra credit. Sent to Grumo as `gen1-controls-v1.zip` (scripts `render_controls.py`, `export_android.py`, `preview.py`; 4x masters; `drawable-hdpi…xxxhdpi`; README; preview). **Not committed to the repo yet.** The sandbox copy does not persist: if the zip is not at hand, rebuild from these notes (the 4x images are also on the mock-up canvas as assets).
- Parts (dp, V4 sizes): `ctl_knob` (52, 72-tooth knurled skirt and spun-aluminium cap, 72×72 image), `ctl_fader_cap` (30×22, concave ribbed grip with centre groove, 42×36), button caps as horizontal 9-patches `ctl_btn` (44 tall, radius 7), `ctl_btn_small` (24, r 5), `ctl_btn_big` (64, r 11), each with a `_pressed` state. 7 dp shadow margin on every image; knob and fader drawn 2.5 dp above centre.
- How: top-down orthographic camera, 1 unit = 1 dp, rendered at 4x, Cycles, transparent film with a shadow catcher; three sun lamps (key from the top-left, fill, rim) so flat parts shade the same along X (needed for the 9-patches); V4 hex colours converted sRGB → linear. 9-patch export fades the cap ends into the centre column over 6 dp (light bouncing off the ends made them ~1% lighter, which showed as a seam).
- Code still draws: knob pointer and scale, fader slot and accent line, LEDs and glow, bezels, labels, step pads and the rest.
- hdpi = Galaxy Tab A9+ (1280×800 dp). Not yet checked on the tablet.

## Licence filter
The app is GPL-3.0-only, so bundled art must be CC0, CC BY 4.0 or CC BY-SA 4.0 (credited in About and `android/README.md`); fonts OFL-1.1. Avoid "royalty-free, no redistribution" packs: the APK and the public repo redistribute the files. The design rule also stands: **our own designs**, so third-party knob art is reference or a starting point to modify, not the final look.

## Tools
- **Blender** (free; used for the first pass).
- **KnobMan / WebKnobMan** (g200kg): knob, slider and switch designer in the browser; exports frames or strips. https://g200kg.com/en/webknobman/
- **Knob Gallery** (same site): shared `.knob` files, each CC0 or CC BY 4.0; check the item's licence and credit line. https://g200kg.com/en/webknobman/gallery.php
- **StripKit** (VybeCode DSP, MIT): one PNG to a rotated filmstrip (not needed if Blender renders the strip).

## Free assets (licence checked)
- **Poly Haven** (CC0): metal textures and HDRIs for Blender lighting. https://polyhaven.com
- **ambientCG** (CC0): metal, plastic and rubber textures (step pads, rubber skirt).
- **OpenGameArt, "Audio knobs, button, sliders etc." by Osmic**: **CC BY 3.0** (prefer 4.0/CC0; check compatibility before bundling). https://opengameart.org/content/audio-knobs-button-sliders-etc
- **Noisehead Analog Knob-Kit 01/02** (HISE forum, Straticah): **no licence stated**; reference only.

## Fonts (all OFL-1.1, bundle + credit)
- Barlow Condensed (labels), Share Tech Mono (displays): Google Fonts.
- **DSEG7** (keshikan) for the 7-segment tempo display; reserved font name "DSEG". https://github.com/keshikan/dseg

## Paid packs (not suitable)
UI Mother, Realgrooves "JUCE UI Kit", Detent, Medialoot: royalty-free but forbid redistributing the files, which clashes with a GPL repo.
