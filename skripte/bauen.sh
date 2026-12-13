#!/usr/bin/env bash
# Bambu Studio bauen. voll: Original, unverändert (Referenz). pi: gleicher Code, für den Pi 4 (Cortex-A72) übersetzt.
# Ohne Fensteroberfläche geht es nicht: das Kommandozeilenprogramm nutzt GUI-Klassen (PartPlate, Camera, GLCanvas …).
# Öffentliche Patches aus patches/*.patch werden bei pi angewandt (patches/ruhend/ wird nicht angewandt).
set -euo pipefail
V="$1"
mkdir -p ergebnis
eval "$(bash skripte/filter-an.sh)"
cd bs
if [ "$V" = pi ]; then
  for p in ../patches/*.patch; do [ -e "$p" ] || continue; echo "Patch: $p"; patch -p1 --forward < "$p"; done
fi
ARGS="-DCMAKE_BUILD_TYPE=Release -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 -DSLIC3R_STATIC=1 -DSLIC3R_GTK=3"
if [ "$V" = pi ]; then
  # Läuft auf jedem neueren ARMv8 (auch Pi 5 und GitHub-Läufer), optimiert für den Pi 4.
  ARGS="$ARGS -DCMAKE_C_FLAGS=-mcpu=cortex-a72 -DCMAKE_CXX_FLAGS=-mcpu=cortex-a72"
fi
export CMAKE_BUILD_PARALLEL_LEVEL=4
start=$(date +%s)
cmake -S . -B build -G Ninja -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_PREFIX_PATH="$PWD/deps/build/destdir/usr/local" $ARGS 2>&1 | tee ../ergebnis/konfig.log
if ! cmake --build build --target BambuStudio > ../ergebnis/bau.log 2>&1; then
  grep -n -B3 -A40 "FAILED:" ../ergebnis/bau.log | head -n 200
  gzip -f ../ergebnis/bau.log; exit 1
fi
gzip -f ../ergebnis/bau.log
echo "Bauzeit Bambu Studio: $(( ($(date +%s) - start) / 60 )) min" | tee ../ergebnis/bauzeit.txt
