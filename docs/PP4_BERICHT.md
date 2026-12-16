# pp4 – Düsen-Mix am H2C: Bericht (15.12.2026)

Weg (c) aus `docs/PP4_DUESEN_MIX.md`: Bambu Studio `v02.09.02.65` + eigene Patches 0001/0002 + `printpi-slicer --duesen`.
Nur Slicen über GitHub Actions, kein Druck, kein Release. PR #9 (Zweig `claude/pp4`), enthält PR #3 (Vorschaubilder).

## Was gebaut ist

| Teil | Änderung |
|---|---|
| `patches/0001`, `0002` | aus `patches/t86-mehr/` in den normalen Bau (`pi`, `schlank`); `voll` bleibt Original |
| Modus | Mehrdurchmesser nur bei `"modus": "mehrdurchmesser"`; ohne `"modus"` gilt `je_filament` (früher: verschiedene Größen → still Mehrdurchmesser) |
| High Flow | Typ je Seite (`nozzle_volume_type`, `extruder_nozzle_stats`) und je Filament (Seite, Typ) **vor** `construct_full_config` (`setze_typen_vorab`); nur wenn der Plan einen Typ außer Standard hat → Standard-Pläne unverändert. Sperre „nur Standard“ aufgehoben. Typ wird gegen `extruder_variant_list` des Profils geprüft (H2C links: Standard, High Flow, E3D High Flow; rechts: Standard, High Flow). `auto_spuelen` nur mit **einem** Typ für alle Düsen (die Profilvariante je Filament steht vor dem Gruppieren fest). |
| Filamentweiche | `"filamentweiche": true` setzt `has_filament_switcher` und `enable_filament_dynamic_map` wie Bambu Studio bei verbundener, bereiter Weiche |
| Merktext | `printpi-duesen-mix-v1` in `--version`/`--help` (dazu weiter `printpi-duesen-gleich-v1`) |
| Diagnose | Protokollzeile `Werte:` (Typ je Seite, `extruder_nozzle_stats`, `filament_map`/`_volume_map`/`_nozzle_map`, Profilvarianten) |
| `bau.yml` | Schritt „Düsenfälle prüfen (Release-Paket, pp4)“ mit allen Fällen unten; Schritt „Vergleich mit pp3“ (inhaltlich, siehe unten); Auslöser `pull_request`. `t86-mehr.yml` entfällt. |
| `neue-version.yml` | Zeile „H2C in multi_nozzle_rules.json?“ für den neuen Tag und `master`, bei „ja“ Warnung: Patch 0001 streichen (Weg a) |

### Plan-Format (Ergänzungen pp4)

```json
{
  "modus": "mehrdurchmesser",
  "duesen": [
    {"seite": "links",  "platz": 0, "durchmesser": 0.4, "typ": "Standard"},
    {"seite": "rechts", "platz": 1, "durchmesser": 0.6, "typ": "High Flow"}
  ],
  "filamente": [0, 1],
  "filamentweiche": true
}
```

- `"modus"`: `je_filament` (Vorgabe), `auto_spuelen`/`auto`, `mehrdurchmesser` (nur ausdrücklich).
- `"typ"`: `Standard`, `High Flow` (links auch `E3D High Flow`); unbekannter Text: Exit 2 (Plan ungültig); ein
  bekannter Typ, den der Modus noch nicht kann: Exit 6.
