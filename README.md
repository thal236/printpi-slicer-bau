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
  Rechenbibliothek `libslic3r` von Bambu Studio nutzt – ohne wxWidgets, GTK, OpenGL/GLEW/glfw und ffmpeg. **Netz:**
  `printpi-slicer.cpp` ruft selbst kein Netz auf. Gelinkt ist aber libcurl, weil `schlank/CMakeLists.txt` Bambus
  `slic3r/Utils/Http.cpp` unverändert mitübersetzt (libslic3r verweist darauf); die leeren Platzhalter in
  `schlank/ohne_netz.cpp` werden zurzeit nicht übersetzt. „Ohne Netz“ ist damit nicht belegt (Stand pp7, siehe
  `docs/PP7.md` „Nebenbefund“). Bambus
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
  zusammengesetzt (`PresetBundle::construct_full_config`). Bambu-3MF mit Platten: Lage aus der Datei, nur Teile auf
  Platte 1 (nach Lage, wie Bambu Studio; der 3MF-Leser füllt `objects_and_instances` nicht). Sonst (STL, 3MF ohne
  Platte): ein Objekt mittig, mehrere automatisch angeordnet wie das Original-CLI (`get_instance_arrange_poly`,
  `update_arrange_params`, `get_shrink_bedpts`, `arrange`; nicht `arrange_objects`, das jedes Teil als „passt nicht“
  verwirft, weil `UNARRANGED` = `BIN_ID_UNFIT` = −1). Ausgabe `.gcode` oder `.gcode.3mf`.
  Die `.gcode.3mf` bekommt Vorschaubilder wie aus Bambu Studio (`Metadata/plate_1.png` 512×512 und daraus
  `plate_1_small.png`, `plate_no_light_1.png`, `top_1.png`, `pick_1.png`) aus einem eigenen kleinen
  Software-Renderer ohne OpenGL (`schlank/vorschau.cpp`, nur Standardbibliothek): Iso-Ansicht wie Bambu Studio,
  Z-Puffer, Licht wie Bambus Thumbnail-Shader, Farbe je Teil aus `filament_colour`, durchsichtiger Hintergrund,
  Kanten 2×2-geglättet. Gezeichnet werden nur Teile, die auch gedruckt werden. Speicher: rund 8 MB beim Rendern,
  die Netze werden nicht kopiert. Abschalten mit `--ohne-vorschau`. Eigenständiger Test ohne libslic3r:
  `g++ -std=c++17 -O2 -I schlank schlank/vorschau.cpp schlank/test/vorschau_test.cpp -o vorschau_test && ./vorschau_test`.
  Der Bau prüft die Bilder der Probe-Slices (`skripte/vorschau_pruefen.py`) und legt sie nach `ergebnis/vorschau/`.
  Exitcode ≠ 0 bei Fehler (2 Parameter/Plan, 3 Profil, 4 Modell, 5 Bett, 6 Prüfung (auch Schichtprofil, Höhenbereich, Ereignis: pp7), 7 Slicen, 8 Export, 9 H2C mit mehreren Filamenten ohne `--duesen`; H3C/P3C seit pp6 nicht mehr).
- Der Job `vergleich` vergleicht den G-Code des Probe-Slice von `pi` und `schlank` mit `voll`
  (`skripte/vergleich.py`, Ergebnis `vergleich.md` als Artefakt und in der Laufzusammenfassung).
- Alle Varianten nutzen denselben Abhängigkeits-Cache (offizielles `deps/`-Projekt).
- Einzige Bauanpassung für arm64: `skripte/compiler-filter.sh` entfernt die x86-Schalter `-msse2` und
  `-DOMC_ENABLE_SSE2` (Bibliothek OpenMeshCraft). Bambu Studio schaltet SSE2 dort selbst nur für Apple ab; der Filter
  ergibt dieselbe Einstellung.
- Welche Version gebaut wurde (Tag und Commit), steht in jedem Lauf in `quelle.txt`.
- `probe-3mf.yml` slict fertige Modelle eines Ordners mit dem `schlank`-Programm eines Bau-Laufs (`skripte/probe.py`:
  Exitcode, Objekte und Lage, Schichten, Stützen, Filament; Läufe in `<ordner>/einstellungen.json`). Probefälle für
  printpi T85 in `probe/t85/` (erzeugt mit `probe/t85/mach.py`).
- `skripte/messen.sh` misst Programmgröße, Profilgröße und den Arbeitsspeicher bei einem Probe-Slice.

Dieses Repo enthält nur Bau- und Messskripte. Bambu Studio ist eine Marke von Bambu Lab; dieses Projekt gehört nicht
zu Bambu Lab.

