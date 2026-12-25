# pp7: Studio-Daten am Modell melden statt still verlieren

Stand: Entwurf. Alles hier ist nur durch Slicen geprüft (Bau-Workflow), **nichts am Drucker**.

## Worum es geht

Eine 3MF aus Bambu Studio kann am Modell hängende Daten tragen: Schichthöhen-Profil (variable Schichthöhe),
Höhenbereiche, Ereignisse je Schicht (Pause, Filamentwechsel, eigener G-Code) und Einstellungen je Platte.
`printpi-slicer` nutzt den unveränderten Kern von Bambu Studio. Der Kern verarbeitet diese Daten, lässt sie aber in
mehreren Fällen **ohne Meldung** weg, wenn für einen anderen Drucker geslict wird:

| Fall | Stelle im Kern (Bambu Studio v02.09.02.65) |
|---|---|
| Profil passt nicht zur Düse, zur Objekthöhe oder zur ersten Schicht → durch gleichmäßige Schichten ersetzt | `PrintObject::update_layer_height_profile` |
| Ereignis über der obersten Schicht → übersprungen | `ToolOrdering::assign_custom_gcodes` |
| „Nacheinander drucken“ → Ereignisse werden gar nicht zugeordnet | `GCode.cpp` (Zweig `is_sequential_print`) |
| Filamentwechsel je Schicht mit nur einem Filament oder mehrfarbigem Objekt → wirkungslos | `ToolOrdering` (Konstruktor) |
| Filamentwechsel je Schicht bei gemischten Düsengrößen → abgeschaltet | `CustomGCode::effective_custom_gcodes` |
| Zwei Ereignisse in derselben Schicht → nur eines bleibt | `ToolOrdering::assign_custom_gcodes` |

Ab pp7 wirken die Daten oder der Lauf endet mit **Exit 6** und einem festen Grund. Ein Bericht nennt, was angewandt
und was verworfen wurde. Am Kern wurde nichts geändert (kein neuer Patch); alles steckt in `schlank/printpi-slicer.cpp`
und `schlank/bericht.cpp/.hpp`. Merktext der Fähigkeit: `printpi-studio-v1` (`--version`, `--help`).

**Ohne neue Argumente und ohne solche Daten bleibt der G-Code wie bei pp6** (Probe A0). Neu ist dann nur: Ereignisse
je Schicht aus der 3MF werden nicht mehr benutzt (siehe `--ereignisse`), und ein unpassendes Profil, ein unpassender
Höhenbereich bricht ab, statt still zu verschwinden.

## Neue Argumente

| Argument | Wirkung |
|---|---|
| `--bericht DATEI` | JSON-Bericht schreiben, auch bei Abbruch (über Zwischendatei `DATEI.teil` und Umbenennen). Ein alter Bericht wird zu Beginn gelöscht. |
| `--ereignisse DATEI` | Ereignisse der geslicten Platte im JSON-Format von Bambu Studio (wie dessen `--load-custom-gcodes`). Ersetzt die Ereignisse aus der 3MF; leere Liste = keine. **Ohne** das Argument werden Ereignisse aus der 3MF nicht benutzt, nur gezählt (`nicht_benutzt.ereignisse_in_datei`). |
| `--schichtprofil streng\|verwerfen` | `streng` (Vorgabe): passt das Profil nicht → Exit 6 mit Grund, keine Zieldatei. `verwerfen`: ohne Profil slicen wie Bambu Studio, mit Warnung und im Bericht. Ein „Klemmen“ (Höhen in die Grenzen ziehen) gibt es nicht. |
| `--platte-aus-3mf` | Einstellungen der geslicten Platte anwenden: `curr_bed_type`, `print_sequence`, `first_layer_print_sequence`, `other_layers_print_sequence`, `other_layers_print_sequence_nums`, `spiral_mode`. Steht der Schlüssel in der `--process`-Datei selbst (oberste Datei, nicht geerbt), geht sie vor. `filament_map` und Verwandte der Platte nie (wird für den Zieldrucker neu bestimmt). |
| `--platte N` | Platte N slicen statt Platte 1: nur deren Teile, deren Lage, deren Einstellungen, deren Turm-Lage (`wipe_tower_x/y` sind Listen je Platte). Die Ausgabe enthält sie als Platte 1 (`Metadata/plate_1.gcode`). |

