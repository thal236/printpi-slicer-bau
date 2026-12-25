# Patches (pp4)

Seit pp4 im normalen Bau: `skripte/bauen.sh` wendet `patches/*.patch` bei den Varianten `pi` und `schlank` an
(also auch im Release-Paket `schlank`). `voll` bleibt das unveränderte Bambu-Studio-Original (Referenz für den
G-Code-Vergleich). Unterordner (z. B. `patches/ruhend/`) werden nie angewandt.

| Patch | Datei | Zweck |
|---|---|---|
| 0001-h2c-mehrdurchmesser-regeln | `resources/info/multi_nozzle_rules.json` | H2C bekommt den Regelsatz des H2D → Mehrdurchmesser-Modus erlaubt |
| 0002-durchmesser-ueber-filament-map | `src/libslic3r/PrintConfig.cpp` | Rückfall `nozzle_diameter_for_filament` über `filament_map` (nach OrcaSlicer PR #14125) |

Wirkung nur, wenn ein Düsenplan es verlangt: der Mehrdurchmesser-Modus gilt nur bei `printpi-slicer --duesen` mit
`"modus": "mehrdurchmesser"` (`schlank/duesen.cpp`). Für Drucke ohne Düsenplan und für gleiche Größe ändert sich nichts;
`bau.yml` prüft das gegen das Release pp3 (Schritt „Vergleich mit pp3“, inhaltlich).

Patch 0001 streichen, sobald Bambu den H2C selbst in `multi_nozzle_rules.json` hat (`neue-version.yml` meldet das).
Herkunft und Lizenz stehen im Kopf jedes Patches (AGPL-3.0). Hintergrund: `docs/T86_MEHR_GROESSEN.md`,
`docs/PP4_BERICHT.md`.

pp8 (gemischte Düsengrößen an H3C/P3C, H2D/H2D Pro): **kein neuer Patch.** Bambu hat diese Modelle selbst in
`multi_nozzle_rules.json`; Patch 0002 greift dort nicht, weil `printpi-slicer` `filament_diameter_map` immer füllt.
Siehe `docs/PP8.md`.
