# Mehrfarbig auf Ein-Extruder-Druckern (X1C, P1S, A1) – „grouping result“

Stand 22.12.2026. Zweig `claude/mehrfarbig-einextruder`, PR #11.

## Kurz

- **Problem:** `printpi-slicer` (pp4) bricht beim Slicen mit 2 Filamenten auf X1C, P1S und A1 mit Exit 7 ab:
  `Slicen fehlgeschlagen: grouping result does not cover filament 1 (old=2 new=1 used=2)`. Mit und ohne Turm.
  H2D stürzt mit 2 Filamenten ohne Düsenplan ab (Signal 11). Einfarbig geht überall, H2C mit Düsenplan geht.
- **Am Drucker liegt es nicht.** X1C/P1S/A1 können mit AMS mehrfarbig drucken; der Fehler sitzt in unserem eigenen
  Programm `printpi-slicer` (Ordner `schlank/`), nicht in Bambu Studio und nicht in den Profilen.
- **Ursache:** Ohne Düsenplan (`--duesen`) übernahm `printpi-slicer` die *Projektwerte je Filament* unverändert aus
  Bambus leerem Projekt (`PresetBundle::project_config`). Dort ist Platz für **1** Filament
  (`filament_colour` = 1 Eintrag). Bambu zählt die Filamente eines Drucks aber über `filament_colour`, nicht über die
  Zahl der `--filament`-Profile. Ergebnis: Die Filament-Gruppierung rechnet für 1 Filament, das Modell nutzt 2 →
  Abbruch. Der H2C-Pfad mit Düsenplan füllte diese Werte schon auf (`ergaenze_projekt_je_filament` in
  `schlank/duesen.cpp`), der Pfad ohne Plan nicht.
- **Korrektur (dieser Zweig):** `printpi-slicer` füllt die Projektwerte je Filament jetzt immer auf, sobald mehr als
  ein `--filament` angegeben ist (`schlank/printpi-slicer.cpp`, Aufruf von `printpi::ergaenze_projekt_je_filament`).
  Einfarbige Drucke bleiben unverändert. Kein Patch am Bambu-Quelltext nötig.
- **Für printpi:** Beim Aufruf muss der Pi **nichts Zusätzliches** mitgeben – je Filament ein `--filament`, Zuordnung
  Teil → Filament wie bisher über die 3MF (`extruder` in `Metadata/model_settings.config`). Siehe unten.

## Ablauf im Bambu-Quelltext (v02.09.02.65)

1. `ToolOrdering::reorder_extruders_for_minimum_flush_volume` (`src/libslic3r/GCode/ToolOrdering.cpp`) ruft für
   jeden Druck ohne Objekt-für-Objekt die Gruppierung `get_recommended_filament_maps` auf – auch beim
   Ein-Extruder-Drucker.
2. Dort: `filament_nums = print_config.filament_colour.values.size()`. Beim Ein-Extruder-Drucker
   (`nozzle_diameter` 1 Eintrag, `extruder_max_nozzle_count` 1, `filament_map_mode` = „Auto For Flush“) wird
   `ret = std::vector<int>(filament_nums, master_extruder_id - 1)` – also **so lang wie `filament_colour`**.
3. Danach schreibt Bambu das Ergebnis zurück:
   `FilamentGroupUtils::update_used_filament_values(filament_map, grouping_result.get_extruder_map(), used_filaments)`
   (`src/libslic3r/FilamentGroupUtils.cpp:344`). Ist das Ergebnis kürzer als die benutzten Filamente, kommt
   `grouping result does not cover filament <n> (old=<filament_map> new=<Ergebnis> used=<benutzt>)`.
   Bei uns: `old=2` (`filament_map` hatte `ergaenze_extruder` schon auf 2 gebracht), `new=1` (aus `filament_colour`),
   `used=2`.
4. `filament_colour`, `flush_volumes_matrix`, `flush_volumes_vector`, `flush_multiplier`, `filament_map`,
   `filament_map_mode` usw. sind in Bambu **Projektwerte** (`s_project_options` in `PresetBundle.cpp`), keine
   Profilwerte. `construct_full_config` nimmt sie aus `project_config`. Bambu Studio (Oberfläche) und das
   Original-CLI füllen sie pro Filament aus der Projektdatei bzw. `update_multi_material_filament_presets`.
   `printpi-slicer` liest die `project_settings.config` einer 3MF **nicht** (nur Modell, Platten, Teil-Filament).
