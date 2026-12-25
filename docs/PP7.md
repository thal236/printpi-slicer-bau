# pp7: Studio-Daten am Modell melden statt still verlieren

Stand: Entwurf (Pull Request, kein Release). Alles hier ist nur durch Slicen geprüft (Bau-Workflow, Lauf 51853882170),
**nichts am Drucker**.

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

### Ergebnisse (Bau-Workflow, Pull Request, Variante `schlank`, Studio v02.09.02.65)

| Lauf | Stand | Ergebnis |
|---|---|---|
| 51846143426 | nur der neue Programmcode | Bau, Düsenfälle (pp4), Werkzeugwechsler gegen pp5, Vergleich mit pp3 „gleich“, Vorschaubilder: alles grün |
| 51848182754 | + Probe pp7 | 27 von 30 Fällen ok, A0 gleich. Falsch waren zwei Fehler der Probe selbst (P1: Toleranz der letzten Schicht, E8: scheiterte schon am Anordnen), offen der Vergleich mit `voll` |
| 51851456252 | Probe berichtigt | 30 Fälle, 0 falsch, 1 offen (`voll` stürzt an der selbst erzeugten 3MF ab) |
| **51853882170** | + Plattentyp, Studio-Projektdatei | **32 Fälle, 0 falsch, 0 offen**; alle anderen Schritte des Baus grün |

Die Fälle des letzten Laufs:

| Fall | Eingabe | Ergebnis |
|---|---|---|
| A0 | 9 Fälle ohne neue Argumente, je zweimal mit pp6 und neu (Würfel STL/3MF, Kopien auf Platte, T-Form, zwei Filamente, Höhenbereich, Schichthöhen-Profil, Platte mit Einstellung) | „gleich“ (Schichten, Filament, Druckzeit, Befehle, alle Einstellungen; `skripte/pp3_vergleich.py`) |
| B1 | Quader 40 mm, Bereich 10–20 mm mit 0,10, Düse 0,4 | 250 Schichten; 100 × 0,10 nur zwischen 10 und 20 mm, 150 × 0,20 |
| B2 | wie B1, Düse 0,8 | Exit 6 `ausserhalb_duese`, Bericht: Grenzen 0,16–0,56 mm |
| P1 | Würfel 20 mm, Profil 0,2 → 0,08 → 0,28 | 135 Schichten, unten 0,20, Mitte 0,08, oben 0,28; Bericht `angewandt` |
| P1_voll | von Bambu Studio selbst geschriebene Projektdatei, dasselbe Profil eingefügt | schlank 135 Schichten, unverändertes Bambu Studio 135, größte Abweichung 0,0 mm |
| P2 | wie P1, Düse 0,2, `streng` | Exit 6 `ausserhalb_duese` (erlaubt 0,04–0,14, schlimmster Wert 0,28), keine Zieldatei |
| P3 | wie P2, `verwerfen` | Exit 0, 200 Schichten zu 0,10, Bericht `verworfen`, Warnung von uns und die Schritt-Warnung des Kerns |
| P4 | wie P1, erste Schichthöhe 0,25 | Exit 6 `erste_schicht` |
| E1 | Pause bei 5,0 mm über `--ereignisse` | eine Pause, `M400 U1` (Pausen-G-Code des Ziels) nach dem Schichtwechsel 5,0 mm; Bericht Schicht 25, `z_ist` 5,0 |
| E2, E2b | dieselbe Pause nur in der 3MF (ohne bzw. mit leerer `--ereignisse`) | keine Pause; Bericht `ereignisse_in_datei: 1` |
| E3 | E1 mit Schichthöhe 0,28 | Pause bei 4,96 mm (nächstliegende Schicht, Abweichung 0,04) |
| E4 | eigener Text `M117 PP7` bei 8,0 mm | Zeile genau einmal, nach dem Schichtwechsel 8,0 mm |
| E5 | zwei Filamente, Wechsel auf 2 bei 10,0 mm | ein Wechsel, in der Schicht 10,0 mm; davor nur Filament 1 |
| E6, E6b | Wechsel mit einem Filament; Wechsel auf Filament 3 bei zweien | Exit 6 `nur_ein_filament`; Exit 6 `filament_fehlt` |
| E7 | Pause bei 25 mm am 20-mm-Würfel | Exit 6 `ueber_objekt` |
| E8 | Pause bei „nacheinander“ (Platte, `--platte-aus-3mf`) | Exit 6 `nach_objekt` |
| E9, E10 | kaputte Ereignis-Datei; `--schichtprofil klemmen` | Exit 2 |
| L1, L1o, L1p | Platte 1 „nacheinander“: mit Schalter / ohne / mit Schalter und `print_sequence` in der Prozessdatei | Objekt für Objekt (200 Schichtwechsel) / Schicht für Schicht und `verworfen` (`ohne_schalter`) / Schicht für Schicht (`prozessdatei_geht_vor`) |
| L2, L2a, L2b, L2x | zwei Platten: `--platte 2` mit Pause / `--platte 1` / ohne / `--platte 3` | nur das Objekt von Platte 2 (50 Schichten, Bettmitte, Objekt-Nr. 2), Pause bei 5,0 mm, Bericht 2 Ereignisse in der Datei für diese Platte und 1 für die andere / Platte 1 / Platte 1 / Exit 2 |
| L2T | zwei Platten, Turm-Lage je Platte 15/200 und 200/25 | Turm von Platte 2 genau um +185/−175 mm versetzt |
| L3 | Plattentyp der Platte „Textured PEI Plate“ | mit Schalter im G-Code, ohne „Cool Plate“ und `verworfen` |
| S | `curr_bed_type` in der Prozessdatei | ohne Schalter entfernt und im Bericht genannt, mit Schalter angewandt |
| R, V | Bericht-Felder; `--version` | vollständig; `v02.09.02.65-pp7`, `printpi-studio-v1` |

