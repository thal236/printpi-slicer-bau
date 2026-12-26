# pp8: Filamentwechsel je Schicht an Druckern mit mehreren Düsen, gemischte Düsengrößen an H3C/P3C

Stand: Entwurf (Pull Request #18 gegen `claude/pp7`, kein Release). Alles hier ist nur durch Slicen geprüft
(Bau-Workflow, letzter Lauf 51868341594), **nichts am Drucker**. Grundlage: Bambu Studio `v02.09.02.65`, Variante `schlank`.

Merktexte: **`printpi-studio-v2`** (ersetzt `printpi-studio-v1`) und neu **`printpi-duesen-wechsel-v1`**
(`--version`, `--help`). Version im Bericht: `…-pp8`.

## Kurz

| Teil | Ergebnis |
|---|---|
| 1 Filamentwechsel ab einer Schicht (`--ereignisse`, `ToolChange`) an H2C, H2D, H2D Pro, X2D, H3C, P3C | geht, mit und ohne `--duesen` (H2C nur mit Plan, wie bisher). Der Kern von Bambu Studio brauchte dafür keine Änderung; pp7 wies den Fall nur ab, weil er ungeprüft war. Neu sind die Prüfungen nach dem Slicen und die Düse je Wechsel im Bericht. |
| 2 Gemischte Düsengrößen an H3C und P3C (`"modus": "mehrdurchmesser"`) | geht **ohne neuen Patch**: Bambu hat H3C und P3C selbst im Regelsatz. Eigene Schichthöhe je Düse über Bambus Zusammenfassen der Schichten wie am H2C, Feinbereich wie am H2C. Einschränkung: ein Filament je Werkzeug. |
| 2 H2D, H2D Pro, X2D | Neu: Düsenplan auch dort (je Seite eine Düse). H2D und H2D Pro: gemischte Größen gehen mit Bambus Original-Regelsatz. X2D: kein Regelsatz bei Bambu → Exit 6. |
| 3 Mehrere Ereignisse, Pause + Wechsel in einer Schicht, Wechsel im Höhenbereich, Wechsel mit Schichthöhen-Profil | geht; zwei Wechsel oder zwei Pausen/Texte in derselben Schicht enden mit Exit 6 `gleiche_schicht`. |

**Ohne neue Ereignisse und ohne neuen Modus bleibt das Ergebnis wie pp7:** belegt mit den vorhandenen Vergleichen im
selben Bau-Lauf (pp7-Probe A0 gegen Release pp6, Werkzeugwechsler-Probe gegen pp5, Vergleich mit pp3, Düsenfälle pp4).

## Teil 1: Filamentwechsel ab einer Schicht

### Was Bambu Studio macht (Quelltext v02.09.02.65, nur gelesen)

- **Ereignis → Schichten:** `ToolOrdering`-Konstruktor (`GCode/ToolOrdering.cpp`): hat der Druck mehr als ein
  Filament, nutzen alle Objekte genau eines und steht der Modus auf `MultiAsSingle`, dann liefert
  `CustomGCode::custom_tool_changes` die Paare (Höhe, Filament). `collect_extruders` setzt ab der ersten Schicht mit
  `print_z ≥ Höhe` den `extruder_override`; diese Schicht und alle darüber drucken mit dem neuen Filament. Das ist
  unabhängig vom Druckermodell.
- **Gruppierung der Düsen:** Die Gruppierung (`ToolOrdering::get_recommended_filament_maps`) rechnet mit der Liste
  „Filamente je Schicht“ (`layer_filaments`), die **nach** dem Überschreiben entsteht. Das Filament aus dem Ereignis
  ist darin enthalten und bekommt wie jedes andere eine Düse: bei „Nozzle Manual“ die aus `filament_nozzle_map`
  (H2C/H3C/P3C mit Plan), bei „Manual“ die Seite aus `filament_map` (H2D/X2D mit Plan), bei „Auto For Flush“ wählt
  Bambu. `Print::extruders(true)` zählt das Ereignis-Filament mit (Turm: `Print::has_wipe_tower`).
- **Turm und Spülen:** Der Turm entsteht, sobald mehr als ein Filament druckt (`has_wipe_tower`, mit
  `enable_prime_tower`). Gespült wird nur zwischen Filamenten derselben Düse; an eigener Düse je Filament ist der
  Wechsel ein Düsen-/Werkzeugwechsel ohne Spülen.
- **Abgeschaltet im Mehrdurchmesser-Modus:** `CustomGCode::tool_changes_active` ist dort falsch,
  `Print::apply` entfernt die Wechsel (`effective_custom_gcodes`). Bleibt Exit 6 `gemischte_duesen`.
- **Dynamische Zuordnung:** Mit Filamentweiche und „Auto For Flush“ darf ein Filament je Schicht auf einer anderen
  Düse liegen (`Print::is_dynamic_group_reorder`). Dann gibt es keine „richtige Düse je Filament“ → Exit 6
  `dynamische_zuordnung`.
- **Pause und Wechsel in derselben Schicht:** `ToolOrdering::assign_custom_gcodes` überspringt `ToolChange` und merkt
  je Schicht **ein** anderes Ereignis (Pause, eigener Text). Pause und Wechsel in einer Schicht wirken darum beide; im
  G-Code steht die Pause am Schichtanfang vor dem Wechsel (`GCode.cpp`, `emit_custom_gcode_per_print_z`).
- **Firmware-Befehle beim Wechsel** (aus Bambus `change_filament_gcode` der Profile, unverändert): `M620 S<n>A` …
  `T<n>` … `M621 S<n>A` (n = Filamentnummer − 1), dazu `M620.6 I<n> H<Düse>`. `H` ist −1, solange die Gruppierung
  keine dynamische Zuordnung meldet (pp6-Befund). Welche Düse ein Filament bekommt, steht in `slice_info.config`
  (`group_id` je `<filament>`, Seite in `filament_maps`); die Firmware bzw. printpi beim Druckstart
  (`nozzle_mapping`) setzt das um. **Was die Firmware damit wirklich tut, ist nur am Gerät prüfbar.**

### Was `printpi-slicer` jetzt macht

- Die Abweisung `mehrere_duesen` aus pp7 entfällt. `ToolChange` geht an allen Modellen, mit und ohne `--duesen`.
- **Vor dem Slicen** (Exit 6, fester Grund): wie pp7 (`nur_ein_filament`, `filament_fehlt`, `nach_objekt`,
  `ueber_objekt`, `gemischte_duesen`, `mehrfarbiges_objekt`, `modus_passt_nicht`), neu `dynamische_zuordnung` und
  `gleiches_filament` (Wechsel auf das Filament, das an der Stelle schon druckt – wirkungslos).
- **Nach dem Slicen** (Exit 6, keine Zieldatei):
  - Wechsel sitzt in der ersten Schicht ab der Höhe (`nicht_im_gcode`),
  - jede Schicht druckt von den beteiligten Filamenten genau das erwartete – also richtige Schicht und kein weiterer
    Wechsel (`falsche_schicht`),
  - zwei Wechsel in derselben Schicht: der erste bliebe wirkungslos (`gleiche_schicht`), ebenso zwei Pausen/eigene
    Texte in derselben Schicht (bei pp7 `nicht_im_gcode`),
  - das neue Filament hat in Bambus Gruppierung genau eine Düse (`duese_fehlt`, `dynamische_zuordnung`),
  - mit Düsenplan wie bisher: gewählte Düse je Filament gegen den Plan (Größe, Typ, Seite); bei einem
    Wechsel-Ereignis nur für die Filamente, die drucken (geladene, unbenutzte Filamente sind dabei üblich).
- **Ohne Plan an zwei Extrudern** (H2D, H2D Pro, X2D): Bambus Gruppierung bestimmt die Seite. Bei einem Wechsel wird
  `filament_map` nach dem Slicen aus dem Ergebnis übernommen (wie das Original-CLI), damit `filament_maps` in
  `slice_info.config` zur Düse passt. Ohne Wechsel-Ereignis bleibt es wie pp7.
- **Bericht** (zusätzliche Felder, sonst wie pp7):
  - `ereignisse[].duese`: `{"platz", "durchmesser_mm", "typ", "extruder"}` der Düse des neuen Filaments
    (`platz` = `group_id` in `slice_info.config`),
  - `filament_folge`: `[{"ab_schicht", "z", "filament"}]` – welches Filament ab welcher Schicht druckt,
  - `duesen_je_filament`: Düse je benutztem Filament (an Druckern mit mehreren Düsen oder mit Plan).

### Düsenplan an H2D, H2D Pro, X2D (neu)

Bisher Exit 6 („kein Düsenlager“). Jetzt: je Seite eine Düse, `"seite": "links"` = Platz 0, `"rechts"` = Platz 1.

```json
{"modus": "je_filament",
 "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4}, {"seite": "rechts", "platz": 1, "durchmesser": 0.4}],
 "filamente": [1, 0]}
```

- `je_filament`: feste Seite je Filament (Bambu „Manual“, `filament_map`). Mehrere Filamente auf einer Seite sind
  erlaubt (dort wird gespült).
- `mehrdurchmesser`: nur H2D und H2D Pro (Bambus Regelsatz), X2D Exit 6.
- `auto_spuelen` und `filamentweiche`: Exit 6 (ohne `--duesen` verteilt Bambu ohnehin selbst).

## Teil 2: gemischte Düsengrößen

### Was Bambu Studio für H3C und P3C vorsieht

- `resources/info/multi_nozzle_rules.json` enthält im Original **H3C, P3C, H2D, H2D Pro** (je 0,2/0,4/0,6/0,8 mm), nicht
  H2C (dafür Patch 0001) und nicht X2D.
- H3C/P3C sind „single-extruder multi-nozzle“. Im Mehrdurchmesser-Modus wählt die Studio-Oberfläche je Filament
  **Durchmesser** (`filament_diameter_map`) und **Fluss** (`filament_volume_map`), Modus „Nozzle Manual“. Der Kern
  ordnet dann nicht nach `filament_nozzle_map` zu, sondern der Reihe nach die erste freie Düse mit passendem
  Durchmesser und Fluss, das AMS-Werkzeug zuletzt (`get_recommended_filament_maps`, Zweig `fmmNozzleManual` +
  `single_ext_multi_nozzle` + `multi_diameter_mode`; `Print::resolve_manual_nozzle_map` kehrt dort sofort zurück).
- Reicht die Kapazität einer Sorte (Durchmesser, Fluss) nicht, hängt der Kern **virtuelle Düsen** an
  (`build_filament_group_context`, „virtual filaments that get mapped onto physical trays when the print starts“).
  Jede feste Düse hält 1 Filament; nur das AMS-Werkzeug mehr, und nur wenn `extruder_ams_count` ein AMS meldet.
- `nozzle_diameter` bleibt der Wert des Druckerprofils; die Größen stehen je Platz in `extruder_nozzle_diameter`
  (`has_authoritative_per_slot_nozzle_diameters` ist bei `handle_hotend_as_extruder` immer wahr).
- Linienbreite der ersten Schicht: Oberfläche und CLI setzen an diesen Modellen im Mehrdurchmesser-Modus
  `initial_layer_line_width` und `initial_layer_infill_line_width` der Prozessprofile auf 0,42 mm
  (`uses_multi_nozzle_initial_layer_line_width`, `PresetBundle::update_multi_nozzle_process_values`,
  `BambuStudio.cpp` `apply_multi_nozzle_process_values`).
- Schichten: wie am H2C Raster = Einstellwert / (Hauptdüse / 0,2), jede Düse druckt ein Band aus Rasterschichten im
  Fenster 0,2–0,7 × Düse (`AdaptiveLayerMerge`, `layer_grid_nozzle_diameter`). Kein Unterschied zum H2C.

### Welcher Patch nötig ist

**Keiner.** Der Regelsatz ist im Original vorhanden; Patch 0002 (Rückfall über `filament_map`) greift nicht, weil
`printpi-slicer` `filament_diameter_map` immer füllt. `patches/` ist unverändert (0001 und 0002 wie pp4).

### Was `printpi-slicer` jetzt macht (H3C, P3C)

```json
{"modus": "mehrdurchmesser",
 "duesen": [{"platz": 0, "durchmesser": 0.4}, {"platz": 2, "durchmesser": 0.6}, {"platz": 5, "durchmesser": 0.2}],
 "filamente": [0, 2, 5]}
```

- Setzt wie Studio: `multi_nozzle_diameter_mode`, „Nozzle Manual“, `filament_diameter_map`/`filament_volume_map` je
  Filament aus dem Plan, Düsenliste je Platz, `nozzle_diameter` unverändert, Linienbreiten der ersten Schicht
  (`initial_layer_line_width`, `initial_layer_infill_line_width`) 0,42 mm. Ist die `--process`-Datei ein Systemprofil
  von Bambu (`"from": "system"`), immer; bei einem eigenen Profil nur für Schlüssel, die nicht in der Datei selbst
  stehen – sonst bleibt deren Wert, mit Warnung auf stderr und im Bericht. **Für printpi:** ein flach
  zusammengeführtes Prozessprofil nennt alle Schlüssel selbst und behält darum seine Breiten (Warnung beachten).
  An H2D/H2D Pro ändert Studio diese Breiten nicht (dort bleibt z. B. 0,5 mm).
- **Ein Filament je Werkzeug** (jeder Platz höchstens einmal in `"filamente"`), sonst Exit 6. Grund: Bambu würde sonst
  virtuelle Düsen anlegen, die es am Gerät nicht gibt. Mehrere Filamente am AMS-Werkzeug gehen im
  Mehrdurchmesser-Modus damit **nicht** (bei gleicher Größe mit `je_filament` weiter ja).
- `--machine` muss die 0,4-Variante sein, Filamentprofil je Düsengröße (`… @BBL H3C 0.6 nozzle`), wie am H2C.
- `"schichthoehe"`, `"feinbereich"` (Zahl oder `"auto"`) wie am H2C.
- Nach dem Slicen: gewählte Düse je Filament muss im Plan stehen, Größe und Typ müssen passen, keine Düse doppelt.
  Bambu darf gleich große Werkzeuge tauschen (Hinweis) – **printpi nimmt die Zuordnung aus `group_id` der Datei.**
- Filamentwechsel je Schicht im Mehrdurchmesser-Modus: Exit 6 `gemischte_duesen` (im Kern abgeschaltet).

## Probe und Läufe

`probe/pp8/pp8_probe.py` (Dateien aus `probe/pp7/mach.py`), Schritt „Mehrdüsen-Drucker (pp8)“ in `bau.yml`, läuft bei
jedem Bau von `schlank`. Prüfung am G-Code (`M620 S<n>A` je Schicht, Marken, Schichthöhen je Werkzeug), an
`slice_info.config` (`group_id`, `filament_maps`, `<nozzle>`) und am Bericht.

### Läufe (Bau-Workflow `bau.yml`, Pull Request #18, Variante `schlank`, Studio v02.09.02.65)

| Lauf | Stand | Ergebnis |
|---|---|---|
| 51861187349 | erster Stand | Bau grün. pp8-Probe 86 Fälle, 6 falsch: (a) Probe verlangte ein unbenutztes Filament in `slice_info` (Fehler der Probe), (b) H2C mit Plan und einem geladenen, aber unbenutzten Filament: Exit 6 aus der Planprüfung (siehe „Befund“ unten). pp6-Probe: 3 Abweichungen, alle gewollt (Mehrdurchmesser an H3C/P3C und Düsenplan am H2D jetzt Exit 0 statt 6). Düsenfälle pp4, pp7-Probe (32 Fälle, A0 gleich pp6), Vergleich mit pp3 „gleich“: grün |
| **51863820706** | Planprüfung bei Wechsel-Ereignis nur für druckende Filamente, Probe nachgebessert, pp6-Sollwerte angepasst | **alles grün:** pp8-Probe **92 Fälle, 0 falsch, 0 offen**; pp7-Probe 32 Fälle, 0 falsch (A0 gleich pp6); Werkzeugwechsler-Probe gegen pp5 ohne Abweichung; Düsenfälle pp4 ok; Vergleich mit pp3 „gleich“; Vorschaubilder ok |
| **51865855066** | Probe schreibt die Erwartung je Fall ins Job-Log (Programm unverändert) | **alles grün**, dieselben Zahlen: pp8-Probe 92 Fälle, 0 falsch; pp7-Probe 32 Fälle, 0 falsch; Vergleich mit pp3 „gleich“. Im Log belegt: Pause vor Wechsel (M2, alle vier Modelle), Schicht 15,1 mm und 250 Schichten (M3) |
| **51868341594** | Korrektur: Erstschicht-Linienbreiten an H3C/P3C im Mehrdurchmesser-Modus. Beim Gegenprüfen am Log von 51865855066 stand nur `initial_layer_line_width` auf 0,42 mm; `initial_layer_infill_line_width` blieb 0,6 mm, weil Bambus Systemprofil den Wert selbst nennt. Jetzt wie Studio: Systemprofil immer 0,42, eigenes Profil behält seinen Wert mit Warnung. Probe prüft beide Breiten | **alles grün:** pp8-Probe **93 Fälle, 0 falsch, 0 offen** (alle Mix-Fälle an H3C/P3C: 0,42 / 0,42; eigenes Profil mit 0,45: bleibt 0,45 mit Warnung im Bericht, die andere 0,42); pp7-Probe 32 Fälle, 0 falsch (A0 gleich pp6); Werkzeugwechsler-Probe gegen pp5, Düsenfälle pp4, Vergleich mit pp3 „gleich“, Vorschaubilder: grün |

Die Tabellen unten stammen aus Lauf 51863820706; die Läufe 51865855066 und 51868341594 haben dieselben Fälle mit
demselben Urteil bestätigt (Filamentlängen der Mix-Fälle an H3C/P3C ändern sich durch die schmalere erste Schicht
leicht).

### Teil 1 (Lauf 51863820706): Wechsel auf Filament 2 ab 10,0 mm, Würfel 20 mm, zwei Filamente

Geprüft je Fall: genau ein `M620 S1A` und zwar in Schicht 10,0 mm, kein weiterer Wechsel in den Schichten, Wechsel
vor dem Druck wie ohne Ereignis, Bericht `angewandt` mit `z_ist` 10,0 und Düse, `group_id` in `slice_info.config`
= Düse im Bericht (mit Plan = geplanter Platz), `filament_maps` passt zur Seite der Düse.

| Modell | ohne Plan | Plan (F1, F2 → Platz) | Plan vertauscht | beide auf einer Düse |
|---|---|---|---|---|
| X1C (Gegenprobe) | F1, F2 → Düse 0 | – | – | – |
| H2C | Exit 9 (wie bisher: nur mit Plan) | [0, 1] → 0, 1; `filament_maps` „1 2“ | [2, 0] → 2, 0; „2 1“ | [0, 0] → 0, 0; +61 mm Filament (Spülen) |
| H2D | Bambu wählt: beide Düse 0 (links), „1 1“ | [0, 1] → 0, 1; „1 2“ | [1, 0] → 1, 0; „2 1“ | [1, 1] → 1, 1; „2 2“; +61 mm |
| H2D Pro | beide Düse 0, „1 1“ | [0, 1] → 0, 1; „1 2“ | [1, 0] → 1, 0; „2 1“ | – |
| X2D | beide Düse 0, „1 1“ | [0, 1] → 0, 1; „1 2“ | [1, 0] → 1, 0; „2 1“ | – |
| H3C | Bambu wählt: F1 → 1, F2 → 0 | [0, 2] → 0, 2 | [5, 3] → 5, 3 | [0, 0] → 0, 0; +116 mm |
| P3C | F1 → 1, F2 → 0 | [0, 2] → 0, 2 | [5, 3] → 5, 3 | [0, 0] → 0, 0; +116 mm |

- **Turm:** in allen Fällen vorhanden (51–52 Turm-Abschnitte). **Spülen:** an eigener Düse je Filament kein
  Mehrverbrauch; teilen sich beide Filamente eine Düse, braucht der Druck 61 mm (H2C, H2D) bzw. 116 mm (H3C, P3C) mehr
  Filament als mit eigenen Düsen (Fälle `W_<Modell>_spuelen`).
- Ohne Plan an H2D/H2D Pro/X2D legt Bambus Gruppierung beide Filamente auf die linke Düse (wie schon bei pp5
  beobachtet); wer die Seite bestimmen will, schickt den Plan.
- Abweisungen (alle Exit 6, keine Zieldatei): H2C Filamentweiche + `auto_spuelen` → `dynamische_zuordnung`; H2C und
  H3C `mehrdurchmesser` + Wechsel → `gemischte_duesen`; Wechsel auf Filament 1, das schon druckt →
  `gleiches_filament`; zwei Wechsel bei 10,05 und 10,1 mm → `gleiche_schicht`; zwei Pausen bei 5,0 und 5,05 mm →
  `gleiche_schicht`.

### Teil 3 (Lauf 51863820706), je an X1C, H3C (Plan [0, 1, 2]), H2D (ohne Plan), H2C (Plan [0, 1, 2])

| Fall | Eingabe | Ergebnis (an allen vier Modellen) |
|---|---|---|
| M1 | Pause 4,0 · Wechsel → 2 ab 8,0 · eigener Text 12,0 · Wechsel → 1 ab 14,0 · Wechsel → 3 ab 16,0 | Wechsel genau in den Schichten 8,0 / 14,0 / 16,0 mm auf Filament 2 / 1 / 3, Pause in 4,0, Text in 12,0; `filament_folge` 1 → 2 → 1 → 3; H3C/H2C: Düsen 0, 1, 2 wie Plan |
| M2 | Pause und Wechsel → 2 beide bei 10,0 | beide in Schicht 10,0 mm; die Pause steht im G-Code vor dem Wechsel (Lauf 51865855066) |
| M3 | Quader 40 mm mit Höhenbereich 10–20 mm (0,10 mm), Wechsel bei 15,05 | 250 Schichten, Wechsel in Schicht 15,1 mm (erste Schicht ab 15,05) |
| M4 | Würfel mit Schichthöhen-Profil 0,2 → 0,08 → 0,28, Wechsel bei 10,0 | Wechsel in Schicht 10,0204 mm (erste Schicht ab 10,0), Bericht `z_ist` 10,020365 |

In M2–M4 sind drei Filamente geladen, es drucken zwei; das dritte steht weder in `slice_info.config` noch in
`duesen_je_filament`.

### Teil 2 (Lauf 51863820706): gemischte Größen, Prozess 0,20 mm, `--machine` 0,4-Variante

Geprüft: `multi_nozzle_diameter_mode` in `slice_info.config`, `group_id` je Filament zeigt auf eine `<nozzle>` des
Plans mit der geplanten Größe, keine Düse doppelt, Schichthöhen je Werkzeug aus dem G-Code (ohne Brücken, Turm,
Stützen) im Fenster 0,2–0,7 × Düse und häufigste Höhe wie erwartet.

| Fall | H3C | P3C | H2D | H2D Pro |
|---|---|---|---|---|
| 0,4 + 0,6 | 0,2 / 0,3 mm | 0,2 / 0,3 | 0,2 / 0,3 | 0,2 / 0,3 |
| 0,4 + 0,6 mit Bambus Original-Regelsatz (`--resources`, ohne Patch 0001) | – | – | 0,2 / 0,3 | 0,2 / 0,3 |
| 0,4 + 0,2 | 0,2 / 0,1 | 0,2 / 0,1 | 0,2 / 0,1 | 0,2 / 0,1 |
| 0,4 + 0,6 + 0,2 auf Platz 0 / 2 / 5 | 0,2 / 0,3 / 0,1; Düsen 0, 2, 5 | ebenso | – | – |
| `"schichthoehe": 0.24`, 0,4 + 0,6 | 0,24 / 0,36 | 0,24 / 0,36 | 0,24 / 0,36 | 0,24 / 0,36 |
| Feinbereich `"auto"` (Sockel 0,4, Aufsatz 0,2 bei Z 10–14) | aktiv, Z 10–14, Feinschicht 0,08: 0,2-Düse druckt 0,04 | ebenso | ebenso | ebenso |
| Feinbereich 0,08 als Zahl | 0,2-Düse 0,04 im Bereich | ebenso | ebenso | ebenso |
| Plan [3, 1, 4] mit 0,4 / 0,4 / 0,6 | Exit 0; Bambu tauscht die gleich großen Werkzeuge (F1 → 1, F2 → 3), Hinweis | ebenso | – | – |
| zwei Filamente auf einem Werkzeug | Exit 6 | Exit 6 | – | – |
| 0,4-Filamentprofil auf 0,6-Düse | Exit 6 | Exit 6 | Exit 6 | Exit 6 |

X2D `mehrdurchmesser`: Exit 6 (kein Regelsatz). H2D mit `auto_spuelen` im Plan: Exit 6.
Gleiche Größe mit Plan an H2D, H2D Pro, X2D: [0, 1] → Düsen 0, 1 (`filament_maps` „1 2“), [1, 0] → 1, 0 („2 1“).

### Tabelle je Modell

| Modell | gleiche Größe | gemischte Größe | eigene Schichthöhe je Düse | Feinbereich |
|---|---|---|---|---|
| H2C | ja, mit Plan (`je_filament`, `auto_spuelen`; pp3/pp4) | ja, `mehrdurchmesser` mit Patch 0001 + 0002 (pp4) | ja (Bambus Zusammenfassen der Schichten, pp4) | ja, Zahl oder `auto` (pp4) |
| H2D | ja: ohne Plan (Bambu verteilt, pp5), **neu** mit Plan feste Seite je Filament | **neu** ja, `mehrdurchmesser` links ≠ rechts; läuft mit Bambus Original-Regelsatz | ja (belegt 0,2/0,3, 0,2/0,1, 0,24/0,36) | ja (belegt `auto` und Zahl) |
| H2D Pro | wie H2D | wie H2D | wie H2D | wie H2D |
| X2D | ja: ohne Plan, **neu** mit Plan feste Seite | **nein**, Exit 6: Bambu führt das Modell nicht im Regelsatz; ginge nur mit einem Patch wie 0001 (nicht gebaut, Bambu nennt keine Werte für das Modell) | – | – |
| H3C | ja (pp6: Plan oder ohne Plan wie Bambu-CLI) | **neu** ja, ohne Patch; ein Filament je Werkzeug | ja (belegt 0,2/0,3/0,1, 0,24/0,36) | ja (belegt `auto` und Zahl) |
| P3C | wie H3C | wie H3C | wie H3C | wie H3C |

„Ohne Patch“ heißt genau: kein neuer Patch, und für H2D/H2D Pro reicht Bambus Originaldatei
`multi_nozzle_rules.json` (Fälle `D_H2D_mix_originalregeln`, `D_H2DP_mix_originalregeln`). Das Programm selbst ist
weiter mit Patch 0001/0002 gebaut; 0002 ändert nur den Rückfall ohne `filament_diameter_map`, der hier nicht läuft.
Gegen das unveränderte Bambu Studio (`voll`) ist der Fall nicht gegengeprüft.

## Befunde und Offenes

- **Am Drucker ist nichts geprüft** (Liste unten).
- **Befund (nicht geändert, wie pp7):** Steht im Düsenplan ein Filament, das im Druck nicht vorkommt, meldet Bambus
  Gruppierung dafür Düse 0, und die Planprüfung nach dem Slicen endet am H2C mit Exit 6 („Bambu wählte Düse 0 …“),
  wenn das Filament laut Plan auf einer anderen Seite liegt (Lauf 51861187349, Fälle M2–M4 am H2C). pp8 prüft **nur
  bei einem Wechsel-Ereignis** bloß die druckenden Filamente; ohne Ereignis bleibt das Verhalten wie pp7, damit sich
  ohne neue Argumente nichts ändert. Sinnvoll wäre, das allgemein zu lockern – eigener Auftrag.
- Mehrdurchmesser an H3C/P3C: nur ein Filament je Werkzeug. Mehrere Farben am AMS-Werkzeug plus eine andere
  Düsengröße bräuchte `extruder_ams_count` (AMS-Angabe), das `printpi-slicer` nicht setzt (schon bei pp6 offen).
- Filamentwechsel je Schicht im Mehrdurchmesser-Modus bleibt abgewiesen (im Kern abgeschaltet).
- Filamentwechsel je Schicht mit Filamentweiche + `auto_spuelen` bleibt abgewiesen; mit Filamentweiche und
  `je_filament` ist der Fall nicht durch einen Probefall belegt.
- Wechsel-Ereignisse an Objekten mit eigenem Stützfilament: die Prüfung zählt nur die beteiligten Filamente
  (Objektfilament und Wechsel-Filamente); kein Probefall.
- `nozzle_volume_type` (High Flow, TPU285) im Mehrdurchmesser-Modus an H3C/P3C/H2D: nicht durch einen Probefall belegt.
- Düsenplan an H2D/H2D Pro/X2D: `extruder_nozzle_slot` usw. werden wie am H2C gesetzt; belegt ist das Ergebnis
  (`group_id`, `filament_maps`), nicht jede einzelne Einstellung.
- Echte Studio-Dateien fehlen weiter (alle Probe-Dateien sind selbst erzeugt), wie bei pp7.
- Die pp6-Probe hat zwei Sollwerte gewechselt (`…_mehrdurchmesser_seit_pp8`, `H2D_plan_seit_pp8`: Exit 0 statt 6).

## Am Gerät zu prüfen (nichts davon ist getestet)

1. Filamentwechsel ab einer Schicht an H2C, H2D, H2D Pro, X2D, H3C, P3C: wechselt die Firmware in der genannten
   Schicht auf die Düse aus `group_id`, mit und ohne `nozzle_mapping` beim Druckstart?
2. Pause und Wechsel in derselben Schicht: Verhalten beim Fortsetzen (Pause steht vor dem Wechsel).
3. H3C/P3C mit gemischten Düsengrößen: nimmt die Firmware die Datei an (`multi_nozzle_diameter_mode = 1`), holt sie
   das Werkzeug mit der Größe aus `<nozzle>`/`group_id`, was passiert bei abweichender Bestückung?
4. H3C/P3C: Bambu tauscht gleich große Werkzeuge – stimmt die Zuordnung am Gerät, wenn printpi `group_id` übernimmt?
5. H2D/H2D Pro mit verschiedenen Größen links/rechts: Annahme der Datei, Erstschicht, Turm mit zwei Linienbreiten.
6. Düsenplan an H2D/H2D Pro/X2D mit fester Seite je Filament: druckt die geplante Seite?
7. Gedruckte Schichthöhen im Feinbereich (0,04 mm an der 0,2-Düse) und am Turm, wie schon bei pp4 offen.
8. Erstschicht-Linienbreite 0,42 mm an H3C/P3C mit 0,2- und 0,8-Düse; an H2D/H2D Pro die unveränderte Breite des
   Profils (0,5 mm) an einer 0,2-Düse.

## Lizenz und Kalibrierdateien im Paket

Das Pi-Paket (`schlank`) enthält jetzt `LICENSE.txt` (AGPL-3.0, aus Bambu Studio), `LIZENZHINWEISE.md`
(Vorlage `schlank/LIZENZHINWEISE.md`), `quelle.txt` (Tag, Commits, Patches, Baulauf) und die unveränderten
Kalibrierdateien `resources/calib/pressure_advance/auto_pa_line_{single,dual}.3mf`. Der Schritt „Paketinhalt prüfen“
in `bau.yml` bricht ab, wenn etwas davon fehlt.
