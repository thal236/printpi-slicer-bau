# Patch-Satz T86 „mehr Düsengrößen am H2C“

Nur für Versuchsbauten (Workflow `t86-mehr.yml`). `bau.yml`/Releases bleiben ohne diese Patches: `bauen.sh` wendet
nur `patches/*.patch` an, Unterordner nicht. Folge im Release: `"modus": "mehrdurchmesser"` endet am H2C mit klarer
Meldung (Exit 6, „… hat keinen Mehrdurchmesser-Regelsatz … nur mit Patch patches/t86-mehr/0001 gebaut“).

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
Gleiche Größe ist deshalb **im Release** enthalten; `bau.yml` prüft sie mit dem Release-Paket (Fälle G4, G4X, G4A,
NG1) und sperrt das Release, wenn `group_id` je Filament nicht zum Plan passt.
