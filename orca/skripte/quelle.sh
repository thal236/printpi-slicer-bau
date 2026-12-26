#!/usr/bin/env bash
# OrcaSlicer-Quelltext holen: festes Tag, Commit wird geprüft. Legt os/ an und schreibt quelle.txt.
# Aufruf: quelle.sh <tag> <commit>
set -euo pipefail
TAG="$1"; COMMIT="$2"
if [ ! -f os/CMakeLists.txt ]; then
  rm -rf os
  git clone --depth 1 --branch "$TAG" https://github.com/OrcaSlicer/OrcaSlicer.git os
  IST=$(git -C os rev-parse HEAD)
  if [ "$IST" != "$COMMIT" ]; then echo "FEHLER: Tag $TAG zeigt auf $IST, erwartet $COMMIT"; exit 1; fi
  git -C os log -1 --format='%H %cs' > os/.printpi-quelle
  rm -rf os/.git   # spart Platz im Cache; der Commit steht in os/.printpi-quelle
fi
grep -q "^$COMMIT " os/.printpi-quelle || { echo "FEHLER: os/ gehört nicht zu $COMMIT"; cat os/.printpi-quelle; exit 1; }
echo "OrcaSlicer $TAG $(cat os/.printpi-quelle)" | tee quelle-kurz.txt