### Format für `--ereignisse`

```json
{"mode": "MultiAsSingle",
 "gcodes": [{"type": "PausePrint", "print_z": 5.0, "extruder": 1, "color": "", "extra": ""},
            {"type": "Custom", "print_z": 8.0, "extruder": 1, "color": "", "extra": "M117 Hinweis"},
            {"type": "ToolChange", "print_z": 10.0, "extruder": 2, "color": "#FF0000"}]}
```

- `type`: `PausePrint`, `ToolChange`, `Custom`, `Template`, `ColorChange`. `print_z` in mm, größer 0.
  `extruder` = Filamentnummer ab 1 (Pflicht bei `ToolChange` und `ColorChange`), `color` und `extra` dürfen fehlen.
- `mode` darf fehlen; mit `ToolChange` muss er `MultiAsSingle` sein (wird ohne Angabe so gesetzt).
- **Pause** gibt die Marke `; PAUSE_PRINTING` und den Pausen-G-Code des **Zieldruckers** aus (`machine_pause_gcode`).
- **Custom** gibt die Marke `; CUSTOM_GCODE` und `extra` unverändert aus (keine Platzhalter). Der Slicer prüft den
  Text nicht; wer ihn übergibt, verantwortet ihn. **Template** gibt `template_custom_gcode` des Zielprofils aus.
- **ColorChange** gibt bei Bambu nur die Marke und `extra` aus (der Zweig für `color_change_gcode` ist im Kern
  abgeschaltet). Wer einen Wechsel von Hand will, übergibt besser eine Pause.
- **ToolChange** (Filament ab dieser Höhe): gilt ab der ersten Schicht mit Höhe ≥ `print_z`. Nur an Druckern mit
  einer Düse, ohne Düsenplan, mit mindestens zwei `--filament` und wenn alle Objekte genau ein Filament nutzen.
- Andere Ereignisse landen auf der **nächstliegenden** Schicht (bei gleichem Abstand der oberen). Soll und Ist stehen
  im Bericht.
- Fehler in der Datei (kein JSON, unbekannter Typ, `print_z` ≤ 0): Exit 2.

## Was geprüft wird

Vor dem Slicen (nach `print.apply`), der erste Verstoß beendet den Lauf mit Exit 6, der Bericht nennt alle:

| Daten | Prüfung | Grund |
|---|---|---|
| Schichthöhen-Profil | letzter Z-Wert = Objekthöhe (±0,001 mm), gerade Länge | `hoehe_passt_nicht` |
| | jede Schichthöhe innerhalb `min_layer_height … max_layer_height` der Zieldüse (mit Grenzen und schlimmstem Wert im Bericht) | `ausserhalb_duese` |
| | erste Schicht des Profils = erste Schichthöhe des Zielprofils (ohne Raft) | `erste_schicht` |
| | Gegenprobe: der Kern übernimmt das Profil unverändert | `vom_kern_verworfen` |
| Höhenbereich | `layer_height` innerhalb der Düsengrenzen | `ausserhalb_duese` |
| | Filamentnummern (`extruder`, `wall_filament`, `sparse_infill_filament`, `solid_infill_filament`, `support_filament`, `support_interface_filament`) ≤ Zahl der `--filament` | `filament_fehlt` |
| Ereignis | Filamentwechsel mit nur einem `--filament` | `nur_ein_filament` |
| | Filamentnummer größer als die Zahl der `--filament` | `filament_fehlt` |
| | „nacheinander drucken“ mit mehr als einem Objekt | `nach_objekt` |
| | Höhe über dem höchsten Objekt | `ueber_objekt` |
| | Filamentwechsel bei gemischten Düsengrößen | `gemischte_duesen` |
| | Filamentwechsel an Druckern mit mehreren Düsen/Werkzeugen (H2C, H2D, H3C, P3C) oder mit `--duesen`: ungeprüft, darum abgewiesen | `mehrere_duesen` |
| | Filamentwechsel, aber ein Objekt nutzt mehrere Filamente | `mehrfarbiges_objekt` |
| | Filamentwechsel mit anderem `mode` als `MultiAsSingle` | `modus_passt_nicht` |