- `null` bei `schichthoehe`, `feinbereich`, `teile_einzeln`, `filamente`, `modus`: wie weggelassen.
- `"filamentweiche"`: `true`, wenn der Drucker die Weiche eingebaut **und** bereit meldet (`aux` Bit 29 und Bereitschaft).
- `"feinbereich": "auto"` (E47, nur `mehrdurchmesser`): bestimmt mit den **geladenen Teilen** (nicht dem Plan):
  feine Düse = kleinste benutzte Größe, wenn kleiner als 0,4. Grundschicht = halbe kleinste grobe Düse (ohne
  `"schichthoehe"`; ohne feine Düse: halbe kleinste Düse), in 0,01-Schritten abwärts, bis **jede** Düse im Fenster
  0,2–0,7 × d druckt (0,2 + 0,6 ohne 0,4: 0,28 statt 0,3). Feinschicht = kleinster Einstellwert ab 0,08 mm, bei dem
  alle Düsen im Fenster drucken und an der feinsten schon das Raster im Fenster liegt; nur im Z-Bereich der Teile an
  der feinen Düse. Reichen diese bei jedem Objekt über ≥ 90 % der Höhe: „Feinbereich bringt nichts“, überall die
  feine Schicht, dann so gewählt, dass jede Düse gedruckt ≥ 0,08 mm druckt (z. B. 0,16 bei 0,2 + 0,4). Im
  Teil-Feinbereich sind gedruckt 0,04 mm an der 0,2-Düse erlaubt (am Gerät ungetestet). Mehrere Objekte mit Reinigungsturm und Grundschicht kein ganzes Vielfaches der Feinschicht: kein
  Bereich, Hinweis (bei Zahl statt `auto`: Exit 6) – Bambu verlangt dann gleiche Schichthöhen (Print.cpp 1596–1626).
  Ergebnis auf stdout, eine Zeile:
  `Feinbereich: {"modus":"auto","aktiv":…,"einheitlich":…,"grundschicht":…,"feinschicht":…,"feine_duese":…,"gedruckt_grund":{"0.2":0.1,…},"gedruckt_fein":{…},"hinweis":"…","bereiche":[{"objekt":"…","von":…,"bis":…}]}`
  (`gedruckt_*` = erwartete gedruckte Höhe je Düse nach Bambus Raster).
- Erwartete Schichten je Düse wie Bambu: Raster = Einstellwert / round(Hauptdüse / 0,2), Anker immer die 0,2-Düse
  (PrintConfig.cpp 461–469), Band je Düse round(d / 0,2) Rasterschichten, angepasst ins Fenster
  (AdaptiveLayerMerge.cpp 105–122).
- Unbekannte Schlüssel im Plan (auch in `duesen`, `filamente`, `teile`, `zuordnung`): Exit 2.
- `mehrdurchmesser` nur mit `--machine` in der 0,4-Variante (Exit 2); Filamentprofil muss zur Düse passen
  (`compatible_printers` enthält „<Modell> <d> nozzle“; leere Liste ist auch Exit 6) und die Variante zum Düsentyp
  (Exit 6).
- Nach dem Slicen: gewählte Düse je Filament (Größe, Typ, Seite) gegen den Plan, Abweichung Exit 6; fehlt Bambus
  Zuordnung (`nozzle_group_result`) bei `je_filament`/`mehrdurchmesser`: Exit 6. Nur anderer Platz bei gleicher
  Größe/Art ist ein Hinweis – Bambu tauscht gleiche Düsen. **printpi MUSS darum das `nozzle_mapping` beim Druckstart
  aus `group_id` in `slice_info.config` der Datei nehmen, nie aus dem Plan.**
- Exitcodes: 2 Plan ungültig, 4 Modell nicht lesbar, 6 Plan passt nicht zu Drucker/Profil/Modell (auch `zuordnung`
  auf ein Teil, das es nicht gibt), 9 H2C (Düsenlager) mit mehreren Filamenten ohne `--duesen`. Bricht ein Lauf ab,
  steht danach keine Zieldatei da (`--out` wird vorher gelöscht, bei Exit 6 nach dem Slicen auch die `.gcode`).

## Filamentweiche (Track Switch) – was 02.09.02.65 braucht

Belegt aus dem Quelltext (`v02.09.02.65`, nur gelesen):

- Bambu Studio setzt beim Verbinden `has_filament_switcher = enable_filament_dynamic_map = is_fila_switch_ready()`
  (`src/slic3r/GUI/Plater.cpp` um 3666–3672; Bereitschaft: `DevFilaSwitch::IsInstalled() && IsReady()`,
  Plater.cpp 1445–1458). Keine Sperre nach Druckermodell – gilt für jeden Drucker, der eine Weiche meldet (H2C).
