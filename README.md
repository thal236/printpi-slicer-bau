# printpi-slicer-bau

Bau-Rezept für den Slicer, den printpi auf dem Raspberry Pi (arm64) nutzt.

**Stand 13.12.2026:** `voll` und `pi` bauen und slicen (Probe-Würfel in 0,1 s, 104 MB Speicher).
`schlank` (`printpi-slicer`) ist im ersten Bau, noch nicht erprobt. Fertige Programme gibt es noch keine zum
Herunterladen, nur als Ergebnis der Bau-Läufe unter *Actions* (90 Tage).

- Grundlage ist der offizielle Quelltext von **Bambu Studio**: <https://github.com/bambulab/BambuStudio>
  (Lizenz AGPL-3.0).
- Variante `voll`: offizieller Standardbau, **Quelltext unverändert** – Referenz und Rückfallebene.
- Variante `pi`: gleicher Quelltext, für den Raspberry Pi 4 übersetzt (`-mcpu=cortex-a72`; läuft auf jedem neueren
  ARMv8, also auch Pi 5). Eigene Patches kämen öffentlich nach `patches/` (Lizenz AGPL-3.0 wie Bambu Studio); zurzeit
  keine. Ein Bau ohne Fensteroberfläche (`SLIC3R_GUI=OFF`) geht nicht: das Kommandozeilenprogramm nutzt GUI-Klassen
  (PartPlate, Camera, GLCanvas …). Der erste Versuch liegt in `patches/ruhend/` und wird nicht angewandt.
- Variante `schlank`: eigenes kleines Kommandozeilenprogramm **`printpi-slicer`** (Ordner `schlank/`), das nur die
  Rechenbibliothek `libslic3r` von Bambu Studio nutzt – ohne wxWidgets, GTK, OpenGL/GLEW/glfw, ffmpeg und **ohne Netz**
  (kein curl; Http und Protokoll-Verschlüsselung, auf die libslic3r verweist, sind leere Platzhalter in `schlank/ohne_netz.cpp`). Bambus
  Quelltext bleibt unverändert; beim Bau wird `schlank/` nach `src/printpi-slicer` kopiert und mit einer Zeile
  `add_subdirectory(printpi-slicer)` eingebunden, gebaut wird nur dieses Ziel (`-DSLIC3R_GUI=OFF`).
  Lizenz **AGPL-3.0** wie Bambu Studio, der Quelltext liegt hier öffentlich.
  Aufruf (Version 1):

  ```
  printpi-slicer --profile-dir resources/profiles/BBL --machine "Bambu Lab X1 Carbon 0.4 nozzle" \
    --process "0.20mm Standard @BBL X1C" --filament "Bambu PLA Basic @BBL X1C" [--filament …] \
    --out teil.gcode.3mf teil.stl
  ```

  Profile werden wie in Bambu Studio aufgelöst (`inherits`, `include`), dann zu einer Gesamteinstellung
  zusammengesetzt (`PresetBundle::construct_full_config`). Platte 1 bzw. alle Objekte, eine STL wird mittig aufs Bett
  gestellt (mehrere Objekte: automatisch angeordnet). Ausgabe `.gcode` oder `.gcode.3mf`.
  Die `.gcode.3mf` bekommt Vorschaubilder wie aus Bambu Studio (`Metadata/plate_1.png` 512×512 und daraus
  `plate_1_small.png`, `plate_no_light_1.png`, `top_1.png`, `pick_1.png`) aus einem eigenen kleinen
  Software-Renderer ohne OpenGL (`schlank/vorschau.cpp`, nur Standardbibliothek): Iso-Ansicht wie Bambu Studio,
  Z-Puffer, Licht wie Bambus Thumbnail-Shader, Farbe je Teil aus `filament_colour`, durchsichtiger Hintergrund,
  Kanten 2×2-geglättet. Abschalten mit `--ohne-vorschau`. Eigenständiger Test ohne libslic3r:
  `g++ -std=c++17 -O2 -I schlank schlank/vorschau.cpp schlank/test/vorschau_test.cpp -o vorschau_test && ./vorschau_test`.
  Exitcode ≠ 0 bei Fehler (2 Parameter, 3 Profil, 4 Modell, 5 Bett, 6 Prüfung, 7 Slicen, 8 Export).