Die Reihenfolge der Profil-Gründe ist die des Kerns. Bei `--schichtprofil verwerfen` wird aus dem Abbruch eine
Warnung; Höhenbereiche und Ereignisse brechen immer ab.

Nach dem Slicen wird jedes Ereignis **im Ergebnis belegt**: Pause und eigener Text über die Marken im G-Code (Schicht
und Höhe aus `; CHANGE_LAYER` / `; Z_HEIGHT`), Filamentwechsel über die Filamente je Schicht. Die Zahl der Pausen muss
zu der passen, die der Kern selbst in die `.gcode.3mf` schreibt. Fehlt ein Ereignis: Exit 6, Grund `nicht_im_gcode`,
**keine Zieldatei**.

Außerdem gibt das Programm jetzt die Schritt-Warnungen des Kerns aus (`Warnung (Schritt): …` auf stderr und im
Bericht). Sie gingen bisher verloren, darunter die einzige Meldung des Kerns zu einem zurückgesetzten Profil.

## Platten

- **Einstellungen** der Platte stehen immer im Bericht (`platte.einstellungen`), je mit `stand` und Grund:
  `ohne_schalter` (kein `--platte-aus-3mf`), `prozessdatei_geht_vor`, `neu_bestimmt` (`filament_map` usw.).
  „Wie global“ an der Platte (`print_sequence` ohne Vorgabe, Plattentyp ohne Vorgabe) zählt als `nicht_vorhanden`.
  `wert_ziel` nennt, womit tatsächlich geslict wurde.
- Mit `--platte-aus-3mf` dürfen `curr_bed_type`, `first_layer_print_sequence`, `other_layers_print_sequence` und
  `other_layers_print_sequence_nums` auch in der `--process`-Datei stehen (sonst werden sie dort wie bisher als
  unbekannte Schlüssel entfernt).
- **Plattenwahl:** Welche Teile auf Platte N liegen, steht in der Datei (`identify_id` je Platte). Fehlt die Kennung,
  entscheidet die Lage im Plattenraster von Bambu Studio (Versatz Spalte·Breite·1,2 / −Zeile·Tiefe·1,2). Das Raster
  rechnet mit dem Bett des Druckers der Datei (`printable_area` aus `project_settings.config`); fehlt das, mit dem
  Zielbett. Die Teile werden an die Stelle von Platte 1 geschoben. Ist das Bett der Datei kleiner oder größer als das
  Zielbett, wird nichts neu angeordnet; passt ein Teil nicht, endet der Lauf wie bisher mit Exit 5.
- Ohne `--platte` bleibt alles wie bei pp6 (Platte 1 nach Lage).

## Bericht

```json
{"version": 1, "slicer": "v02.09.02.65-pp7", "exit": 0, "drucker": "Bambu Lab X1 Carbon 0.4 nozzle",
 "duese_mm": [0.4], "schicht_min_max_mm": [0.08, 0.28],
 "platte": {"geslict": 1, "in_datei": 2, "einstellungen": [
   {"schluessel": "print_sequence", "wert": "by object", "wert_ziel": "by layer", "stand": "angewandt"}]},
 "objekte": [{"name": "Vase", "nr": 1, "hoehe_mm": 40.0,
   "schichtprofil": {"in_datei": true, "stand": "angewandt", "min_max_mm": [0.08, 0.28], "grenzen_mm": [0.08, 0.28],
                     "schichten": 187},
   "bereiche": [{"z_von": 10.0, "z_bis": 20.0, "stand": "angewandt", "werte": {"layer_height": "0.12"}}],
   "bemalung": {"farbe": true, "stuetzen": false, "naht": false, "fuzzy": false}, "haftpunkte": 0}],
 "ereignisse": [{"typ": "PausePrint", "z_soll": 5.0, "z_ist": 5.0, "schicht": 25, "stand": "angewandt"}],
 "nicht_benutzt": {"project_settings": true, "eingebettete_profile": 0, "ereignisse_in_datei": 0,
                   "andere_platten_ereignisse": 0},
 "profil_schluessel_entfernt": {"prozess": []}, "warnungen": []}
```

