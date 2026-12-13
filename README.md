# printpi-slicer-bau

Bau-Rezept für den Slicer, den printpi auf dem Raspberry Pi (arm64) nutzt.

- Gebaut wird **Bambu Studio unverändert** aus dem offiziellen Quelltext:
  <https://github.com/bambulab/BambuStudio> (Lizenz AGPL-3.0). Es gibt keine Änderungen am Quelltext.
- Die Variante `cli` wird ohne Fensteroberfläche gebaut (`SLIC3R_GUI=OFF`). Die Variante `voll` ist der offizielle
  Standardbau und dient zum Vergleich.
- Einzige Bauanpassung für arm64: `skripte/compiler-filter.sh` entfernt die x86-Schalter `-msse2` und
  `-DOMC_ENABLE_SSE2` (Bibliothek OpenMeshCraft). Bambu Studio schaltet SSE2 dort selbst nur für Apple ab; der Filter
  ergibt dieselbe Einstellung. Der Quelltext bleibt unverändert.
- Welche Version gebaut wurde (Tag und Commit), steht in jedem Lauf in `quelle.txt`.
- `skripte/messen.sh` misst Programmgröße, Profilgröße und den Arbeitsspeicher bei einem Probe-Slice.

Dieses Repo enthält nur Bau- und Messskripte. Bambu Studio ist eine Marke von Bambu Lab; dieses Projekt gehört nicht
zu Bambu Lab.
