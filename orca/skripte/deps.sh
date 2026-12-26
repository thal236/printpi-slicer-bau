#!/usr/bin/env bash
# Abhängigkeiten von OrcaSlicer bauen: amtliches deps/-Projekt, unverändert, mit dem amtlichen Skript
# (build_linux.sh -d, clang + lld wie Orcas eigener arm64-Bau). Ergebnis: os/deps/build/OrcaSlicer_dep (Cache).
set -euo pipefail
mkdir -p ergebnis
cd os
if [ -d deps/build/OrcaSlicer_dep/usr/local/lib ]; then echo "Abhängigkeiten aus dem Cache"; exit 0; fi
start=$(date +%s)
if ! ./build_linux.sh -drlL > ../ergebnis/deps-bau.log 2>&1; then
  grep -n -B3 -A40 -E "FAILED:|CMake Error" ../ergebnis/deps-bau.log | head -n 300
  tail -n 60 ../ergebnis/deps-bau.log
  gzip -f ../ergebnis/deps-bau.log; exit 1
fi
tail -n 20 ../ergebnis/deps-bau.log
gzip -f ../ergebnis/deps-bau.log
echo "Bauzeit Abhängigkeiten: $(( ($(date +%s) - start) / 60 )) min" | tee ../ergebnis/deps-bauzeit.txt
du -sh deps/build/OrcaSlicer_dep
