#!/usr/bin/env bash
# Abhängigkeiten von Bambu Studio bauen (offizielles deps/-Projekt, unverändert). Variante cli ohne GUI-Bibliotheken.
set -euo pipefail
V="$1"
mkdir -p ergebnis
cd bs
if [ -d deps/build/destdir/usr/local ]; then echo "Abhängigkeiten aus dem Cache"; exit 0; fi
ARGS="-DDEP_WX_GTK3=ON"
if [ "$V" = cli ]; then
  ARGS="$ARGS -DDEP_BUILD_WXWIDGETS=OFF -DDEP_BUILD_FFMPEG=OFF -DDEP_BUILD_GLFW=OFF"
fi
export CMAKE_BUILD_PARALLEL_LEVEL=4
mkdir -p deps/build
cmake -S deps -B deps/build -G Ninja -DCMAKE_POLICY_VERSION_MINIMUM=3.5 $ARGS 2>&1 | tee ../ergebnis/deps-konfig.log
cmake --build deps/build 2>&1 | tail -n 400 > ../ergebnis/deps-bau.log
