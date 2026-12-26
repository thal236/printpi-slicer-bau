# Lizenzhinweise – printpi-slicer, Variante orca

`printpi-slicer` (Variante orca) ist ein abgeleitetes Werk von **OrcaSlicer** und steht wie OrcaSlicer unter der
**GNU Affero General Public License, Version 3 (AGPL-3.0)**. Der Lizenztext liegt als `LICENSE.txt` bei.

## Quelltext

- OrcaSlicer (unverändert, bis auf die in `quelle.txt` genannten Patches): <https://github.com/OrcaSlicer/OrcaSlicer>,
  Tag und Commit stehen in `quelle.txt`.
- Eigener Quelltext, Bau-Rezept und Patches: <https://github.com/thal236/printpi-slicer-bau>, Ordner `orca/`
  (Programm `orca/programm/`, gemeinsamer Vorschau-Renderer `schlank/vorschau.cpp`), ebenfalls AGPL-3.0.
  Der Commit des Bau-Rezepts steht in `quelle.txt`.
- Mit beidem und `.github/workflows/orca.yml` lässt sich genau dieses Programm neu bauen.

OrcaSlicer geht auf Bambu Studio, PrusaSlicer und Slic3r zurück (alle AGPL-3.0); deren Urheberhinweise stehen im
OrcaSlicer-Quelltext. Das Programm enthält Bibliotheken, die OrcaSlicer mitbringt oder in seinem `deps/`-Projekt
selbst baut (unter anderem Boost, oneTBB, CGAL, OpenCASCADE, OpenCV, OpenVDB, Clipper2, libnest2d, admesh, nanosvg,
miniz, NLopt, Eigen, cereal); ihre Lizenzen stehen im OrcaSlicer-Quelltext (`deps/`, `deps_src/`).

Die Druckerprofile unter `resources/profiles/` stammen unverändert aus OrcaSlicer.

## Gewähr

Ohne Gewähr, siehe AGPL-3.0 Abschnitte 15 und 16.

## Marken

OrcaSlicer, Bambu Lab, Snapmaker, Elegoo, Prusa, Qidi, Sovol, Creality und alle anderen genannten Namen sind Marken
ihrer jeweiligen Inhaber. Dieses Projekt gehört zu keinem dieser Unternehmen und wird von keinem unterstützt.
