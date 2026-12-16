# T86 – Mehr als zwei Düsengrößen am H2C (links + Lager rechts)

> **Stand pp4 (15.12.2026):** Patches 0001/0002 liegen jetzt in `patches/` und sind im normalen Bau (`pi`, `schlank`).
> Der Workflow `t86-mehr.yml` ist entfallen; alle Fälle laufen in `bau.yml` (Schritt „Düsenfälle prüfen“). Mehrdurchmesser
> nur noch mit ausdrücklichem `"modus": "mehrdurchmesser"`. Bericht: `docs/PP4_BERICHT.md`.

Stand 14.12.2026. **Nur Quellcode-Analyse, Patches und ein vorbereiteter Workflow – kein Druck.**
Neu (Zweig `claude/t86-gleiche-groesse`): Abschnitt **„Gleiche Größe“** – je Filament eigene Düse ohne
Mehrdurchmesser-Modus, Merktext `printpi-duesen-gleich-v1`.
Auftrag: mcp-bambu `docs/ENTSCHEIDUNGEN.md` „T86 Erweiterung (Nutzer 14.12.2026)“: am H2C links + mehrere
verschiedene Größen im rechten Lager (bis 6 Köpfe) in **einem** Druck. Ergänzt `docs/T86_DUESEN.md` (Zweig
`claude/t86-duesen`, Fall A–C, nur zwei Größen); dessen Dateien sind hier nicht geändert.

Quellen (nur gelesen):

- Bambu Studio `v02.09.02.65`, Commit `7aff212e8ab491fb29065973e65de5e5fe0918b8` (07.12.2026). Pfade unten relativ
  zu `src/` bzw. `resources/`.
- OrcaSlicer PR #14125 „H2D X2D Multi Nozzle Size Printing Support“ (Squash-Commit `7d44b60a` auf `main`,
  08.10.2026) und PR #13782 (Zweig von LixNix, Kopf `24360505`, 26.05.2026, **nicht** in `main`; Vorläufer von #14125).
  Geholt per `git fetch` der PR-Refs (die GitHub-API war für dieses Repo in der Sitzung nicht freigeschaltet).

## Kurzantwort

- **Orca** löst „gemischte Größen“ nur über die Frage *welcher Extruder druckt dieses Filament* (`filament_map`).
  Ein Durchmesser je Extruder (`nozzle_diameter[e]`). Beim H2C gibt es zwei Extruder → **höchstens zwei Größen**.
  Für das Lager hat Orca nichts. Übernehmen lohnt nur die kleine Index-Korrektur (Durchmesser über `filament_map`).
- **Bambu Studio 02.09.02.65** hat schon alles, was man für mehr Größen braucht: eine Düsenliste **je Lagerplatz**
  mit eigenem Durchmesser (`extruder_nozzle_diameter`), Zuordnung Filament → Düse (`filament_nozzle_map`,
  `filament_diameter_map`), Schichtraster an der 0,2-Düse mit **zusammengefassten Schichten** für gröbere Düsen,
  Linienbreiten und Werte je Durchmesser, Reinigungsturm je Düse, Wechsel-G-Code mit Durchmesser je Düse.
  Das alles hängt am **Mehrdurchmesser-Modus**, und der ist für den H2C **nicht freigeschaltet**.
- Die „zweite zusätzliche Größe“ scheitert an drei Stellen (Details unten, Teil 2):
  1. kein H2C-Eintrag in `resources/info/multi_nozzle_rules.json` → Modus aus (CLI und GUI schalten ab,
     libslic3r wirft bei Modus an einen Fehler);
  2. ohne Modus bleiben in der Düsenliste nur Düsen mit **dem einen** Druckdurchmesser (`printer_variant`) nutzbar;
  3. mit Modus, aber ohne Durchmesser je Platz (`extruder_nozzle_diameter` fehlt, so füllt es die Bambu-CLI) gilt
     **ein Durchmesser je Extruder** (`nozzle_diameter = [links, rechts]`) – alle 6 Lagerplätze haben dann die Größe
     „rechts“. Das ist genau „links ≠ rechts geht, eine weitere Größe im Lager geht nicht“.
- **Weg für printpi** (Patch-Satz `patches/t86-mehr/`): H2C-Regelsatz eintragen (Werte wie H2D), Durchmesser-Fallback
  über `filament_map` (aus Orca), und `printpi-slicer --duesen <json>` füllt die Düsenliste je Platz mit Durchmesser
  und Typ, setzt den Modus und die Zuordnung Filament → Düse. Kein Umbau der Engine.

## Gleiche Größe – je Filament eigene Düse (Hauptfall, ohne Mehrdurchmesser-Modus)

Nutzerentscheidung 14.12.2026: Am H2C (links festes Hotend, rechts Vortek-Lager Plätze 1–6) soll die Düsenwahl auch
mit **mehreren gleich großen Düsen** gehen, am besten **je Filament eine eigene Düse** (weniger Spülen). Das darf
nicht vom Mehrdurchmesser-Modus (`multi_nozzle_diameter_mode`, `multi_nozzle_rules.json`, Patch 0001) abhängen.

### Quellcode-Befund (Bambu Studio 02.09.02.65, Commit `7aff212e`)

Kurz: **Geht ohne Mehrdurchmesser-Modus.** Bambu hat dafür den Modus `filament_map_mode = "Nozzle Manual"`
(`fmmNozzleManual`, laut Kommentar „nur H2C“): `filament_nozzle_map` ist dann je Filament der **Index in der
Düsenliste**, und die Engine nimmt genau diese Düse.