Beobachtungen aus den Läufen:

- Mit dem Profil endet die oberste Schicht bei 20,096 mm statt 20,0 mm. Das macht der Kern so; pp6 und das
  unveränderte Bambu Studio liefern dieselben 135 Schichten.
- Das unveränderte Bambu Studio (Kommandozeile) stürzt an den selbst erzeugten 3MF-Dateien gleich nach dem Start ab
  (Signal 11, in einer Zeichenketten-Zuweisung; die Dateien haben keine Projekt-Einstellungen). Mit einer Projektdatei,
  die es selbst geschrieben hat, slict es. `printpi-slicer` slict beide.
- Zwei Würfel ohne Platte mit „nacheinander“ in der Prozessdatei scheitern schon am Anordnen (Exit 5 „passen nicht
  auf das Bett“, 1 von 2; Lauf 51848182754, Fall E8). Der Code zum Anordnen ist in pp7 unverändert; mit pp6 wurde der
  Fall nicht gegengeprüft. Nicht Teil dieses Auftrags.
- Unter den entfernten Schlüsseln des Prozessprofils steht auch `pre_start_fan_time`, das aus Bambus eigenem Profil
  stammt (bisher nur als Hinweis auf stderr sichtbar).

## Offen

- **Am Drucker ist nichts geprüft.** Pause, eigener G-Code und Filamentwechsel am Gerät brauchen eine eigene Freigabe.
- **Echte Studio-Dateien fehlen.** Alle Probe-Dateien sind selbst erzeugt. Erst eine in Bambu Studio gespeicherte
  Datei zeigt, was Studio wirklich schreibt (z. B. welchen Typ „Filament wechseln ab Schicht“ bekommt).
- Filamentwechsel je Schicht an H2C/H2D/H3C/P3C und mit Düsenplan wird abgewiesen, nicht unterstützt.
- Plattenwahl bei anderem Bett als in der Datei ordnet nicht neu an.
- `first_layer_print_sequence`, `other_layers_print_sequence(_nums)` und `spiral_mode` der Platte werden angewandt
  wie im Bambu-CLI, sind aber nicht einzeln durch einen Probefall belegt (belegt: `print_sequence`, `curr_bed_type`).
- Bemalung, Haftpunkte, eingebettete Profile und Projekt-Einstellungen stehen im Bericht, aber kein Probefall hat
  eine Datei mit solchen Daten (dafür braucht es echte Studio-Dateien).
- Die Probe vergleicht mit dem festen Release pp6. Bei einer neuen Studio-Version laufen die pp7-Fälle mit; der
  Teil A0 kann dann wegen der anderen Studio-Version abweichen (wie schon der Vergleich mit pp3).
- Ob die Zuordnung Teil → Platte über die Kennung oder über die Lage lief, steht nur im Log des Laufs (stderr), nicht
  im Bericht.

## Nebenbefund: „ohne Netz“

`README.md` sagte „ohne Netz, Platzhalter in `schlank/ohne_netz.cpp`“. Tatsächlich übersetzt `schlank/CMakeLists.txt`
Bambus `slic3r/Utils/Http.cpp` und `BBLUtil.cpp` unverändert mit und linkt `libcurl` und OpenSSL; `ohne_netz.cpp` steht
nicht in der Liste der Quelldateien. `ldd` zeigt am fertigen Programm keine Netz-Bibliothek („keine“ im Schritt
„Messen“, Lauf 51853882170) – die Abhängigkeiten werden statisch gebaut, das sagt also nichts darüber, ob Netzcode
enthalten ist. Das README ist entsprechend berichtigt. `printpi-slicer.cpp` selbst ruft kein
Netz auf; ob der Kern beim Slicen über `Http` etwas abruft, ist hier nicht untersucht. Nicht geändert, weil es nicht
zum Auftrag pp7 gehört.