- Zweites kleines Programm im schlanken Paket: **`printpi-schema`** (`schlank/printpi-schema.cpp`, linkt ebenfalls nur
  libslic3r). Es liest die Einstellungs-Definitionen von Bambu Studio (`print_config_def`) und gibt sie als JSON aus –
  Grundlage für die Einstellungs-Oberfläche in printpi. Je Einstellung: Schlüssel, Beschriftung, Tooltip, Kategorie,
  Bereich (Prozess/Filament/Drucker), Typ, Einheit, Min/Max, Auswahlwerte mit Beschriftung, Standardwert, Stufe
  (`simple`/`advanced`/`develop`) und `gefaehrlich` (G-Code-Felder `*_gcode` und `post_process`-Skripte – diese
  darf printpi nicht frei bearbeitbar anbieten). Texte sind englisch wie im Original.

  ```
  printpi-schema                 # ca. 70 wichtige Einstellungen (Liste schlank/wichtige_einstellungen.txt, eingebaut)
  printpi-schema --alle          # alle FDM-Einstellungen (ca. 665)
  printpi-schema --liste DATEI   # eigene Liste; --out DATEI statt Standardausgabe
  ```

  Die Liste `schlank/wichtige_einstellungen.txt` (ein Schlüssel je Zeile, `[Gruppe]` als Überschrift) wird beim Bau
  ins Programm übernommen. Unbekannte Schlüssel stehen im JSON unter `fehlend`. `messen.sh` schreibt bei jedem Bau
  `ergebnis/schema.json` und nennt Größe und Anzahl im Protokoll.
- Der Job `vergleich` vergleicht den G-Code des Probe-Slice von `pi` und `schlank` mit `voll`
  (`skripte/vergleich.py`, Ergebnis `vergleich.md` als Artefakt und in der Laufzusammenfassung).
- Alle Varianten nutzen denselben Abhängigkeits-Cache (offizielles `deps/`-Projekt).
- Einzige Bauanpassung für arm64: `skripte/compiler-filter.sh` entfernt die x86-Schalter `-msse2` und
  `-DOMC_ENABLE_SSE2` (Bibliothek OpenMeshCraft). Bambu Studio schaltet SSE2 dort selbst nur für Apple ab; der Filter
  ergibt dieselbe Einstellung.
- Welche Version gebaut wurde (Tag und Commit), steht in jedem Lauf in `quelle.txt`.
- `skripte/messen.sh` misst Programmgröße, Profilgröße und den Arbeitsspeicher bei einem Probe-Slice.

Dieses Repo enthält nur Bau- und Messskripte. Bambu Studio ist eine Marke von Bambu Lab; dieses Projekt gehört nicht
zu Bambu Lab.

## Versionen und Aktualität

- Version = `<Bambu-Studio-Tag>-pp<N>`, z. B. `v02.09.02.65-pp1`. Der Tag nennt das Original, `ppN` zählt unsere
  Änderungen an derselben Bambu-Version. Jede Version ist ein GitHub-Release mit `voll`- und `schlank`-Paket
  (arm64), `SHA256SUMS`, `quelle.txt` (Bambu-Commit) und `vergleich.md`.
- `neue-version.yml` prüft montags, ob es ein neues **stabiles** Bambu-Studio-Release gibt. Wenn ja: voll + schlank
  bauen, Würfel und Pilz slicen, G-Code vergleichen. Nur bei „identisch“ entsteht eine **Vorabversion**. Scheitert
  etwas, meldet GitHub den fehlgeschlagenen Lauf per Mail.
- Stabil wird eine Version erst nach Freigabe (von Hand: `gh release edit <ver> --prerelease=false`).
  Auf den Pi kommt sie nur über das signierte printpi-Update.
- Nur der Release-Schritt hat Schreibrecht (Releases dieses Repos); alle Bau-Schritte lesen nur.