- Wirkung in libslic3r:
  - Gruppieren ohne AMS-Grenze je Seite (`ToolOrdering.cpp` 1835–1840: `group_size` = alle Filamente), Auswahl ohne
    AMS-Farbabgleich (`FilamentGroup.cpp` 547–548). Das ist „AMS an beiden Extrudern“: jedes Filament darf auf jede Seite.
  - Dynamische Düsenzuordnung (ein Filament je Schicht auf verschiedenen Düsen) nur bei `auto_spuelen`
    (`fmmAutoForFlush`), mehr als einem Extruder und **nicht** im Mehrdurchmesser-Modus (`Print::is_dynamic_group_reorder`,
    `Print.cpp` 1308–1323). Dann steht im G-Code die Düsennummer an `T…/M620 … H…` (`GCode.cpp` 118) und in
    `slice_info.config` `enable_filament_dynamic_map = true` → Druckstart braucht `nozzle_mapping` V1.
  - G-Code: zusätzliche Kühlung vor dem Turm bei gemischten Extrudertypen, PETG-Vorextrusion (`GCode.cpp` 1058, 1245;
    `WipeTower.cpp` 2246).
  - `slice_info.config`: `<metadata key="has_filament_switcher" value="true"/>` (`bbs_3mf.cpp` 9217).
  - Bambu blendet bei Weiche den Modus „Auto For Match“ aus (`FilamentMapDialog.cpp` 115–117).
- Nicht im Slicer, sondern im Druckstart (printpi): Weiche/AMS-Zuordnung (`ams_mapping` mit Eingang A/B), ggf.
  `nozzle_mapping` V1 bei dynamischer Zuordnung. Das ist printpi-Arbeit (CAPABILITIES T39), nicht Teil von pp4.

## Probe-Slices (Lauf siehe unten)

