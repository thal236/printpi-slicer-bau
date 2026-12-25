# pp6: Mehrfarbig auf den Werkzeugwechslern H3C und P3C

Stand 23.12.2026 (Probe grün, Lauf 51229457689). Zweig `claude/pp6-werkzeugwechsler`, PR #14. Grundlage: Probe aus PR #13 (pp5: einfarbig Exit 0,
mehrfarbig ohne Plan Exit 9, mit Plan Exit 6).

## Kurz

- H3C und P3C sind in Bambu Studio 02.09.02.65 **ein Extruder mit Werkzeuglager** (`handle_hotend_as_extruder = 1`,
  `nozzle_diameter` 1 Eintrag, `extruder_max_nozzle_count` H3C 9 / P3C 7, `ams_nozzle_idx` 0). Studio nennt das
  „single-extruder multi-nozzle“ (`is_single_ext_multi_nozzle`, PrintConfig.cpp).
- Studio verwaltet die Werkzeuge mit **derselben Düsenliste je Platz wie beim H2C** (`extruder_nozzle_count`,
  `extruder_nozzle_volume_type`, `extruder_nozzle_diameter`, `extruder_nozzle_slot`), nur liegen alle Plätze am
  Extruder 1 (`MultiNozzleUtils.cpp` `build_nozzle_list_from_extruder_nozzles`: `extruder_id = 0`).
  Filament → Werkzeug: `filament_nozzle_map` (Platz je Filament) mit `filament_map_mode` = „Nozzle Manual“, oder
  Bambus Gruppierung mit „Auto For Flush“ (`ToolOrdering.cpp` `get_recommended_filament_maps`). `filament_map` bleibt
  überall 1.
- `printpi-slicer` (pp6) macht genau das: `--duesen` geht jetzt auch für H3C/P3C. Merktext **`printpi-werkzeug-v1`**.
- **Ohne `--duesen`** mit mehreren Filamenten: wie das Bambu-Studio-CLI (`BambuStudio.cpp`, „Multi-sub-nozzle
  machine“): alle Plätze des Lagers als Standard-Werkzeuge mit dem Profildurchmesser, „Auto For Flush“. Früher Exit 9.
- H2C ohne Plan bleibt Exit 9, H2D/X1C/P1S/A1 unverändert.
- `T65535` im Log ist **kein Fehler von uns**: steht in Bambus eigenem End-G-Code (siehe unten).

## Werkzeugplan (Format, gleiche Datei wie `--duesen` beim H2C)

```json
{
  "modus": "je_filament",
  "duesen": [ {"platz": 0, "durchmesser": 0.4}, {"platz": 3, "durchmesser": 0.4, "typ": "High Flow"} ],
  "filamente": [0, 3]
}
```

- `duesen`: die eingesteckten Werkzeuge. `platz` = Werkzeugplatz 0…8 (H3C) bzw. 0…6 (P3C), wie Bambus Düsenliste
  (= `group_id` in `slice_info.config`). `"seite"` weglassen (oder `"links"`); `"rechts"` = Exit 6. Ohne `platz`:
  nächster freier ab 0. `typ`: was das Profil kennt (`extruder_variant_list`: Standard, High Flow, TPU285).
  Alle Werkzeuge gleicher Durchmesser = Durchmesser des `--machine`-Profils (z. B. „Bambu Lab H3C 0.4 nozzle“).
- `filamente`: je `--filament` der Platz seines Werkzeugs. Weglassen = der Reihe nach je Filament ein Werkzeug.
- `modus`: `je_filament` (Standard, = Studio „Nozzle Manual“) oder `auto_spuelen`/`auto` (= „Auto For Flush“, ohne
  `filamente`, ein Typ für alle Werkzeuge). `mehrdurchmesser` am Werkzeugwechsler: Exit 6, noch nicht freigegeben
  (Studio hat dafür einen eigenen Weg über gewählten Durchmesser/Fluss je Filament, ungeprüft).
  **Seit pp8 freigegeben** (ein Filament je Werkzeug), siehe `docs/PP8.md`.
