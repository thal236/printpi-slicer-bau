#!/usr/bin/env bash
# Größe und Speicherbedarf messen. Schreibt ergebnis/messung.md. Bricht nie ab (Messung soll immer etwas liefern).
V="$1"; TAG="$2"
mkdir -p ergebnis
M=ergebnis/messung.md
{
echo "# Messung Bambu Studio $TAG – Variante $V (arm64)"
echo
echo "Quelle: $(cat quelle.txt 2>/dev/null)"
cat ergebnis/bauzeit.txt 2>/dev/null
if [ "$V" = schlank ]; then
  BIN=$(find bs/build -maxdepth 4 -type f -perm -u+x -name 'printpi-slicer' 2>/dev/null | head -1)
else
  BIN=$(find bs/build -maxdepth 3 -type f -perm -u+x \( -iname 'bambu-studio' -o -iname 'BambuStudio' \) 2>/dev/null | head -1)
fi
if [ -z "$BIN" ]; then echo; echo "**Kein Programm gebaut** – siehe bau.log"; exit 0; fi
echo "Programm: \`$BIN\`"
echo
echo "## Größe"
echo "| Teil | Größe |"
echo "|---|---|"
echo "| Programm (wie gebaut) | $(du -h "$BIN" | cut -f1) |"
cp "$BIN" /tmp/bs-strip && strip /tmp/bs-strip
echo "| Programm (strip) | $(du -h /tmp/bs-strip | cut -f1) |"
echo "| resources/ gesamt | $(du -sh bs/resources | cut -f1) |"
echo "| resources/profiles (alle Hersteller) | $(du -sh bs/resources/profiles | cut -f1) |"
for d in bs/resources/*/; do echo "| $(basename "$d") | $(du -sh "$d" | cut -f1) |"; done
mkdir -p /tmp/paket/printpi-slicer && cp /tmp/bs-strip /tmp/paket/printpi-slicer/bambu-studio && cp -r bs/resources /tmp/paket/printpi-slicer/
tar -C /tmp/paket -cJf /tmp/paket.tar.xz printpi-slicer
echo "| Paket (strip + alle resources, xz) | $(du -h /tmp/paket.tar.xz | cut -f1) |"
if [ "$V" = schlank ]; then
  # Was printpi-slicer wirklich braucht: Programm, BBL-Profile, flush-Daten (Mehrfarb-Spülmengen).
  mkdir -p /tmp/paket2/printpi-slicer/resources/profiles && cp /tmp/bs-strip /tmp/paket2/printpi-slicer/printpi-slicer
  cp -r bs/resources/profiles/BBL bs/resources/profiles/BBL.json /tmp/paket2/printpi-slicer/resources/profiles/
  [ -d bs/resources/flush ] && cp -r bs/resources/flush /tmp/paket2/printpi-slicer/resources/
  # info/ (klein): multi_nozzle_rules.json (mit Patch 0001: H2C), nozzle_incompatibles.json – für --duesen (Düsenplan)
  [ -d bs/resources/info ] && cp -r bs/resources/info /tmp/paket2/printpi-slicer/resources/
  # Kalibrierdateien „K neu“ (printpi liest sie von hier) und Lizenz: Text, Hinweise, Herkunft (AGPL-3.0)
  P2=/tmp/paket2/printpi-slicer
  mkdir -p "$P2/resources/calib/pressure_advance"
  cp bs/resources/calib/pressure_advance/auto_pa_line_single.3mf bs/resources/calib/pressure_advance/auto_pa_line_dual.3mf \
    "$P2/resources/calib/pressure_advance/"
  cp bs/LICENSE "$P2/LICENSE.txt"
  cp schlank/LIZENZHINWEISE.md "$P2/LIZENZHINWEISE.md"
  {
    echo "printpi-slicer, Variante schlank, arm64"
    echo "Grundlage: Bambu Studio $TAG, Commit $(cat quelle.txt), https://github.com/bambulab/BambuStudio"
    echo "Bau-Rezept und eigener Quelltext: https://github.com/${GITHUB_REPOSITORY:-thal236/printpi-slicer-bau}, Commit ${GITHUB_SHA:-unbekannt}"
    echo "Patches an Bambu Studio: $(find patches -maxdepth 1 -name '*.patch' -printf '%f\n' | sort | tr '\n' ' ')"
    echo "Gebaut: $(date -u +%F), GitHub-Actions-Lauf ${GITHUB_RUN_ID:-unbekannt}"
  } > "$P2/quelle.txt"
  tar -C /tmp/paket2 -cJf /tmp/paket2.tar.xz printpi-slicer
  echo "| Paket (strip + profiles/BBL + flush + info, xz) | $(du -h /tmp/paket2.tar.xz | cut -f1) |"
fi
echo
echo "## Gebraucht zur Laufzeit (dynamische Bibliotheken)"
echo '```'
ldd "$BIN" 2>&1 | head -60
echo '```'
echo
echo "## Netz-Bibliotheken (soll bei schlank leer sein)"
echo '```'
ldd "$BIN" 2>&1 | grep -iE "curl|libssl|nghttp|libssh" || echo "keine"
echo '```'
echo
echo "## Hilfe (Auszug)"
echo '```'
timeout 60 "$BIN" --help 2>&1 | head -80
echo '```'
echo
bash skripte/slicen.sh "$V" "$BIN" bs/resources/profiles/BBL
} > "$M" 2>&1
cat "$M"
exit 0