| Stelle | Was dort passiert |
|---|---|
| `src/libslic3r/PrintConfig.hpp` 393–399, `PrintConfig.cpp` 1122–1127 | Modi: `Auto For Flush`, `Auto For Match`, `Manual`, `Nozzle Manual`, `Default` |
| `src/libslic3r/MultiNozzleUtils.cpp` 36–98 `build_nozzle_list_from_extruder_nozzles` | Düsenliste aus `extruder_nozzle_count/_volume_type/_diameter/_slot`. Mit `extruder_nozzle_slot` gilt **Index = Platz = `group_id`**, leere Plätze werden Platzhalter (`installed = false`). Gilt für alle Maschinen, ohne Modus-Abfrage. |
| `src/libslic3r/GCode/ToolOrdering.cpp` 1923–1932 | Die Gruppierung nimmt diese Liste „for ALL machine types“. |
| `ToolOrdering.cpp` 1986–1993 | **Ohne** Mehrdurchmesser-Modus wird jede Düse mit Durchmesser ≠ `printer_variant` abgeschaltet. Gleiche Größe = Profilgröße → alle Düsen bleiben nutzbar. (Folge: links ≠ rechts geht ohne Modus **nicht**.) |
| `src/libslic3r/Print.cpp` 3314–3337 `resolve_manual_nozzle_map` | Bei `Nozzle Manual` am Mehrdüsen-Drucker (H2C) wird `filament_nozzle_map` aufgelöst – **außer** im Mehrdurchmesser-Modus an Einzel-Extrudern. Aufruf vor der Gruppierung (`ToolOrdering.cpp` 3636–3638). |
| `MultiNozzleUtils.cpp` 101–176 `resolve_manual_nozzle_map_to_index` | Ist jeder Wert schon ein gültiger Index (im Bereich, Düse eingebaut, **Extruder = `filament_map`−1**, Typ passt zu `filament_volume_map`), bleibt die Liste **unverändert**. Sonst gilt sie als alter „Gruppen-Schlüssel“: gleicher Schlüssel = gleiche Düse, neuer Schlüssel = erste freie passende Düse. Darum setzt printpi Seite und Typ immer passend zur Düse. |
| `ToolOrdering.cpp` 2662–2731 `get_recommended_filament_maps`, Zweig `fmmNozzleManual` | Beim H2C (kein `handle_hotend_as_extruder`, also nicht „Einzel-Extruder“) der `else`-Zweig 2712–2726: **`ret[fil] = filament_nozzle_map[fil]`** – Index geprüft (im Bereich, eingebaut), Durchmesser nur im Mehrdurchmesser-Modus. Mehrere Filamente auf einer Düse sind erlaubt (dann wird dort gespült). |
| `ToolOrdering.cpp` 2007–2018 | Kommentar: „Non-multi-diameter fmmNozzleManual (CLI / calibration) uses explicit nozzle maps.“ |
| `ToolOrdering.cpp` 2737–2763, `FilamentGroup.cpp` 1469–1484 | `Auto For Flush` am H2C: `FilamentGroup::calc_filament_group` → `calc_min_flush_group` verteilt die Filamente nach Spülkosten auf die Düsen der Liste. Keine feste Zusage „je Filament eine Düse“, aber bei genug Düsen ist das die spülärmste Lösung. |
| `Print.cpp` 1308–1323 `is_dynamic_group_reorder` | Zuordnung je Schicht wechselt nur mit `enable_filament_dynamic_map` (Standard aus, H2C-Profil setzt es nicht). |
| `ToolOrdering.cpp` 3700–3717, `Print.cpp` 3233–3254 | Nach der Gruppierung werden `filament_map`, `filament_volume_map`, `filament_nozzle_map` aus dem Ergebnis zurückgeschrieben (bei `Nozzle Manual` gleich der Eingabe). |
| `src/BambuStudio.cpp` 7757–7811 | Die Bambu-CLI erlaubt `Nozzle Manual` nur mit `filament_volume_map`, `filament_nozzle_map`, `extruder_nozzle_count`, `extruder_nozzle_volume_type`, `filament_map` – dieselben Schlüssel setzt printpi. |

**3MF.** `Print::export_gcode` hängt das Gruppierungsergebnis an (`Print.cpp` 2856). `PlateData::parse_filament_info`
(`Format/bbs_3mf.cpp` 876–908) schreibt daraus je Filament die Düsen; in `Metadata/slice_info.config`
(`bbs_3mf.cpp` 9284–9325) steht dann:

```xml
<filament id="1" ... group_id="0" nozzle_diameter="0.4" volume_type="Standard" .../>
<filament id="2" ... group_id="1" nozzle_diameter="0.4" volume_type="Standard" .../>
<nozzle id="0" extruder_id="1" nozzle_diameter="0.4" volume_type="Standard"/>
<nozzle id="1" extruder_id="2" nozzle_diameter="0.4" volume_type="Standard"/>
```

`group_id` = Platz aus dem Plan (= `id` der `<nozzle>`-Zeile), `extruder_id` 1 = links, 2 = rechts.
`multi_nozzle_diameter_mode` steht auf 0, `nozzle_diameters` je Extruder auf der einen Größe.

**`nozzle_mapping` steht nicht in `slice_info.config`.** In Bambu Studio entsteht es erst beim Druckstart: die GUI
fragt den Drucker per MQTT `get_auto_nozzle_mapping` (`slic3r/GUI/DeviceCore/DevMappingNozzle.cpp` 84–281, V1 schickt
je logischer Düse `id` = `group_id`, `ext`, `dia`, `vol`), der Drucker antwortet mit `mapping` (je Filament die
physische Düse), das geht als `print.nozzle_mapping` in den Druckbefehl (`SelectMachine.cpp` 3795–3801). Lagerdüsen
meldet der Drucker in V0 als `pos = Platz + 0x10`. printpi übernimmt `nozzle_mapping` aus der Datei – also aus
`group_id` je Filament. Ob der H2C dafür die logische Nummer (= Platz im Plan) so nimmt, ist nur am Gerät prüfbar.

### Schnittstelle `printpi-slicer --duesen plan.json`

Neues Feld `modus`. Fehlt es, gilt: alle Düsen gleich groß → `je_filament`, sonst `mehrdurchmesser` (wie bisher).

| `modus` | Wann | Bambu-Einstellung | Patch 0001 nötig |
|---|---|---|---|
| `je_filament` | gleiche Größe, Filament → genau eine Düse | `filament_map_mode = Nozzle Manual`, `filament_nozzle_map` = Platz | nein |
| `auto_spuelen` (oder `auto`) | gleiche Größe, Bambu verteilt mit wenig Spülen | `filament_map_mode = Auto For Flush` | nein |
| `mehrdurchmesser` | verschiedene Größen | `Manual` + `multi_nozzle_diameter_mode = 1` (Teil 3) | ja (H2C) |