- **Mehrere Filamente auf einem Werkzeug** nur auf dem AMS-Werkzeug (Platz `ams_nozzle_idx`, H3C/P3C: 0), dort wird
  gespült. Jedes andere Werkzeug hält 1 Filament, sonst Exit 6. Grund: Studios Gruppierung gibt jedem „fixed nozzle“
  die Kapazität 1, nur das AMS-Werkzeug mehr (`ToolOrdering.cpp`: `per_nozzle_capacity`, `ams_nozzle_capacity`).
- Teile/Zuordnung (`teile`, `zuordnung`, `schichthoehe`) wie beim H2C. Nicht am Werkzeugwechsler: `filamentweiche`,
  `feinbereich` (Exit 6).

Was `printpi-slicer` daraus setzt (wie Studio): `extruder_nozzle_count` = [Anzahl Werkzeuge],
`extruder_nozzle_slot` = Plätze, `extruder_nozzle_volume_type`/`_diameter` je Werkzeug, `nozzle_volume_type` 1 Eintrag
(gemischt = Hybrid), `filament_map` = 1, `filament_nozzle_map` = Platz, `filament_map_mode` „Nozzle Manual“ bzw.
„Auto For Flush“. Nach dem Slicen prüft `pruefe_ergebnis` wie beim H2C, ob Bambu je Filament das geplante Werkzeug
(Größe, Typ) nahm.

## T65535

Bambus Log meldet bei H3C/P3C `Invalid T command (T65535)`. Ursache: Bambus eigener End-G-Code
(`Bambu Lab H3C/P3C 0.4 nozzle template machine_end_gcode.json`, Abschnitt „pull back filament to AMS“) enthält
`M620 S65535` / `T65535` / `M621 S65535` – den Befehl zum Zurückziehen ins AMS. Dieselbe Zeile steht bei H2C, H2D,
H2S, P2S, A2L, X2D. Der G-Code-Leser (`GCodeProcessor::process_T`) kennt nur T255/T1000/T1100 als Sonderbefehle und
schreibt darum die Fehlerzeile, überspringt den Befehl aber (keine Wirkung auf Zeit/Filament). Nicht behoben, weil das
Original genau so arbeitet; der G-Code bleibt wie aus Studio.

## Probe

Teil des PR-Baus (`bau.yml`, Schritt „Werkzeugwechsler H3C/P3C (pp6) gegen pp5“, Skript
`probe/pp6/werkzeug_probe.py`): jeder Fall mit dem neuen Programm und mit Release pp5.

### Belegläufe

| Lauf (`bau.yml`, nur schlank) | Ergebnis |
|---|---|
| 51223392586 | Bau grün. H3C/P3C mehrfarbig Exit 7: `machine_start_gcode Parsing error at line 246: Indexing an empty vector variable` bei `M1002 set_next_filament_id:{filament_ids[initial_no_support_filament_id]}`. Ursache: Bambus statische `PresetBundle::construct_full_config` füllt `filament_ids` nur bei 1 Filament; die Studio-Oberfläche füllt sie je Filament (`full_fff_config`). Korrektur: `printpi-slicer` füllt `filament_ids` am Werkzeugwechsler je Filament (Commit 96f6623) |
| 51229457689 | alles grün: Düsenfälle pp4, pp3-Vergleich „gleich“, Vorschaubilder, pp6-Probe ohne Abweichung (Tabelle unten) |

Probe-Ergebnis Lauf 51229457689 (Modelle: Quader je Filament; Wechsel = `M620 S<n>A`; Werkzeug = `group_id` in
`slice_info.config`, Filament:Platz):

