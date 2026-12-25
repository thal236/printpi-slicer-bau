# pp8: Filamentwechsel je Schicht an Druckern mit mehreren Düsen, gemischte Düsengrößen an H3C/P3C

Stand: Entwurf (Pull Request #18 gegen `claude/pp7`, kein Release). Alles hier ist nur durch Slicen geprüft
(Bau-Workflow, Läufe unten), **nichts am Drucker**. Grundlage: Bambu Studio `v02.09.02.65`, Variante `schlank`.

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
  - mit Düsenplan wie bisher: gewählte Düse je Filament gegen den Plan (Größe, Typ, Seite).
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
  Filament aus dem Plan, Düsenliste je Platz, `nozzle_diameter` unverändert, Linienbreiten der ersten Schicht 0,42 mm
  (außer der Schlüssel steht in der `--process`-Datei selbst).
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

ERGEBNISSE_FOLGEN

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
8. Erstschicht-Linienbreite 0,42 mm an H3C/P3C mit 0,2- und 0,8-Düse.
