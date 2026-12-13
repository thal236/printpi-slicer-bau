#!/usr/bin/env bash
# Bambu Studio bauen – Quelltext unverändert, nur Bauoptionen. cli: ohne Fensteroberfläche.
set -euo pipefail
V="$1"
mkdir -p ergebnis
eval "$(bash skripte/filter-an.sh)"
cd bs
ARGS="-DCMAKE_BUILD_TYPE=Release -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 -DSLIC3R_STATIC=1"
if [ "$V" = cli ]; then ARGS="$ARGS -DSLIC3R_GUI=OFF"; else ARGS="$ARGS -DSLIC3R_GTK=3"; fi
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
