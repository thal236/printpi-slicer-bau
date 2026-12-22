# Spül-Optionen und Turm-Position für printpi

Stand 22.12.2026, Zweig `claude/spuel-optionen`. Bambu Studio v02.09.02.65.

Fünf Optionen galten in printpi als „noch nicht verfügbar“: Spülen ins Infill, ins Objekt, in die Stützen,
Spülmengen-Faktor und Turm nach hinten. Hier steht für jede: geht so … oder geht nicht, weil …, mit Belegläufen.

## Kurz

| Option | Ergebnis | So setzt printpi sie |
|---|---|---|
| Spülen ins Infill | **geht** (auch mit pp4), nur **mit Turm** und nur, wenn Filamente sich eine Düse teilen | Prozessdatei `"flush_into_infill": "1"` oder Objektwert in `model_settings.config` |
| Spülen ins Objekt | **geht nur mit eigenem Spülobjekt** (auch mit pp4); nie für alle Teile setzen | Objektwert `flush_into_objects = 1` **nur** am Spülobjekt |
| Spülen in Stützen | **geht** (auch mit pp4), ist **schon an** (Standard 1); nur mit Turm und Stützen | Prozessdatei `"flush_into_support": "1"/"0"` oder Objektwert |
| Spülmengen-Faktor | **geht ab diesem Zweig** (pp4 hat ihn verworfen) | Prozessdatei `"flush_multiplier": ["0.5"]` oder 3MF + `--projekt-aus-3mf` |
| Turm nach hinten | **geht ab diesem Zweig** (pp4 hat die Position verworfen) | Prozessdatei `"wipe_tower_x": ["…"], "wipe_tower_y": ["…"]` oder 3MF + `--projekt-aus-3mf` |

Merktext im neuen Programm: `printpi-projektwerte-v1` (`printpi-slicer --version`). printpi soll Faktor und
Turm-Position nur setzen, wenn der Merktext da ist; sonst wirken sie nicht.

## Warum ging es bisher nicht?

- `flush_multiplier`, `flush_multiplier_fast`, `prime_volume_mode`, `wipe_tower_x`, `wipe_tower_y` und
  `wipe_tower_rotation_angle` sind in Bambu **Projektwerte** (`s_project_options` in `PresetBundle.cpp`), keine
  Prozesswerte. `printpi-slicer` hat die Prozessdatei mit `Preset::remove_invalid_keys` gegen die Liste der
  Prozesswerte geprüft und sie darum als „ungültige Schlüssel“ entfernt. Die Projektwerte aus der 3MF
  (`Metadata/project_settings.config`) hat er nie übernommen. Ergebnis: Faktor und Turm-Position blieben immer
  auf Bambus Standard (Faktor 1, Turm-Ecke x = 15, y = 220).
- `flush_into_infill/_objects/_support` sind Prozess- und Objektwerte (`PrintObjectConfig`). Sie stehen zwar nicht
  in den BBL-Prozessprofilen, werden aber angenommen und wirken. Nur: Bambu spült ins Infill, Objekt oder Stützen
  **nur beim Bau des Turms** (`Print::_make_wipe_tower` → `mark_wiping_extrusions`). Ohne Turm wird alles in den
  Schacht gespült, die Werte wirken dann nicht.

## Änderung am schlanken Bau (`schlank/printpi-slicer.cpp`)

1. Projektwerte in der `--process`-Datei werden nicht mehr verworfen, sondern nach dem Düsenplan als Projektwerte
   gesetzt (Log: `Projektwerte (Prozessdatei): …`). Erlaubte Schlüssel: `flush_multiplier`, `flush_multiplier_fast`,
   `prime_volume_mode`, `wipe_tower_x`, `wipe_tower_y`, `wipe_tower_rotation_angle`. Ein Faktor gilt für alle
   Extruder (H2C hat zwei). Faktor außerhalb 0 … 3 oder Turm-Ecke neben dem Bett: Exit 2.
