# Orca-Variante pp2/pp3: gemischte Düsen und Schichthöhe je Düse – Bericht

Stand: 25.12.2026, Zweig `claude/orca-pp2`, PR #17 (gegen `claude/orca-schlank`, PR #15). Version `v2.5.4-pp2`.
**Nichts davon ist an einem Drucker getestet.** Alle Aussagen stützen sich auf den Quelltext von OrcaSlicer v2.5.4
(Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c`) oder auf die genannten Actions-Läufe des Workflows `orca`
(<https://github.com/thal236/printpi-slicer-bau/actions/workflows/orca.yml>). Zeiten sind Schätzungen des Slicers,
Speicher und Rechenzeit stammen vom GitHub-Läufer (arm64, 4 Kerne), nicht von einem Raspberry Pi.
Zahlen ohne andere Angabe: Lauf **51864943720**; der ganze Probe-Bericht steht dort im Protokoll des Schritts
„Düsenplan-Probe (pp2)“ und in der Laufzusammenfassung.

> Nachtrag pp4 (PR #19): Das Speicherziel ist inzwischen erreicht (großes Modell 506–529 MB, Patch 0003); es gibt
> `--ereignisse`, und die Umstellung bemalter Modelle auf Köpfe hat drei Lücken weniger. Siehe `docs/ORCA_PP4.md`;
> dieser Bericht beschreibt den Stand pp2/pp3.

## Kurzfassung

| Frage | Antwort | Beleg |
|---|---|---|
| Gemischte Düsen am U1 mit `--duesen plan.json`? | ja: 0,4+0,6, 0,2+0,4, 0,4+0,8, vier verschiedene Köpfe (drei drucken), Lücken, Turm an/aus, Stützen, gemalte Flächen | Abschnitt 4 |
| Druckt jeder Kopf seine Breite und Höhe? | ja, im Programm geprüft (Exit 6 bei Abweichung) und in der Probe unabhängig aus dem G-Code gelesen | Abschnitt 4 |
| Unbenutzte Köpfe? | kein Heizbefehl über 0 °C, nach dem Startcode nicht angesprochen. Der Startcode des Herstellers selbst heizt alle Köpfe kurz auf 140 °C vor | Abschnitt 4 |
| Ohne Plan weiter identisch zum amtlichen Programm? | ja: alle Vergleiche aus pp1 unverändert (22 Fälle „identisch“), dazu Plan mit gleichen Düsen = `--koepfe` = ohne Angabe, Befehl für Befehl | Abschnitt 5 |
| Patch an OrcaSlicer? | zwei kleine Patches (100 und 51 Zeilen samt Kopf), drei Schalter, Vorgabe aus | Abschnitt 3 |
| Vergleich mit dem fertigen Profil 0.4+0.6? | Das amtliche Programm **lehnt sein eigenes Profil ab** (seine Wertprüfung rechnet die Brückenbreite gegen die größte Düse). Mit fester Brückenbreite: printpi-slicer ohne Plan = amtliches Programm, Befehl für Befehl; der Plan aus den Einzelprofilen weicht wie erwartet ab (anderer Start- und Wechselcode) | Abschnitt 6 |
| Speicher ≤ 600 MB beim großen Modell? | **nein**: 758–766 MB. Mit `--threads 2` 709 MB, `--threads 1` 683 MB. Ursache gefunden (Bewegungsliste des G-Code-Prozessors), ohne Eingriff dort nicht zu senken | Abschnitt 7 |
| pp3, eigene Schichthöhe je Düse? | Als kleiner Patch gebaut: die grobe Düse druckt die Füllung in Bändern über mehrere Schichten. **In keinem Probefall schneller als eine Düse**; `"auto"` erkennt das und nimmt die einfache Fassung | Abschnitt 8 |

## 1. Ausgangslage am Quelltext (nachgeprüft)

| Annahme | Befund | Fundstelle (OrcaSlicer v2.5.4) |
|---|---|---|
| Filamentplatz = Druckkopf | stimmt für Nicht-Bambu-Drucker: der Düsendurchmesser je Filament ist `nozzle_diameter[Platz]` | `PrintConfig.cpp` 148–155 (`nozzle_diameter_for_filament`) |
| Gemischte Düsen erlaubt | ja; Breiten in Prozent werden je Rolle mit der Düse des druckenden Filaments aufgelöst | `PrintRegion.cpp` 33–61 |
| Nur ein fertiges Profil 0,4 (T0/T1) + 0,6 (T2/T3) | stimmt: `Snapmaker U1 (0.4+0.6 nozzle)` mit Prozess `0.20 Standard @Snapmaker U1 (0.4+0.6 nozzle)`, Breiten 105 %/112 %/125 % | `resources/profiles/Snapmaker/` |
| … und es ist gleichwertig zu den Einzelprofilen | **nein**: es erbt direkt von `fdm_U1` und hat einen anderen Start- und Endcode (`PRINT_START TOOL_TEMP=…` statt des langen U1-Startcodes), **keinen** Werkzeugwechsel-Code, Rückzug 0,8 statt 1,5/1,4 mm, Rückzug beim Wechsel 2 statt 10 mm, `max_layer_height` 0,48 statt 0,42 für 0,6. Kein Filamentprofil nennt es in `compatible_printers` | Vergleich der aufgelösten Profile; Abschnitt 6 |
| Turm mit gemischten Düsen: nur Warnung | stimmt | `Print.cpp` 2560–2573 |
| Alle Düsen dieselbe Schichthöhe | stimmt; geprüft wird nur „Schichthöhe ≤ kleinste Düse“, `min_/max_layer_height` gar nicht | `Print.cpp` 2737–2743 |
| `combine_infill` begrenzt auf den Düsendurchmesser (FIXME) | stimmt: kleinere der Düsen von dünner Füllung und Vollfüllung, dazu `infill_combination_max_layer_height` (Vorgabe 100 % der Düse) | `PrintObject.cpp` 4997–5004 |
| (neu) Linienbreite des Turms | 1,25 × Düse des **letzten** Filamentplatzes, für alle Köpfe („all extruders are now assumed to have the same diameter“). Je nach Plan druckte die 0,6-Düse also 0,5 mm breite Turmlinien | `GCode/WipeTower2.cpp` 1193, Aufruf `Print.cpp` 5606–5607 |
| (neu) Anfahrmenge | bei Werkzeugwechslern (Turm Typ 2, kein Spülen im Turm) je Wechsel fest `prime_volume` (45 mm³), unabhängig von der Düse | `Print.cpp` 5594–5601, 5631 |

## 2. Aufruf und Plan

```
printpi-slicer --profile-dir …/profiles/Snapmaker --machine "Snapmaker U1 (0.4 nozzle)" \
  --process "0.20 Standard @Snapmaker U1 (0.4 nozzle)" --filament "Generic PLA @U1 0.4 nozzle" \
  --filament "Generic PLA @U1 0.4 nozzle" --duesen plan.json --out teil.gcode teil.3mf
```

```json
{
  "duesen": [ {"platz": 0, "durchmesser": 0.4}, {"platz": 2, "durchmesser": 0.6, "typ": "Standard"} ],
  "filamente": [0, 2],
  "schichthoehe": "auto",
  "rollen": {"aussenwand": "fein", "innenwand": "fein", "fuellung": "grob", "stuetzen": "grob", "stuetzen_trennschicht": "fein"},
  "schichthoehe_je_duese": "auto"
}
```

| Schlüssel | Bedeutung | Unterschied zum Bambu-Plan |
|---|---|---|
| `duesen` | eingesetzte Düsen: `platz` = Kopf ab 0 (= `T<platz>`), `durchmesser` 0.2/0.4/0.6/0.8 frei je Kopf, `typ` `Standard` oder `High Flow`. Ohne `platz`: nächster freier | kein `seite`; `--koepfe` zählt ab 1, der Plan ab 0 |
| `filamente` | Platz je `--filament`; fehlt: der Reihe nach. Jeder Kopf höchstens ein Filament | wie Bambu |
| `schichthoehe` | Zahl (mm) oder `"auto"`; fehlt: Wert des Prozessprofils | wie Bambu, `"auto"` neu |
| `rollen` | Außenwand, Innenwand, Füllung, Stützen, Stützen-Trennschicht: `"fein"` (erstes Filament an der kleinsten Düse), `"grob"` (erstes an der größten) oder Filamentnummer ab 1. Setzt `outer_wall_filament_id`, `inner_wall_filament_id`, `sparse_infill_filament_id`, `support_filament`, `support_interface_filament` | neu |
| `schichthoehe_je_duese` | pp3: `true`, `false`, `"auto"` (Abschnitt 8) | neu |
| `modus` | weglassen, `je_filament` oder `mehrdurchmesser` (hier dasselbe) | `auto_spuelen` gibt es nicht |
| `teile`, `zuordnung`, `feinbereich`, `filamentweiche`, `seite` | Exit 2 („gibt es nur in der Bambu-Fassung“) | |

Was das Programm daraus macht:

1. **Maschinenprofil je Kopf.** `--machine` ist ein Profil mit gleicher Düse an allen Köpfen (Bezug). Für jeden Kopf
   mit anderer Düse sucht das Programm das Profil derselben Maschine (`printer_model`) mit dieser Düse an allen Köpfen
   und übernimmt daraus die Werte dieses Kopfs: Listen mit einem Eintrag je Kopf (`nozzle_diameter`,
   `min_/max_layer_height`, …), je Kopf und Variante (`printer_extruder_id`: `retraction_length`, `nozzle_type`,
   `wipe_distance`, …) oder Paaren davon. Unterscheidet sich etwas, das nicht je Kopf einstellbar ist: Exit 6 mit dem
   Namen der Einstellung. Ausnahmen: Namen/Kennungen, und die Resonanz-Vermeidung (gilt für die ganze Maschine; es
   bleibt der Wert aus `--machine`, mit Hinweis – am U1: 0,4-Profil an mit 40–90 mm/s, die anderen aus).
2. **Filamentprofil je Kopf.** Nennt das angegebene Profil das Einzelprofil der Düse nicht in `compatible_printers`,
   nimmt das Programm das Profil derselben Sorte (gleiche `filament_id`) für diese Düse und meldet das. Am U1 gibt
   es je Sorte und Größe genau eines (z. B. `Generic PLA @U1 0.6 nozzle`). Gibt es keins (z. B. `Snapmaker PLA @U1`
   nur für 0,4): Exit 6.
3. **Breiten in Prozent.** Bei verschiedenen Düsen werden alle festen `…line_width` des Prozessprofils in Prozent
   der Bezugsdüse umgerechnet (0,42 → 105 %, 0,45 → 112,5 %, 0,5 → 125 %). Das Prozessprofil muss für `--machine`
   freigegeben sein, sonst Exit 6.
4. **Schichthöhe.** Fenster je Kopf = 0,2 bis 0,7 × Durchmesser, geschnitten mit `min_/max_layer_height` seines
   Einzelprofils. Gemeinsames Fenster aller Köpfe, die wirklich drucken (libslic3r wird gefragt: Teile, gemalte
   Flächen, Stützen, Rollen). Gilt für `layer_height` und `initial_layer_print_height`. Außerhalb: Exit 6 mit
   Vorschlag; `"auto"` nimmt den nächsten Wert im Fenster. Kein Fenster (0,2 mit 0,8): Exit 6.

   | Düsen | Fenster mm |
   |---|---|
   | 0,4 + 0,6 | 0,12–0,28 |
   | 0,2 + 0,4 | 0,08–0,14 |
   | 0,4 + 0,8 | 0,16–0,28 |
   | 0,2 + 0,6 | 0,12–0,14 |
   | 0,4 + 0,6 + 0,8 | 0,16–0,28 |
   | 0,2 + 0,8 | keins |
5. **Turm.** Linienbreite für alle Köpfe: mindestens die größte benutzte Düse, höchstens das Doppelte der kleinsten,
   darin möglichst 1,25 × größte Düse: 0,4+0,6 → 0,75; 0,2+0,4 → 0,40; 0,4+0,8 → 0,80. Gibt es den Bereich nicht
   (0,2+0,6): Exit 6 mit dem Rat, den Turm abzuschalten. Die **Anfahrmenge bleibt** `prime_volume` des Prozessprofils
   (45 mm³): sie füllt den Schmelzraum, und der ist laut Profil bei allen Größen gleich (`nozzle_volume` 143 mm³).
   Daraus folgt die Linienlänge je Wechsel (0,4+0,6 bei 0,2 mm: 300 mm; 0,2+0,4 bei 0,14 mm: 804 mm). Ob 45 mm³ an
   einer 0,8-Düse reichen, ist ungetestet.
6. **Prüfung nach dem Slicen** (Exit 6, Zieldatei wird gelöscht): nur geplante Köpfe drucken; Schichthöhe je Kopf
   zwischen seinem Mindestwert und `max_layer_height`; häufigste Breite je Kopf und Rolle = Einstellwert für seine
   Düse ± 12 %; unbenutzte Köpfe ohne Heizbefehl über 0 °C und nach dem Startcode nicht angesprochen (`T<n>`,
   `M104/M109 … T<n>`, `EXTRUDER=<n>`, `INDEX=<n>`). Ende des Startcodes = erster Schichtwechsel (die Marke
   `MACHINE_START_GCODE_END` schreibt OrcaSlicer nur für wenige Bambu-Drucker, `GCode.cpp` 4429–4435).
7. **Ausgabe** auf stdout zusätzlich eine Zeile `Duesenplan: {…}` (Schichthöhe, Fenster, Köpfe mit Düse, Typ,
   Einzelprofil, Filamentprofil, Rollen, Turm-Linienbreite, Anfahrmenge und -länge, Hinweise).

Weiteres: `--koepfe` bleibt als Kurzform (gleiche Düsen) und stellt jetzt auch gemalte Mehrfarb-Flächen um
(`FacetsAnnotation::remap_states`; in pp1 Exit 6). Merktexte neu: `printpi-orca-duesen-v1`, `printpi-orca-je-duese-v1`.

## 3. Patches an OrcaSlicer (`orca/patches/`)

Eigener Code, AGPL-3.0, Herkunft im Patchkopf. Neue Datei `src/libslic3r/printpi.hpp` mit drei Schaltern, Vorgabe aus.
Gesetzt werden sie nur mit `--duesen`.

| Patch | Schalter | Wirkung | Umfang |
|---|---|---|---|
| 0001 | `printpi_fuellung_je_kopf` | `combine_infill`: höchstens bis `max_layer_height` des Kopfs, der diese Füllung druckt (0 = ¾ der Düse), nie mehr als seine Düse | 14 Zeilen in `PrintObject.cpp` |
| 0001 | `printpi_turm_linienbreite` | `WipeTower2::set_extruder`: diese Linienbreite statt 1,25 × Düse des letzten Platzes | 3 Zeilen in `WipeTower2.cpp` |
| 0002 | `printpi_fuellreste_fein` | `combine_infill`: Füllreste außerhalb der Bänder werden Vollfüllung (und gehen so an die feine Düse) – nur pp3 | 4 Zeilen in `PrintObject.cpp` |

Beleg, dass die Patches ohne Plan nichts ändern: alle pp1-Vergleiche weiter identisch (Abschnitt 5); dazu
Füllung zusammenfassen an der 0,6-Düse ohne Plan = amtliches Programm, Befehl für Befehl.

| Füllung zusammenfassen (`infill_combination`, Schicht 0,2 mm) | höchste Füllschicht |
|---|---|
| 0,6-Düse ohne Plan (= OrcaSlicer) | 0,60 mm |
| 0,6-Düse mit Plan (Grenze 0,42) | 0,40 mm |
| 0,4 + 0,6, Füllung am 0,6-Kopf | 0,40 mm |

`orca/skripte/bauen.sh` wendet die Patches genau einmal an (Vermerk `.printpi-patches` mit Prüfsumme im Quellbaum)
und bricht ab, wenn einer nicht passt.

## 4. Probefälle (Snapmaker U1)

Maschine `Snapmaker U1 (0.4 nozzle)`, Prozess `0.20 Standard @Snapmaker U1 (0.4 nozzle)`, Filament
`Generic PLA @U1 0.4 nozzle`, wo nichts anderes steht. Breiten und Höhen hat `orca/skripte/probe_duesen.py`
unabhängig vom Programm aus dem G-Code gelesen (häufigste Breite je Kopf und Rolle; Höhen ohne Brücken und Stützen).
Alle Fälle Exit 0, außer wo angegeben.

| Fall | Köpfe (Düse) | Schicht / erste mm | Außenwand / Innenwand / Füllung mm je Kopf | Turm-Linie mm | Schichten | Zeit s | unbenutzte Köpfe |
|---|---|---|---|---|---|---|---|
| 0,4 + 0,6, Turm an | T0 (0,4), T2 (0,6) | 0,2 / 0,25 | T0: 0,42 / 0,45 / 0,45; T2: 0,63 / 0,67 / 0,68 | 0,75 | 75 | 1570 | T1, T3 kalt, nicht angesprochen |
| 0,4 + 0,6, Turm aus | T0, T2 | 0,2 / 0,25 | wie oben | – | 75 | 1131 | T1, T3 |
| 0,2 + 0,4, `"auto"` | T0 (0,2), T1 (0,4) | 0,14 / 0,14 | T0: 0,21 / 0,22 / 0,23; T1: 0,42 / 0,45 / 0,45 | 0,40 | 107 | 6111 | T2, T3 |
| 0,2 + 0,4, 0,12 | T0, T1 | 0,12 / 0,12 | wie oben | 0,40 | 125 | 6750 | T2, T3 |
| 0,4 + 0,8 | T0 (0,4), T1 (0,8) | 0,2 / 0,25 | T0: 0,42 / 0,45 / 0,45; T1: 0,84 / 0,90 / 0,90 | 0,80 | 75 | 1600 | T2, T3 |
| vier verschiedene Köpfe, drei drucken | T1 (0,4), T2 (0,6), T3 (0,8) | 0,2 / 0,25 | T1: 0,42 / 0,45 / 0,45; T2: 0,63 / 0,67 / 0,68; T3: 0,84 / 0,90 / 0,90 | 0,80 | 75 | 3024 | T0 (0,2) |
| vier verschiedene Köpfe, alle vier drucken | – | – | **Exit 6**: kein gemeinsames Fenster (0,2: bis 0,14; 0,8: ab 0,16) | – | – | – | – |
| vier Köpfe im Plan, Modell nutzt zwei | T1 (0,4), T2 (0,6) | 0,2 / 0,25 | wie 0,4 + 0,6 | 0,75 | 75 | 1587 | T0, T3 |
| Lücken: Platz 0 (0,4) und 3 (0,6), Filament 1 → Platz 3 | T0, T3 | 0,2 / 0,25 | T0: 0,42 / 0,45 / 0,45; T3: 0,63 / 0,67 / 0,68 | 0,75 | 75 | 1586 | T1, T2 |
| einfarbig am 0,6-Kopf auf Platz 2 | T2 (0,6) | 0,2 / 0,25 | 0,63 / 0,67 / 0,68 | – | 100 | 884 | T0, T1, T3 |
| 0,2 + 0,6 ohne Turm, `"auto"` | T0 (0,2), T1 (0,6) | 0,14 / 0,14 | T0: 0,21 / 0,22 / 0,23; T1: 0,63 / 0,67 / 0,68 | – | 107 | 2644 | T2, T3 |
| 0,2 + 0,6 mit Turm | – | – | **Exit 6**: keine gemeinsame Turm-Linienbreite | – | – | – | – |
| Rollen: Außenwand fein, Innenwand + Füllung grob (ein Würfel) | T0, T2 | 0,2 / 0,25 | T0: Außenwand 0,42; T2: Innenwand 0,67, Füllung 0,68 | 0,75 | 100 | 1929 | T1, T3 |
| Stützen grob, Trennschicht fein (T-Stück) | T0, T2 | 0,2 / 0,25 | T0: Teil und Trennschicht 0,42; T2: nur Stützen 0,63 | 0,75 | 75 | 1361 | T1, T3 |
| Baumstützen grob | T0, T2 | 0,2 / 0,25 | T0: Teil und Trennschicht 0,42; T2: nur Stützen 0,63 | 0,75 | 75 | 1459 | T1, T3 |
| gemalte Deckfläche (Filament 2 → Platz 2, 0,6) | T0, T2 | 0,2 / 0,25 | T0: 0,42 / 0,45 / 0,45; T2: 0,63 / 0,67 | 0,75 | 75 | 1056 | T1, T3 |
| gemalte Deckfläche mit `--koepfe 3,1` | T0, T2 (beide 0,4) | 0,2 / 0,25 | 0,42 / 0,45 | 0,50 | 75 | 1025 | T1, T3 |
| Düsentyp High Flow am 0,6-Kopf | T0, T2 | 0,2 / 0,25 | wie 0,4 + 0,6 | 0,75 | 75 | 1586 | T1, T3 |

Dazu im Startcode des Herstellers (nicht von uns): drei Zeilen `SM_PRINT_EXTRUDER_PREHEAT EXTRUDER=1…3 TEMP=140` und
`M104 S0 T0…T3` für alle Köpfe, gleich ob benutzt. Danach bleiben unbenutzte Köpfe kalt.

Fehlerfälle (alle wie erwartet, nach jedem steht keine Zieldatei da):

| Fall | Exit | Meldung (gekürzt) |
|---|---|---|
| Plan ist kein JSON / unbekannter Schlüssel / `feinbereich` / Durchmesser 0,5 / unbekannter Düsentyp / `schichthoehe_je_duese` falsch | 2 | „Düsenplan ungültig: …“ |
| `--duesen` und `--koepfe` zusammen; `--machine` ist schon gemischt | 2 | |
| Platz 7; zwei Filamente auf einem Platz; 3 Einträge für 2 Filamente | 6 | „Düsenplan passt nicht: …“ |
| Schichthöhe 0,4 bei 0,4 + 0,6 | 6 | „… nicht im gemeinsamen Fenster 0.12–0.28 mm … Vorschlag: "schichthoehe": 0.28 oder "auto"“ |
| Prozess 0,20 bei 0,2 + 0,4 ohne `schichthoehe` | 6 | „… Fenster 0.08–0.14 mm … Vorschlag: "schichthoehe": 0.14 oder "auto"“ |
| `Snapmaker PLA @U1` an der 0,6-Düse | 6 | „… kein Profil derselben Sorte (filament_id OFlufQpZ) für diese Düse“ |
| Prozessprofil der 0,6-Düse zu `--machine` 0,4 | 6 | „… ist nicht für "Snapmaker U1 (0.4 nozzle)" freigegeben“ |
| Rollen fein/grob oder `schichthoehe_je_duese` bei gleichen Düsen | 6 | „… braucht Filamente an verschieden großen Düsen“ |
| Modell braucht Filament 3, angegeben sind 2 | 6 | |
| Plan am Drucker mit einem Kopf (Centauri Carbon) | 6 | „… hat nur einen Druckkopf“ |

## 5. Ohne Plan unverändert

- Alle Vergleiche aus `docs/ORCA_BERICHT.md` Abschnitt 5 laufen weiter mit und sind unverändert: 22 Fälle „identisch“
  (einfarbig alle neun Drucker, U1 mit 2 und 4 Köpfen, mittleres und großes Modell), die fünf bekannten Abweichungen
  wegen anderer Vorgabefarben bleiben wie sie waren. Pflichtfälle der pp1-Probe: alle in Ordnung.
- zwei Filamente ohne Angabe = `--koepfe 1,2` = Plan mit 4 × 0,4: Befehl für Befehl gleich.
- Füllung zusammenfassen an der 0,6-Düse ohne Plan = amtliches Programm: Befehl für Befehl gleich.

## 6. Vergleich 0,4 + 0,6 mit dem amtlichen Programm und dessen fertigem Profil

Zwei Würfel 15 mm, einer an T0 (0,4), einer an T2 (0,6), Turm fest bei x 170 / y 150.

**Das amtliche Programm lehnt sein eigenes fertiges Profil ab** (Lauf 51863618918): `bridge_line_width: Bridge line
width must not exceed nozzle diameter: 0.600000`, Exit 238. Grund am Quelltext: die Wertprüfung des amtlichen
Programms (`PrintConfig.cpp` 12649–12668) rechnet die Brückenbreite in Prozent gegen die **größte** Düse und vergleicht
mit der **kleinsten** – 100 % (Vorgabe) von 0,6 mm sind 0,6 mm und damit mehr als 0,4 mm. Mit der Vorgabe lässt sich
im amtlichen Kommandozeilenprogramm also kein Druck mit gemischten Düsen slicen. `printpi-slicer` ruft diese
Wertprüfung nicht auf (wie in pp1 festgehalten) und slict; die eigentliche Druckprüfung (`Print::validate`, je Rolle
mit der Düse des druckenden Kopfs) besteht das Profil. Für den Vergleich bekommen beide Programme
`bridge_line_width` = 0,4 mm:

| Lauf (51864943720) | Schichten | Zeit s | Filament mm (Platz 0 / 2) | Befehle im Startcode | Werkzeugbefehle | T0 (0,4): Außenwand / Innenwand / Füllung / Turm | T2 (0,6): ebenso |
|---|---|---|---|---|---|---|---|
| amtliches Programm, fertiges Profil 0.4+0.6 | 75 | 1126 | 1364,10 / 1542,94 | 41 | 78 | 0,42 / 0,45 / 0,42 / 0,75 | 0,63 / 0,67 / 0,63 / 0,75 |
| printpi-slicer, dasselbe Profil, ohne Plan | 75 | 1126 | 1364,10 / 1542,94 | 41 | 78 | 0,42 / 0,45 / 0,42 / 0,75 | 0,63 / 0,67 / 0,63 / 0,75 |
| printpi-slicer, Plan 0,4 + 0,6 aus den Einzelprofilen | 75 | 1570 | 1346,32 / 1528,09 | 104 | 79 | 0,42 / 0,45 / 0,45 / 0,75 | 0,63 / 0,67 / 0,68 / 0,75 |

Die ersten beiden Zeilen sind **Befehl für Befehl gleich**: mit demselben Profil liefert `printpi-slicer` auch bei
gemischten Düsen den G-Code des amtlichen Programms. Der Plan weicht ab, weil er andere Profile zugrunde legt:

| | fertiges Profil 0.4+0.6 | Plan aus den Einzelprofilen |
|---|---|---|
| Startcode | `PRINT_START TOOL_TEMP=…` (Grundprofil), 41 Befehle | U1-Startcode der Einzelprofile, 104 Befehle |
| Werkzeugwechsel-Code | keiner | `change_filament_gcode` der Einzelprofile (`M109 … T<n>`, `SM_PRINT_PREEXTRUDE_FILAMENT`) |
| Rückzug / beim Wechsel | 0,8 / 2 mm | 1,5 (0,4) und 1,4 (0,6) / 10 mm |
| Z-Hub | Normal Lift | Auto Lift |
| `max_layer_height` 0,6-Kopf | 0,48 | 0,42 |
| Innenwand / Füllung | 112 % / 105 % | 112,5 % / 112,5 % (aus 0,45 mm des 0,4-Prozesses) |
| Turm-Linienbreite | 0,75 (letzter Platz ist 0,6) | 0,75 (gewählt) |
| geschätzte Zeit | 1125 s | 1570 s |

Die längere Zeit des Plans kommt aus dem Wechsel-Code und den Werten der Einzelprofile (Rückzug 10 mm, Wartezeiten);
welcher der beiden Wege am Gerät richtig ist, entscheidet dieser Vergleich nicht. Für den Plan spricht, dass er genau
die Werte nimmt, die der Hersteller je Düsengröße ausliefert.

## 7. Speicher

Großes Modell (Pilz, 1,92 Mio. Dreiecke, 96 MB STL, Baumstützen, 250 Schichten, 32 MB G-Code), U1, Lauf 51863618918
(Lauf 51864943720 bestätigt: 761/768, 767, 705, 683, 733/746 MB).
Neu: `--speicher` meldet den Arbeitsspeicher je Arbeitsschritt, `--threads N` begrenzt die Rechenfäden.

| Lauf | Spitze MB | Zeit s | vor dem Slicen | nach dem Slicen | nach Freigabe | nach dem G-Code | G-Code gleich |
|---|---|---|---|---|---|---|---|
| wie ausgeliefert (alle Kerne, Freigabe nach dem Slicen) | 764 / 758 | 10,4 / 10,2 | 85 | 420 / 426 | 338 / 346 | 696 / 711 | ja |
| ohne Freigabe (wie pp1) | 763 | 10,2 | 85 | 426 | 426 | 717 | ja |
| `--threads 2` | 709 | 15,1 | 85 | 329 | 309 | 662 | ja |
| `--threads 1` | 683 | 25,5 | 85 | 278 | 257 | 616 | ja |
| Arenen der C-Bibliothek auf 1 / 2 begrenzt | 730 / 734 | 15,8 / 11,7 | 85 | 324 / 339 | 306 / 319 | 662 / 675 | ja |

Zum Vergleich pp1 (gleiche Messung über `/usr/bin/time`): 756–784 MB; amtliches Programm 813–841 MB. In der pp1-Probe
dieses Laufs: U1 766 MB, Centauri Carbon 794 MB.

Was die Messung zeigt:

- **Das Ziel 600 MB ist nicht erreicht**, auch nicht mit einem Faden (683 MB bei 2,5-facher Rechenzeit).
- Bis zum Ende des Slicens braucht der Prozess rund 420 MB (Modell laden: kurz rund 400 MB). **Die Spitze entsteht
  erst beim G-Code-Schreiben**: der Bedarf wächst dort um rund 350 MB. Lokal (x86) Schicht für Schicht verfolgt:
  stetiger Anstieg von 330 auf 630 MB und einzelne Sprünge (466 → 559 → 746 MB), wie sie eine Liste macht, die
  beim Wachsen umkopiert wird. Das ist die Bewegungsliste des G-Code-Prozessors (`GCodeProcessorResult::moves`, ein
  Eintrag je Bewegung). libslic3r füllt sie immer; Zeitschätzung, Naht-Erkennung und Schichtzeiten greifen darauf zu
  (`GCodeProcessor.cpp` 648–667, 2008–2045, 5552, 5801–5836). Sie wegzulassen wäre kein kleiner, sicherer Patch.
- Ohne Änderung am Ergebnis bleibt: weniger Fäden (−7 % bei 2, −10 % bei 1), Arenen begrenzen (−4 %, kostet Zeit,
  nicht eingeschaltet). Die Freigabe nach dem Slicen (`malloc_trim`) gibt rund 80 MB zurück, senkt die Spitze auf
  dem Läufer aber nicht messbar (lokal x86: 752 statt 765–770 MB); sie bleibt drin, weil sie nichts kostet.
- `--threads` begrenzt über die Kern-Zuordnung des Prozesses. Eine Grenze über `tbb::global_control` ließ das
  Programm hängen (lokal: 1 bis 3 Fäden liefen nie los).
- Mit „Schichthöhe je Düse: auto“ slict das Programm zwei- bis dreimal nacheinander; der Speicher eines Durchgangs
  wird vor dem nächsten freigegeben, die Rechenzeit vervielfacht sich.

Offen wäre ein Patch am G-Code-Prozessor (Bewegungsliste nicht oder in Blöcken halten); geschätzt 300 MB weniger,
aber mit Eingriff in die Zeitschätzung – das braucht einen eigenen Auftrag und den Nachweis identischen G-Codes.

## 8. pp3: eigene Schichthöhe je Düse

### Vergleich der zwei Wege (am Quelltext)

(a) **CadenceSlicer** <https://github.com/HMITCHR/CadenceSlicer>, Stand Commit `6a5c4a9` (09.11.2026), AGPL-3.0,
Änderungen von HMR3D (`NOTICE.md`), Abkömmling von OrcaSlicer **2.5.0**. Zwei Verfahren (`mixed_nozzle_slicing_mode`):
„Feature Split“ – die feine Düse druckt Wände und Deckflächen, die grobe die dünne Füllung in Bändern über N Schichten,
aufgesetzt auf Orcas `combine_infill` (`PrintObject.cpp` 6123–6632) – und „Body Split“ – ganze Teile oder Bereiche je
Düse mit eigenem Schichtraster (`RegionalGrids.cpp`, 1003 Zeilen).
(b) **AdaptiveLayerMerge** aus Bambu Studio `v02.09.02.65`, AGPL-3.0 (Bambu Lab): das Objekt wird im Raster der
kleinsten Düse geschnitten, die größere Düse druckt je Band die Kontur der obersten Schicht mit Bandhöhe; die Datei
selbst (365 + 159 Zeilen) enthält nur Hilfsfunktionen, die Logik liegt in `PrintObject.cpp`
(`compute_adaptive_merge_groups` rund 720 Zeilen, `combine_adaptive_infill` rund 690), `PrintObjectSlice.cpp`,
`Layer.cpp`, `GCode.cpp`, `ToolOrdering.cpp`, Stützen (`SupportMergePlan`), Bambu-Turm.

| Kriterium | (a) Cadence Feature Split | (a) Cadence Body Split | (b) Bambu AdaptiveLayerMerge |
|---|---|---|---|
| Größe gegen Orca v2.5.4 | Kern klein (sitzt in `combine_infill`); ganz Cadence: 90 Dateien, +25 693 / −1 187 Zeilen in libslic3r gegen Orca 2.5.0 | mehrere tausend Zeilen | geschätzt 3 500–4 500 Zeilen und der Mehrdurchmesser-Unterbau, den Orca nicht hat (0 Treffer für `AdaptiveLayerMerge`, `multi_nozzle_diameter_mode` in v2.5.4) |
| Pflege | gering | hoch | sehr hoch (fast alle Stufen) |
| Schichtgrenzen | Bandoberkante = feine Schichtebene, Außenhaut ganz fein | grobe Stufen an Schrägen (aus dem Schnitt auf der Mittelebene; vermutet) | Unterfüllung an schrumpfenden Formen im Quelltext ausdrücklich hingenommen |
| Wechsel | höchstens ein Paar je Band | je Band | je Band |
| Stützen | laufen unverändert (fein) | eigener Code | eigener Code |
| Turm | Cadence verlangt den Bambu-artigen Turm (Typ 1); Orcas `WipeTower2` dort „currently unreachable“ | Typ 1 | Bambu-Turm |
| Zeitgewinn | Angaben des Autors (0,2/0,8, N = 7), nicht nachgeprüft; am U1 „Enabled, not print-tested“ | | |

Entscheidung: **(a) Feature Split, und davon nur der Kern.** Body Split und (b) sind als kleiner Patch nicht
vertretbar. Es wurde **kein Code übernommen**: Orca hat die Bausteine schon (`infill_combination`,
`sparse_infill_filament_id`); nötig waren Patch 0001 (Grenze nach dem druckenden Kopf) und Patch 0002 (Reste an die
feine Düse, 4 Zeilen). Nicht übernommen aus Cadence: Ausrichtung der Bänder an der ersten Füllschicht, Schutz der
Decke über einem Band, Abwägung je Band.

### Was gebaut ist

`"schichthoehe_je_duese": true` im Plan: die dünne Füllung geht an das Filament der gröbsten Düse (wenn `rollen`
nichts anderes sagt), `infill_combination` an; die grobe Düse druckt die Füllung nur jede N-te Schicht mit N-facher
Höhe, N = größte Zahl mit N × Schichthöhe ≤ `max_layer_height` der groben Düse. `"auto"`: das Programm slict die
einfache Fassung (Plan ohne Bänder) und die Fassung mit Bändern, vergleicht die geschätzte Druckzeit und nimmt die
Bänder nur, wenn sie schneller sind; sonst sagt es „lohnt sich zeitlich nicht“ und liefert die einfache Fassung.
Ausgabe: `Schichthoehe je Duese: {"gewaehlt": …, "zeit_einfach": …, "zeit_baender": …, "wechsel_…": …, "grund": …}`.

### Messwerte (Schätzung des Slicers, kein Druck)

0,4 + 0,6, Schicht 0,2 mm (N = 2, Bänder 0,4 mm):

| Modell | Füllung | nur 0,4-Düse | Füllung grob, gleiche Höhe: Zeit / Wechsel | Bänder: Zeit / Wechsel | Bänder gegen eine Düse | `"auto"` wählt |
|---|---|---|---|---|---|---|
| Würfel 20 mm | 15 % | 905 s | 1797 s / 92 | 2092 s / 92 | +131 % | einfach |
| Pilz (mittel) | 15 % | 3999 s | 6740 s / 242 | 7046 s / 240 | +76 % | einfach |
| Pilz (mittel) | 40 % | 5748 s | 8231 s / 242 | 8220 s / 240 | +43 % | einfach |

0,4 + 0,8, Schicht 0,16 mm (N = 3, Bänder 0,48 mm), Pilz, Füllung 40 %:

| Lauf | Zeit | Wechsel |
|---|---|---|
| nur 0,4-Düse | 6481 s | 0 |
| Füllung grob, gleiche Höhe | 9442 s | 302 |
| Bänder 0,48 mm | 8632 s | 202 |
| Bänder, 0,8-Düse als High Flow | 8632 s | 202 |

Befund:

- Die Füllung der groben Düse ist wie geplant 0,4 bzw. 0,48 mm hoch; mit Turm slict es ebenfalls (Fall `je_turm`).
- **Bei N = 2 sparen Bänder keinen Wechsel**: ohne Bänder ordnet OrcaSlicer die Köpfe je Schicht abwechselnd (ein
  Wechsel je Schicht), mit Bändern sind es zwei Wechsel je zwei Schichten. Erst ab N = 3 werden es weniger (202
  statt 302).
- **Gegen eine Düse verliert jede Zweidüsen-Fassung in diesen Fällen deutlich.** Ein Wechsel kostet in der Schätzung
  rund 10 s, und die grobe Düse füllt nicht schneller: die Filamentprofile des U1 begrenzen den Durchfluss für alle
  Düsengrößen und beide Düsentypen gleich (`filament_max_volumetric_speed` 12 mm³/s bei `Generic PLA @U1`), die
  0,4-Düse erreicht diese Grenze bei der Füllung schon selbst.
- Gewinn wäre erst zu erwarten, wenn ein Filamentprofil der groben Düse deutlich mehr Durchfluss erlaubt und das Teil
  groß und füllungsreich ist. Solch ein Fall ist hier nicht belegt.

## 9. Grenzen und Offenes

- **An keinem Drucker getestet.** Insbesondere ungetestet: Turmlinien 0,75/0,8 mm aus der 0,4-Düse (188–200 % der
  Düse), 0,40 mm aus der 0,2-Düse, Anfahrmenge 45 mm³ an großen Düsen, der Werkzeugwechsel-Code des U1 zwischen
  verschieden großen Düsen, Füllbänder.
- Geprobt ist nur der Snapmaker U1. Das Zusammensetzen ist allgemein geschrieben (jeder Drucker mit mehreren Köpfen
  und Einzelprofilen je Düsengröße), für andere Hersteller aber nicht belegt.
- Jeder Kopf druckt genau ein Filament; zwei Filamente an einem Kopf gibt es nicht.
- `rollen` gelten für alle Objekte; gemalte Flächen gehen vor (OrcaSlicer setzt dort alle Rollen auf das gemalte Filament).
  Deckflächen und Vollfüllung haben keine eigene Rolle im Plan und bleiben beim Filament des Teils.
- Die Breitenprüfung nach dem Slicen nimmt die häufigste Breite je Kopf und Rolle. Ein Teil, das überwiegend aus
  dünnen Wänden besteht (Arachne druckt sie schmaler), kann dadurch mit Exit 6 abgelehnt werden.
- Mit `"schichthoehe_je_duese"` zählt das Fenster der groben Düse immer mit, auch wenn am Ende die einfache Fassung
  geliefert wird. Die Wirkung von Patch 0002 (Reste an die feine Düse) ist nicht einzeln gemessen.
- Die Resonanz-Vermeidung bleibt wie im `--machine`-Profil (Hinweis im Protokoll).
- Düsentyp `High Flow`: belegt ist, dass der Endcode des U1 den Typ je Platz meldet (`filament_volume_type`); an den
  geprobten Filamentprofilen ändert er weder Zeit noch Breiten.
- Speicherziel 600 MB verfehlt (Abschnitt 7).
- Wertebereiche der Profile prüft das Programm weiter nicht (wie pp1).

## 10. Läufe

| Lauf | Commit | Ergebnis |
|---|---|---|
| 51853133486 | `15ea2e7` | nur Versionsnummer; Abhängigkeiten neu gebaut (25 min: der Cache aus PR #15 ist von PR #17 aus nicht sichtbar) |
| 51854663689 | `a8e5201` | Düsenplan und Patch 0001 übersetzen; pp1-Probe grün (ohne Plan identisch) |
| 51856304500 | `4e8e1be` | pp3 und Patch 0002 übersetzen; Düsenplan-Probe rot ohne Ausgabe (der Schritt brach vor dem Ausgeben ab) |
| 51858283214 | | alle Fälle slicen wie erwartet; Probe rot: das Ende des Startcodes wurde nicht erkannt (Marke gibt es bei Nicht-Bambu-Druckern nicht) – damit war auch die Prüfung „nach dem Startcode nicht angesprochen“ im Programm wirkungslos |
| 51859668366 | | behoben (erster Schichtwechsel); alle Pflichtfälle in Ordnung |
| 51863618918 | `b7b072e` | dazu Speichermessung; alle Pflichtfälle in Ordnung |
| 51864943720 | `47331ab` | Endstand: Düsentyp im Endcode geprüft (`standard,standard,high_flow`), Vergleich mit dem fertigen Profil bei fester Brückenbreite; alle Pflichtfälle beider Proben in Ordnung |

Größe (Lauf 51863618918): Programm 51 966 064 Byte (pp1: 51 832 560), Paket 14 465 936 Byte.
