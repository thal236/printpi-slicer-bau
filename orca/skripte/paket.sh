#!/usr/bin/env bash
# Paket der Orca-Variante schnüren (wie das schlank-Paket): tar.xz mit Programm, Profilen der Hersteller aus
# orca/hersteller.txt, kleinen Laufzeit-Ressourcen, quelle.txt und Lizenzhinweisen. Schreibt ergebnis/groesse.md.
# Aufruf: paket.sh <version> <orca-tag> <orca-commit>
set -euo pipefail
VER="$1"; TAG="$2"; COMMIT="$3"
BIN=$(find os/build -maxdepth 4 -type f -perm -u+x -name 'printpi-slicer' | head -1)
[ -n "$BIN" ] || { echo "kein Programm gebaut"; exit 1; }
P=/tmp/orca-paket/printpi-slicer
rm -rf /tmp/orca-paket && mkdir -p "$P/resources/profiles" ergebnis
cp "$BIN" "$P/printpi-slicer" && strip "$P/printpi-slicer"
grep -v '^\s*#' orca/hersteller.txt | sed '/^\s*$/d' > /tmp/orca-hersteller.txt
while IFS= read -r h; do
  [ -d "os/resources/profiles/$h" ] || { echo "Hersteller fehlt in OrcaSlicer: $h"; exit 1; }
  cp -r "os/resources/profiles/$h" "$P/resources/profiles/"
  if [ -f "os/resources/profiles/$h.json" ]; then cp "os/resources/profiles/$h.json" "$P/resources/profiles/"; fi
done < /tmp/orca-hersteller.txt
# Bilder und Bett-Modelle der Hersteller braucht das Slicen nicht (nur JSON-Profile).
find "$P/resources/profiles" -type f ! -name '*.json' -delete
# Kleine Laufzeit-Ressourcen, die libslic3r liest: info/ (Düsendaten), flush/ (Spülmengen), filament_mixing/.
for d in info flush filament_mixing; do
  if [ -d "os/resources/$d" ]; then cp -r "os/resources/$d" "$P/resources/"; fi
done
cp os/LICENSE.txt "$P/LICENSE.txt"
PATCHES=$(find orca/patches -maxdepth 1 -name '*.patch' -printf '%f ' | sort)
{
  echo "printpi-slicer $VER, Variante orca, arm64"
  echo "Grundlage: OrcaSlicer $TAG, Commit $COMMIT ($(cut -d' ' -f2 os/.printpi-quelle)), https://github.com/OrcaSlicer/OrcaSlicer"
  echo "Bau-Rezept und eigener Quelltext: https://github.com/${GITHUB_REPOSITORY:-thal236/printpi-slicer-bau} (Ordner orca/), Commit ${GITHUB_SHA:-unbekannt}"
  echo "Patches an OrcaSlicer: ${PATCHES:-keine}"
  echo "Profile (Hersteller): $(tr '\n' ' ' < /tmp/orca-hersteller.txt)"
  echo "Gebaut: $(date -u +%F), GitHub-Actions-Lauf ${GITHUB_RUN_ID:-unbekannt}"
} > "$P/quelle.txt"
cp orca/LIZENZHINWEISE.md "$P/LIZENZHINWEISE.md"
tar -C /tmp/orca-paket -cJf "/tmp/printpi-slicer-$VER-orca-arm64.tar.xz" printpi-slicer
(cd /tmp && sha256sum "printpi-slicer-$VER-orca-arm64.tar.xz" > "printpi-slicer-$VER-orca-arm64.tar.xz.sha256")
cp "$P/quelle.txt" quelle.txt
{
  echo "## Größe (Variante orca, $VER)"
  echo
  echo "| Teil | Größe |"
  echo "|---|---|"
  echo "| Programm (wie gebaut) | $(du -h "$BIN" | cut -f1) |"
  echo "| Programm (strip) | $(du -h "$P/printpi-slicer" | cut -f1) ($(stat -c %s "$P/printpi-slicer") Byte) |"
  echo "| Profile aller Hersteller in OrcaSlicer (resources/profiles) | $(du -sh os/resources/profiles | cut -f1) |"
  echo "| Profile im Paket (nur JSON) | $(du -sh "$P/resources/profiles" | cut -f1) |"
  while IFS= read -r h; do echo "| – $h | $(du -sh "$P/resources/profiles/$h" | cut -f1) |"; done < /tmp/orca-hersteller.txt
  echo "| resources/info + flush + filament_mixing | $(du -sch "$P"/resources/info "$P"/resources/flush "$P"/resources/filament_mixing 2>/dev/null | tail -1 | cut -f1) |"
  echo "| Paket entpackt | $(du -sh "$P" | cut -f1) |"
  echo "| Paket (tar.xz) | $(du -h "/tmp/printpi-slicer-$VER-orca-arm64.tar.xz" | cut -f1) ($(stat -c %s "/tmp/printpi-slicer-$VER-orca-arm64.tar.xz") Byte) |"
  echo
  echo "### Dynamische Bibliotheken"
  echo '```'
  ldd "$P/printpi-slicer" 2>&1 | sed 's/ (0x[0-9a-f]*)//' || true
  echo '```'
  echo
  echo "### Netz- und Fenster-Bibliotheken (soll leer sein)"
  echo '```'
  ldd "$P/printpi-slicer" 2>&1 | grep -iE "curl|libssl|nghttp|libssh|gtk|libGL|libX11|wayland|webkit|wx" || echo "keine"
  echo '```'
  echo
  echo "### quelle.txt"
  echo '```'
  cat "$P/quelle.txt"
  echo '```'
  echo
  echo "### --version"
  echo '```'
  "$P/printpi-slicer" --version 2>&1 | head -5 || true
  echo '```'
} > ergebnis/groesse.md
cat ergebnis/groesse.md
