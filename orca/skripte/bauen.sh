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
# Patches der Reihe nach, genau einmal: der Stand steht in .printpi-patches (Prüfsummen). Der Quelltext im Cache hängt
# am selben Schlüssel wie die Patches; passt der Vermerk nicht, ist der Baum unbrauchbar -> Abbruch statt Mischstand.
SOLL=$(cat ../orca/patches/*.patch 2>/dev/null | sha256sum | cut -d' ' -f1)
if [ -f .printpi-patches ]; then
  [ "$(cat .printpi-patches)" = "$SOLL" ] || { echo "FEHLER: os/ trägt andere Patches als orca/patches (Cache-Schlüssel prüfen)"; exit 1; }
  echo "Patches schon angewandt"
  echo "- alle Patches aus \`orca/patches\` sind angewandt (Quelltext aus dem Cache, Prüfsumme der Patches stimmt)" > ../ergebnis/patches.md
else
  # Ergebnis je Patch nach ergebnis/patches.md (für den Kurzbericht und die Wochenprüfung).
  : > ../ergebnis/patches.md
  for p in ../orca/patches/*.patch; do
    [ -e "$p" ] || continue
    echo "Patch: $p"
    if patch -p1 --forward < "$p" > ../ergebnis/patch.log 2>&1; then
      cat ../ergebnis/patch.log
      if grep -qE "offset|fuzz" ../ergebnis/patch.log; then
        echo "- \`$(basename "$p")\`: passt mit Versatz (Zeilen verschoben)" >> ../ergebnis/patches.md
      else
        echo "- \`$(basename "$p")\`: passt" >> ../ergebnis/patches.md
      fi
    else
      cat ../ergebnis/patch.log
      { echo "- \`$(basename "$p")\`: **passt nicht**"; echo '  ```'; grep -E "FAILED|can.t find|No such file|malformed" ../ergebnis/patch.log | head -n 12 | sed 's/^/  /'; echo '  ```'; } >> ../ergebnis/patches.md
      echo "FEHLER: Patch passt nicht auf diesen Quelltext: $p"; exit 1
    fi
  done
  echo "$SOLL" > .printpi-patches
fi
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