| Fall | H3C neu | P3C neu | pp5 | Wechsel | Werkzeug je Filament |
|---|---|---|---|---|---|
| 1 Filament | 0 | 0 | 0, gleich (Filament ±0,5 %, Zeit ±1 %) | 2 | 1:0 |
| 2 ohne Plan (Turm an/aus) | 0 | 0 | 9 | 52 | 1:1, 2:0 (Bambu wählt) |
| 4 ohne Plan | 0 | 0 | 9 | 152 | 1:3, 2:2, 3:1, 4:0 |
| 2 Plan [0, 1] (Turm an/aus) | 0 | 0 | 2 | 52 | 1:0, 2:1 |
| 4 Plan [0…3] | 0 | 0 | 2 | 152 | 1:0, 2:1, 3:2, 4:3 |
| 4 Plan Lücken, Plätze [6, 4, 3, 1] | 0 | 0 | 2 | 152 | 1:6, 2:4, 3:3, 4:1 |
| 4 Plan, 3 Filamente auf AMS-Werkzeug 0 | 0 | 0 | 2 | 152 | 1:0, 2:0, 3:0, 4:2 (≈ 2,9× Filament durch Spülen) |
| 4 auto_spuelen | 0 | 0 | 2 | 152 | 1:3, 2:2, 3:1, 4:0 |
| 2 Filamente auf Werkzeug 1 (ohne AMS) | 6 | 6 | 2 | – | – |
| Platz 9 | 6 | 6 | 2 | – | – |
| `"seite": "rechts"` | 6 | 6 | 6 | – | – |
| mehrdurchmesser | 6 | 6 | 2 | – | – |

pp5 = Exit 2 bei Plänen ohne `"seite"` (pp5 kannte das Format nicht), Exit 6 mit H2C-Plan, Exit 9 ohne Plan.

Gegenprobe (wie pp5, Exit/Wechsel/Filament/Zeit gleich): X1C 1/2/4 Filamente Exit 0 (1/51/151 Wechsel), H2C 1 Filament
und 2 mit Plan Exit 0, H2C 2 ohne Plan Exit 9, H2D 2 Filamente Exit 0, H2D mit Plan Exit 6. Dazu im selben Lauf der
pp3-Vergleich („gleich“) und die pp4-Düsenfälle (grün).

Auffällig: `next_hotend`/`H` in `M620.6 … H…` ist überall −1 (auch beim H2C): Bambu schreibt das Werkzeug nur, wenn
die Gruppierung „dynamic nozzle map“ meldet (`NOZZLE_ID_FOR_GCODE`). Der G-Code wählt per `T<Filament>`; welches
Werkzeug die Firmware dafür nimmt, steht in `slice_info.config` (`group_id`) bzw. ist Sache der Firmware.

## Offen / ungeprüft am Gerät

- Kein Druck am H3C/P3C. Ob die Firmware das Werkzeug aus dem G-Code so wählt, wie der Plan sagt (Wechsel-G-Code:
  `T[next_filament_id]`, `M620.6 I[next_filament_id] H[next_hotend]`), ist nur am Gerät prüfbar.
- Welche Werkzeuge im Lager stecken und welches am AMS hängt, weiß nur printpi; ohne Plan nimmt `printpi-slicer` wie
  das Bambu-CLI alle Plätze an – am Gerät dann womöglich ein Werkzeug, das nicht steckt.
- `extruder_ams_count` (AMS am Werkzeug) wird nicht gesetzt. Dann rechnet Bambu „ohne AMS“
  (`get_effective_ams_nozzle_idx` = −1): bei `auto_spuelen`/ohne Plan bekommt jedes Filament ein eigenes Werkzeug.
  So macht es auch das Original-CLI, solange kein `ams_nozzle_idx` übergeben wird („1#0|4#0“, BambuStudio.cpp);
  mit `ams_nozzle_idx` nimmt das CLI ein AMS mit 4 Plätzen an („1#0|4#1“). Das gibt es in pp6 noch nicht (ungeprüft).
  Bei `je_filament` gilt der Plan unabhängig davon.
- Mehrdurchmesser am Werkzeugwechsler, Typ TPU285, Spül-Optionen am H3C/P3C: nicht geprüft.