Beispiel 1 – vier Farben, je Farbe eine eigene 0,4-Düse (links + Lager 1–3), Zuordnung der Reihe nach:

```json
{
  "modus": "je_filament",
  "duesen": [
    {"seite": "links",  "platz": 0, "durchmesser": 0.4},
    {"seite": "rechts", "platz": 1, "durchmesser": 0.4},
    {"seite": "rechts", "platz": 2, "durchmesser": 0.4},
    {"seite": "rechts", "platz": 3, "durchmesser": 0.4}
  ]
}
```

```
printpi-slicer --profile-dir …/BBL --machine "Bambu Lab H2C 0.4 nozzle" --process "0.20mm Standard @BBL H2C" \
  --filament "Bambu PLA Basic @BBL H2C" (4×) --duesen plan.json --out aus.gcode.3mf modell.3mf
```

→ Filament 1 → Platz 0, 2 → 1, 3 → 2, 4 → 3.

Beispiel 2 – feste Zuordnung: `"filamente": [3, 1, 2, 0]` (Filament 1 auf Platz 3 usw.). Zwei Filamente auf
demselben Platz sind erlaubt (Hinweis auf stderr: dort wird gespült).

Beispiel 3 – automatisch: `{"modus": "auto_spuelen", "duesen": [...]}` ohne `filamente` (`"filamente": null` gilt
wie weggelassen; `"modus": "auto"` wie `auto_spuelen`, so sendet es printpi). Die linke Düse muss im Plan stehen.

Felder (zusätzlich zu Teil 3):

| Feld | `je_filament` | `auto_spuelen` | `mehrdurchmesser` |
|---|---|---|---|
| `modus` | optional (Standard bei gleicher Größe) | Pflicht | optional (Standard bei verschiedenen Größen) |
| `duesen[]` | alle gleich groß, Größe = Druckerprofil (`printer_variant`) | wie `je_filament` | wie bisher |
| `filamente[]` | optional: je `--filament` der Platz; **fehlt es (oder `null`): der Reihe nach je Filament eine eigene Düse** (sortiert: links 0, dann rechts 1, 2 …) | **nicht erlaubt** (`null` geht) | Pflicht |
| `teile[]`, `zuordnung[]`, `schichthoehe` | wie bisher | wie bisher | wie bisher |
| `feinbereich` | nicht erlaubt | nicht erlaubt | wie bisher |

**Düsentyp vorerst nur Standard** (`je_filament`, `auto_spuelen`): Bambu wählt die Profilvarianten schon beim
Zusammenstellen der Einstellungen (`construct_full_config`) mit Typ Standard, der Plan setzt den Typ erst danach. Ein
anderer Typ (High Flow, TPU High Flow …) würde still mit Standard-Werten slicen – printpi weist ihn ab (Exit 6,
„Düsentyp … geht im Modus … noch nicht“; Prüffälle NG3, NG4). Bei `auto_spuelen` ist `filament_volume_map` vor dem
Slicen Standard, wenn alle Düsen Standard sind.

Fehlt links im Plan, trägt printpi bei `je_filament` das Profil-Hotend (Profilgröße, Standard) als eingebaut, aber
unbenutzt ein. Bei `auto_spuelen` muss links im Plan stehen (Bambu darf dorthin verteilen).
Ganze Zahlen (`platz`, `filament`, `objekt`, `teil`) werden vorab auf Typ und Bereich geprüft. Der Plan gilt nur für
Drucker mit Düsenlager (`extruder_max_nozzle_count` > 1 auf einer Seite, H2C); beim H2D gibt es einen Fehler.
Bei `auto_spuelen` übernimmt printpi Bambus Zuordnung nach dem Slicen (`filament_map`/`_volume_map`/`_nozzle_map`),
damit `filament_maps` in `slice_info.config` zu `group_id` passt.
Ohne Projektdatei füllt printpi die Projektwerte je Filament auf (`filament_colour` mit festen Farben,
`flush_volumes_matrix` je Paar 280 mm³ = `flush_volumes_vector` 140 + 140, wie Bambus
`update_multi_material_filament_presets`). Bambu zählt die Filamente über `filament_colour`; mit nur einem Eintrag
brach das Slicen ab. Die Spülmengen sind damit Standardwerte, nicht nach Farbe berechnet.

Was ins Projekt bzw. 3MF geschrieben wird (`je_filament` / `auto_spuelen`):

| Schlüssel | Wert |
|---|---|
| `extruder_nozzle_count` | Düsen je Seite, z. B. `[1, 3]` |
| `extruder_nozzle_slot`, `extruder_nozzle_volume_type`, `extruder_nozzle_diameter` | je Düse (links zuerst): Platz, Typ, Durchmesser |
| `extruder_nozzle_stats` | Anzahl je Typ und Seite |
| `nozzle_volume_type` | je Seite (gemischt → Hybrid) |
| `multi_nozzle_diameter_mode` | `0` |
| `filament_map_mode` | `Nozzle Manual` bzw. `Auto For Flush` |
| `filament_map` | Seite je Filament (1 links, 2 rechts); bei `auto_spuelen` Bambus Ergebnis |
| `filament_volume_map` | Typ der Düse je Filament; bei `auto_spuelen` Bambus Ergebnis |
| `filament_nozzle_map` | Platz je Filament; bei `auto_spuelen` Bambus Ergebnis |
| `filament_diameter_map` | die eine Größe je Filament |
| `slice_info.config` | je Filament `group_id` (= Platz), je benutzter Düse `<nozzle id extruder_id nozzle_diameter volume_type/>` |

Fehler (Exitcode 6, Text beginnt mit „Düsenplan:“):

