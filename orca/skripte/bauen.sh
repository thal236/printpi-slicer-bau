#!/usr/bin/env bash
# printpi-slicer (Orca-Variante) bauen: orca/programm/ + der gemeinsame Vorschau-Renderer aus schlank/ kommen nach
# os/src/printpi-slicer, dazu eine Zeile add_subdirectory in os/src/CMakeLists.txt. Orcas Quelltext bleibt sonst
# unverändert (außer orca/patches/*.patch). Gebaut wird ohne GUI, nur das Ziel printpi-slicer.
# Compiler und Linker wie Orcas amtlicher Linux-Bau (clang, lld).
# Aufruf: bauen.sh <stufe>   stufe = bibliothek (nur libslic3r, für den Cache) oder programm
set -euo pipefail
STUFE="${1:-programm}"
mkdir -p ergebnis
cd os
for p in ../orca/patches/*.patch; do
  [ -e "$p" ] || continue
  if patch -p1 --dry-run --forward < "$p" > /dev/null 2>&1; then echo "Patch: $p"; patch -p1 --forward < "$p"
  elif patch -p1 --dry-run --reverse < "$p" > /dev/null 2>&1; then echo "Patch schon angewandt: $p"
  else echo "FEHLER: Patch passt nicht auf diesen Quelltext: $p"; patch -p1 --dry-run --forward < "$p" || true; exit 1; fi
done
mkdir -p src/printpi-slicer
# Nur geänderte Dateien ersetzen, damit ninja nicht unnötig neu baut.
for f in ../orca/programm/* ../schlank/vorschau.cpp ../schlank/vorschau.hpp; do
  z="src/printpi-slicer/$(basename "$f")"
  cmp -s "$f" "$z" || cp "$f" "$z"
done
grep -q 'add_subdirectory(printpi-slicer)' src/CMakeLists.txt || echo 'add_subdirectory(printpi-slicer)' >> src/CMakeLists.txt
start=$(date +%s)
if [ ! -f build/build.ninja ]; then
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_LINKER="$(command -v ld.lld)" -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld \
    -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld -DCMAKE_MODULE_LINKER_FLAGS=-fuse-ld=lld \
    -DSLIC3R_GUI=OFF -DSLIC3R_PCH=ON -DPRINTPI_VERSION="${PRINTPI_VERSION:-unbekannt}" 2>&1 | tee ../ergebnis/konfig.log
fi
ZIEL=printpi-slicer
[ "$STUFE" = bibliothek ] && ZIEL=libslic3r
if ! cmake --build build --target "$ZIEL" > "../ergebnis/bau-$STUFE.log" 2>&1; then
  grep -n -B3 -A40 -E "FAILED:|undefined reference|undefined symbol|error:" "../ergebnis/bau-$STUFE.log" | head -n 300
  gzip -f "../ergebnis/bau-$STUFE.log"; exit 1
fi
tail -n 3 "../ergebnis/bau-$STUFE.log"
gzip -f "../ergebnis/bau-$STUFE.log"
echo "Bauzeit ($ZIEL): $(( ($(date +%s) - start) / 60 )) min" | tee "../ergebnis/bauzeit-$STUFE.txt"
