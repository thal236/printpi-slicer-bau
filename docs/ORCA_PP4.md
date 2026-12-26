# Orca-Variante pp4: Ereignisse je Schicht, Bemalung mit Kopfzuordnung, Speicher, Wochenprüfung – Bericht

Stand: 26.12.2026, Zweig `claude/orca-pp4`, PR #19 (gegen `claude/orca-pp2`, PR #17). Version `v2.5.4-pp4`.
**Nichts davon ist an einem Drucker getestet.** Alle Aussagen stützen sich auf den Quelltext von OrcaSlicer v2.5.4
(Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c`) oder auf die genannten Actions-Läufe der Workflows `orca`
(<https://github.com/thal236/printpi-slicer-bau/actions/workflows/orca.yml>) und `orca-wochenpruefung`. Zeiten sind
Schätzungen des Slicers, Speicher und Rechenzeit stammen vom GitHub-Läufer (arm64, 4 Kerne), nicht von einem
Raspberry Pi. Zahlen ohne andere Angabe: Lauf **51879312427**; der ganze Probe-Bericht steht dort im Protokoll des
Schritts „Probe pp4 (Ereignisse, Bemalung, Speicher)“ und in der Laufzusammenfassung.

> Nachtrag pp5 (PR #20): drei Hersteller mehr im Paket, Probe aller 565 Druckerprofile gegen das amtliche
> Programm, Bericht `--bericht` (angewandt/umgerechnet/verworfen), `--projekt-aus-3mf` rechnet auf Filamente und Köpfe
> um. Siehe `docs/ORCA_PP5.md`; dieser Bericht beschreibt den Stand pp4.

## Kurzfassung

| Teil | Ergebnis | Beleg |
|---|---|---|
| 1 Ereignisse (`--ereignisse`) | Pause, Filamentwechsel ab einer Schicht, eigener G-Code, Vorlage: gehen, mit und ohne `--koepfe`/`--duesen`. Dateiaufbau und Exitcodes wie bei der Bambu-Fassung. Ereignisse, die eine 3MF mitbringt, gelten weiter und werden jetzt auf den Kopf umgestellt und geprüft. Nach dem Slicen wird jedes Ereignis belegt (Schicht, genau einmal, Kopf), sonst Exit 6 mit festem Grund. **Filamentwechsel zwischen verschieden großen Düsen wird abgewiesen** (`gemischte_duesen`) | Abschnitt 1: 20 Fälle gelingen, 25 Fehlerfälle |
| 2 Bemalung mit Kopfzuordnung | Gemalte Farben (zwei Farben an einem Würfel), gemalte Stützen (erzwingen, sperren) und gemalte Naht landen dort, wo sie gemalt sind, am Kopf laut `--koepfe`/Plan, auch bei 0,4 + 0,6. **Drei Lücken aus pp2 geschlossen**: Modifier ohne eigenes Filament, Filament je Rolle am Objekt/Teil/Höhenbereich, Filament je Rolle im Prozessprofil | Abschnitt 2: 19 Fälle |
| 3 Arbeitsspeicher | **Ziel erreicht: großes Modell 506–529 MB statt 770–773 MB** (mittleres Modell mit Baumstützen 422–447 statt 741–754 MB). Kleiner Patch 0003 (zwei Schalter, 17 eingefügte Zeilen in libslic3r). G-Code und Zeitangaben Byte für Byte gleich; alle 22 Vergleiche mit dem amtlichen Programm weiter „identisch“ | Abschnitt 3 |
| 4 Wochenprüfung | Workflow `orca-wochenpruefung`: montags, neueste stabile OrcaSlicer-Version, Probebau über `orca.yml`, Ergebnis als Issue (höchstens ein offenes je Version). Kein Release, keine Versionsänderung. Belegt durch einen Trockenlauf am PR mit der festen Version; **der Zeitplan selbst läuft erst, wenn die Datei auf dem Hauptzweig liegt** | Abschnitt 4 |
| Ohne neue Schalter unverändert? | ja: pp1-Probe (22 Vergleiche „identisch“ mit dem amtlichen Programm), pp2/pp3-Probe (alle Pflichtfälle), dazu „leere `--ereignisse` = ohne“ Befehl für Befehl | Abschnitt 5 |

Neue Merktexte (`--version`): `printpi-orca-ereignisse-v1`, `printpi-orca-bemalung-v1`.

## 1. Ereignisse je Schicht

### Aufruf und Datei

```
printpi-slicer … --filament A --filament B [--koepfe 3,1 | --duesen plan.json] --ereignisse ereignisse.json --out teil.gcode teil.stl
```

```json
{"mode": "MultiAsSingle",
 "gcodes": [{"type": "PausePrint", "print_z": 5.0},
            {"type": "Custom", "print_z": 8.0, "extra": "M117 Hinweis"},
            {"type": "ToolChange", "print_z": 10.0, "extruder": 2, "color": "#FF0000"}]}
```

Aufbau wie bei der Bambu-Fassung (`docs/PP7.md` auf `claude/pp7`, `docs/PP8.md` auf `claude/pp8`): `type` ist
`PausePrint`, `ToolChange`, `Custom`, `Template` oder `ColorChange`; `print_z` in mm, größer 0; `extruder` = Nummer des
`--filament` ab 1 (Pflicht bei `ToolChange`/`ColorChange`); `color`, `extra`, `mode` dürfen fehlen.

| | Bambu-Fassung (pp7/pp8) | Orca-Fassung (pp4) |
|---|---|---|
| Fehler in der Datei (kein JSON, `gcodes` fehlt, unbekannter Typ, `print_z` ≤ 0, Datei fehlt) | Exit 2 | Exit 2; zusätzlich unbekannter `mode` |
| Ereignis passt nicht / steht nicht im Ergebnis | Exit 6, fester Grund, keine Zieldatei | ebenso; der Grund steht in Klammern am Ende der Meldung |
| Ereignisse aus der 3MF ohne `--ereignisse` | nicht benutzt, nur gezählt | **gelten** (Platte 1), wie OrcaSlicer sie anwendet; neu: auf den Kopf umgestellt und geprüft. Andere Platten: nicht benutzt, Hinweis |
| `--ereignisse` mit 3MF-Ereignissen | ersetzt sie; leere Liste = keine | ebenso |
| Bericht | `--bericht datei.json` | kein `--bericht` (gibt es hier nicht); stattdessen eine Zeile `Ereignisse: {…}` auf stdout |
| `"extruder"` mit Kopfzuordnung | Düse aus Bambus Gruppierung | Filamentplatz = Kopf laut `--koepfe` bzw. `"filamente"` im Plan (`T<platz>`) |
| Filamentwechsel bei gemischten Düsengrößen | Exit 6 `gemischte_duesen` (im Kern abgeschaltet) | Exit 6 `gemischte_duesen` (hier vom Programm, Begründung unten) |
| `ColorChange` ohne `extra` | Marke ohne Befehl, Exit 0 | Exit 6 `farbwechsel_ohne_befehl` |

Ausgabe bei Erfolg (eine Zeile, hier umbrochen):

```json
Ereignisse: {"quelle": "datei", "schichten": 100,
 "liste": [{"typ": "PausePrint", "z_soll": 4.0, "z_ist": 4.05, "schicht": 20, "zeile": 13687, "stand": "angewandt"},
           {"typ": "ToolChange", "z_soll": 8.0, "z_ist": 8.05, "schicht": 40, "filament": 2, "platz": 3, "duese_mm": 0.4, "stand": "angewandt"}],
 "filament_folge": [{"ab_schicht": 1, "z": 0.25, "filament": 1, "platz": 1}, {"ab_schicht": 40, "z": 8.05, "filament": 2, "platz": 3}]}
```

`quelle` ist `datei` oder `3mf`; `platz` zählt ab 0 wie im Düsenplan (= `T<platz>`).

### Was OrcaSlicer v2.5.4 mit Ereignissen macht (nur gelesen)

- `ToolOrdering` (Konstruktor, `GCode/ToolOrdering.cpp` 594–606, 843–847): ein Filamentwechsel wirkt ab der ersten
  Schicht mit Höhe ≥ `print_z` – aber nur, wenn es mehr als einen Filamentplatz gibt, **alle Objekte genau ein
  Filament nutzen** und der Modus `MultiAsSingle` ist. Sonst entfällt er ohne Meldung.
- `ToolOrdering::assign_custom_gcodes` (3341–3403): Pause, eigener Text, Vorlage landen auf der nächstliegenden
  Schicht (bei gleichem Abstand der unteren); je Schicht bleibt **eines**, das andere entfällt ohne Meldung.
- `GCode.cpp` 3632–3670: bei „nacheinander drucken“ werden Ereignisse gar nicht zugeordnet.
- `GCode.cpp` 5731–5808 (`emit_custom_gcode_per_print_z`): Pause = Marke `;PAUSE_PRINT` + `machine_pause_gcode` des
  Druckers (am U1: `M600`); eigener Text = Marke `;CUSTOM_GCODE` + `extra`; Vorlage = Marke + `template_custom_gcode`.
  Der Zweig für `ColorChange` (`color_change_gcode`/M600) ist abgeschaltet (`#if 0`): es käme nur die Marke und `extra`.
- Der Wechsel selbst tauscht nur das Werkzeug (`extruder_override`). **Linienbreiten und Abstände bleiben die der
  Düse des Objekts**: im ersten Probelauf druckte die 0,6-Düse nach einem Wechsel 0,42 mm breite Außenwände
  (lokal gemessen; die Düsenplan-Prüfung aus pp2 hat es mit Exit 6 abgefangen). Darum `gemischte_duesen`.

### Prüfungen

Vor dem Slicen (alle Verstöße werden gemeldet, der erste beendet den Lauf mit Exit 6):

| Grund | Bedeutung |
|---|---|
| `nur_ein_filament` | Filamentwechsel, aber nur ein `--filament` |
| `filament_fehlt` | Filamentnummer größer als die Zahl der `--filament` |
| `nach_objekt` | „nacheinander drucken“ (`print_sequence` by object) |
| `ueber_objekt` | Höhe über dem höchsten Objekt (ohne Raft; mit Raft entscheidet die Prüfung nach dem Slicen) |
| `mehrfarbiges_objekt` | Filamentwechsel, aber ein Objekt nutzt mehrere Filamente (auch gemalte Farbe oder Rollen im Plan) |
| `modus_passt_nicht` | Filamentwechsel mit anderem `mode` als `MultiAsSingle` |
| `gemischte_duesen` | Filamentwechsel zwischen Köpfen mit verschieden großen Düsen |
| `gleiches_filament` | Wechsel auf das Filament, das an der Stelle schon druckt |
| `pause_ohne_befehl` | Pause, aber das Druckerprofil hat keinen `machine_pause_gcode` |
| `vorlage_leer` | Vorlage, aber `template_custom_gcode` ist leer |
| `text_leer` | eigener G-Code ohne Text |
| `farbwechsel_ohne_befehl` | `ColorChange` ohne `extra` |
| `ereignis_ungueltig` | Ereignis aus der 3MF mit unbekanntem Typ, Höhe ≤ 0 oder fehlender Filamentnummer |

Mit Düsenplan zählt der Kopf, auf den gewechselt wird, schon beim Schichtfenster und beim Turm mit (Fall `f_fenster`:
Objekt an 0,2, Wechsel auf 0,8 → „Düsenplan passt nicht“, kein gemeinsames Fenster).

Nach dem Slicen (Exit 6, die Zieldatei wird gelöscht):

- Pause / eigener Text / Vorlage / Farbwechsel: im G-Code-Text steht in der erwarteten Schicht **genau eine** Marke
  dieser Art, bei eigenem Text folgt ihr die erste Zeile des Textes; keine Marke ohne Ereignis. Gründe:
  `nicht_im_gcode`, `mehrfach`, `text_fehlt`, `gleiche_schicht` (zwei Ereignisse derselben Art in einer Schicht).
- Filamentwechsel: aus den Bewegungen des G-Code-Prozessors wird je Schicht bestimmt, welche Köpfe drucken. Von den
  beteiligten Köpfen (Kopf des Objekts, Köpfe der Wechsel) druckt jede Schicht genau den erwarteten und keinen
  anderen – damit sitzt jeder Wechsel in der richtigen Schicht, es gibt keinen weiteren, und der Kopf ist der des
  Filaments. Gründe: `nicht_im_gcode`, `falsche_schicht`, `gleiche_schicht`.

Pause und Wechsel in derselben Schicht wirken beide; die Pause steht im G-Code vor dem Werkzeugbefehl.

### Ergebnisse (Snapmaker U1, Würfel 20 mm, 100 Schichten: 0,25 / 0,45 / … / 20,05 mm)

Die Probe (`orca/skripte/probe_pp4.py`) rechnet die erwartete Schicht selbst aus der Schichtliste des G-Codes und
liest Marken, Werkzeugbefehle und druckende Bewegungen aus dem Text, unabhängig vom Programm.

| Fall | Ergebnis am G-Code |
|---|---|
| Pause 5,0 mm | `;PAUSE_PRINT` + `M600` in Schicht 25 (5,05 mm), einmal |
| eigener G-Code 8,0 mm (zwei Zeilen) | `;CUSTOM_GCODE` + `M117 Hinweis` in Schicht 40 (8,05 mm) |
| Wechsel → 2 ab 10,0 mm, ohne Angabe | T0 bis Schicht 49, T1 ab Schicht 50 (10,05 mm) |
| … `--koepfe 3,1` | T2 bis Schicht 49, T0 ab Schicht 50 |
| … Plan 0,4 + 0,6, Filamente auf Platz 0 und 1 (beide 0,4) | T0 → T1 ab Schicht 50; Außenwand beider Köpfe 0,42 mm |
| … Plan, Filamente auf Platz 3 und 2 (beide 0,6) | T3 → T2 ab Schicht 50; Außenwand beider Köpfe 0,63 mm |
| … Plan, Turm aus | T0 → T1 ab Schicht 50 |
| Pause 4,0 · Wechsel → 2 ab 8,0 · Text 12,0 · Wechsel → 1 ab 14,0 · Wechsel → 3 ab 16,0 | Pause Schicht 20, Text Schicht 60; T0 → T1 (Schicht 40) → T0 (70) → T2 (80) |
| dasselbe mit Plan 0,6 + 3 × 0,4, Filamente auf Platz 1, 3, 2 | T1 → T3 (40) → T1 (70) → T2 (80), alle 0,42 mm; Platz 0 (0,6) unbenutzt |
| Pause und Wechsel beide bei 10,0 mm | beide in Schicht 50; Pause (Zeile 28850) vor dem Werkzeugbefehl (Zeile 28936) |
| Pause und Wechsel bei 8,18 mm (zwischen zwei Schichten) | beide in Schicht 41 (8,25 mm) |
| Vorlage (`template_custom_gcode` gesetzt) | Marke + `M117 Vorlage` in Schicht 30 |
| `ColorChange` mit `"extra": "M600"` | Marke + `M600` in Schicht 35 |
| Ziel `.gcode.3mf` | wie `.gcode` |
| Ereignisse aus der 3MF (Pause 4,0, Wechsel → 2 ab 10,0), ohne `--ereignisse` | Pause Schicht 20, T0 → T1 ab Schicht 50 |
| … `--koepfe 2,4` | T1 → T3 ab Schicht 50 |
| … Plan, Filamente auf Platz 3 und 2 | T3 → T2 ab Schicht 50, 0,63 mm |
| `--ereignisse` ersetzt die Ereignisse der 3MF | nur der eigene Text, kein Wechsel |
| Elegoo Centauri Carbon (ein Kopf): Pause 5,0 mm | `;PAUSE_PRINT` + `M600` in Schicht 25 |

Fehlerfälle (alle mit dem erwarteten Exitcode und Grund, nach jedem steht keine Zieldatei da): kein JSON, `gcodes`
fehlt, unbekannter Typ, `print_z` 0, unbekannter `mode`, Datei fehlt (alle Exit 2); `nur_ein_filament`,
`filament_fehlt`, `ueber_objekt`, `nach_objekt`, `mehrfarbiges_objekt` (zwei Objekte mit verschiedenen Filamenten;
gemalte Farbe; Rollen im Plan), `modus_passt_nicht`, `gemischte_duesen` (aus der Datei und aus der 3MF),
`gleiches_filament`, `gleiche_schicht` (zwei Wechsel; zwei Pausen), `pause_ohne_befehl`, `text_leer`, `vorlage_leer`,
`farbwechsel_ohne_befehl`, kein gemeinsames Schichtfenster mit dem Kopf des Wechsels, 3MF-Ereignis mit nur einem
`--filament` (alle Exit 6).

## 2. Bemalte Modelle mit Kopfzuordnung

### Was das Programm tut

Mit `--koepfe` oder `--duesen` wird das Modell vom Filament (Reihenfolge der `--filament`) auf den Filamentplatz =
Kopf umgestellt (`stelle_modell_auf_koepfe_um`):

- gemalte Farben (`paint_color`, Zustand je Dreieck = Filament): `FacetsAnnotation::remap_states` (seit pp2);
- `extruder` am Objekt, am Teil, an Höhenbereichen (seit pp1);
- **neu:** Filament je Rolle (`outer_wall_filament_id`, `inner_wall_filament_id`, `sparse_infill_filament_id`,
  `internal_solid_filament_id`, `top_surface_filament_id`, `bottom_surface_filament_id`, `support_filament`,
  `support_interface_filament`, `wipe_tower_filament`) am Objekt, am Teil, an Höhenbereichen **und im Prozessprofil**.
  OrcaSlicer gibt einer gesetzten Nummer Vorrang vor dem Filament des Teils (`PrintObject.cpp`, `apply_to_print_region_config`); ohne
  Umstellen druckte die Rolle an einem Platz, auf dem nur ein Platzhalter liegt. Rollen aus dem Plan (`"rollen"`)
  gehen wie bisher vor;
- **neu:** ein Teil oder Modifier **ohne** eigenes Filament bleibt ohne. pp2 schrieb ihm das Filament des Objekts
  fest ein; ein Modifier erbt aber vom Teil, das er überdeckt.

Gemalte Stützen (`paint_supports`) und Nähte (`paint_seam`) tragen keine Filamentnummer und bleiben unverändert;
welcher Kopf Stützen druckt, bestimmen `support_filament` bzw. die Rolle `stuetzen` im Plan.

Gemalt mit einem Filament, das nicht angegeben ist: an Druckern mit mehreren Köpfen **Exit 6** (bisher nur mit
`--koepfe`/Plan; ohne Angabe druckte libslic3r die Fläche still mit einem anderen Filament). An Druckern mit einem
Kopf bleibt der einfarbige Druck möglich, mit Hinweis „die Farbe entfällt“.

Ausgabe bei bemalten Modellen zusätzlich (eine Zeile):

```json
Bemalung: {"farben": [{"filament": 3, "platz": 2, "duese_mm": 0.6, "druckt": true}, {"filament": 2, "platz": 3, "duese_mm": 0.6, "druckt": true}],
           "stuetzen": {"erzwingen": 0, "sperren": 0}, "naht": {"erzwingen": 0, "sperren": 0}, "fuzzy": 0}
```

`druckt` sagt, ob der Kopf der Farbe im Ergebnis druckt (aus den Bewegungen des G-Code-Prozessors). Eine gemalte
Fläche, die keinen Druck ergibt (zu klein, verdeckt), ist ein Hinweis, kein Abbruch.

### Ergebnisse (Probe, Lage aus der Datei, Objekt bei x 100)

| Fall | Köpfe | Befund am G-Code |
|---|---|---|
| Würfel 15 mm: Deckfläche Filament 2, Seite +X Filament 3; ohne Angabe | T0, T1, T2 | Grundkörper T0 z 0,25–14,85; Deckfläche T1 nur z 14,25–15,05; Seite T2 nur x 107,8–114,8 |
| … `--koepfe 2,4,1` | T1, T3, T0 | Grundkörper T1, Deckfläche T3, Seite T0, gleiche Bereiche |
| … Plan 0,4 + 0,6, Filamente auf Platz 1 / 3 / 2 | T1 (0,4), T3 (0,6), T2 (0,6) | gleiche Bereiche; Außenwand T1 0,42, T3 0,63, T2 0,63 mm |
| … Plan, Grundkörper an 0,6: Platz 2 / 0 / 1 | T2 (0,6), T0 (0,4), T1 (0,4) | gleiche Bereiche; Außenwand T2 0,63, T0 0,42, T1 0,42 mm |
| gemalt mit Filament 3, nur zwei `--filament` (ohne Angabe; mit Plan) | – | Exit 6 |
| T-Stück, gemalte Stützen nur unter dem linken Arm, Stützart „nur gemalt“ | T0 | Stützen nur links (x 97,9–119,1; Säulenmitte bei 120) |
| Gegenprobe ohne Bemalung | T0 | keine Stützen |
| … Plan 0,4 + 0,6, Rolle `stuetzen` „grob“ | T0, T2 | Teil T0, Stützen nur T2 (0,6), nur links |
| linker Arm gemalt „keine Stützen“, Stützart automatisch, `--koepfe 3` | T2 | Stützen nur rechts (x 120,9–142,1) |
| `support_filament` 2 im Prozessprofil, `--koepfe 3,1` | T2, T0 | Teil T2, Stützen T0 (= Kopf von Filament 2) |
| `support_filament` 2 am Objekt (3MF), `--koepfe 3,1` | T2, T0 | Teil T2, Stützen T0 |
| Quader 20 mm, gemalte Naht (Streifen 4 mm auf der Seite +X) | T0 | Außenwand beginnt in 100 von 100 Schichten im Streifen |
| Gegenprobe ohne Bemalung | T0 | 0 von 100 Schichten |
| … Plan 0,4 + 0,6, Teil auf Platz 3 (0,6) | T3 | 100 von 100 Schichten im Streifen |
| Teil A (Filament 1), Teil B (Filament 2), Modifier ohne Filament in B; ohne Angabe | T0, T1 | A nur T0 (x 100,2–114,8), B nur T1 (x 120,2–134,8) |
| … `--koepfe 3,1` | T2, T0 | A nur T2, B nur T0 |
| … Plan 0,4 + 0,6, Filamente auf Platz 0 und 2 | T0, T2 | A nur T0, B nur T2 |
| Elegoo Centauri Carbon (ein Kopf): gemalter Würfel, ein Filament | – | Exit 0, Hinweis „die Farbe entfällt“ |

Gegenprobe zur Modifier-Lücke, **lokal auf x86** mit dem Programmtext von pp2 und derselben libslic3r (kein
Actions-Lauf): mit `--koepfe 3,1` druckte pp2 im Bereich des Modifiers in Teil B mit T2, dem Kopf von Filament 1
(193 mm Filament: Außenwand 39, Innenwand 39, Füllung 116); pp4 druckt Teil B ganz mit T0.

## 3. Arbeitsspeicher

### Befund

pp2 hatte die Bewegungsliste des G-Code-Prozessors (`GCodeProcessorResult::moves`, 96 Byte je Eintrag) als Ursache
benannt. Genauer (Quelltext und Messung mit `--speicher`, das jetzt die Liste ausweist):

1. Die Liste hat beim großen Modell 1,07 Mio. echte Bewegungen (98 MB). `GCodeProcessor::calculate_time` merkt sich
   dazu je Bewegung bis zu drei Einträge `actual_speed_moves` und **fügt daraus Zwischenpunkte in
   die Liste ein**: 2,72 Mio. Einträge = 249 MB, belegt 367 MB. Gelesen werden die Zwischenpunkte nur von der
   Vorschau der Oberfläche (Ansicht „tatsächliche Geschwindigkeit“).
2. Die Liste wächst durch Verdoppeln und wird dabei umkopiert; geschieht das kurz vor dem Ende, liegen alte und neue
   Fassung zugleich im Speicher (beim großen Modell: Verdopplung bei 1 048 576 von 1 071 622 Einträgen).

Die Liste ganz wegzulassen oder nach der Zeitschätzung freizugeben geht nicht klein: `GCodeProcessor::finalize`
liest sie nach dem Schreiben noch (Bahn außerhalb des Betts, Warnungen), und die Prüfungen dieses Programms
(Düsenplan, Ereignisse, Bemalung) lesen sie ebenfalls.

### Patch 0003 (`orca/patches/0003-printpi-bewegungsliste-klein.patch`)

Zwei Schalter in `printpi.hpp`, Vorgabe aus = OrcaSlicer unverändert; `printpi-slicer` setzt beide immer.
17 eingefügte Zeilen in `GCodeProcessor.cpp` und `.hpp`, keine gelöschte.

| Schalter | Wirkung |
|---|---|
| `printpi_ohne_zwischenpunkte` | `calculate_time` legt keine `actual_speed_moves` an; es werden keine Zwischenpunkte eingefügt |
| `printpi_bewegungen_vorab` | so viele Einträge werden zu Beginn belegt (`reserve`), kein Umkopieren. Das Programm schätzt die Zahl nach dem Slicen aus den fertigen Druckbahnen (2 × Punkte + 16 × Bahnen + Turm + 200 000; beim großen Modell 2,67 Mio. für 1,07 Mio. echte). Unbenutzter Platz kostet nur Adressraum; schlägt das Belegen fehl, wächst die Liste wie sonst |

Neu zur Messung: `--bewegungen-voll` schaltet beides ab (libslic3r wie in pp2).

### Bedingung „Byte für Byte gleich“

- Die Probe slict jedes Modell „wie ausgeliefert“ (zweimal) und mit `--bewegungen-voll` und vergleicht die ganze
  G-Code-Datei über SHA-256 sowie die gemeldete Druckzeit. Ausgenommen ist genau eine Kopfzeile, die Datum und
  Uhrzeit des Laufs trägt (`; generated by OrcaSlicer 2.5.4 on …`). Ergebnis: gleich bei allen drei Modellen.
- Alle 22 Vergleiche der pp1-Probe mit dem amtlichen OrcaSlicer bleiben „identisch“ (Abschnitt 5).
- **Ein erster Versuch war nicht gleich** und wurde verworfen: er übersprang den ganzen Block in `calculate_time`.
  Darin steht ein `continue`, das für Blöcke, die weder Druck noch Leerfahrt noch Wischen sind, auch den Eintrag in
  die Zeittabelle der M73-Zeilen auslässt. Folge: 17 M73-Zeilen um ein bis zwei Zeilen verschoben (lokal gesehen),
  und im Lauf 51875295915 meldete die pp1-Probe bei acht Druckern „nicht mehr identisch mit der Referenz“. Der
  Patch lässt das `continue` jetzt unangetastet.

### Messwerte (Lauf 51879312427, Spitze des Prozesses über `/usr/bin/time`)

| Modell | Lauf | Spitze MB | Rechenzeit s | nach Freigabe MB | nach dem G-Code MB | Einträge der Bewegungsliste | Druckzeit s | G-Code gleich dem ersten Lauf |
|---|---|---|---|---|---|---|---|---|
| großes Modell (Pilz, 1,92 Mio. Dreiecke, Baumstützen, 32 MB G-Code) | wie ausgeliefert | **513** | 8,3 | 337 | 513 | 1 071 622 (98 MB) | 9920 | – |
| | wie ausgeliefert, zweiter Lauf | **511** | 8,2 | 332 | 511 | 1 071 622 | 9920 | ja |
| | `--bewegungen-voll` (libslic3r wie pp2) | 773 | 8,4 | 346 | 706 | 2 723 043 (249 MB, belegt 367 MB) | 9920 | ja |
| | `--threads 2` | 483 | 12,2 | 317 | 482 | 1 071 622 | 9920 | ja |
| | `--threads 1` | 444 | 20,2 | 257 | 443 | 1 071 622 | 9920 | ja |
| mittleres Modell (Pilz, 120 000 Dreiecke, Baumstützen) | wie ausgeliefert | **447** | 5,2 | 261 | 411 | 1 071 585 | 10071 | – |
| | wie ausgeliefert, zweiter Lauf | **422** | 5,2 | 251 | 387 | 1 071 585 | 10071 | ja |
| | `--bewegungen-voll` | 741 | 5,4 | 247 | 600 | 2 738 992 (250 MB, belegt 458 MB) | 10071 | ja |
| Würfel mit Plan (Platz 3 → 2), Pause und Filamentwechsel | wie ausgeliefert (zweimal) | 40 | 0,2 | 32 | 40 | 27 346 | 1070 | ja |
| | `--bewegungen-voll` | 42 | 0,2 | 32 | 42 | 40 821 | 1070 | ja |

„Gleich“ heißt: SHA-256 der ganzen Datei ohne die Datumszeile und die gemeldete Druckzeit stimmen überein
(großes Modell 31 974 249 Byte, mittleres 31 960 667 Byte, Würfel 971 117 Byte).

Dieselbe Messung im Schritt „Düsenplan-Probe“ dieses Laufs (großes Modell, wie ausgeliefert): 506 und 518 MB; im
Lauf 51877720159: 522 und 529 MB (mit `--bewegungen-voll` 770 MB). Über beide Läufe also **506–529 MB**.

In der pp1-Probe desselben Laufs (gleiche Messung): U1 großes Modell 526 MB (pp2: 766), Centauri Carbon 551 MB
(pp2: 794); amtliches Programm 838 und 840 MB.

Was die Messung zeigt:

- Der Bedarf nach dem G-Code-Schreiben ist jetzt zugleich die Spitze; davor liegt das Slicen mit rund 420 MB.
- Mit `--threads 2` rund 30 MB weniger bei anderthalbfacher Rechenzeit, mit `--threads 1` rund 70 MB weniger bei
  2,4-facher Rechenzeit.
- Auf dem Zielgerät nicht gemessen. Der vorab belegte Adressraum (beim großen Modell 244 MB, davon 98 MB benutzt)
  setzt voraus, dass das System Speicher nicht streng zuteilt (Linux-Vorgabe `vm.overcommit_memory` 0 oder 1); bei
  strenger Zuteilung (2) und knappem Speicher fällt das Programm auf das alte Wachsen zurück.

## 4. Wochenprüfung (`.github/workflows/orca-wochenpruefung.yml`)

Vorbild ist `neue-version.yml` des Bambu-Teils (wöchentlich, Aufruf des Bau-Workflows) – dort mit Release, hier
bewusst ohne.

| Job | Rechte | Was er tut |
|---|---|---|
| `pruefen` | `contents: read` | liest die feste Version aus `orca.yml`, fragt die neueste stabile OrcaSlicer-Version ab (`releases/latest`, zählt keine Vorabversionen), lässt nur Namen der Form `vX.Y.Z` zu, vergleicht, holt den Commit des Tags |
| `probe` | `contents: read` | ruft `orca.yml` mit dem neuen Tag auf: Patches anwenden, libslic3r und `printpi-slicer` bauen, Paket, amtliches AppImage als Referenz, alle drei Proben |
| `melden` | nur `issues: write` | baut aus `ergebnis/kurz.md` (neu: `orca/skripte/kurzbericht.sh`, Ergebnis je Schritt, wie die Patches passten, Pflichtfall-Listen) den Text und legt das Issue „Orca-Wochenprüfung: OrcaSlicer vX.Y.Z“ an |

- Zeitplan montags 04:30 UTC; von Hand mit `tag` (bestimmte Version) und `trocken` (kein Issue).
- **Höchstens ein offenes Issue je Version:** gibt es schon eines mit genau diesem Titel, wird keines angelegt. Hat
  sich das Ergebnis seit dem letzten Vermerk geändert (z. B. nach einer Korrektur der Patches), kommt ein Kommentar
  dazu, sonst nichts.
- Nichts wird geändert: kein Release, kein Commit, kein Umstellen von `ORCA_TAG`. Das Probe-Paket liegt nur als
  Artefakt des Laufs vor (Name `…-vX.Y.Z-probe-…`).
- `orca.yml` ist dafür aufrufbar geworden (`workflow_call` mit `tag`, `commit`, `version`); ohne Eingaben gelten die
  festen Werte wie bisher. Im Probelauf wird die Prüfsumme des AppImage nur festgehalten (`orca/referenz.txt`
  gehört zur festen Version). `bauen.sh` schreibt je Patch „passt“, „passt mit Versatz“ oder „passt nicht“ nach
  `ergebnis/patches.md`.

Belegt: bei einem Pull Request, der die Workflow-Datei ändert, läuft ein Trockenlauf mit der festen Version
selbst. Lauf **51879312460** (Commit `128513a`): `pruefen` grün (feste Version
v2.5.4 gefunden, Commit des Tags geholt), `probe` grün (derselbe Ablauf wie `orca.yml`, alle drei Proben in
Ordnung), `melden` grün – der Issue-Text steht im Protokoll des Jobs und in der Laufzusammenfassung („Die Patches
passen, der Bau gelingt und alle Proben sind in Ordnung“, Tabelle je Schritt, Pflichtfall-Listen), angelegt wurde
nichts. Dass ein fehlgeschlagener Probebau den Ablauf nicht abbricht, zeigt Lauf 51875295891 (`probe` rot,
`melden` trotzdem grün).

Nicht belegt, weil am PR nicht möglich: der Zeitplan (läuft nur auf dem Hauptzweig), das Anlegen eines echten
Issues, der Kommentar bei geändertem Ergebnis, und der Fall „neue Version vorhanden“ (v2.5.4 ist die neueste).

## 5. Ohne neue Schalter unverändert

- pp1-Probe (Schritt „Probe-Slices und Vergleich“): alle Pflichtfälle in Ordnung, **22 Vergleiche mit dem amtlichen
  OrcaSlicer „identisch“** (Befehl für Befehl), wie in pp2 – jetzt mit Patch 0003 und beiden Schaltern an.
- pp2/pp3-Probe (Schritt „Düsenplan-Probe“): alle Pflichtfälle in Ordnung, darunter „ohne Angabe = `--koepfe 1,2` =
  Plan mit gleichen Düsen“ und der Vergleich mit dem fertigen Profil 0.4+0.6.
- pp4-Probe: `--ereignisse` mit leerer Liste = ohne `--ereignisse`; 3MF mit Ereignissen + leere Liste = 3MF, deren
  Ereignisse zu Platte 2 gehören – jeweils Befehl für Befehl gleich.

Verhalten, das sich ohne neue Schalter ändert (alles Fälle, die vorher still falsch liefen oder scheiterten):

| Fall | pp2 | pp4 |
|---|---|---|
| 3MF mit Ereignissen, die OrcaSlicer still wegließe (z. B. Wechsel bei mehrfarbigem Objekt, zwei Pausen in einer Schicht, Pause ohne Pausenbefehl im Profil) | Exit 0, Ereignis fehlt | Exit 6 mit Grund |
| 3MF mit Filamentwechsel und `--koepfe`/Plan | Wechsel auf den Platz mit der Filamentnummer (nicht umgestellt) | Wechsel auf den Kopf des Filaments |
| Modifier ohne Filament in einem Teil mit anderem Filament, mit `--koepfe`/Plan | Bereich druckt am Kopf des Objekt-Filaments | druckt am Kopf des Teils |
| Filament je Rolle am Modell oder im Prozessprofil, mit `--koepfe`/Plan | nicht umgestellt | umgestellt |
| gemalt mit einem nicht angegebenen Filament, Drucker mit mehreren Köpfen, ohne `--koepfe` | Exit 0, andere Farbe | Exit 6 |
| `--out datei.gcode` ohne Ordner | Exit 7 (libslic3r legt den Ordner „“ an) | geht |
| stdout | – | zusätzliche Zeilen `Ereignisse: {…}` und `Bemalung: {…}`, wenn es welche gibt |

## 6. Was offen ist

- **An keinem Drucker getestet** (Liste unten).
- Filamentwechsel je Schicht zwischen verschieden großen Düsen geht nicht (abgewiesen). Dafür müsste libslic3r die
  Bahnen ab der Wechselschicht mit der anderen Düse rechnen – kein kleiner Patch.
- Filamentwechsel je Schicht geht nur, wenn alle Objekte genau ein Filament nutzen (Bedingung von OrcaSlicer). Mit
  Rollen im Plan, gemalter Farbe oder mehreren Filamenten: Exit 6.
- Ereignisse sind nur am Snapmaker U1 und (Pause) am Elegoo Centauri Carbon geprobt. Filamentwechsel an einem
  Drucker mit einem Kopf und mehreren Filamenten (Wechsler vor einer Düse) ist nicht geprobt.
- Ereignisse zusammen mit `"schichthoehe_je_duese"` (zwei Durchgänge) sind nicht geprobt.
- Die Prüfung „Filamentwechsel“ zählt nur die beteiligten Köpfe (Kopf des Objekts und der Wechsel); ein eigenes
  Stützfilament an einem dritten Kopf wird nicht mitgeprüft (kein Probefall).
- Den Text von eigenem G-Code prüft niemand; wer ihn übergibt, verantwortet ihn. Spricht er einen unbenutzten Kopf
  an, lehnt die Düsenplan-Prüfung den Lauf ab (Exit 6).
- Gemalte Fuzzy-Skin-Flächen werden gezählt (`"fuzzy"`), sind aber nicht geprobt.
- Bemalung: geprobt sind ungeteilte Dreiecke (ganze Flächen), selbst erzeugte Dateien. Fein gemalte Flächen aus
  der Oberfläche von OrcaSlicer/Bambu Studio (geteilte Dreiecke) laufen durch denselben Code von libslic3r
  (`remap_states`), sind aber nicht mit einer echten Datei belegt.
- Speicher: gemessen auf dem Läufer, nicht auf dem Zielgerät mit 2 GB. Der Bedarf beim Slicen selbst (rund 420 MB
  beim großen Modell) ist unverändert.
- Wochenprüfung: Zeitplan, echtes Issue und Kommentar sind unbelegt (Abschnitt 4). Sie wird erst wirksam, wenn
  `orca/` und die Workflow-Dateien auf dem Hauptzweig liegen.
- Ein `--bericht` wie in der Bambu-Fassung gibt es in der Orca-Fassung nicht; printpi liest die Zeilen
  `Ereignisse:` und `Bemalung:` von stdout.

## 7. Am Drucker zu prüfen (nichts davon ist getestet)

1. Pause am U1: hält `M600` (Pausenbefehl des Profils) den Druck an der genannten Schicht an, und setzt er sauber fort?
2. Filamentwechsel ab einer Schicht am U1 (T0 → T1, gleiche Düsengröße): Wechsel in der genannten Schicht, Turm,
   Temperatur des neuen Kopfs rechtzeitig, Haftung der ersten Schicht des neuen Filaments.
3. Pause und Wechsel in derselben Schicht: Verhalten beim Fortsetzen (die Pause steht vor dem Werkzeugbefehl).
4. Eigener G-Code je Schicht: wird der Text an der Stelle ausgeführt (z. B. `M117`), stört er den Ablauf nicht?
5. Gemalte Farben bei 0,4 + 0,6: Passung der Farbgrenzen, wenn Grundkörper und gemalte Fläche mit verschieden
   breiten Linien gedruckt werden (Deckfläche 0,63 mm auf Körper 0,42 mm und umgekehrt).
6. Gemalte Stützen am groben Kopf (0,6) unter einem Teil vom feinen Kopf: Ablösen, Abstand der Trennschicht.
7. Gemalte Naht: liegt die Naht am Teil im gemalten Streifen (hier nur am Beginn der Außenwand im G-Code belegt)?
8. Speicher und Rechenzeit auf dem Zielgerät (2 GB) mit dem großen Modell, mit und ohne `--threads 2`.
9. Weiter offen aus pp2: Turmlinien 0,75/0,8 mm aus der 0,4-Düse, Anfahrmenge an großen Düsen, Werkzeugwechsel-Code
   des U1 zwischen verschieden großen Düsen, Füllbänder.

## 8. Läufe

| Lauf | Workflow | Commit | Ergebnis |
|---|---|---|---|
| 51869016416 | orca | `35a8884` | nur Versionsnummer; Abhängigkeiten neu gebaut (Cache von PR #17 nicht sichtbar); alle Proben grün |
| 51873618304 | orca | `b80bd4c` | erster Stand; Bau rot: Übersetzungsfehler im Programm (Textverkettung) |
| 51875295915 | orca | `88f8fc1` | übersetzt. pp1-Probe rot: acht Drucker „nicht mehr identisch mit der Referenz“ – der erste Zuschnitt von Patch 0003 verschob M73-Zeilen. pp4-Probe rot: die Prüfung zählte die Schichten der Bewegungen ab 1 statt ab 0 |
| 51875295891 | orca-wochenpruefung | `88f8fc1` | Trockenlauf: `pruefen` grün, `probe` rot (wie oben), `melden` grün – der Ablauf steht |
| 51877720159 | orca | `ada49b0` | Patch 0003 neu (M73 unverändert, Vorab-Belegung), `gemischte_duesen`, Schichtzählung ab 0: **alle drei Proben grün**, 22 Vergleiche „identisch“; großes Modell 522–529 MB (770 mit `--bewegungen-voll`) |
| 51877720140 | orca-wochenpruefung | `ada49b0` | vom nächsten Lauf abgelöst (abgebrochen) |
| **51879312427** | orca | `128513a` | Endstand des Programms: dazu Drucker mit einem Kopf in der Probe. **Alle drei Proben grün**, 22 Vergleiche „identisch“; großes Modell 511–513 MB (773 mit `--bewegungen-voll`) |
| **51879312460** | orca-wochenpruefung | `128513a` | Trockenlauf vollständig grün, Issue-Text im Protokoll |
| 51881164764, 51881164710 | orca, orca-wochenpruefung | `2d8141e` | Bestätigung nach dem Bericht (Programm unverändert): beide grün |

Größe (Lauf 51879312427): Programm 52 066 224 Byte (pp2: 51 966 064), Paket 14 497 324 Byte (pp2: 14 465 936).
libslic3r neu bauen nach geändertem Patch: 6 min (Lauf 51877720159).

Lokal (x86, Ubuntu 24.04, gleicher Quelltext, MPFR und Python aus dem System statt aus Orcas `deps`, weil die
Downloads hier gesperrt waren) liefen alle drei Proben ebenfalls durch; lokale Werte sind im Bericht als solche
bezeichnet und ersetzen keinen Actions-Lauf.
