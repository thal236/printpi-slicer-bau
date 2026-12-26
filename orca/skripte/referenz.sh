#!/usr/bin/env bash
# Amtliches OrcaSlicer-AppImage (Linux aarch64) holen, Prüfsumme festhalten/prüfen, entpacken (ohne FUSE) und
# prüfen, ob das Kommandozeilenprogramm ohne Fenster startet. Schreibt ergebnis/referenz.md und, wenn es läuft,
# den Pfad des Programms nach /tmp/orca-referenz/pfad.txt. Bricht nie den Lauf ab (Exit 0), außer bei falscher
# Prüfsumme.
# Aufruf: referenz.sh <tag>      (braucht GH_TOKEN zum Lesen des öffentlichen Releases)
set -uo pipefail
TAG="$1"
R=/tmp/orca-referenz
rm -rf "$R" && mkdir -p "$R" ergebnis
M=ergebnis/referenz.md
haupt() {
echo "## Referenz: amtliches OrcaSlicer-AppImage $TAG (Linux aarch64)"
echo
gh release view "$TAG" -R OrcaSlicer/OrcaSlicer --json assets --jq '.assets[] | "\(.name)\t\(.size)\t\(.digest // "")"' > "$R/assets.tsv" 2> "$R/gh.log"
if [ ! -s "$R/assets.tsv" ]; then echo "Release nicht lesbar:"; echo '```'; cat "$R/gh.log"; echo '```'; return 0; fi
echo "Dateien des Releases:"
echo '```'
cut -f1,2 "$R/assets.tsv"
echo '```'
NAME=$(cut -f1 "$R/assets.tsv" | grep -iE 'aarch64|arm64' | grep -iE 'appimage$' | grep -ivE 'nightly' | head -1)
if [ -z "$NAME" ]; then echo; echo "**Kein AppImage für aarch64 im Release $TAG gefunden.**"; return 0; fi
gh release download "$TAG" -R OrcaSlicer/OrcaSlicer -p "$NAME" -D "$R" 2>> "$R/gh.log" || { echo "Herunterladen fehlgeschlagen:"; cat "$R/gh.log"; return 0; }
SUM=$(sha256sum "$R/$NAME" | cut -d' ' -f1)
echo
echo "- Datei: \`$NAME\` ($(stat -c %s "$R/$NAME") Byte)"
echo "- SHA256 (selbst berechnet): \`$SUM\`"
echo "- Prüfsumme laut GitHub (digest): \`$(grep -F "$NAME" "$R/assets.tsv" | cut -f3)\`"
SOLL=$(grep -v '^#' orca/referenz.txt | awk 'NF>=2 {print $1}' | head -1)
# Probelauf der Wochenprüfung mit einer anderen Version: die Prüfsumme gehört zur festen Version, nur festhalten.
if [ -n "${PRINTPI_PROBELAUF:-}" ]; then SOLL=""; echo "- Probelauf: Prüfsumme nur festgehalten (orca/referenz.txt gehört zur festen Version)"; fi
if [ -n "$SOLL" ]; then
  if [ "$SOLL" = "$SUM" ]; then echo "- stimmt mit orca/referenz.txt überein"; else echo "- **FALSCHE PRÜFSUMME**, erwartet \`$SOLL\`"; echo falsch > "$R/falsch"; return 0; fi
else
  echo "- in orca/referenz.txt steht noch keine Prüfsumme (nur festgehalten)"
fi
chmod +x "$R/$NAME"
(cd "$R" && "./$NAME" --appimage-extract > "$R/extract.log" 2>&1)
if [ ! -d "$R/squashfs-root" ]; then echo; echo "Entpacken fehlgeschlagen:"; echo '```'; tail -5 "$R/extract.log"; echo '```'; return 0; fi
BIN="$R/squashfs-root/AppRun"
echo "- entpackt: $(du -sh "$R/squashfs-root" | cut -f1); Start über \`squashfs-root/AppRun\`"
echo
echo "Start ohne Fenster (kein DISPLAY), \`--help\`:"
echo '```'
env -u DISPLAY -u WAYLAND_DISPLAY timeout 120 "$BIN" --help > "$R/help.log" 2>&1; echo "Exitcode: $?"
head -12 "$R/help.log"
echo '```'
echo "$BIN" > "$R/pfad.txt"
}
haupt > "$M" 2>&1
cat "$M"
[ -f "$R/falsch" ] && exit 1
exit 0