| Fall | Meldung (Anfang) |
|---|---|
| mehr Filamente als Düsen, `filamente` fehlt | „zu viele Filamente für eigene Düsen: 5 --filament, aber nur 4 Düse(n) (links 1, rechts 3) …“ |
| `filamente` hat falsche Länge | „"filamente" hat 3 Einträge, es gibt aber 4 --filament“ |
| Düsengröße ≠ Druckerprofil | „Düsen 0.6 mm, das Druckerprofil ist für 0.4 mm. Passendes Profil wählen …“ |
| mehr als 6 Plätze rechts / Platz > 6 | „rechts sind höchstens 6 Düse(n) möglich“ / „rechts hat das Profil nur 6 Plätze“ |
| verschiedene Größen mit `je_filament`/`auto_spuelen` | „Modus je_filament geht nur mit Düsen gleicher Größe, der Plan hat 0.4, 0.6 mm. Für verschiedene Größen "modus": "mehrdurchmesser" senden …“ (Exit 2) |
| `auto_spuelen` ohne linke Düse | „im Modus auto_spuelen die linke Düse … mit angeben …“ (Exit 2) |
| Drucker ohne Düsenlager (H2D) | „Druckerprofil "…" hat kein Düsenlager …“ |
| `filamente` bei `auto_spuelen` | „im Modus auto_spuelen kein "filamente" angeben …“ (Exit 2) |
| `mehrdurchmesser` ohne Regelsatz | wie bisher, mit Hinweis auf `je_filament` |

### Merktext (Fähigkeit ablesen ohne Start)

Fest im Programm: **`printpi-duesen-gleich-v1`** (Konstante `printpi::MERKTEXT_DUESEN_GLEICH` in `schlank/duesen.hpp`).
Er steht im Programmtext (`grep -a printpi-duesen-gleich-v1 printpi-slicer`), in `--help` (letzte Zeile
„Fähigkeiten: …“) und in `--version` (Zeile „Faehigkeiten: printpi-duesen-v1 printpi-duesen-gleich-v1“).
`printpi-duesen-v1` = `--duesen` mit Mehrdurchmesser-Modus (Stand Teil 3). Ändert sich die Schnittstelle
inkompatibel, kommt ein neuer Merktext (`…-v2`).

### Nur am echten H2C prüfbar

- Nimmt die Firmware `group_id` bzw. das daraus abgeleitete `nozzle_mapping` als Lagerplatz (Platz 1 = erster
  Vortek-Platz)? Oder braucht sie die Antwort von `get_auto_nozzle_mapping`?
- Prüft der Drucker Größe/Typ der Lagerdüsen gegen die Datei, und was passiert bei Abweichung?
- Wird beim Wechsel auf eine Düse, die vorher nur ein Filament hatte, wirklich nicht gespült (nur Vorheizen)?
- Druckzeit mit Düsenwechseln im Lager (Aufheizen/Abkühlen, `hotend_cooling_rate_on_rack`).

## Teil 1 – Orca-Änderungen

### PR #14125 (in `main`, 13 Dateien, +63/−44)

**libslic3r** (alle Stellen gleich gebaut): neue Funktion

```cpp
double nozzle_diameter_for_filament(const PrintConfig& config, int filament_id, bool is_bbl_printer)
{   int extruder = filament_id;
    if (is_bbl_printer && config.nozzle_diameter.size() > 1 && filament_id >= 1 && filament_id-1 < config.filament_map.size())
        extruder = config.filament_map.get_at(filament_id - 1);
    return config.nozzle_diameter.get_at(extruder - 1); }
```

und ersetzt `nozzle_diameter.get_at(filament - 1)` durch diese Funktion in:

| Bereich | Datei / Stelle |
|---|---|
| Linienbreiten (Flow je Region) | `PrintRegion.cpp` `PrintRegion::flow` |
| Brücken | `LayerRegion.cpp` `bridging_flow`; `Print.cpp` Prüfung Brückenbreite |
| Stützen | `Flow.cpp` `support_material_flow`, `…_interface_flow`, `…_1st_layer_flow`, `support_transition_flow`; `Support/SupportMaterial.cpp`; `Support/TreeSupport.cpp` |
| Brim / Skirt | `Print.cpp` `brim_flow`, `skirt_flow` |
| Füllung zusammenfassen | `PrintObject.cpp` `combine_infill` |
| Bügeln, „Locked Zag“-Haut | `Fill/Fill.cpp` |

Nicht geändert: Schichthöhen-Grenzen (eine gemeinsame `layer_height`), Prime-/Wipe-Tower, Spülmengen, G-Code-Wechsel,
3MF. Die Engine von Orca hat also **keine** Schichtzusammenfassung; die feinste Düse bestimmt die Schichthöhe.

**GUI** (nicht für uns): `Plater.cpp` – Dialog „The software does not support using different diameter of nozzles“
entfernt, stattdessen `nozzle_diameter[0]/[1]` getrennt setzen; `AMSMaterialsSetting.cpp` – Durchmesser rechts für die
Kalibrieranzeige; `Tab.cpp` – Auswahl erlaubt.

### PR #13782 (Vorläufer, nicht gemergt, 21 Dateien, +532/−97)

**libslic3r:**

- `Flow.cpp/.hpp`: `physical_extruder_for_filament()` – wie oben, aber nur wenn mehr Filamente als Düsen
  (bei Werkzeugwechslern ist Filament = Extruder). Neue Rolle `frBottomSurface`.
- `PrintConfig.cpp/.hpp`, `Preset.cpp`, `PrintApply.cpp`, `PrintObject.cpp`, `PrintRegion.cpp`,
  `GCode/ToolOrdering.cpp`, `GCode.cpp`, `Layer.cpp`: **Filament je Merkmal** – neue Schlüssel
  `outer_wall_filament`, `top_surface_filament`, `bottom_surface_filament` (0 = wie Wand/Massivfüllung);
  `wall_filament`, `sparse_infill_filament`, `solid_infill_filament` mit 0 = „Objektfarbe“. Außenwand wird in
  `GCode::process_layer` von den Innenwänden getrennt und einem anderen Werkzeug gegeben (z. B. Außenwand mit 0,2,
  innen 0,4). Linienbreite je Extruder überschreibbar (auch in %), automatische Skalierung auf die Düse.
- `PrintObject.cpp` `detect_extruder_geometric_unprintables`: Druckbereich je Extruder über die physische Zuordnung.

**GUI:** `ConfigManipulation.cpp`, `GLCanvas3D`, `PartPlate.cpp` (+127), `Plater.cpp`, `Tab.cpp`: Auswahl je Merkmal,
unterschiedliche Größen links/rechts im „Vorbereiten“-Reiter.

