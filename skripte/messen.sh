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
  SCHEMA=$(find bs/build -maxdepth 4 -type f -perm -u+x -name 'printpi-schema' 2>/dev/null | head -1)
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
  # Dazu printpi-schema (Einstellungs-Schema als JSON für die Oberfläche).
  mkdir -p /tmp/paket2/printpi-slicer/resources/profiles && cp /tmp/bs-strip /tmp/paket2/printpi-slicer/printpi-slicer
  if [ -n "$SCHEMA" ]; then
    cp "$SCHEMA" /tmp/paket2/printpi-slicer/printpi-schema && strip /tmp/paket2/printpi-slicer/printpi-schema
    echo "| printpi-schema (strip) | $(du -h /tmp/paket2/printpi-slicer/printpi-schema | cut -f1) |"
  else
    echo "| printpi-schema | **fehlt** |"
  fi
  cp -r bs/resources/profiles/BBL bs/resources/profiles/BBL.json /tmp/paket2/printpi-slicer/resources/profiles/
  [ -d bs/resources/flush ] && cp -r bs/resources/flush /tmp/paket2/printpi-slicer/resources/
  tar -C /tmp/paket2 -cJf /tmp/paket2.tar.xz printpi-slicer
  echo "| Paket (strip + profiles/BBL + flush, xz) | $(du -h /tmp/paket2.tar.xz | cut -f1) |"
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
if [ "$V" = schlank ]; then
  echo "## Einstellungs-Schema (printpi-schema)"
  if [ -n "$SCHEMA" ] && timeout 60 "$SCHEMA" > ergebnis/schema.json 2> ergebnis/schema.log; then
    echo "- \`ergebnis/schema.json\`: $(du -h ergebnis/schema.json | cut -f1), $(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d["anzahl"], "Einstellungen,", sum(1 for e in d["einstellungen"] if e["gefaehrlich"]), "gefährlich, fehlend:", ", ".join(d.get("fehlend", [])) or "keine")' ergebnis/schema.json 2>&1)"
  else
    echo "**printpi-schema fehlgeschlagen** (Exitcode $?)"
  fi
  sed 's/^/    /' ergebnis/schema.log 2>/dev/null
  echo
fi
bash skripte/slicen.sh "$V" "$BIN" bs/resources/profiles/BBL
} > "$M" 2>&1
cat "$M"
exit 0