5. H2D (2 Extruder, ohne Düsenplan): dieselbe Ursache. Die Gruppierung für zwei Extruder (`FilamentGroup`) baut
   ihre Tabellen für 1 Filament, meldet `filament_id=1 nozzle_num=1 filament fits no nozzle` und liest danach über
   das Tabellenende hinaus → Signal 11 (gdb-Spur in Lauf 51141228992, Programm ohne Symbole).

### Die Vermutungen aus dem Auftrag

| Vermutung | Befund |
|---|---|
| `filament_map` fehlt oder passt nicht (z. B. nicht alle 1) | Nein. `ergaenze_extruder` setzt `filament_map` = alle 1 und `filament_volume_map` = Düsentyp, wie das Original-CLI (`BambuStudio.cpp`, „set filament_map“). `old=2` im Fehlertext belegt das. |
| `filament_map_mode` passt nicht | Nein. Standard „Auto For Flush“ wie im Original-CLI; beim Ein-Extruder-Drucker egal (kein Düsenlager, kein zweiter Extruder). |
| Der schlanke Bau entfernt einen nötigen Projektwert | Indirekt ja: nicht der Bau, aber `printpi-slicer` setzt die Projektwerte je Filament (`filament_colour` usw.) ohne Düsenplan nicht. |
| Patch am Slicer (Bambu-Quelltext) nötig | Nein. Korrektur nur in unserem Programm `schlank/`. |

## Was printpi beim Aufruf mitgeben muss

Mit dem korrigierten Programm (ab diesem Zweig, nächste Version pp5):

```
printpi-slicer --profile-dir resources/profiles/BBL \
  --machine "Bambu Lab X1 Carbon 0.4 nozzle" --process "0.20mm Standard @BBL X1C" \
  --filament "Bambu PLA Basic @BBL X1C" --filament "Bambu PLA Basic @BBL X1C" \
  --out teil.gcode.3mf teil.3mf
```

- Je benutztem Filament ein `--filament` (Reihenfolge = Filament 1, 2, …). Die Zahl der `--filament` bestimmt die
  Zahl der Filamente; daraus setzt `printpi-slicer` selbst:
  - `filament_map` = alle 1, `filament_volume_map` = Düsentyp des Druckers (wie bisher, `ergaenze_extruder`),
  - `filament_colour`, `filament_multi_colour`, `filament_colour_type` (Platzhalterfarben),
  - `flush_volumes_vector` (140 je Filament ein/aus), `flush_volumes_matrix` (n × n, 280 mm³ je Wechsel,
    0 auf der Diagonale), `flush_multiplier` 1.
- **Kein `--duesen`** bei X1C, P1S, A1 (und H2D): der Düsenplan ist nur für den H2C (Exit 6 sonst). Seit pp8 geht der Düsenplan auch an H2D, H2D Pro und X2D (feste Seite je Filament, `docs/PP8.md`).
- Teil → Filament wie bisher in der 3MF: `Metadata/model_settings.config`, `<metadata key="extruder" value="2"/>` am
  Objekt oder Teil (1-basiert). Gemalte Mehrfarb-Flächen (`mmu_segmentation`) gehen ebenso.
- **Keine** 3MF-Projektwerte nötig (`project_settings.config` wird nicht gelesen; `filament_map` u. ä. dort
  hätten keine Wirkung).
- Turm: Bambu legt beim Ein-Extruder-Drucker mit mehreren Filamenten den Reinigungsturm selbst an
  (`enable_prime_tower` im Prozessprofil, Standard an). Ohne Turm wird nur in den Schacht gespült.

Grenzen (bewusst so gelassen):

- **H2D ohne Düsenplan:** slict jetzt, aber Bambus Gruppierung legt beide Filamente auf **dieselbe** Düse
  (`group_id` 0 für beide in `slice_info.config`, 52 Wechsel). Bambu Studio würde je nach AMS-Belegung auf beide
  Seiten verteilen; dafür fehlt `printpi-slicer` die AMS-Angabe (`extruder_ams_count`). Für Autoprint am H2D am Gerät
  prüfen oder später eine Zuordnung je Seite anbieten (wie `--duesen` beim H2C).

- Die Spülmengen sind Bambus Standardwerte (280 mm³ je Wechsel), **nicht** nach Farbe berechnet wie in Bambu Studio
  (dort aus den Farben der Spulen). Für helle → dunkle Wechsel reicht das, dunkel → hell kann es knapp sein. Wenn
  printpi das genauer will, bräuchte `printpi-slicer` eine Eingabe für Farben/Spülmatrix (später).