- `stand`: `angewandt`, `umgerechnet` (zurzeit nicht vergeben), `verworfen`, `nicht_vorhanden`. Jedes `verworfen` hat
  einen `grund` aus der Liste oben; dazu `abbruch` für Ereignisse, die wegen eines früheren Abbruchs nicht mehr
  geprüft wurden.
- Bei Abbruch: `exit` ≠ 0, `fehler` (Text) und, wenn es einen festen Grund gibt, `fehler_grund`.
- `objekte[].nr` ist die laufende Nummer des Objekts in der Datei. An dieser Nummer hängen Profil und Bereiche in der
  3MF; mit Name und `hoehe_mm` lässt sich prüfen, ob sie nach einem Umbau der Datei noch am richtigen Objekt sitzen.
- `objekte[].schichtprofil.schichten` = Zahl der Objektschichten nach dem Slicen (auch ohne Profil).
- `ereignisse[].filament` und `filament_profil` (Name des `--filament`) bei Filament- und Farbwechsel.
- `nicht_benutzt.project_settings`: die Datei hat Projekt-Einstellungen; benutzt werden daraus nur die sechs
  Projektwerte mit `--projekt-aus-3mf`. `eingebettete_profile`: Zahl der Profile in der Datei, nie benutzt.
- `profil_schluessel_entfernt`: unbekannte Schlüssel je Profilart (`drucker`, `prozess`, `filament`).
- Kann der Bericht nach einem gelungenen Lauf nicht geschrieben werden: Exit 8.

## Probe

`probe/pp7/mach.py` erzeugt die Dateien (Quader mit Höhenbereich, Profil, Ereignissen, Platten),
`probe/pp7/pp7_probe.py` slict die Fälle und prüft G-Code und Bericht inhaltlich (Schichtzahl, Marken, Höhen – kein
Dateivergleich), `skripte/probe.py` liefert dafür die Schichtdaten. Der Schritt „Studio-Daten am Modell (pp7) gegen
pp6“ in `bau.yml` läuft bei jedem Bau von `schlank`, also auch für neue Studio-Versionen. Eigenständiger Test ohne
libslic3r: `schlank/test/bericht_test.cpp`.

Ergebnisse der Läufe: folgen (Abschnitt wird mit den Lauf-Nummern ergänzt).

## Offen

- **Am Drucker ist nichts geprüft.** Pause, eigener G-Code und Filamentwechsel am Gerät brauchen eine eigene Freigabe.
- **Echte Studio-Dateien fehlen.** Alle Probe-Dateien sind selbst erzeugt. Erst eine in Bambu Studio gespeicherte
  Datei zeigt, was Studio wirklich schreibt (z. B. welchen Typ „Filament wechseln ab Schicht“ bekommt).
- Filamentwechsel je Schicht an H2C/H2D/H3C/P3C und mit Düsenplan wird abgewiesen, nicht unterstützt.
- Plattenwahl bei anderem Bett als in der Datei ordnet nicht neu an.
- `first_layer_print_sequence`, `other_layers_print_sequence`, `spiral_mode` und `curr_bed_type` der Platte werden
  angewandt wie im Bambu-CLI, sind aber nicht einzeln durch einen Probefall belegt (nur `print_sequence`).

## Nebenbefund: „ohne Netz“

`README.md` sagte „ohne Netz, Platzhalter in `schlank/ohne_netz.cpp`“. Tatsächlich übersetzt `schlank/CMakeLists.txt`
Bambus `slic3r/Utils/Http.cpp` und `BBLUtil.cpp` unverändert mit und linkt `libcurl` und OpenSSL; `ohne_netz.cpp` steht
nicht in der Liste der Quelldateien. Das README ist entsprechend berichtigt. `printpi-slicer.cpp` selbst ruft kein
Netz auf; ob der Kern beim Slicen über `Http` etwas abruft, ist hier nicht untersucht. Nicht geändert, weil es nicht
zum Auftrag pp7 gehört.