## Variante `orca`: printpi-slicer auf Basis von OrcaSlicer (Entwurf, v2.5.4-pp2)

- **pp2/pp3 (PR #17, Bericht `docs/ORCA_PP2.md`)**: `--duesen plan.json` für Drucker mit mehreren Köpfen, auch mit
  verschieden großen Düsen (0,2/0,4/0,6/0,8 frei je Kopf am Snapmaker U1): Maschinenprofil je Kopf aus den
  Einzelprofilen, Filamentprofil je Kopf, Breiten in Prozent, Schichthöhe im gemeinsamen Fenster, Rollen fein/grob,
  Prüfung nach dem Slicen. Zwei kleine Patches an OrcaSlicer (`orca/patches/`, Schalter, Vorgabe aus). Ohne Plan
  bleibt der G-Code identisch zum amtlichen Programm. Nichts davon ist an einem Drucker getestet.

- Eigenes kleines Kommandozeilenprogramm wie `schlank`, aber mit `libslic3r` aus **OrcaSlicer**
  (<https://github.com/OrcaSlicer/OrcaSlicer>), festes Tag `v2.5.4`. Für Drucker, die OrcaSlicer kennt, Bambu Studio aber
  nicht: Snapmaker U1, Elegoo Centauri Carbon / Carbon 2, Prusa CORE One, Qidi, Sovol SV08, Creality K2.
- Alles dazu liegt in `orca/` (Programm `orca/programm/`, Skripte `orca/skripte/`, Herstellerliste
  `orca/hersteller.txt`), gebaut wird nur über `.github/workflows/orca.yml`. Der Bambu-Bau ist davon unberührt; der
  Vorschau-Renderer `schlank/vorschau.cpp` wird unverändert mitbenutzt.
- Gleiche Aufrufform und Exitcodes wie `schlank`. Unterschiede für printpi: `--profile-dir` ist der Ordner des
  Herstellers, Profilnamen von OrcaSlicer, `--koepfe` statt `--duesen` (Druckkopf je Filament am U1), Vorschaubild
  auch im G-Code, Filamentfarben für die Spülmengen als `filament_colour` in der `--process`-Datei.
- Stand 25.12.2026 (Lauf 51849762801): baut für arm64 ohne Fenster und Netz; alle neun Probe-Drucker slicen ein- und
  zweifarbig, U1 auch vierfarbig. Einfarbig ist der G-Code Befehl für Befehl gleich dem amtlichen OrcaSlicer v2.5.4
  (AppImage aarch64 als Referenz, Prüfsumme in `orca/referenz.txt`), mehrfarbig bei gleichen Filamentfarben ebenso.
  Programm 49 MB, Paket 14 MB. Speicher: Würfel 47 MB, mittleres Modell rund 205 MB, großes Modell rund 780 MB
  (Ziel 600 MB verfehlt).
- Paket `printpi-slicer-v2.5.4-pp1-orca-arm64.tar.xz` nur als Artefakt des Laufs, kein Release.
- Bericht mit Belegen, Vergleichstabelle, Messwerten, Pflege und Änderungen für printpi: `docs/ORCA_BERICHT.md`.
  **An keinem Drucker getestet.**

### Lizenz und Quelltext der Variante `orca` (AGPL-3.0)

- OrcaSlicer steht unter der **GNU Affero General Public License v3**. `printpi-slicer` (Variante orca) ist ein
  abgeleitetes Werk und steht ebenfalls unter AGPL-3.0.
- Vollständiger Quelltext: OrcaSlicer am Tag `v2.5.4` (Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c`,
  <https://github.com/OrcaSlicer/OrcaSlicer>) plus dieses Repository (Ordner `orca/`, `schlank/vorschau.cpp`,
  `.github/workflows/orca.yml`). Patches an OrcaSlicer kämen nach `orca/patches/`; zurzeit keine.
- Jedes Paket enthält `LICENSE.txt` (AGPL-3.0), `LIZENZHINWEISE.md` und `quelle.txt` (Tag, Commit, Patches, Profile,
  Commit dieses Repos). Damit lässt sich das Programm neu bauen.
- OrcaSlicer, Snapmaker, Elegoo, Prusa, Qidi, Sovol, Creality und Bambu Lab sind Marken ihrer jeweiligen Inhaber.
  Dieses Projekt gehört zu keinem dieser Unternehmen.

## Mehrfarbig ohne Düsenplan (X1C, P1S, A1, H2D)

- Bis pp4 brach `printpi-slicer` mit 2+ Filamenten ohne `--duesen` ab (Exit 7 „grouping result does not cover
  filament 1“, H2D Absturz). Ab pp5 füllt es die Projektwerte je Filament selbst auf; printpi gibt nur je
  Filament ein `--filament`. Ursache, Parameter und Belegläufe: `docs/MEHRFARBIG_EINEXTRUDER.md`.

## Werkzeugwechsler H3C/P3C (pp6, Entwurf)

- H3C/P3C sind für Bambu ein Extruder mit Werkzeuglager (9 bzw. 7 Plätze). `printpi-slicer --duesen <plan.json>` geht
  dort jetzt auch: Werkzeuge ohne `"seite"`, `"platz"` = Werkzeugplatz (H3C 0–8, P3C 0–6), `"filamente"` = Werkzeug je
  Filament (Modus `je_filament`, Standard) oder `"modus": "auto_spuelen"`. Beispiel:
  `{"duesen": [{"platz": 0, "durchmesser": 0.4}, {"platz": 3, "durchmesser": 0.4}], "filamente": [0, 3]}`.
  Mehrere Filamente auf einem Werkzeug nur auf dem AMS-Werkzeug (Platz 0), sonst Exit 6.
- Ohne `--duesen` mit mehreren Filamenten: wie das Bambu-CLI alle Plätze, Bambu verteilt (Auto For Flush); früher Exit 9.
  H2C ohne Plan bleibt Exit 9. Merktext `printpi-werkzeug-v1`.
- `Invalid T command (T65535)` im Log stammt aus Bambus End-G-Code (Filament ins AMS zurück), harmlos.
- Pull Requests bauen nur `schlank` (der Pi braucht nur diese Fassung). Einzelheiten, Belege und Probe:
  `docs/PP6_WERKZEUGWECHSLER.md`; am Gerät ungeprüft.

## Studio-Daten am Modell (pp7, Entwurf)

- Was in Bambu Studio am Modell eingestellt wurde, wirkt beim Slicen für einen anderen Drucker oder der Lauf endet mit
  Exit 6 und klarem Grund – nichts fällt mehr still weg. Merktext `printpi-studio-v1` (seit pp8 `printpi-studio-v2`). Neue Argumente:
  `--bericht DATEI` (JSON: angewandt / verworfen je mit Grund, auch bei Abbruch), `--ereignisse DATEI` (Pause,
  Filamentwechsel, eigener G-Code je Schicht im JSON-Format von Bambu Studio), `--schichtprofil streng|verwerfen`,
  `--platte-aus-3mf` (Plattentyp, Druckreihenfolge, Vasenmodus der Platte), `--platte N`.
- Ereignisse je Schicht aus der 3MF werden nie benutzt, nur im Bericht gezählt; sie kommen allein über `--ereignisse`.
- Ohne neue Argumente und ohne solche Daten bleibt der G-Code wie bei pp6 (Probe `A0`).
- Einzelheiten, Gründe, Bericht-Format und Belege: `docs/PP7.md`; Probe `probe/pp7/` im Bau-Workflow; am Gerät ungeprüft.

## Mehrdüsen-Drucker: Filamentwechsel je Schicht, gemischte Größen an H3C/P3C (pp8, Entwurf)

- **Filamentwechsel ab einer Schicht** (`--ereignisse`, Typ `ToolChange`) geht jetzt auch an H2C, H2D, H2D Pro, X2D,
  H3C und P3C, mit und ohne `--duesen` (H2C mit mehreren Filamenten weiter nur mit Plan). Nach dem Slicen geprüft:
  Wechsel in der richtigen Schicht, kein weiterer Wechsel, Düse des neuen Filaments. Der Bericht nennt je Wechsel die
  Düse (`ereignisse[].duese`, Platz = `group_id` in `slice_info.config`) und die Folge der Filamente
  (`filament_folge`). Abgewiesen mit festem Grund (Exit 6): `gemischte_duesen`, `dynamische_zuordnung`,
  `gleiches_filament`, `gleiche_schicht`, `falsche_schicht`, `duese_fehlt`.
- **Düsenplan an H2D, H2D Pro, X2D** (je Seite eine Düse): `"seite": "links"` = Platz 0, `"rechts"` = Platz 1,
  `je_filament` = feste Seite je Filament; `mehrdurchmesser` an H2D und H2D Pro (X2D: Exit 6, Bambu hat keinen
  Regelsatz).
- **Gemischte Düsengrößen an H3C und P3C:** `"modus": "mehrdurchmesser"` wie am H2C, ohne neuen Patch (Bambu hat beide
  Modelle im Regelsatz). Ein Filament je Werkzeug; eigene Schichthöhe je Düse und Feinbereich wie am H2C.
- Mehrere Ereignisse, Pause und Wechsel in derselben Schicht, Wechsel in einem Höhenbereich und mit
  Schichthöhen-Profil gehen. Merktexte `printpi-studio-v2`, `printpi-duesen-wechsel-v1`.
- Einzelheiten, Belege, Tabelle je Modell und die Liste für die Prüfung am Gerät: `docs/PP8.md`; Probe `probe/pp8/`
  im Bau-Workflow; am Gerät ungeprüft.

## T86 / pp4 Düsen am H2C

- **pp4 Düsen-Mix** (im Release, am Gerät noch zu prüfen): verschiedene Größen und Typen (Standard/High Flow) in einem
  Druck, links ≠ rechts und mehrere Düsen im Lager: `printpi-slicer --duesen <plan.json>` mit `"modus": "mehrdurchmesser"`.
  Braucht `patches/0001` (H2C-Regelsatz) und `0002`, seit pp4 im normalen Bau (`patches/README.md`). Typ je Düse
  (`"typ": "High Flow"`) geht in allen Modi; `auto_spuelen` nur mit einem Typ für alle Düsen. `"filamentweiche": true`
  = Filamentweiche (Track Switch) eingebaut und bereit. Merktext: `printpi-duesen-mix-v1`.
  `bau.yml` slict die Probe-Fälle (P1–P6, M3, U1–U3, W1/W2, Fehlerfälle) und prüft G-Code und `slice_info.config`;
  bei Abweichung kein Release. Bericht: `docs/PP4_BERICHT.md`.
- **Gleiche Größe** (je Filament eine eigene Düse, mehrere gleich große Düsen am H2C): `--duesen` mit
  `"modus": "je_filament"` (Standard, wenn `"modus"` fehlt) oder `"auto_spuelen"` (auch `"auto"`). Merktext
  `printpi-duesen-gleich-v1`. Abschnitt „Gleiche Größe“ in `docs/T86_MEHR_GROESSEN.md`.
- **Bisherige Drucke bleiben gleich:** `bau.yml` slict Würfel/Pilz und die Gleich-Größe-Pläne mit dem Release pp3 und
  dem neuen Programm und vergleicht inhaltlich (`skripte/pp3_vergleich.py`: Schichten, Filament ±0,5 %, Druckzeit ±1 %,
  Düsenzuordnung, Werkzeugwechsel, Temperatur- und Startbefehle; Bambu slict den H2C nicht deterministisch).

## Spül-Optionen und Turm-Position (ab pp5)

- Spülmengen-Faktor (`flush_multiplier`) und Turm-Position (`wipe_tower_x/y`) sind Projektwerte. `printpi-slicer`
  nimmt sie jetzt aus der `--process`-Datei an (früher als „ungültige Schlüssel“ verworfen) oder mit
  `--projekt-aus-3mf` aus `Metadata/project_settings.config`. Merktext `printpi-projektwerte-v1`.
- Mit Turm: stdout-Zeile `Turm: x0 x1 y0 y1`; gesetzter Turm auf einem Teil oder über den Bettrand = Exit 6,
  Turm-Ecke neben dem Bett oder Faktor außerhalb 0 … 3 = Exit 2.
- Spülen ins Infill/Objekt/Stützen ging schon (Prozess- oder Objektwert), wirkt aber nur mit Turm; ins Objekt nur
  an einem eigenen Spülobjekt. Belege und Werte: `docs/SPUEL_OPTIONEN.md`, Probe `spuelen.yml`.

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

## Lizenz

Alles in diesem Repo (Patches, Bauskripte und die damit gebauten Programme) steht unter der
**GNU Affero General Public License, Version 3 (AGPL-3.0)**, siehe [LICENSE](LICENSE). Jeder darf printpi-slicer nach
ihren Bedingungen verwenden, verändern und weitergeben. Ohne Gewährleistung.

Das gilt für beide Varianten:

| Variante | Grundlage | Lizenz der Grundlage |
|---|---|---|
| Bambu | [Bambu Studio](https://github.com/bambulab/BambuStudio) von Bambu Lab, das auf PrusaSlicer und Slic3r beruht | AGPL-3.0 |
| Orca (in Vorbereitung) | [OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer), das auf Bambu Studio, PrusaSlicer und Slic3r beruht | AGPL-3.0 |

Die Urheberrechte an den Grundlagen liegen bei ihren jeweiligen Autoren. Unsere Änderungen stehen offen in `patches/`.
printpi-slicer ist kein Produkt von Bambu Lab oder dem OrcaSlicer-Projekt; Namen und Marken gehören ihren Inhabern.

*In English: everything in this repository, for both the Bambu and the Orca variant, is licensed under the AGPL-3.0.*