Lauf 49641356427 (PR #9, erster Stand), bestätigt in Lauf 49659724131 (grün), Variante `schlank`, Release-Paket mit Patch 0001/0002. Alle Fälle ohne Drucker.
Prüfung: `skripte/t86_mehr_auswerten.py` (G-Code + `slice_info.config`).

| Fall | Inhalt | Ergebnis |
|---|---|---|
| P1 | links 0,4 / rechts 0,6 | ok – group_id [0, 1], Mehrdurchmesser-Modus 1, 1 Wechsel |
| M3 (= P2) | links 0,4, Lager 0,2 + 0,6 | ok – drei Größen, group_id [0, 1, 2] |
| M3F | wie M3, Prozess 0,28, Feinbereich 0,07 | **Befund:** Schrift (0,2-Düse) mit 0,035 mm Schichten, unter Bambus Fenster 0,2–0,7 × Düse (0,04). Feinbereich wird für die feinste Düse geteilt → Feinbereich ≥ 0,08 wählen. Mit 0,08: ok (Lauf 2 und 49659724131), drei Größen, 2 Wechsel. |
| M2 | links 0,4 (2 Teile) / Lager 0,6 | ok |
| P3 | links 0,4 Std, Lager 1 = 0,4 High Flow, Lager 2 = 0,4 Std (je_filament) | ok – group_id [0, 1, 2], rechts „Hybrid“, Profilvariante High Flow für F2, `<nozzle id=1 volume_type="High Flow">` |
| P3L | High Flow links, Standard rechts | ok |
| P3A | alle High Flow (auto_spuelen) | ok – Bambu wählte [2, 1, 0], Varianten alle High Flow |
| P4 | 0,4 Std links + 0,6 High Flow rechts (mehrdurchmesser) | ok |
| P5 | Lager 0,6 + 0,6 + 0,2 | ok; Hinweis: Bambu tauscht die zwei gleichen 0,6-Düsen (F2 → Platz 2, F4 → Platz 1). Größe/Typ stimmen; printpi muss `nozzle_mapping` aus `group_id` der Datei nehmen, nicht aus dem Plan. |
| P6 | Stützen + Turm, drei Größen | ok – Support und Prime tower im G-Code, 72 Wechsel |
| U1 | Nutzer-H2C: links 0,4, Vortek 1–3 0,4, 4–5 0,6, montiert 0,4 auf Platz 6 (mehrdurchmesser) | ok; Hinweis wie P5: 0,6-Düsen 4/5 getauscht (F2 → 5, F4 → 4) |
| U2 | Nutzer-H2C nur 0,4 (Plätze 0, 1, 2, 3, 6), 5 Filamente je eigene Düse | ok – group_id [0, 1, 2, 3, 6] |
| U3 | wie U2, auto_spuelen + Filamentweiche | ok – Bambu wählte [1, 3, 6, 2, 0], `has_filament_switcher = true`, `enable_filament_dynamic_map = false` (kein Filament auf mehreren Düsen nötig) |
| W1 | Weiche, je_filament gleiche Größe | ok – `has_filament_switcher = true`, group_id [0, 1, 2, 3] |
| W2 | Weiche + mehrdurchmesser | ok |
| G4, G4X, G4R, G4A, G3L, G4T | gleiche Größe (wie pp3) | ok |
| N1, N2, NG1–NG5 | Fehlerfälle (ohne Regelsatz, 7 Düsen rechts, zu viele Filamente, falsches Profil, TPU High Flow rechts, auto mit gemischten Typen, verschiedene Größen ohne `"modus"`) | alle Fehler wie erwartet (Exit 6 bzw. NG5 Exit 2) |


## Vergleich mit pp3

Bambu Studio slict den H2C **schon gegen sich selbst nicht deterministisch**: pp3 gegen pp3 wich bei G4, G4R, G4T, G4X
und Würfel H2C in 160–210 Zeilen ab (Lauf 49641356427); in Lauf 49646089109 waren drei pp3-Läufe bei G4T gleich, das
neue Programm aber 172 Zeilen anders, obwohl es in Lauf 1 Byte für Byte einem pp3-Lauf glich. Pilz X1C (Baumstützen):
pp3 gegen pp3 4867 Zeilen Unterschied, neu gegen pp3 807 – reine Schwankung. Unterschiede lagen nur in Reihenfolge,
Fortschrittsanzeige (M73) und Kleinigkeiten an einzelnen Stellen.

Deshalb vergleicht `skripte/pp3_vergleich.py` jetzt **inhaltlich** (Vorgabe Koordinator 15.12.2026): gleiche Schichtzahl,
Filament je Filament in mm und g ±0,5 %, Druckzeit laut slice_info ±1 %, gleiche Düsen-/Extruderzuordnung
(filament_maps, Modus, group_id, nozzle-Angaben), gleiche Zahl Werkzeugwechsel, gleiche Temperaturbefehle (Menge) und
Startbefehle (ohne M73). Kommentare, Zeitstempel, Reihenfolge innerhalb einer Schicht zählen nicht. pp3 läuft dreimal,
neu zweimal (Pilz je zweimal); jeder neue Lauf muss einem pp3-Lauf gleichen, sonst kein Release. Gegenprobe lokal:
vertauschte Fälle (G4R statt G4, G3L statt G4A) werden als ABWEICHUNG erkannt.

Lauf 49659724131: **alle 9 Fälle gleich** (G3L, G4, G4A, G4R, G4T, G4X, Pilz X1C, Würfel H2C, Würfel X1C).

Weitere Befunde aus den Läufen (nicht neu durch pp4):
- Job `vergleich` (voll gegen schlank) meldet für Würfel und Pilz „abweichend“ – genauso schon im pp3-Hauptlauf
  49356991186; pp3 wurde damals von Hand als gleichwertig veröffentlicht.
- pi gegen voll: Würfel jetzt 65/59 Zeilen Unterschied (umgestellte Zeilen), vorher gleich – vermutlich dieselbe
  Bambu-Schwankung, beim nächsten Release ansehen.


## Nach der Fable-Durchsicht (16.12.2026) und Feinbereich „auto“ (E47)

Umgesetzt auf `claude/pp4`:

| Punkt | Umsetzung | Prüffall |
|---|---|---|
| M1 | Mehrdurchmesser: Filamentprofil muss zur Düse passen (`compatible_printers`), Profilvariante je Filament zum Düsentyp (alle Modi) – sonst Exit 6 | NG6 (0,4-Profil auf 0,2-Düse) |
| M2 | Nach dem Slicen: Düse je Filament (Größe, Typ, Seite) gegen den Plan, Abweichung Exit 6; anderer Platz bei gleicher Größe/Art nur Hinweis | alle Mix-Fälle (P5/U1: Hinweis) |
| M3 | pp3-Vergleich: feste Fallliste (fehlend = Abweichung), fehlender Kennwert = Abweichung, T-Befehle je Werkzeug, Einstellungen Schlüssel für Schlüssel, alle Befehle außer G0–G3/G17–G19/M73; neuer Fall H2C mehrfarbig ohne `--duesen` | 11 Fälle |
| K3 | Auswertung prüft die Filament-Profilvariante je Filament | alle Fälle |
| K4 | unbekannte Plan-Schlüssel -> Exit 2 | NG9 |
| K5 | Schichthöhe/Feinbereich außerhalb 0,2–0,7 × Düse -> Exit 6 (vorher nur WARNUNG) | NG7 (Feinbereich 0,07) |
| K6 | `mehrdurchmesser` nur mit `--machine` 0,4-Variante, sonst Exit 2 | NG8 |
| Workflow | `inputs.tag` über `env` statt direkt im Skript | – |
| E47 | `"feinbereich": "auto"` (siehe Plan-Format) | FA1 Schrift oben: Bereich nur Z 21,2–22,4, Grund 0,2 / Fein 0,08; FA2 Würfel 0,2 über 94 % der Höhe: „bringt nichts“, einheitlich 0,08; FA3 0,4 + 0,6: kein Bereich, Grund 0,2 |

K1, K7, K8 nicht bearbeitet (Inhalt lag mir nicht vor).

**K2 (pi gegen voll):** mit den Kennwerten von `pp3_vergleich.py` inhaltlich gleich (Würfel 100 Schichten, 955 s;
Pilz 250 Schichten, 9351/9348 s) – die 65/59 Zeilen sind nur Reihenfolge. schlank gegen voll weicht in Einstellungen
(Profil-Laden, z. B. `compatible_printers_condition`, `filament_dev_*`) und beim Pilz in wenigen Befehlen ab
(`M204`, `G29`) – bekannter Stand seit pp3, nicht durch pp4.

**Befund H2C mehrfarbig ohne Düsenplan:** pp3 und pp4 stürzen beide ab (core dump bei „Detect overhangs for
auto-lift“, 4 Würfel, 4 Filamente, `filament_map` aus dem Profil). Kein Rückschritt durch pp4, aber: printpi muss
beim H2C mit mehreren Filamenten immer `--duesen` senden. Der Vergleich führt den Fall mit `--wie-pp3-kaputt`; sobald
pp3 dort ein Ergebnis liefert, gilt wieder der normale Vergleich.

**Läufe:** 49680215372 – alle Düsenfälle ok (FA1–FA3, NG6–NG9 neu), pp3-Vergleich 9 Fälle gleich, Mehrfarb-Modell
fehlte (Eingabe leer). 49690448418 – Düsenfälle ok, pp3-Vergleich: Mehrfarb-Fall stürzt in pp3 und neu ab (s. o.),
übrige 9 Fälle gleich. **49698542932 – grün:** alle Bauten, alle Düsenfälle ok, pp3-Vergleich 10 Fälle gleich,
Mehrfarb-Fall „kaputt wie pp3“.


## Zweite Fable-Durchsicht (16.12.2026, Stand f1d74d3)

| Punkt | Umsetzung | Prüffall |
|---|---|---|
| 1 | Nutzerentscheidung: im Teil-Feinbereich gedruckt 0,04 mm an der 0,2-Düse erlaubt (im Bambu-Fenster; **am Gerät ungetestet**); bei „bringt nichts“ (einheitlich feine Schicht) gedruckt an jeder Düse ≥ 0,08 mm; JSON nennt `gedruckt_grund`/`gedruckt_fein` je Düse | M3F, FA1 (Fein 0,08 → 0,04 gedruckt), FA2 (einheitlich 0,16 → 0,08 an 0,2) |
| 2 | Grundschicht bei `auto` abwärts, bis alle Düsen im Fenster drucken | FA4 (0,6 + 0,2 + 0,6): Grund 0,28, Fein 0,08 |
| 3 | fehlendes `nozzle_group_result` bei `je_filament`/`mehrdurchmesser`: Exit 6 | – |
| 4 | H2C mit mehreren Filamenten ohne `--duesen`: Exit 9 mit klarer Meldung statt Absturz; „kaputt wie pp3“ ganz entfernt; Vergleich `--erwarteter-abbruch h2c_mehrfarbig=9`: jeder neue Lauf Exit 9, jeder pp3-Lauf Exit 9 oder ≥ 128, Exitcodes je Lauf in `<fall>.exit`, Eingabe vorher `test -s` | h2c_mehrfarbig |
| 5 | Auswertung prüft **alle** Schichthöhen je Werkzeug (außer der ersten Schicht) gegen 0,2–0,7 × d; bei `auto` muss die gemeldete Feinschicht an der feinen Düse vorkommen | alle Mix-Fälle |
| 5a | Befund dabei: Brücken melden als `LAYER_HEIGHT` die Fadendicke (≈ Düse), nicht ausgewertet. Turm und Stützen folgen der Schichtung aller Objekte: die 0,6-Düse druckt am Turm im Feinbereich 0,04 mm (M3F, FA4), bei P6 Stützen-Kontaktschicht 0,1 mm an der 0,6-Düse – unter Bambus Fenster, nur Hinweis (am Gerät ungetestet) | M3F, FA4, P6 |
| 6 | mehrere Objekte + Reinigungsturm: Feinbereich nur bei ganzzahligem Verhältnis, sonst `auto` ohne Bereich mit Hinweis, Zahl Exit 6 | FA5 (2 Objekte, `auto`), NG10 (2 Objekte, Zahl 0,08 bei Grund 0,2 = 2,5: Exit 6) |
| 7 | Vorhersage mit Anker 0,2 und Bambus Band-Regel | `plan_text`, `pruefe_schichten` |
| 8 | feine Düse bei `auto` aus den geladenen Teilen | FA1–FA5 |
| 9 | `--out` wird vor dem Lauf gelöscht; bei Exit 6 nach dem Slicen auch die `.gcode` | – |
| 10 | Exitcodes vereinheitlicht (oben), `null` wie weggelassen | – |
| 11 | `steps.v.outputs.tag` und `matrix.variante` über `env` | – |
| 12 | leere `compatible_printers` im Mix: Exit 6 | – |
| 13 | im Befehlsvergleich nur G17 ausgenommen (pp3 gegen pp3 mit G18/G19 gleich, geprüft an Lauf 49698542932) | alle |
| 14 | Doku: printpi nimmt `nozzle_mapping` aus `group_id` (Plan-Format oben) | – |

**Läufe (zweite Durchsicht):** 49708961062 – FA5/NG10 Testmodell falsch (Teile per firstid/lastid, Bambu liest
`<components>`), korrigiert. 49717069587 – Schichtprüfung schlug bei Brücken (Fadendicke als `LAYER_HEIGHT`) und Turm
an, getrennt. **49722292848 – grün:** alle Bauten, alle Düsenfälle (FA1–FA5, NG1–NG10) ok, pp3-Vergleich gleich,
`h2c_mehrfarbig`: pp3 Exit 139 (Absturz), pp4 Exit 9 (saubere Abweisung) – erwarteter Abbruch.

## Offene Gerätefragen (nur am H2C klärbar, jeweils nach Freigabe)

1. Nimmt die heutige H2C-Firmware Dateien mit `multi_nozzle_diameter_mode = 1` an (oder HMS wie H3C 0502-4010)?
2. Reicht `nozzle_mapping` aus `group_id` (Platz → Kopfposition 0/1/16–21), oder braucht es `get_auto_nozzle_mapping`?
3. Verhalten, wenn `<nozzle>` (Durchmesser/Typ) nicht zum Lager passt.
4. High Flow + Standard gemischt (Stufe 1): richtige Düse, richtige Profilwerte, Wechselzeit.
5. Filamentweiche: Rohdaten mit eingebauter Weiche (`aux` Bit 29) noch nicht beobachtet; ob der Drucker Dateien mit
   `has_filament_switcher = true` ohne `nozzle_mapping` V1 annimmt; Eingang A/B im `ams_mapping`.
6. Wechselzeit und Temperaturen beim Lagerwechsel mit verschiedenen Größen; Erstschicht.

Reihenfolge laut `mcp-bambu/docs/SLICER_PP4.md` Schritt 10: Stufe 1 Standard + High Flow gleicher Größe → Stufe 2
links 0,4 / rechts 0,6 → Stufe 3 Lager 0,4 + 0,6 (Nutzer-H2C: Vortek 1–3 0,4, 4–5 0,6).
