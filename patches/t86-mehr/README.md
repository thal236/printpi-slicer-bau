# Patch-Satz T86 „mehr Düsengrößen am H2C“

Nur für Versuchsbauten (Workflow `t86-mehr.yml`), **nicht** für `bau.yml`/Releases. `bauen.sh` wendet nur
`patches/*.patch` an, Unterordner nicht.

| Patch | Datei | Zweck |
|---|---|---|
| 0001-h2c-mehrdurchmesser-regeln | `resources/info/multi_nozzle_rules.json` | H2C bekommt den Regelsatz des H2D → Mehrdurchmesser-Modus erlaubt |
| 0002-durchmesser-ueber-filament-map | `src/libslic3r/PrintConfig.cpp` | Rückfall `nozzle_diameter_for_filament` über `filament_map` (nach OrcaSlicer PR #14125) |

Dazu gehört die CLI-Erweiterung `printpi-slicer --duesen <plan.json>` (`schlank/duesen.cpp`), die die Düsenliste je
Lagerplatz mit Durchmesser füllt. Anwenden (im Bambu-Quelltext): `for p in patches/t86-mehr/*.patch; do patch -p1 < $p; done`.
Herkunft und Lizenz stehen im Kopf jedes Patches (AGPL-3.0). Hintergrund: `docs/T86_MEHR_GROESSEN.md`.

**Gleiche Größe** (`"modus": "je_filament"` / `"auto_spuelen"`, Merktext `printpi-duesen-gleich-v1`): braucht
**keinen** dieser Patches. Bambu 02.09.02.65 kann das mit `filament_map_mode = Nozzle Manual` bzw. `Auto For Flush`
schon (Abschnitt „Gleiche Größe“ in `docs/T86_MEHR_GROESSEN.md`). Die Patches sind nur für verschiedene Größen.
