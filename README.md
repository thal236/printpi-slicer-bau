# printpi-slicer-bau

Bau-Rezept für den Slicer, den printpi auf dem Raspberry Pi (arm64) nutzt.

- Gebaut wird **Bambu Studio unverändert** aus dem offiziellen Quelltext:
  <https://github.com/bambulab/BambuStudio> (Lizenz AGPL-3.0). Es gibt keine Änderungen am Quelltext.
- Die Variante `cli` wird ohne Fensteroberfläche gebaut (`SLIC3R_GUI=OFF`). Die Variante `voll` ist der offizielle
  Standardbau und dient zum Vergleich.
- Welche Version gebaut wurde (Tag und Commit), steht in jedem Lauf in `quelle.txt`.
- `skripte/messen.sh` misst Programmgröße, Profilgröße und den Arbeitsspeicher bei einem Probe-Slice.

Dieses Repo enthält nur Bau- und Messskripte. Bambu Studio ist eine Marke von Bambu Lab; dieses Projekt gehört nicht
zu Bambu Lab.
