# printpi-slicer-bau

Bau-Rezept für den Slicer, den printpi auf dem Raspberry Pi (arm64) nutzt.

- Grundlage ist der offizielle Quelltext von **Bambu Studio**: <https://github.com/bambulab/BambuStudio>
  (Lizenz AGPL-3.0).
- Variante `voll`: offizieller Standardbau, **Quelltext unverändert** – Referenz und Rückfallebene.
- Variante `pi`: ohne Fensteroberfläche (`SLIC3R_GUI=OFF`), optimiert für den Raspberry Pi. Dafür werden die kleinen
  Patches aus `patches/` angewendet (vollständig hier veröffentlicht, Lizenz AGPL-3.0 wie Bambu Studio). Sie ändern nur
  den Bau ohne Oberfläche; mit Oberfläche verhält sich das Programm wie das Original.
  - `0001-cli-ohne-wxwidgets.patch`: Das Kommandozeilenprogramm holt den Temp-Ordner ohne wxWidgets.
- Einzige Bauanpassung für arm64: `skripte/compiler-filter.sh` entfernt die x86-Schalter `-msse2` und
  `-DOMC_ENABLE_SSE2` (Bibliothek OpenMeshCraft). Bambu Studio schaltet SSE2 dort selbst nur für Apple ab; der Filter
  ergibt dieselbe Einstellung.
- Welche Version gebaut wurde (Tag und Commit), steht in jedem Lauf in `quelle.txt`.
- `skripte/messen.sh` misst Programmgröße, Profilgröße und den Arbeitsspeicher bei einem Probe-Slice.

Dieses Repo enthält nur Bau- und Messskripte. Bambu Studio ist eine Marke von Bambu Lab; dieses Projekt gehört nicht
zu Bambu Lab.
