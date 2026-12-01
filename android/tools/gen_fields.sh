#!/bin/sh
# Regenerates app/src/main/java/com/grum0/gen1/Fields.kt and app/src/main/cpp/field_names.h (0.6.1). Run it after changing gen1_engine.h.
set -e
cd "$(dirname "$0")"
cc -I../../app -I../app/src/main/cpp -o /tmp/gen_fields gen_fields.c
/tmp/gen_fields > ../app/src/main/java/com/grum0/gen1/Fields.kt
/tmp/gen_fields names > ../app/src/main/cpp/field_names.h