### Bewertung für printpi

- Grundmodell Orca = **ein Durchmesser je Extruder**. Für das H2C-Lager (mehrere Düsen an *einem* Extruder) hilft
  es nicht; die Begrenzung „H2C nur 2 Größen“ folgt direkt daraus.
- Bambu 02.09.02.65 ist weiter: dort gibt es `filament_diameter_map` (Durchmesser je Filament) und die Düsenliste je
  Platz. Orcas Ersatzfunktion ist dort schon enthalten, nur der **Rückfall** ohne `filament_diameter_map` indiziert
  noch nach Filament-Nummer (`PrintConfig.cpp` 621–641). Diesen Rückfall übernehmen wir aus #14125 (Patch 0002).
- „Filament je Merkmal“ (#13782) wäre der Weg für „Außenwand fein, innen grob“ in **einem** Teil. Großer Eingriff
  (Konfig-Schlüssel, Werkzeugreihenfolge, G-Code-Aufteilung), nicht gemergt → **nicht übernommen**; für „Schrift als
  eigenes Teil“ reicht die Zuordnung je Teil (Filament je Volumen), die libslic3r schon kann.
- Lizenz: OrcaSlicer ist AGPL-3.0 wie Bambu Studio und dieses Repo. Übernommene Zeilen tragen im Patch-Kopf die
  Herkunft (PR, Commit, Autor).

## Teil 2 – Wo Bambu 02.09.02.65 das H2C-Lager modelliert

### Profil

`resources/profiles/BBL/machine/Bambu Lab H2C 0.4 nozzle.json`: `nozzle_diameter = [0.4, 0.4]` (je Extruder),
`extruder_max_nozzle_count = [1, 6]` (links 1, rechts Lager mit 6), `printer_variant = "0.4"`,
`hotend_cooling_rate_on_rack` (Abkühlen im Lager), `master_extruder_id = 2`. Eigene Profile je Größe
(`H2C 0.2/0.6/0.8 nozzle`) mit gleichen Werten links und rechts. `handle_hotend_as_extruder` ist beim H2C **aus**
(das ist der „N1X“-Fall: ein Extruder, viele Düsen).

### Datenstrukturen

| Struktur | Ort | Inhalt |
|---|---|---|
| `extruder_nozzle_count` | `PrintConfig.cpp` 5989 | Düsen je Extruder, z. B. `[1, 6]` |
| `extruder_nozzle_volume_type` | 5995 | Typ je Platz (flach), Standard/High Flow/TPU … |
| `extruder_nozzle_diameter` | 6012 | **Durchmesser je Platz** (flach). Tooltip: „Lets one extruder mix nozzles of different diameters“ |
| `extruder_nozzle_slot` | 6019 | physischer Platz je Düse (leere Plätze erlaubt) |
| `extruder_nozzle_stats` | `PrintConfig.cpp` ~1440 | alt: je Extruder „Standard#3\|High Flow#2“ – **Anzahl je Typ, ohne Durchmesser** |
| `MultiNozzleUtils::NozzleInfo` | `MultiNozzleUtils.hpp` 17 | eine Düse: `diameter`, `volume_type`, `extruder_id`, `group_id` (= Platz), `installed` |
| `build_nozzle_list_from_extruder_nozzles` | `MultiNozzleUtils.cpp` 36 | baut daraus die Düsenliste; Durchmesser je Platz nur, wenn `extruder_nozzle_diameter` genau so lang ist wie die Summe der Plätze, sonst `nozzle_diameter[e]` |
| `filament_nozzle_map` | `PrintConfig.cpp` 3293 | Filament → Düse (Index in der Düsenliste) bei `filament_map_mode = Nozzle Manual` |
| `filament_diameter_map` | 6081 | Durchmesser je Filament (Mehrdurchmesser-Modus) |
| `multi_nozzle_diameter_mode` | 6086 | der Modus selbst (Projekt-Schlüssel) |
| `NozzleInventory` | `NozzleInventory.hpp/.cpp` | GUI-Seite: Lager je Platz aus Profil, Projekt, Drucker-Sync, Benutzer. Kommentar: „A rack can mix diameters“ |
| `DualNozzleView` | `slic3r/GUI/DualNozzleView.cpp` 506–511 | GUI: ohne Modus „not the printing diameter“ = ausgegraut; „mixed“ = links ≠ rechts |
| Kalibrierung | `slic3r/Utils/CalibUtils.cpp` 2043 | „mixed-diameter“ nur, wenn der Drucker `SupportMultiDiameterCalibration` meldet |

### Mehrdurchmesser-Modus (was die Engine schon kann)

- Schichtraster fest an 0,2 (`layer_grid_nozzle_diameter`, `PrintConfig.cpp` 461); gröbere Düsen drucken
  **zusammengefasste Schichten** im Fenster 0,2–0,7 × d (`AdaptiveLayerMerge.cpp` 24, 110–121). Beispiel Prozess
  0,20 mm: 0,2-Düse 0,10 mm, 0,4-Düse 2 × 0,10 = 0,20, 0,6-Düse 3 × 0,10 = 0,30 (wenn ≤ 0,42).
- Nutzt eine Platte nur **eine** Größe, wird direkt in deren Höhe geslict (`Print::resolve_single_diameter_layering_nozzle`).
- Linienbreiten von der Bezugsdüse auf die echte Düse umgerechnet (`Flow::extrusion_width_for_nozzle`).
- Werte je Durchmesser aus `multi_nozzle_rules.json`: Wände, Deck-/Bodenschichten, Rückzug, Stützabstand, Bügeln,
  Turm-Linienbreite (`PrintConfig.cpp` 298–412, Rückzug je Filamentzeile 10993).
- Reinigungsturm mit Werten je Düse (`Print.cpp` 4223 `set_per_nozzle_tower_params`).
- Düsengruppierung: Filament darf nur auf eine Düse mit passendem Durchmesser und Typ (`GCode/ToolOrdering.cpp`
  ~1906–2010 und Gruppierungslöser).
- Wechsel-G-Code H2C (`… H2C 0.4 nozzle template change_filament_gcode.json`): `M620 S[next_filament_id]A
  H[next_hotend]`, `M620.10 … H{nozzle_diameter_at_nozzle_id[next_nozzle_id]}`, `T[next_filament_id] H[next_hotend]`
  – **schon je Düse**. `nozzle_diameter_at_nozzle_id` kommt aus der Düsenliste (`GCode.cpp` 120, 848 …).
- 3MF `Metadata/slice_info.config`: je Filament `group_id`, `nozzle_diameter`, `volume_type`; je benutzter Düse
  `<nozzle id extruder_id nozzle_diameter volume_type/>` (`bbs_3mf.cpp` 9293, 9323; `NozzleInfo::serialize`);
  `multi_nozzle_diameter_mode`; `nozzle_diameters` (**ein Wert je Extruder**, s. u.).

### Genau diese Stellen verhindern die zweite zusätzliche Größe

1. **Regelsatz fehlt:** `resources/info/multi_nozzle_rules.json` enthält nur `H2D`, `H2D Pro`, `H3C`, `P3C`.
   `supports_multi_nozzle_diameter_mode()` (`PrintConfig.cpp` 293) ist für den H2C falsch.
   - Bambu-CLI: `BambuStudio.cpp` 3469–3474 setzt den Modus dann hart auf 0 („does not offer multi-diameter mode“).
   - GUI: ebenso beim Öffnen/Umschalten (`NozzleInventory.cpp` 707 `printer.supports_multi_diameter && …`).
   - libslic3r: ist der Modus trotzdem an, wirft `find_multi_nozzle_diameter_rule()` (`PrintConfig.cpp` 268)
     „printer model Bambu Lab H2C has no multi-diameter rule set“.
2. **Ohne Modus nur ein Druckdurchmesser:** `GCode/ToolOrdering.cpp` 1986–1993 – jede Düse, deren Durchmesser ≠
   `primary_nozzle_diameter()` (= `printer_variant`), wird `installed = false`. Im Lager kann man beliebige Größen
   eintragen, gedruckt wird nur mit der einen.
3. **Mit Modus, aber Durchmesser nur je Extruder:** `ToolOrdering.cpp` 1994–1998 – ist `extruder_nozzle_diameter`
   nicht „maßgeblich“ (`has_authoritative_per_slot_nozzle_diameters`, `PrintConfig.cpp` 129: Länge = Summe
   `extruder_nozzle_count`), gilt `nozzle_diameter[extruder]`; Düsen anderer Größe am selben Extruder werden
   abgeschaltet. Die Bambu-CLI füllt beim H2C nur Anzahl und Typ (`BambuStudio.cpp` 4753–4763, alle Standard), nicht
   den Durchmesser je Platz; die alte Struktur `extruder_nozzle_stats` kennt gar keinen Durchmesser. Ergebnis:
   **höchstens eine Größe links + eine Größe rechts (für alle 6 Lagerplätze)**.
4. **3MF-Kopf:** `nozzle_diameters` in `slice_info.config` hat **einen Wert je Extruder**; Kommentar in
   `bbs_3mf.cpp` 9183: „an extruder that used several diameters reports the last one listed; no printer offering the
   mode has such an extruder yet“. Die `<nozzle …>`-Zeilen je Düse sind dagegen vollständig.

Punkte 1–3 sind Slicer-Sache und mit wenig Code lösbar. Punkt 4 und alles, was die Firmware mit der Datei macht,
ist nur am Drucker prüfbar.

> Hinweis zum Issue bambulab/BambuStudio#8051: konnte in der Sitzung nicht gelesen werden (keine API-Freigabe). Die
> Aussage „links ≠ rechts geht, eine weitere Lagergröße geht, eine zweite nicht“ passt zu Punkt 3.

## Teil 3 – Patch-Satz und CLI

### Patches (`patches/t86-mehr/`, nur im Workflow `t86-mehr.yml` angewandt)

| Patch | Datei | Änderung | Herkunft |
|---|---|---|---|
| `0001-h2c-mehrdurchmesser-regeln.patch` | `resources/info/multi_nozzle_rules.json` | Eintrag „Bambu Lab H2C“ = Werte des H2D (0,2/0,4/0,6/0,8: Rückzug 0,4/0,8/1,4/3,0, Wände, Deckschichten, Turm-Linienbreite …). Schaltet Sperre 1 frei. | eigene Änderung |
| `0002-durchmesser-ueber-filament-map.patch` | `src/libslic3r/PrintConfig.cpp` `nozzle_diameter_for_filament` | Rückfall ohne `filament_diameter_map`: Durchmesser über `filament_map` (Extruder des Filaments) statt Filament-Nummer | OrcaSlicer PR #14125 (LixNix, `7d44b60a`), AGPL-3.0, Herkunft im Patch-Kopf |

Bewusst **nicht** gepatcht: die Engine selbst (Schichtraster, Zusammenfassen, Gruppierung, G-Code, 3MF). Bambu hat
den Weg für „mehrere Durchmesser an einem Extruder“ schon vorgesehen (`ToolOrdering.cpp` 2573–2577: „An extruder
with several nozzles contributes all of them, and the exact nozzle is picked by the nozzle-level manual grouping
path“). Sperre 2 und 3 löst die CLI, indem sie die Daten vollständig liefert. `bauen.sh` wendet nur `patches/*.patch`
an, der Unterordner bleibt bei `bau.yml`/Releases außen vor: im Release endet `mehrdurchmesser` am H2C mit klarer
Meldung, gleiche Größe (`je_filament`/`auto_spuelen`) geht ohne Patch und ist im Release.

### `printpi-slicer --duesen <plan.json>` (Code `schlank/duesen.cpp`, Aufruf in `printpi-slicer.cpp`)

Ohne `--duesen` ändert sich nichts. Mit `--duesen`:

```json
{
  "duesen": [
    {"seite": "links",  "platz": 0, "durchmesser": 0.4, "typ": "Standard"},
    {"seite": "rechts", "platz": 1, "durchmesser": 0.2, "typ": "Standard"},
    {"seite": "rechts", "platz": 2, "durchmesser": 0.6, "typ": "High Flow"}
  ],
  "filamente": [0, 1, 2],
  "teile": [
    {"datei": "sockel.stl",  "filament": 1},
    {"datei": "wuerfel.stl", "filament": 3},
    {"datei": "schrift.stl", "filament": 2}
  ],
  "teile_einzeln": false,
  "zuordnung": [{"objekt": 1, "teil": 2, "filament": 3}],
  "schichthoehe": 0.20,
  "feinbereich": 0.08
}
```

| Feld | Bedeutung |
|---|---|
| `duesen[]` | eingebaute Düsen. `seite` links/rechts (oder 1/2). `platz` = physischer Platz in Bambus Liste: links 0, rechts 1–6 (fehlt er: links 0, rechts der nächste freie). `durchmesser` 0.2/0.4/0.6/0.8. `typ` Standard, High Flow, TPU High Flow, TPU285, E3D High Flow. Fehlt links, wird das Profil-Hotend (z. B. 0,4 Standard) als vorhanden, aber unbenutzt eingetragen. |
| `filamente[]` | je `--filament` (gleiche Reihenfolge) der **Platz** der Düse, die es druckt. Mehrere Filamente dürfen sich eine Düse teilen. |
| `teile[]` | optional: Modell aus mehreren Dateien, je Teil ein Filament. Ohne `teile_einzeln` wird daraus **ein** Objekt aus Teilen (Lage zueinander wie in den Dateien, z. B. Schrift auf dem Würfel); mit `teile_einzeln: true` einzelne Objekte. Dann keine Modelldatei auf der Kommandozeile. Pfade relativ zur Plan-Datei. |
| `zuordnung[]` | optional, für ein geladenes Modell (z. B. 3MF mit Teilen): Objekt/Teil (1-basiert) → Filament. |
| `schichthoehe` | optional, überschreibt `layer_height` des Prozesses (Bezugshöhe für die 0,4-Bezugsdüse). |
| `feinbereich` | optional: diese Schichthöhe nur im Z-Bereich der Teile, die die **feinste** Düse druckt (Höhenbereich im Modell, `layer_config_ranges`). Bambu teilt sie an der feinen Düse durch das Raster der 0,4-Hauptdüse (0,08 → 0,04 mm); liegt das außerhalb 0,2–0,7 × Düse: Exit 6. Mehrere Objekte mit Reinigungsturm: Grundschicht muss ein ganzes Vielfaches sein, sonst Exit 6. `"auto"` (pp4, E47): der Slicer wählt selbst, siehe docs/PP4_BERICHT.md. |

Was die CLI daraus macht (alles Bambu-Schlüssel, keine neuen):

- `extruder_nozzle_count` = Düsen je Seite, `extruder_nozzle_volume_type`, `extruder_nozzle_diameter`,
  `extruder_nozzle_slot` je Platz (flach, links zuerst) → Durchmesser je Platz „maßgeblich“; `extruder_nozzle_stats`
  passend.
- `nozzle_diameter[e]` = kleinste Düse der Seite, `nozzle_volume_type[e]` = Typ der Seite (gemischt → Hybrid).
- `multi_nozzle_diameter_mode = 1`, `filament_map_mode = Manual`, je Filament `filament_map` (Seite),
  `filament_volume_map` (Typ), `filament_diameter_map` (Durchmesser), `filament_nozzle_map` (Platz, nur Auskunft:
  bei „Manual“ wählt Bambus Gruppierung auf der Seite eine Düse mit passendem Durchmesser und Typ – bei zwei gleichen
  Düsen also evtl. die andere).
- Teile: `extruder` je Volumen. Prüfungen mit klaren Fehlern (Exit 2 Plan, 6 Drucker): Plätze je Seite gegen
  `extruder_max_nozzle_count`, Anzahl `filamente` = Anzahl `--filament`, Regelsatz vorhanden (sonst Hinweis auf
  Patch 0001).
- Auf stderr ein Plan mit **erwarteten** Schichthöhen je Düse (Raster = Prozesshöhe / round(Bezugsdüse/0,2), Anker
  0,2-Düse; Band round(d/0,2) Rasterschichten, angepasst ins Fenster 0,2–0,7 × d). Die echten Werte zeigt erst der G-Code.

**Schichthöhe:** Mit dem Modus gilt ein gemeinsames Raster an der feinsten möglichen Düse (0,2): Prozess 0,20 mm →
Raster 0,10 mm. Die 0,2-Düse druckt 0,10, die 0,4-Düse 2 × 0,10 = 0,20, die 0,6-Düse 3 × 0,10 = 0,30 mm in einem Zug.
Das ist besser als eine gemeinsame Höhe für alle (die grobe Düse muss nicht in Feinschichten drucken). Der
`feinbereich` legt zusätzlich nur im Z-Bereich des Feinteils eine eigene Höhe fest; außerhalb bleibt die
Prozesshöhe. Bambu verlangt mit Reinigungsturm, dass solche Höhen ganzzahlige Vielfache des Rasters sind
(`Print.cpp` ~1607–1625), sonst Fehler bei der Prüfung.

**Wechsel-G-Code und Spülen:** unverändert aus dem H2C-Profil (`… template change_filament_gcode.json`), das schon je
Düse arbeitet (`H[next_hotend]`, `nozzle_diameter_at_nozzle_id[next_nozzle_id]`, 0,2-Sonderfall beim Spülen).
Spülmengen aus Bambus Tabellen je Extruder/Typ; Turm je Düse (`set_per_nozzle_tower_params`).

**3MF:** `slice_info.config` bekommt je benutzter Düse `<nozzle id extruder_id nozzle_diameter volume_type/>`, je
Filament `group_id`/`nozzle_diameter`/`volume_type`, `multi_nozzle_diameter_mode=1` und `filament_maps`. Damit kennt der
Drucker die Zuordnung – sofern die Firmware diese Felder für den H2C liest (offen, s. Risiken).

### Lokal geprüft (Sitzung 14.12.2026)

- Beide Patches lassen sich auf `v02.09.02.65` anwenden (`patch -p1 --dry-run`, `git apply --check`); JSON gültig,
  H2C-Eintrag = H2D-Eintrag.
- `schlank/duesen.cpp`, `schlank/printpi-slicer.cpp` und das gepatchte `PrintConfig.cpp` kompilieren
  (`g++ -std=c++17 -fsyntax-only` gegen die Bambu-Header, System-Boost 1.83/OCCT). **Nicht gelinkt, nicht gelaufen** –
  libslic3r mit allen Abhängigkeiten zu bauen dauert Stunden; das macht der Workflow.
- `t86_mehr_vorbereiten.py` erzeugt Modelle/Pläne; `t86_mehr_auswerten.py` mit künstlichem G-Code geprüft
  (Wechsel, H-Werte, M620.10, Breiten, Schichten, `slice_info.config`, erwartete Fehler).
- `actionlint` und `yamllint` für `t86-mehr.yml` ohne Befund.

## Teil 4 – Workflow `t86-mehr.yml`

Nur `workflow_dispatch`, **nicht gestartet**. Baut `schlank` mit Patches (Abhängigkeits-Cache wie `bau.yml`), dann:

| Fall | Einstellung | Erwartung |
|---|---|---|
| M3 | links 0,4 (Sockel), Lager Platz 1 = 0,2 (Schrift), Platz 2 = 0,6 (Würfel), Prozess 0,20 | Exit 0; drei Werkzeuge; M620.10 kündigt 0,2/0,4/0,6 an; Linien ≈ 0,21 / 0,42 / 0,63; Schichten 0,1 / 0,2 / 0,3 |
| M3F | wie M3, Prozess 0,28, Feinbereich 0,07 im Schrift-Bereich | Schrift-Schichten 0,07; sonst Raster 0,14 |
| M2 | links 0,4 (Sockel + Schrift), Lager 0,6 (Würfel) | Gegenprobe zwei Größen |
| N1 | wie M3 ohne Patch 0001 (`--resources` mit Originaldatei) | Exit 6 „keinen Mehrdurchmesser-Regelsatz“ |
| N2 | 7 Düsen rechts | Exit 6 „höchstens 6 Düse(n)“ |

Bericht: Artefakt `t86-mehr-bericht` (`t86_mehr_bericht.md`, Protokolle, `.gcode.3mf`) und Laufzusammenfassung.
Dazu die Gleich-Größe-Fälle G4, G4X, G4R, G4A (Erwartung: `group_id` je Filament = Plan) und NG1, NG2 (Fehler), alle
mit Ressourcen **ohne** Patch 0001. Vorher prüft ein Schritt den Merktext im Programm.
Start: `gh workflow run t86-mehr.yml --ref claude/t86-gleiche-groesse -f tag=v02.09.02.65`.

## Teil 5 – Offene Risiken

1. **Firmware nimmt die Datei evtl. nicht an.** Bambu hat den Modus für den H2C nicht freigegeben. Ob die
   H2C-Firmware `multi_nozzle_diameter_mode=1`, mehrere `<nozzle>` mit verschiedenen Durchmessern an Extruder 2 und
   `nozzle_diameters` (ein Wert je Extruder, bei zwei Größen im Lager nur der letzte) akzeptiert, ob sie die Düsen im
   Lager gegen die Datei prüft („Düse passt nicht“) oder abbricht, steht nicht im Quellcode (Firmware geschlossen).
2. **Platznummern.** `platz` folgt Bambus flacher Liste (links 0, rechts 1–6) und landet als `H…` im G-Code. Ob das
   die physische Nummerierung des Vortek-Lagers ist, zeigt erst ein Abgleich mit dem gemeldeten Druckerzustand
   (Sync in Studio / MQTT `extruder`-Infos) – vorher nicht drucken.
3. **Regelwerte vom H2D.** Rückzug, Wände, Turm-Linienbreite je Durchmesser sind vom H2D übernommen (decken sich mit
   den H2C-Profilwerten), aber für den H2C mit Lager nicht von Bambu abgestimmt.
4. **Kalibrierung je Düse.** Fluss und Druckausgleich (K) sind je Filament + Durchmesser + Typ gespeichert. Jede
   Lagerdüse braucht eigene Werte; Mehrdurchmesser-Kalibrierung nur, wenn der Drucker
   `SupportMultiDiameterCalibration` meldet (`CalibUtils.cpp` 2043). Sonst je Durchmesser einzeln kalibrieren.
5. **Pressure Advance je Düse.** Der Slicer schreibt K je Filament; ob die Firmware beim Düsenwechsel im Lager den
   K-Wert der neuen Düse lädt, ist offen.
6. **Volumenstrom 0,2.** PLA @ 0,2: 2 mm³/s – Schrift und Spülen sehr langsam; je Schicht mit Schrift ein
   Düsenwechsel (Aufheizen/Abkühlen im Lager, `hotend_cooling_rate_on_rack`) → deutlich längere Druckzeit.
7. **Zusammengefasste Schichten** (0,6 druckt 3 Raster-Schichten in einem Zug) sind beim H2D erprobt, beim H2C nicht.
8. **Variabler Feinbereich** und Reinigungsturm: nur ganzzahlige Vielfache des Rasters; sonst Prüf-Fehler.
9. **Bambu-Updates:** Bambu kann den H2C jederzeit selbst freischalten oder die Struktur ändern. `neue-version.yml`
   sollte prüfen, ob `multi_nozzle_rules.json` den H2C enthält (dann entfällt Patch 0001) und ob die Patches noch
   passen.

## Nur der Probedruck klärt (nach Freigabe des Nutzers, H2C)

- Startet der H2C die Datei, wechselt er zu Platz 1/2 (`H1`, `H2`) und sind das die erwarteten Lagerplätze?
- Prüft er die Durchmesser der Lagerdüsen gegen die Datei (Meldung, Abbruch)?
- Spülen/Abstreifen beim Wechsel 0,2 ↔ 0,6, Luftdruck-/Verstopfungserkennung mit 0,2.
- Druckbild: 0,2-Schrift auf 0,6-Körper, zusammengefasste 0,30-mm-Schichten, Haftung zwischen den Teilen.
- Druckzeit und Turmmenge gegen die Schätzung.
- Übernimmt er Kalibrierwerte (K, Fluss) je Lagerdüse?

Reihenfolge: zuerst M2 (zwei Größen, links ≠ rechts – der von Bambu teilweise unterstützte Fall), dann M3. Jeder Druck
nur nach Freigabe.
