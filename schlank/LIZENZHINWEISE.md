# Lizenzhinweise – printpi-slicer, Variante schlank

`printpi-slicer` (Variante schlank) ist ein abgeleitetes Werk von **Bambu Studio** und steht wie Bambu Studio unter der
**GNU Affero General Public License, Version 3 (AGPL-3.0)**. Der Lizenztext liegt als `LICENSE.txt` bei.

## Quelltext

- Bambu Studio (unverändert, bis auf die in `quelle.txt` genannten Patches): <https://github.com/bambulab/BambuStudio>,
  Tag und Commit stehen in `quelle.txt`. Copyright Bambu Lab und die im Quelltext genannten Urheber.
- Eigener Quelltext, Bau-Rezept und Patches: <https://github.com/thal236/printpi-slicer-bau> (Ordner `schlank/`,
  `patches/`, `skripte/`), ebenfalls AGPL-3.0. Der Commit des Bau-Rezepts steht in `quelle.txt`.
- Mit beidem und `.github/workflows/bau.yml` lässt sich genau dieses Programm neu bauen.

Bambu Studio geht auf PrusaSlicer (Prusa Research) und Slic3r (Alessandro Ranellucci und Mitwirkende) zurück (beide
AGPL-3.0); deren Urheberhinweise stehen im Quelltext von Bambu Studio. Das Programm enthält Bibliotheken, die Bambu
Studio mitbringt oder in seinem `deps/`-Projekt selbst baut (unter anderem Boost, oneTBB, CGAL, OpenCASCADE, OpenCV,
OpenVDB, Clipper, libnest2d, admesh, nanosvg, miniz, NLopt, Eigen, cereal); ihre Lizenzen stehen im Quelltext von
Bambu Studio.

Unverändert aus Bambu Studio stammen außerdem:

- die Druckerprofile unter `resources/profiles/` und die Daten unter `resources/flush/`,
- die Kalibrierdateien unter `resources/calib/pressure_advance/`.

`resources/info/multi_nozzle_rules.json` ist durch Patch 0001 geändert.

## Gewähr

Ohne Gewähr, siehe AGPL-3.0 Abschnitte 15 und 16.

## Marken

Bambu Lab und Bambu Studio sind Marken ihres Inhabers. Dieses Projekt gehört nicht zu Bambu Lab und wird von Bambu Lab
nicht unterstützt.
