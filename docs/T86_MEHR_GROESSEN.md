# T86 – Mehr als zwei Düsengrößen am H2C (links + Lager rechts)

Stand 14.12.2026. **Nur Quellcode-Analyse, Patches und ein vorbereiteter Workflow – kein Druck, kein Lauf gestartet.**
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
