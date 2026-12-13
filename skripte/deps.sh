#!/usr/bin/env bash
# Abhängigkeiten von Bambu Studio bauen (offizielles deps/-Projekt, unverändert). Variante pi ohne GUI-Bibliotheken (ohne wxWidgets).
set -euo pipefail
V="$1"
mkdir -p ergebnis
eval "$(bash skripte/filter-an.sh)"
cd bs
if [ -d deps/build/destdir/usr/local ]; then echo "Abhängigkeiten aus dem Cache"; exit 0; fi
ARGS="-DDEP_WX_GTK3=ON"
if [ "$V" = pi ]; then
  ARGS="$ARGS -DDEP_BUILD_WXWIDGETS=OFF"
  # GLFW, GLEW, OpenGL und ffmpeg verlangt Bambus CMakeLists immer (auch ohne GUI) – bleiben drin
fi
export CMAKE_BUILD_PARALLEL_LEVEL=4
mkdir -p deps/build
cmake -S deps -B deps/build -G Ninja -DCMAKE_POLICY_VERSION_MINIMUM=3.5 $ARGS 2>&1 | tee ../ergebnis/deps-konfig.log
if ! cmake --build deps/build > ../ergebnis/deps-bau.log 2>&1; then
  grep -n -B3 -A40 "FAILED:" ../ergebnis/deps-bau.log | head -n 200
  gzip -f ../ergebnis/deps-bau.log; exit 1
fi
gzip -f ../ergebnis/deps-bau.log