2. Neuer Schalter `--projekt-aus-3mf`: dieselben Schlüssel aus `Metadata/project_settings.config` der 3MF.
   Ohne Schalter bleibt alles wie bisher. Steht ein Wert in beiden, gilt die Prozessdatei.
3. Turm-Prüfung nach dem Slicen: stdout bekommt die Zeile `Turm: x0 x1 y0 y1` (Grundfläche mit Rand, mm,
   Bettkoordinaten). Liegt ein **gesetzter** Turm auf einem Teil oder ragt er über das Bett: Exit 6
   (`Turm liegt auf Teil "…"`). Bei Bambus Standard-Position nur ein Hinweis, damit bisherige Drucke gleich bleiben.
   Bambu selbst prüft das beim Slicen nicht; ohne Prüfung druckt der Turm still durch ein Teil (Beleg T_mitte, alt).
4. Ohne diese Werte ändert sich nichts: `bau.yml` (Vergleich mit pp3, Düsenfälle) läuft unverändert grün.

## Belegläufe

Workflow `spuelen.yml`, Lauf 51149311069 (Commit 6655505): baut schlank aus dem Zweig und slict jeden Fall mit dem
neuen Programm (neu) und dem Release v02.09.02.65-pp4 (alt). Skript `skripte/spuel_probe.py`, Tabelle `spuel.md` in
der Laufzusammenfassung und im Artefakt `spuelen`.

Modelle (selbst erzeugt): `zwei` = zwei Würfel 30 × 30 × 10 mm, Filament 1 und 2; `zwei_opfer` = dazu ein
Spülobjekt 20 × 20 × 10 mm; `pilz` = zwei Pilze (Säule + überhängende Platte), Stützen an.
Drucker: H2C mit **einer** Düse für beide Filamente (Plan `filamente [0, 0]`, gespült wird bei jedem Wechsel),
H2C mit **zwei** Düsen (je Filament eine, es wird nicht gespült), X1C mit einem Filament.
Gemessen: Filament gesamt (mm, Log), Werkzeugwechsel (M620), Turm-Abschnitte, Turm-Fläche.
(Die Spalte „Schacht mm“ der Tabelle ist nicht belegt: Bambus H2C-Wechsel-G-Code spült ohne erkennbare Marke.)

### Spülen ins Infill

| Fall (H2C eine Düse) | alt | neu |
|---|---|---|
| Bezug, Turm an | 9473,8 mm | 9473,8 mm |
| `flush_into_infill` Prozessdatei | 8991,6 mm | 8991,9 mm |
| `flush_into_infill` Objektwert | 8991,9 mm | 8991,6 mm |
| Bezug, Turm aus | 8664,1 mm | 8664,1 mm |
| Turm aus + Prozessdatei / Objektwert | 8664,4 / 8664,4 mm | 8664,4 / 8664,1 mm |

Spart **482 mm (5,1 %)**, alle 52 Wechsel und 100 Turm-Abschnitte bleiben. Ohne Turm keine Wirkung.
H2C zwei Düsen: 3898,6 → 3898,9 mm (keine Wirkung, es wird nicht gespült). Abweichungen um 0,3 mm kommen von
Bambus nicht deterministischem H2C-Slicen.

**Geht so:** Turm an (`enable_prime_tower` 1) und `"flush_into_infill": "1"` in die Prozessdatei (gilt für alle
Teile) oder als Objektwert `<metadata key="flush_into_infill" value="1"/>` im `<object>` der
`model_settings.config` (je Teil). Geht schon mit pp4. Sinnvoll nur, wenn Filamente sich eine Düse teilen.

### Spülen ins Objekt

| Fall (H2C eine Düse) | Filament | Wechsel |
|---|---|---|
| `flush_into_objects` = 1 in der Prozessdatei (alle Teile) | 2843,9 mm | **2** |
| mit Spülobjekt, ohne Wert | 10175,3 mm | 52 |
| mit Spülobjekt, Objektwert **nur** am Spülobjekt | 9464,5 mm | 52 |