- In `slice_info.config` stehen die Filamentfarben als Platzhalter. Für den Druck ordnet printpi die AMS-Plätze
  selbst zu (`ams_mapping` beim Druckauftrag); die Farbe im G-Code-Paket spielt dafür keine Rolle.

## Belegläufe

| Lauf | Programm | Ergebnis |
|---|---|---|
| 49883908112 (16.12., Zweig `claude/t94-probe`, `turm.yml`) | Release pp4 | X1C/P1S/A1 mehrfarbig Exit 7 (Text abgeschnitten), H2D Signal 11, H2C mit Plan geht |
| 51141228992 (22.12., `mehrfarbig.yml`) | Release pp4 | voller Text: `grouping result does not cover filament 1 (old=2 new=1 used=2)` bei X1C, P1S, A1 (mit/ohne Turm); einfarbig Exit 0; H2C mit Plan Exit 0 (Turm an/aus); H2D 2 Filamente Signal 11 im Gruppier-Code (gdb); H2D mit Plan Exit 6 (Plan nur H2C) |
| 51141619870 (`bau.yml`, PR #11, Commit 0227e84) | korrigiertes `printpi-slicer` | Bau aller Varianten grün; Vergleich mit pp3 „gleich“ (einfarbige Drucke und H2C-Düsenpläne unverändert; H2C mehrfarbig ohne Plan weiter sauber Exit 9); Düsenfälle P1–P6/U1–U3 ok. Urteil „abweichend“ gegenüber `voll` wie in jedem Lauf (Bambu slict nicht deterministisch, gleiches Bild wie Lauf 49850907789 auf main) |
| 51152378577 (`mehrfarbig.yml`, `bau_lauf` 51141619870) | korrigiert | X1C, P1S, A1: 2 Filamente Exit 0, 51 Werkzeugwechsel, Turm an 100 / aus 0 Abschnitte, `slice_info` mit 2 Filamenten; einfarbig unverändert (gleiche Filamentlänge wie pp4). H2C mit Plan Exit 0 (52 Wechsel). **H2D ohne Plan jetzt Exit 0** (52 Wechsel, kein Absturz mehr); H2D mit Plan Exit 6 wie vorgesehen |
| 51152384063 (`turm.yml`, `bau_lauf` 51141619870, gleiches Skript wie 16.12.) | korrigiert | alle 5 Läufe × 3 Modelle Exit 0 bei X1C, P1S, A1, H2D, H2C (zwei Düsen / eine Düse); Turm aus = 0 Turm-Abschnitte, Spülen ins Infill und Faktor 0,5 gehen; X1C mit 1 Filament: 1 Wechsel. Nur `H2D_plan` Exit 6 (Plan nur für H2C) |

Workflows: `.github/workflows/mehrfarbig.yml` (Skript `skripte/mehrfarbig_probe.py`: volle Fehlermeldung,
Bambu-Log, gdb-Spur bei Absturz) und `.github/workflows/turm.yml` (Skript `skripte/turm_probe.py`, unverändert
vom Zweig `claude/t94-probe`). Beide nehmen ohne Eingabe das Release pp4, mit `bau_lauf` das Programm eines
Bau-Laufs (Artefakt `programm-schlank`, Paket wie im Release).

## H3C und P3C (Werkzeugwechsler), Probe 23.12.2026 mit pp5

Lauf `h3c-p3c.yml` 51194224313 (Programm aus Bau-Lauf 51181892326 = Release v02.09.02.65-pp5). Profile: H3C
330 × 320 mm, Düsenlager 9; P3C 256 × 256 mm, Düsenlager 7 (`extruder_max_nozzle_count`), im Profil je 1 Extruder.

| Fall | Ergebnis |
|---|---|
| 1 Filament | Exit 0 (Log: `Invalid T command (T65535)`, 2 Werkzeugbefehle M620) |
| 2 Filamente ohne Plan, Turm an/aus | Exit 9 „Drucker mit Düsenlager … nur mit --duesen“ |
| 2 Filamente, Plan eine Düse bzw. zwei Düsen | Exit 6 „Düsenplan: nur für Drucker mit zwei Extrudern (H2C)“ |
| Spül-Optionen (Infill, Stützen, Faktor, Turm hinten) | nicht messbar, weil mehrfarbig nicht slict |

**Ergebnis:** pp5 kann H3C/P3C nur einfarbig. Mehrfarbig braucht eine eigene Änderung (Werkzeug je Filament für
Ein-Extruder-Drucker mit Düsenlager: Sperre Exit 9 lockern bzw. Düsenplan ohne „links/rechts“). printpi sperrt
mehrfarbig dort mit Grund.
