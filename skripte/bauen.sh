#!/usr/bin/env bash
# Bambu Studio bauen. voll: Original, unverändert (Referenz). pi: gleicher Code, für den Pi 4 (Cortex-A72) übersetzt.
# Ohne Fensteroberfläche geht es nicht: das Kommandozeilenprogramm nutzt GUI-Klassen (PartPlate, Camera, GLCanvas …).
# Öffentliche Patches aus patches/*.patch werden bei pi angewandt (patches/ruhend/ wird nicht angewandt).
# schlank: eigene Programme printpi-slicer und printpi-schema (schlank/), linken nur libslic3r; Bambus Quelltext bleibt unverändert,
#          nur src/CMakeLists.txt bekommt eine Zeile add_subdirectory(printpi-slicer).
set -euo pipefail
V="$1"
mkdir -p ergebnis
eval "$(bash skripte/filter-an.sh)"
cd bs
if [ "$V" = pi ]; then
  for p in ../patches/*.patch; do [ -e "$p" ] || continue; echo "Patch: $p"; patch -p1 --forward < "$p"; done
fi
ARGS="-DCMAKE_BUILD_TYPE=Release -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 -DSLIC3R_STATIC=1 -DSLIC3R_GTK=3"
ZIEL=BambuStudio
if [ "$V" = pi ]; then
  # Läuft auf jedem neueren ARMv8 (auch Pi 5 und GitHub-Läufer), optimiert für den Pi 4.
  ARGS="$ARGS -DCMAKE_C_FLAGS=-mcpu=cortex-a72 -DCMAKE_CXX_FLAGS=-mcpu=cortex-a72"
fi
if [ "$V" = schlank ]; then
  # Gleiche Compiler-Schalter wie voll (sauberer G-Code-Vergleich), ohne GUI, nur Ziele printpi-slicer und printpi-schema.
  rm -rf src/printpi-slicer && cp -r ../schlank src/printpi-slicer
  grep -q 'add_subdirectory(printpi-slicer)' src/CMakeLists.txt || echo 'add_subdirectory(printpi-slicer)' >> src/CMakeLists.txt
  ARGS="$ARGS -DSLIC3R_GUI=OFF"
  ZIEL="printpi-slicer printpi-schema"
fi
export CMAKE_BUILD_PARALLEL_LEVEL=4
start=$(date +%s)
cmake -S . -B build -G Ninja -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_PREFIX_PATH="$PWD/deps/build/destdir/usr/local" $ARGS 2>&1 | tee ../ergebnis/konfig.log
# $ZIEL ungequotet: bei schlank zwei Ziele.
if ! cmake --build build --target $ZIEL > ../ergebnis/bau.log 2>&1; then
  grep -n -B3 -A40 -E "FAILED:|undefined reference|error:" ../ergebnis/bau.log | head -n 250
  gzip -f ../ergebnis/bau.log; exit 1
fi
gzip -f ../ergebnis/bau.log
echo "Bauzeit ($ZIEL): $(( ($(date +%s) - start) / 60 )) min" | tee ../ergebnis/bauzeit.txt