Spart mit Spülobjekt **711 mm (7,0 %)** gegenüber demselben Modell ohne Wert. Alt und neu gleich (10175,6 / 9464,2 mm).
Achtung: In der Prozessdatei gilt der Wert für **alle** Teile. Bambu macht dann jedes Teil zum Opferteil, druckt es
mit dem gerade geladenen Filament und wechselt kaum noch (2 statt 52 Wechsel) – **die Farben sind falsch**.
Am H2C mit zwei Düsen bricht der Lauf dann mit Exit 6 ab (`Filament 2: Bambu wählte Düse 0 …`).
H2C zwei Düsen mit Spülobjekt: 4600,4 → 4600,4 mm (keine Wirkung).

**Geht so:** Turm an, printpi legt ein eigenes Spülobjekt an (eigenes `<object>`, beliebiges Filament) und setzt nur
dort den Objektwert `flush_into_objects = 1`. **Nie** in der Prozessdatei setzen. Geht schon mit pp4.

### Spülen in Stützen

| Fall (H2C eine Düse, Pilz mit Stützen) | alt | neu |
|---|---|---|
| Standard (`flush_into_support` = 1) | 9556,6 mm | 9556,3 mm |
| `flush_into_support` = 0 Prozessdatei | 10821,8 mm | 10821,8 mm |
| `flush_into_support` = 0 Objektwert | 10821,8 mm | 10821,8 mm |

Spart **1265 mm (11,7 %)**. Ist in Bambu **schon an**. H2C zwei Düsen: 4131,7 / 4131,4 mm (keine Wirkung).

**Geht so:** Standard lassen (an). Abschalten mit `"flush_into_support": "0"` in der Prozessdatei oder als
Objektwert. Wirkt nur mit Turm und mit Stützen. Geht schon mit pp4.

### Spülmengen-Faktor

| Fall (H2C eine Düse) | alt (pp4) | neu |
|---|---|---|
| Bezug, Faktor 1 | 9473,8 mm | 9473,8 mm |
| Prozessdatei `["0.5"]` | 9473,5 mm (entfernt) | **6563,5 mm** |
| Prozessdatei `["1.5"]` | 9473,5 mm (entfernt) | **12384,1 mm** |
| Prozessdatei `["0.5"]`, Turm aus | 8664,1 mm | **5753,8 mm** |
| 3MF `["0.5","0.5"]` + `--projekt-aus-3mf` | – | **6563,5 mm** |
| 3MF `["0.5","0.5"]` ohne Schalter | 9473,5 mm | 9473,8 mm |
| Prozessdatei `["5"]` | 9473,5 mm | Exit 2 (`außerhalb 0 … 3`) |

Faktor 0,5 spart hier **2910 mm (30,7 %)**, mit und ohne Turm gleich viel; das Turm-Material bleibt gleich
(939,4 mm) – gespült wird in den Schacht. H2C zwei Düsen: keine Wirkung (3898,6 mm bei 0,5 und 1,5).

**Geht so (neuer Bau):** `"flush_multiplier": ["0.5"]` in die Prozessdatei (ein Wert gilt für beide Extruder; zwei
Werte = links, rechts). Oder in der 3MF `project_settings.config` und `--projekt-aus-3mf`. Erlaubt: größer 0 bis 3. Gilt im Modus `prime_volume_mode` = Default/Saving; bei `Fast` wirkt
`flush_multiplier_fast` (ebenfalls erlaubt). Achtung: weniger Spülen kann Farbreste geben, am Gerät prüfen.

### Turm nach hinten

Bambus Standard-Ecke x = 15, y = 220 (Projektwert, gilt für alle Drucker). Bett H2C: X 0–330, Y 0–320.
Die Grundfläche (Zeile `Turm:`) beginnt 0,9 mm vor/links der gesetzten Ecke; die Größe hängt von den Wechseln ab.

