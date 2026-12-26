#!/usr/bin/env bash
# Kurzbericht eines orca-Laufs: Ergebnis je Schritt (aus der Umgebung S_…), wie die Patches passten und die
# Pflichtfall-Listen der Proben. Schreibt ergebnis/kurz.md und ergebnis/kurz.txt (eine Zeile: ok oder fehler).
# Die Wochenprüfung (.github/workflows/orca-wochenpruefung.yml) nimmt beides in ihr Issue.
set -uo pipefail
mkdir -p ergebnis
K=ergebnis/kurz.md
wort() { case "${1:-}" in success) echo "in Ordnung";; failure) echo "**fehlgeschlagen**";; skipped) echo "nicht gelaufen";; *) echo "${1:-unbekannt}";; esac; }
gesamt=ok
for s in "${S_BIBLIOTHEK:-}" "${S_PROGRAMM:-}" "${S_PAKET:-}" "${S_PROBE:-}" "${S_DUESEN:-}" "${S_PP4:-}" "${S_PP5:-}" "${S_BERICHT:-}"; do
  [ "$s" = success ] || gesamt=fehler
done
{
  echo "| Schritt | Ergebnis |"
  echo "|---|---|"
  echo "| Patches anwenden und libslic3r bauen | $(wort "${S_BIBLIOTHEK:-}") |"
  echo "| printpi-slicer bauen | $(wort "${S_PROGRAMM:-}") |"
  echo "| Paket schnüren | $(wort "${S_PAKET:-}") |"
  echo "| Referenz holen (amtliches AppImage) | $(wort "${S_REFERENZ:-}") |"
  echo "| Probe-Slices und Vergleich (pp1) | $(wort "${S_PROBE:-}") |"
  echo "| Düsenplan-Probe (pp2/pp3) | $(wort "${S_DUESEN:-}") |"
  echo "| Probe pp4 (Ereignisse, Bemalung, Speicher) | $(wort "${S_PP4:-}") |"
  echo "| Probe pp5 (alle Drucker gegen die Referenz) | $(wort "${S_PP5:-}") |"
  echo "| Probe pp5 (Bericht, --projekt-aus-3mf) | $(wort "${S_BERICHT:-}") |"
  echo
  if [ -f ergebnis/patches.md ]; then echo "Patches:"; echo; cat ergebnis/patches.md; echo; fi
  for d in ergebnis/bauzeit-bibliothek.txt ergebnis/bauzeit-programm.txt; do
    if [ -f "$d" ]; then echo "- $(cat "$d")"; fi
  done
  echo
  for paar in "pp1:ergebnis/probe/bericht.md" "pp2/pp3:ergebnis/duesen/duesen.md" "pp4:ergebnis/pp4/pp4.md" "pp5:ergebnis/pp5/pp5.md" "pp5-Bericht:ergebnis/bericht/bericht_probe.md"; do
    name="${paar%%:*}"; datei="${paar#*:}"
    echo "Pflichtfälle $name:"
    echo
    if [ -f "$datei" ]; then
      # Abschnitt „## Pflichtfälle“ bis zur nächsten Überschrift, höchstens 40 Zeilen
      awk '/^## Pflichtf/{an=1; next} /^## /{an=0} an && NF' "$datei" | head -n 40
    else
      echo "- kein Bericht (Schritt nicht gelaufen)"
    fi
    echo
  done
} > "$K"
echo "$gesamt" > ergebnis/kurz.txt
cat "$K"
