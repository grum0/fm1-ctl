#!/bin/sh
# Two cheap checks that catch what the Android build cannot: that Kotlin and C agree on the native functions (or the
# app dies at start with UnsatisfiedLinkError), that Fields.kt is what gen_fields.c makes of the headers now, and that
# app/style_grids.h is what make_grids.py makes of the style grids, tanz_data.h what make_tanz.py makes of the
# Tanzbär profile, JvData.kt, jv_data.h and jv1010_user01.syx what make_jv.py makes of the JV-1010 tables, and
# sound_data.h what make_sounds.py makes of the suggested sounds (0.7.9), and app/snd_kits.h what make_kits.py makes
# of the built-in sampler's sounds and kits, the sound files in assets/kits as listed (0.10.0), and app/snd_fm.h and
# the Volca FM bank what make_volcafm.py makes of the GEN-1 Styles voices (0.13.0), and patch_data.h what
# make_patches.py makes of the styles' own sounds (0.26.0).
cd "$(dirname "$0")/.." || exit 1
kt=app/src/main/java/com/grum0/gen1/Native.kt
c=app/src/main/cpp/gen1_jni.c
bad=0
for n in $(sed -n 's/^ *external fun \([A-Za-z0-9_]*\).*/\1/p' "$kt"); do
    grep -q "JNICALL J($n)" "$c" || { echo "Kotlin has $n, gen1_jni.c does not"; bad=1; }
done
for n in $(sed -n 's/.*JNICALL J(\([A-Za-z0-9_]*\)).*/\1/p' "$c"); do
    grep -q "external fun $n(" "$kt" || { echo "gen1_jni.c has $n, Native.kt does not"; bad=1; }
done
cc -I../app -Iapp/src/main/cpp -o /tmp/gen_fields_check tools/gen_fields.c || exit 1
/tmp/gen_fields_check | cmp -s - app/src/main/java/com/grum0/gen1/Fields.kt || { echo "Fields.kt is out of date: run tools/gen_fields.sh"; bad=1; }
/tmp/gen_fields_check names | cmp -s - app/src/main/cpp/field_names.h || { echo "field_names.h is out of date: run tools/gen_fields.sh"; bad=1; }
python3 ../app/styles/make_grids.py --check || bad=1
python3 tools/tanzbar/make_tanz.py --check || bad=1
python3 tools/jv1010/make_jv.py --check || bad=1
python3 tools/sounds/make_sounds.py --check || bad=1
python3 tools/sounds/make_patches.py --check || bad=1
python3 tools/profiles/make_profiles.py --check || bad=1
python3 tools/kits/make_kits.py --check || bad=1
python3 tools/volcafm/make_volcafm.py --check || bad=1
[ $bad = 0 ] && echo "native functions and field ids agree"
exit $bad