| Fall | gesetzt x / y | Turm-Fläche X / Y (eine Düse) | zwei Düsen: gesetzt → Fläche |
|---|---|---|---|
| Standard | 15 / 220 | 14,1–37,2 / 219,1–240,6 | 15 / 220 → 14,1–39,4 / 219,1–242,9 |
| hinten links, Prozessdatei | 15 / 294,4 | 14,1–37,2 / **293,5–315,0** | 15 / 292,1 → 14,1–39,4 / 291,2–315,0 |
| hinten rechts, Prozessdatei | 302,8 / 294,4 | **301,9–325,0 / 293,5–315,0** | 300,6 / 292,1 → 299,7–325,0 / 291,2–315,0 |
| hinten rechts, 3MF + Schalter | 302,8 / 294,4 | 301,9–325,0 / 293,5–315,0 | gleich |
| 3MF ohne Schalter | – | Standard | Standard |
| 3MF rechts + Prozessdatei links | – | links (Prozessdatei geht vor) | gleich |
| y = 370 (neben dem Bett) | 15 / 370 | Exit 2 | Exit 2 |
| Bettmitte (auf den Teilen) | 153,4 / 149,2 | Exit 6 `Turm liegt auf Teil "teil_1"` | Exit 6 |

Alt (pp4): immer Standard-Fläche, auch in der Bettmitte ohne Fehler. Filament bleibt gleich (9473,8 / 3898,9 mm).
Mit pp4 wird die Mitte ohne Meldung durch das Teil gedruckt.

**Geht so (neuer Bau):** in die Prozessdatei `"wipe_tower_x": ["<x>"], "wipe_tower_y": ["<y>"]` (Ecke vorn links,
Platte 1). Oder in der 3MF und `--projekt-aus-3mf`. Werte für printpi (H2C, Rand 5 mm zur Bettkante):

- Zuverlässig in zwei Schritten: einmal mit Standard slicen, die Zeile `Turm: x0 x1 y0 y1` lesen, dann
  `y = 320 − 5 − (y1 − 220)` (hinten) und für rechts `x = 330 − 5 − (x1 − 15)`, erneut slicen.
- Fest für 2 Filamente am H2C: hinten links `x = 15, y = 292`; hinten rechts `x = 300, y = 292`
  (Fläche endet ≤ 315,0 / 325,0 mm). Mit mehr Filamenten wird der Turm tiefer; Exit 6 meldet, wenn er dann über
  das Bett ragt oder auf einem Teil liegt – printpi nimmt dann den Standard (Wert weglassen).
- Andere Drucker: gleiche Formel mit dem eigenen Bett (`printable_area`, X1C 256 × 256).

## X1C

- X1C mit **einem** Filament: alle Werte werden angenommen, es gibt keinen Turm und kein Spülen, also keine
  Wirkung (2914,7–2915,0 mm in allen Fällen). Ungültige Werte (Faktor 5, Turm neben dem Bett): Exit 2.
- X1C mit **zwei** Filamenten: alle 47 Läufe (alt und neu) Exit 7 `grouping result does not cover filament 1`.
  Daran arbeitet der Zweig `claude/mehrfarbig-einextruder`, hier nicht geändert. Die Wege oben sind nicht
  H2C-spezifisch (Bambu rechnet den Faktor je Extruder, der X1C hat einen); belegt ist es am X1C erst, wenn das
  dort behoben ist. Dann `spuelen.yml` neu laufen lassen (die X1C-Fälle sind schon drin).
- H2D: nicht geprüft (pp4 stürzt beim H2D mit zwei Filamenten ab, Probe 16.12.2026).

## Offen

- Am Gerät prüfen: Faktor < 1 (Farbreste?), Turm hinten rechts am H2C (Abstand zum Schacht/Abstreifer).
- Release: keins angelegt. Die Änderung kommt mit dem nächsten ppN.
