# printpi-slicer-bau

Bau-Rezept für den Slicer, den printpi auf dem Raspberry Pi (arm64) nutzt.

- Grundlage ist der offizielle Quelltext von **Bambu Studio**: <https://github.com/bambulab/BambuStudio>
  (Lizenz AGPL-3.0).
- Variante `voll`: offizieller Standardbau, **Quelltext unverändert** – Referenz und Rückfallebene.
- Variante `pi`: gleicher Quelltext, für den Raspberry Pi 4 übersetzt (`-mcpu=cortex-a72`; läuft auf jedem neueren
  ARMv8, also auch Pi 5). Eigene Patches kämen öffentlich nach `patches/` (Lizenz AGPL-3.0 wie Bambu Studio); zurzeit
  keine. Ein Bau ohne Fensteroberfläche (`SLIC3R_GUI=OFF`) geht nicht: das Kommandozeilenprogramm nutzt GUI-Klassen
  (PartPlate, Camera, GLCanvas …). Der erste Versuch liegt in `patches/ruhend/` und wird nicht angewandt.
- Einzige Bauanpassung für arm64: `skripte/compiler-filter.sh` entfernt die x86-Schalter `-msse2` und
  `-DOMC_ENABLE_SSE2` (Bibliothek OpenMeshCraft). Bambu Studio schaltet SSE2 dort selbst nur für Apple ab; der Filter
  ergibt dieselbe Einstellung.
- Welche Version gebaut wurde (Tag und Commit), steht in jedem Lauf in `quelle.txt`.
- `skripte/messen.sh` misst Programmgröße, Profilgröße und den Arbeitsspeicher bei einem Probe-Slice.

Dieses Repo enthält nur Bau- und Messskripte. Bambu Studio ist eine Marke von Bambu Lab; dieses Projekt gehört nicht
zu Bambu Lab.
