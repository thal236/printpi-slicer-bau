# Orca-Variante pp5: alle Hersteller, Probe je Modell und Düse, Einstellungsbericht – Bericht

Stand: 26.12.2026, Zweig `claude/orca-pp5`, PR #20 (gegen `main`, aufbauend auf `claude/orca-pp4`, PR #19). Version
`v2.5.4-pp5`. **Nichts davon ist an einem Drucker getestet.** Alle Aussagen stützen sich auf den Quelltext von
OrcaSlicer v2.5.4 (Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c`) oder auf die genannten Actions-Läufe des
Workflows `orca` (<https://github.com/thal236/printpi-slicer-bau/actions/workflows/orca.yml>). „identisch“ heißt:
derselbe G-Code wie das amtliche OrcaSlicer v2.5.4 (AppImage aarch64), Befehl für Befehl. Zahlen ohne andere Angabe:
Lauf **52020707532**; der ganze Probe-Bericht steht dort im Protokoll des Schritts „Probe pp5 (alle Drucker gegen die
Referenz)“ (ab der Zeile `===== ergebnis/pp5/pp5.md =====`) und in der Laufzusammenfassung.

## Kurzfassung

| Teil | Ergebnis | Beleg |
|---|---|---|
| 1 Hersteller | Voron, Anycubic, Flashforge kommen ins Paket; Creality, Qidi, Sovol, Snapmaker, Elegoo, Prusa waren schon ganz drin (je Ordner alle Drucker). Zusammen **565 Druckerprofile** (je Modell und mitgelieferter Düse) in 9 Herstellerordnern, darunter die ganze verlangte Creality-Reihe (K1, K1C, K1 Max, K1 SE, K2, K2 Pro, K2 Plus, Hi, Ender-3 V3, V3 KE). Paket 14 654 632 statt 14 502 320 Byte (tar.xz) | Abschnitt 1 |
| 2 Probe | je Druckerprofil einfarbig und mit Stützen, an den 193 Profilen mit Materialwechsler oder mehreren Köpfen zweifarbig: **1 156 von 1 323 Vergleichen identisch**, 62 nur in der letzten Stelle gerundeter Zahlen verschieden. Jede andere Abweichung hat eine nachgewiesene Ursache (Abschnitt 2.3); alle, bei denen das amtliche Programm ablehnt, sind mit einer Gegenprobe identisch, bis auf 3 + 3 Fälle ohne Gegenprobe. Vier Abweichungen lagen am Programm und sind behoben (Turm-Prüfung, Vorgabefarbe, Ausrichtung auf i3-Druckern, nicht gemeldete ungültige Profilwerte) | Abschnitt 2 |
| 3 Bericht | `--bericht datei.json`: was aus Profilen, Projektwerten und Modell **angewandt, umgerechnet oder verworfen** wurde, mit festem Grund; Aufbau wie in der Bambu-Fassung (pp7/pp8), soweit es passt. `--projekt-aus-3mf` geprüft: Farben, Spülmengen, Faktor und Turm der 3MF werden jetzt auf Filamente und Köpfe des Laufs umgerechnet statt mit Exit 2 abzubrechen | Abschnitt 3: 13 Fälle |
| 4 Merktexte | `printpi-orca-bericht-v1`, `printpi-orca-hersteller-v1` (dazu `--version` mit Zeile `Hersteller:`) | Abschnitt 4 |
| Ohne neue Schalter unverändert? | pp1-, pp2/pp3- und pp4-Probe weiter in Ordnung. Absichtlich geändert: Vorgabefarbe (dadurch jetzt auch die pp1-Mehrfarb-Vergleiche ohne Farbangabe identisch), Ausrichtung länglicher Teile auf i3-Druckern, Turm-Prüfung nur noch bei gesetzter Position | Abschnitt 5 |

## 1. Hersteller und Paketgröße

`orca/hersteller.txt` nennt jetzt 10 Ordner: `OrcaFilamentLibrary` (Filamente, auf die die Hersteller verweisen),
`Snapmaker`, `Elegoo`, `Prusa`, `Qidi`, `Sovol`, `Creality` (wie bisher) und neu `Voron`, `Anycubic`, `Flashforge`.
Ein Ordner bringt immer alle Drucker mit, die OrcaSlicer v2.5.4 für den Hersteller kennt; ausgewählt wird nichts.
Gezählt sind Druckerprofile mit `"instantiation": "true"` in `<Hersteller>.json` (das sind die, die man in OrcaSlicer
auswählen kann; je Modell eines je Düsengröße):

| Hersteller | Modelle | Druckerprofile | davon mit Materialwechsler / mehreren Köpfen (Regel in 2.1) |
|---|---|---|---|
| Creality | 57 | 120 | 44 / 0 |
| Snapmaker | 19 | 77 | 0 / 45 |
| Elegoo | 18 | 73 | 14 / 1 |
| Prusa | 20 | 72 | 10 / 8 |
| Voron | 8 | 64 | 0 / 0 |
| Flashforge | 13 | 47 | 19 / 10 |
| Qidi | 13 | 43 | 24 / 0 |
| Anycubic | 22 | 36 | 17 / 0 |
| Sovol | 13 | 33 | 0 / 1 |
| zusammen | 183 | 565 | 128 / 65 |

Creality Sermoon D3 Pro schreibt `nozzle_diameter` als eine Zeichenkette (`"0.4,0.4"`); OrcaSlicer liest daraus zwei
Köpfe, die Zählung hier führt das Profil unter „Materialwechsler“ (zweifarbig geprobt ist es so oder so).

Die verlangte Creality-Reihe ist vollständig da: K1 (0,4/0,6/0,8), K1C (0,4/0,6/0,8), K1 Max (0,4/0,6/0,8), K1 SE
(0,4/0,6/0,8), dazu je eine CFS-C-Fassung von K1, K1C, K1 Max, K1 SE (0,4), K2, K2 Pro, K2 Plus, Hi (je
0,2/0,4/0,6/0,8), K2 SE (0,4), Ender-3 V3 (0,4/0,6/0,8), Ender-3 V3 KE (0,2/0,4/0,6/0,8), Ender-3 V3 Plus, V3 SE.
Die vollständige Liste mit Düsen und Ergebnis steht in Abschnitt 8.

Größe (Lauf 52020707532 gegen Lauf 52001642433 mit dem Paket von pp4):

| Teil | pp4 (7 Ordner) | pp5 (10 Ordner) |
|---|---|---|
| Programm ohne Symbole | 52 066 224 Byte | 52 164 328 Byte |
| Profile im Paket (nur JSON) | 32 MB | 39 MB |
| – Voron / Anycubic / Flashforge | – | 0,5 / 2,9 / 3,4 MB |
| Paket entpackt | 82 MB | 89 MB |
| **Paket (tar.xz)** | **14 502 320 Byte** | **14 654 632 Byte** |

Die Profile sind JSON-Text und packen sich gut: sieben Megabyte mehr Profile kosten im Paket rund 150 kB.
Alle Hersteller, die OrcaSlicer mitbringt (94 MB Profile), wären entpackt rund 55 MB mehr; das ist nicht Teil des
Auftrags und nicht gemessen.

## 2. Probe je Drucker und Düse gegen das amtliche OrcaSlicer

### 2.1 Aufbau (`orca/skripte/probe_pp5.py`, Schritt „Probe pp5“ in `orca.yml`)

- **Welche Profile:** jedes Druckerprofil der neun Hersteller (Abschnitt 1), also je Modell und je mitgelieferter
  Düsengröße. Prozess und Filament: die Vorgabe des Druckerprofils (`default_print_profile`,
  `default_filament_profile`). Bei 23 Druckerprofilen nennt OrcaSlicer v2.5.4 eine Vorgabe, die es nicht gibt (z. B.
  Creality K1C 0,4/0,6/0,8, K1 SE 0,4, K2 0,2, K2 Pro 0,2, Ender-3 V3, Qidi Q2/Q2C 0,2/0,6/0,8, Prusa MK3S 0,25/0,8,
  Voron Trident 350 0,5, Anycubic Kobra X, Predator, 4Max Pro, Sovol SV07); dann nimmt die Probe ein passendes Profil
  (`compatible_printers` nennt den Drucker, bevorzugt „0.20 … Standard“ bzw. PLA) und vermerkt das als Hinweis.
- **Fälle je Profil:**
  - *einfarbig*: Würfel 20 mm (STL). printpi-slicer zweimal – mit Profilnamen (prüft den eigenen Profil-Lader) und mit
    flach aufgelösten Profilen –, das amtliche Programm mit denselben flachen Profilen.
  - *Stützen*: T-Stück (STL, Säule 10 × 10 × 12 mm, darauf eine Platte 40 × 10 × 3 mm, die beidseits 15 mm
    übersteht), Prozessprofil mit `enable_support` = 1, Stützart wie im Profil (normal oder Baum).
  - *zweifarbig*, nur an Geräten mit Materialwechsler oder mehreren Köpfen: zwei Würfel 15 mm in Bettmitte, Filament 1
    und 2 (Kopien desselben Filamentprofils mit eigenem Namen, sonst schaltet das amtliche Programm den Turm ab), Turm
    fest vorn links (25 % der Breite, 10 % der Tiefe vom Bettrand). printpi-slicer bekommt die 3MF mit
    Plattenblock, das amtliche Programm dieselbe Geometrie ohne (beide behalten so die Lage, wie in pp1).
  - **Regel „Materialwechsler oder mehrere Köpfe“:** mehr als ein Eintrag in `nozzle_diameter` (Köpfe), oder der
    Wechsel-G-Code des Profils (`change_filament_gcode`) spricht einen Wechsler an (`next_extruder`, `FLUSH_START`,
    `TOOL_CHANGE`, `CHANGE_FILAMENT_GCODE`, `z_after_toolchange`, `change filament start`, `Change Tool`), oder der
    Name nennt einen (`MMU`, `CFS`, `AD5X`, `Guider4`). Ein reines `M600`/`PAUSE` (Wechsel von Hand) zählt nicht.
    Ergebnis: 128 Profile mit Wechsler vor einer Düse (CFS, MMU3, Qidi Box, ACE, IFS, Canvas …), 65 mit mehreren
    Köpfen (Snapmaker J1/Artisan/A250/A350 Dual/U1, Prusa XL 5T, CORE One INDX, Flashforge Creator 5 und Adventurer 3,
    Elegoo Neptune 2D, Sovol SV02).
- **Vergleich** Befehl für Befehl wie in pp1: alle Befehlszeilen ohne Kommentare, mit GNU `diff` gezählt. Urteile:
  *identisch* (keine Zeile verschieden), *gleichwertig* (Schichten, Filament ±0,5 %, Zeit ±1 %, Temperaturen,
  Start-/Endcode, Werkzeuge, Turm, Stützen gleich), *abweichend*, *Referenz lehnt ab*, *beide scheitern*,
  *printpi scheitert*. Bei *gleichwertig* prüft die Probe zusätzlich, ob nur Zahlen um höchstens 0,001 (Vorschub
  ±1 mm/min) auseinanderliegen („nur Rundung“), bei *abweichend*, ob nur der Startcode verschieden ist.
- **Gegenproben**, wenn das amtliche Programm ablehnt: Wertebereich (`… not in range [a, b]`, auch `nil`) → beide
  noch einmal mit dem nächsten erlaubten Wert; Exit −17 (Prozess passt laut `compatible_printers_condition` nicht)
  → beide ohne diese Bedingung; Exit −64 beim Würfel (Kollision nach eigenem Anordnen) → das amtliche Programm mit
  dem Würfel an der Stelle, an die printpi-slicer ihn legt; zweifarbig verschieden und die Referenz nennt andere
  Farben → printpi-slicer mit diesen Farben. Das Urteil des Originalfalls bleibt stehen; die Gegenprobe steht daneben.
- **Pflichtfälle** (sonst Exit 1): printpi-slicer slict jeden Fall, den die Referenz slict; G-Code mit Profilnamen =
  mit flachen Profilen, außer der Unterschied ist erklärt (2.3, Fall U). Abweichungen von der Referenz allein sind
  kein Pflichtfall; sie stehen alle im Bericht.
- Vier Probeläufe parallel, je Lauf des amtlichen Programms ein eigener Datenordner (`--datadir`). Dauer auf dem
  GitHub-Läufer (arm64, 4 Kerne): 3 min für 565 Profile.

### 2.2 Ergebnis (Lauf 52020707532)

| Fall | geprobt | identisch | gleichwertig, nur Rundung (R) | abweichend | Referenz lehnt ab | davon Gegenprobe identisch | beide scheitern | printpi scheitert allein |
|---|---|---|---|---|---|---|---|---|
| einfarbig (Würfel) | 565 | **507** | 23 | 3 (Z) | 29 (K 12, P 8, N 4, A 4, B 1) | 28 | 3 (G) | 0 |
| Stützen (T-Stück) | 565 | **478** | 39 | 3 (Z) | 27 (K 12, P 8, N 3, A 3, B 1) | 23 | 18 (T 15, G 3) | 0 |
| zweifarbig | 193 | **171** | 0 | 3 (Z) | 17 (K 12, N 4, B 1) | 16 | 2 (W) | 0 |
| zusammen | 1 323 | **1 156** | 62 | 9 | 73 | 67 | 23 | 0 |

Profilnamen = flach (der eigene Profil-Lader gegen die vorab aufgelösten Profile): bei 529 von 562 Profilen mit
G-Code gleich (3 davon bis auf den Startcode, Z), bei 33 verschieden und erklärt (U); bei 3 Profilen liefern beide
keinen G-Code (G). Pflichtfälle: alle in Ordnung.

Auf arm64 (CI) und x86 (lokal, AppImage v2.5.4 für x86_64) kamen dieselben Zahlen heraus, Fall für Fall dieselben
Urteile.

Zweifarbig sind 193 Profile geprobt (128 mit Wechsler vor einer Düse, 65 mit mehreren Köpfen).

### 2.3 Abweichungen und ihre Ursachen

Jede Abweichung ist einer der folgenden Ursachen zugeordnet (Kennbuchstabe wie in der Tabelle in Abschnitt 8).
Die Gegenproben laufen automatisch; die Erklärungen stammen aus dem Quelltext und aus lokal nachgestellten Fällen
(x86, AppImage v2.5.4 für x86_64), die wie angegeben gekennzeichnet sind.

| | Ursache | Profile | betroffen | Beleg / Gegenprobe |
|---|---|---|---|---|
| R | **Rundung in der letzten Stelle.** Einzelne Koordinaten weichen um 0,001 mm ab, Vorschübe um 1 mm/min; Zahl der Zeilen, Schichten, Filament, Zeit gleich. Die Abweichung liegt in Füll- und Stützlinien, nicht an der Lage des Teils (lokal geprüft: dieselbe Abweichung, wenn auch ein einzelnes Teil über libnest2d angeordnet wird wie im amtlichen CLI). Ursache sind Gleitkomma-Unterschiede zwischen den beiden Bauten (anderer Compiler/Bibliotheksstand), die einen Wert über eine Rundungsgrenze schieben. Auf arm64 (CI) und x86 (lokal) dieselben Profile | Snapmaker A250/A350 (Einzel- und Dual-Fassungen mit QS/B-Kit), Qidi Q1 Pro, X-Max 4, Anycubic Kobra 3 Max | einfarbig 23, Stützen 39 | Probe weist „nur Rundung“ je Fall nach |
| Z | **Zufallszahl im Startcode.** Das Druckerprofil legt die Anfahrlinie mit `random(-160,-152)` fest; jeder Lauf ergibt eine andere Y-Lage. Außerhalb des Startcodes ist der G-Code gleich (ohne die Restzeit-Zeilen `M73`, die aus der Länge der Anfahrlinie folgen) | Flashforge Guider 3 Ultra (0,4/0,6/0,8) | 9 | Probe weist „nur im Startcode“ nach; auch Profilnamen ≠ flach nur deshalb |
| K | **Wertebereich `retraction_distances_when_cut`.** Das amtliche CLI prüft den Bereich 10–18 und lehnt die mitgelieferten Profile ab (Exit −18), printpi-slicer prüft ihn nicht (wie pp1, K2) | Creality K2 0,4, SPARKX i7, Sermoon M300 0,4 (Wert 28/30); Anycubic Kobra 3 V2, Kobra S1 Max 0,4, Kobra X (Wert 0) | 36 | mit dem Grenzwert 18 bzw. 10: identisch |
| N | **Wert `nil` für `filament_flush_temp`.** Das amtliche CLI hält „nicht gesetzt“ für außerhalb 0–1500 (Exit −18) | Anycubic Kobra S1 Max 0,25/0,6/0,8, Kobra 3 Max V2 0,25 | 11 | mit 0: identisch |
| P | **Vorgabe-Prozess passt nicht zum eigenen Drucker.** Das Druckerprofil nennt als Vorgabe einen Prozess, dessen `compatible_printers_condition` (`printer_notes!~/.*HF_NOZZLE.*/`, CORE-One-Modellkennung) genau diesen Drucker ausschließt. Das amtliche CLI bricht ab (Exit −17, `CLI_PROCESS_NOT_COMPATIBLE`), printpi-slicer wertet die Bedingung nicht aus | Prusa CORE One HF 0,4, CORE One L 0,5/0,6/0,8, CORE One L HF 0,4/0,5/0,6/0,8 | 16 | ohne die Bedingung: identisch |
| A | **Das amtliche CLI ordnet den Würfel in den Sperrrahmen und lehnt das dann ab.** Das Profil sperrt einen 2 mm breiten Rand (`bed_exclude_area` als ein Polygon aus Außen- und Innenrand). Das CLI ordnet die STL selbst an, meldet danach „too close to exclusion area“ (Exit −64). printpi-slicer legt den Würfel in die Bettmitte | Anycubic Kobra 3 (0,2/0,4/0,6/0,8) | 7 | Würfel: das amtliche Programm mit derselben Lage (3MF ohne Platte) ist identisch. Stützen: keine Gegenprobe (ein vorab gedrehtes T-Stück ergibt andere Nahtpunkte, lokal ausprobiert); an der 0,8-Düse scheitert printpi-slicer dort ohnehin an T |
| B | **Das amtliche CLI lehnt sein eigenes Profil ab** (`bridge_line_width` größer als die 0,4-Düse; aus pp2 bekannt) | Snapmaker U1 (0.4+0.6 nozzle) | 3 | keine Gegenprobe; printpi-slicer slict (pp2) |
| T | **Baumstützen an groben Düsen**: „Organic support tree tip diameter must not be smaller than support material extrusion width“ – beide Programme lehnen gleich ab (Wertprüfung von libslic3r) | 0,8-Düsen von Snapmaker U1, Qidi (10), Flashforge Creator 5/5 Pro, Anycubic Kobra 3/S1 Max | 15 | gleiches Ergebnis in beiden |
| G | **Relative Extrusion ohne `G92 E0` im Schichtwechsel-Code** – beide lehnen ab (Exit −51 bzw. 6) | Anycubic Kobra Max, Kobra Plus, Vyper | 6 | gleiches Ergebnis |
| W | **Turm nur mit relativer Extrusion** – beide lehnen zweifarbig ab | Flashforge Adventurer 3 Series 0,4/0,6 | 2 | gleiches Ergebnis |
| U | **Profilnamen ≠ flach** (nur printpi-slicer): Herstellerprofile tragen Werte, die libslic3r nicht annimmt (`"initial_layer_speed": "35%"`, `"support_object_xy_distance": "60%"` in reinen Zahlenfeldern, u. a.). Über Profilnamen bleibt der Wert des Elternprofils – wie OrcaSlicer seine Systemprofile selbst lädt (`PresetBundle::load_vendor_configs_from_json`) –, die flach aufgelöste Datei der Probe trägt den ungültigen Wert weiter und bekommt die Vorgabe. Die Probe gilt als erklärt, wenn sich nur Einstellungen unterscheiden, die der Bericht unter `profil_werte_verworfen` nennt | Sovol SV01/SV01 Pro/SV02/SV05/SV06/SV06 Plus/SV07 Plus, Creality CR-10 V2/V3, Ender-3/Pro/S1/S1 Plus/S1 Pro, Ender-5/Plus/S1/5S, Ender-6, Anycubic 4Max Pro 2, Chiron, Kobra 2, i3 Mega S | 33 | Einstellung je Profil in der Tabelle des Laufs |

Welche Fassung „richtig“ ist, ist bei U eine Frage an den Hersteller: der G-Code mit Profilnamen entspricht dem, was
die OrcaSlicer-Oberfläche mit diesem Systemprofil erzeugt; der Vergleich mit dem amtlichen CLI ist über die flachen
Profile geführt und dort identisch.

### 2.4 Was die Probe am Programm aufgedeckt hat (behoben)

| Befund (erster Lauf 52005284715) | Ursache | Korrektur |
|---|---|---|
| 93 Profile scheiterten einfarbig mit Exit 2 („Turm-Position wipe_tower_x/y = 15/220 liegt nicht auf dem Bett (Prozessdatei)“), dazu 91 Stützen-Fälle | Viele Prozessprofile (Prusa, Creality, Anycubic …) nennen `wipe_tower_rotation_angle`. Jeder Projektwert aus der Prozessdatei löste bis pp4 die strenge Prüfung der Turm-Position aus – mit Orcas Vorgabe 15/220, auch beim einfarbigen Druck | Die Position wird nur geprüft, wenn `wipe_tower_x/y` selbst gesetzt ist und mehr als ein Filament druckt |
| zweifarbig 56 × „abweichend, mit den Farben der Referenz identisch“ (auch die pp1-Fälle „Vorgabefarben“) | Fehlende Farben füllte printpi-slicer mit einer eigenen Palette (`#000000`, `#C12E1F` …), das amtliche CLI mit `#FFFFFF` (`OrcaSlicer.cpp` 3880); daraus andere Spülmengen | Auffüllen mit `#FFFFFF` wie das CLI. Seitdem sind auch die pp1-Mehrfarb-Vergleiche ohne Farbangabe identisch (vorher „nur Spülmenge“) |
| Stützen 91 × „abweichend“, davon 88 an Bettschubsern (Ender-3, Neptune 4, CR-10 SE, Hi …; die übrigen 3 sind Z) | Das CLI dreht beim Anordnen jedes Teil an Druckern mit `printer_structure` = `i3` längs zur Y-Achse (`align_to_y_axis`, `OrcaSlicer.cpp` 6005–6008), auch ein einzelnes; printpi-slicer stellte ein einzelnes Teil nur mittig | Dieselbe Ausrichtung im Programm; das T-Stück liegt jetzt wie beim CLI |
| Profilnamen ≠ flach bei 36 Profilen | ungültige Werte in Herstellerprofilen (2.3, U) – nicht am Programm, aber bisher nirgends gemeldet | Bericht `profil_werte_verworfen`, Hinweis auf stderr |

Dazu in der Probe selbst: der Turm lag bei manchen Profilen außerhalb (sie drehen ihn um 90°), Pythons `difflib`
brauchte bei großen Abweichungen quadratisch Zeit (ein lokaler Lauf hing daran) – jetzt GNU `diff`.

## 3. Bericht `--bericht` (übernommen, umgerechnet, verworfen)

### Aufruf

```
printpi-slicer … --bericht bericht.json [--projekt-aus-3mf] --out teil.gcode teil.3mf
```

Der Bericht wird immer geschrieben, auch bei Abbruch (über `bericht.json.teil` und Umbenennen); ein alter Bericht wird
gleich beim Lesen der Option gelöscht. Kann er nach einem gelungenen Lauf nicht geschrieben werden: Exit 8. Ohne
`--bericht` ändert sich nichts (Fall G1 der Probe: G-Code mit und ohne Bericht Befehl für Befehl gleich).

### Aufbau (wie die Bambu-Fassung, soweit es passt)

Vorbild ist der Bericht der Bambu-Fassung (`docs/PP7.md` auf `claude/pp7`, `docs/PP8.md` auf `claude/pp8`):

| Feld | Bambu-Fassung (pp7/pp8) | Orca-Fassung (pp5) |
|---|---|---|
| `version`, `slicer`, `exit`, `fehler`, `fehler_grund` | ja | ja; dazu `variante: "orca"`. `fehler_grund` ist der feste Grund in Klammern am Ende der Meldung (z. B. `nur_ein_filament`) |
| `drucker`, `duese_mm`, `schicht_min_max_mm` | ja | ja; dazu `prozess`, `filamente` (Profilnamen) |
| `platte.geslict`, `platte.in_datei`, `platte.einstellungen[]` | ja, mit `--platte-aus-3mf` angewandt | ja, aber **immer `verworfen`, Grund `nicht_unterstuetzt`**: die Orca-Fassung slict Platte 1 nach Lage und hat kein `--platte-aus-3mf` |
| `objekte[]`: `name`, `nr`, `hoehe_mm`, `schichtprofil`, `bereiche[]`, `bemalung`, `haftpunkte` | ja | ja; dazu `geslict`, `einstellungen[]` (am Objekt) und `teile[].einstellungen[]` (am Teil/Modifier) |
| `schichtprofil.stand` | `angewandt` oder Exit 6 (`--schichtprofil streng`) / `verworfen` | **nur Bericht, kein Abbruch**: `angewandt`, `verworfen` mit Grund (`ungerade_laenge`, `hoehe_passt_nicht`, `erste_schicht` – dieselben Bedingungen wie `PrintObject::update_layer_height_profile`), `nicht_vorhanden`. Liegt ein angewandtes Profil außerhalb der Düsengrenzen, nur eine Warnung (`ausserhalb_duese`): OrcaSlicer übernimmt es |
| `bereiche[].stand` | `angewandt` oder Exit 6 | `angewandt`, wenn die Objektschichten im Bereich die verlangte Schichthöhe haben (`schichthoehe_ist` = häufigste Höhe), sonst `verworfen` (`vom_kern_verworfen`, `ueber_objekt`); `umgerechnet`, wenn `--koepfe` eine Filamentnummer im Bereich umgestellt hat (`werte_ziel`) |
| `ereignisse[]`, `filament_folge`, `duesen_je_filament` | ja | ja (wie die Zeile `Ereignisse:`), dazu `ereignisse_quelle` (`datei`/`3mf`). `duesen_je_filament` an Druckern mit mehreren Köpfen: `filament`, `platz` (= `T<platz>`), `durchmesser_mm` |
| `nicht_benutzt` | `project_settings`, `eingebettete_profile`, `ereignisse_in_datei`, `andere_platten_ereignisse` | ebenso; dazu `project_settings_schluessel` (Zahl) und `project_settings_abweichend` (Schlüssel der 3MF, deren Wert sich von dem unterscheidet, womit geslict wurde). `ereignisse_in_datei` zählt nur, was `--ereignisse` ersetzt hat – ohne `--ereignisse` gelten die Ereignisse der 3MF (pp4) |
| `profil_schluessel_entfernt` | `drucker`, `prozess`, `filament` | ebenso (unbekannte Schlüssel, die der Profil-Lader entfernt) |
| `projektwerte[]` | – (Projektwerte stehen dort nicht im Bericht) | **neu**: je Projektwert `schluessel`, `quelle` (`3mf`, `prozessdatei`, `berechnet`, `vorgabe`), `wert`, `wert_ziel` (womit geslict wurde), `stand`, `grund` |
| `beim_lesen` | – | **neu**: `ersetzt[]` (Werte, die OrcaSlicer beim Lesen der 3MF durch einen gültigen ersetzt hat, `umgerechnet`) und `unbekannt[]` (Schlüssel, die es nicht kennt) |
| `duesenplan` | – | mit `--duesen` der Inhalt der Zeile `Duesenplan:` |
| `warnungen[]` | ja | ja (Warnungen der Prüfung von libslic3r, verworfene Profile, verschobener Turm …), jede nur einmal |
| `--bericht` bei Exit 9 | ja | Exit 9 gibt es hier nicht |

`stand` ist immer eines von `angewandt`, `umgerechnet`, `verworfen`, `nicht_vorhanden` (dieselben Wörter wie in der
Bambu-Fassung). Jedes `umgerechnet` und `verworfen` hat einen `grund`:

| Bereich | Grund | Bedeutung |
|---|---|---|
| Projektwert aus der 3MF | `ohne_schalter` | in der Datei, aber kein `--projekt-aus-3mf` |
| | `prozessdatei_geht_vor` | derselbe Schlüssel steht in der `--process`-Datei |
| | `auf_filamente_gekuerzt` (umgerechnet) | die 3MF hat mehr Filamente; genommen werden Farben/Spülmengen der ersten n |
| | `filament_auf_kopf` (umgerechnet) | mit `--koepfe`/`--duesen`: auf die Filamentplätze (Köpfe) umgestellt, freie Plätze wie Filament 1 |
| | `auf_duesenzahl` (umgerechnet) | `flush_multiplier[_fast]` auf die Zahl der Köpfe gebracht (letzter Wert wiederholt) |
| | `nur_platte_1` (umgerechnet) | `wipe_tower_x/y` ist je Platte eine Liste; genommen wird Platte 1 |
| | `zu_wenige_werte`, `andere_duesenzahl`, `passt_nicht` (verworfen) | weniger Farben/Spülmengen als `--filament`, Spülmatrix für eine andere Zahl Düsen, falsches Format |
| Projektwert, sonst | `aus_farben` (berechnet) | Spülmengen aus den Farben gerechnet, wie OrcaSlicer (pp1) |
| | `ins_bett_geschoben` (vorgabe) | Orcas Turm-Vorgabe lag neben dem Bett (pp1) |
| Objekt, Teil, Bereich | `filament_auf_kopf` | `extruder` und Filament je Rolle mit `--koepfe`/`--duesen` umgestellt (pp1/pp4), `wert` → `wert_ziel` |
| Objekt | `nicht_auf_platte_1` | liegt nicht auf Platte 1, nicht geslict |
| Schichtprofil, Bereich | siehe oben | |
| Platte | `nicht_unterstuetzt` | Einstellung der Platte (`print_sequence`, `curr_bed_type`, `spiral_mode`, …) wird nicht übernommen |
| beim Lesen | `beim_lesen_ersetzt` | ungültiger Wert in der 3MF, von OrcaSlicer ersetzt |


Beispiel (Fall P2 der Probe: U1, zwei Filamente, `--projekt-aus-3mf --koepfe 3,1`, gekürzt auf je einen Eintrag der
Listen):

```json
{
 "version": 1,
 "slicer": "v2.5.4-pp5",
 "variante": "orca",
 "exit": 0,
 "drucker": "Snapmaker U1 (0.4 nozzle)",
 "prozess": "0.20 Standard @Snapmaker U1 (0.4 nozzle)",
 "filamente": ["Snapmaker PLA", "Snapmaker PLA"],
 "duese_mm": [0.4, 0.4, 0.4, 0.4],
 "schicht_min_max_mm": [0.08, 0.32],
 "platte": {"einstellungen": [{"grund": "nicht_unterstuetzt", "schluessel": "curr_bed_type", "stand": "verworfen", "wert": "Textured PEI Plate"}, {"grund": "nicht_unterstuetzt", "schluessel": "print_sequence", "stand": "verworfen", "wert": "by object"}], "geslict": 1, "in_datei": 1},
 "objekte": [{
   "name": "objekt_1",
   "nr": 1,
   "geslict": true,
   "hoehe_mm": 15.0,
   "einstellungen": [{"grund": "filament_auf_kopf", "schluessel": "extruder", "stand": "umgerechnet", "wert": "1", "wert_ziel": "3"}, {"schluessel": "sparse_infill_density", "stand": "angewandt", "wert": "30%"}],
   "schichtprofil": {"grenzen_mm": [0.08, 0.32], "in_datei": false, "schichten": 75, "stand": "nicht_vorhanden"},
   "bereiche": [],
   "bemalung": {"farbe": false, "fuzzy": false, "naht": false, "stuetzen": false},
   "haftpunkte": 0}],
 "projektwerte": [
   {"grund": "auf_duesenzahl", "quelle": "3mf", "schluessel": "flush_multiplier", "stand": "umgerechnet", "wert": "0.5", "wert_ziel": "0.5,0.5,0.5,0.5"},
   {"grund": "nur_platte_1", "quelle": "3mf", "schluessel": "wipe_tower_x", "stand": "umgerechnet", "wert": "30,200", "wert_ziel": "30"},
   {"grund": "filament_auf_kopf", "quelle": "3mf", "schluessel": "filament_colour", "stand": "umgerechnet", "wert": "#FF0000;#00FF00;#0000FF;#FFFFFF", "wert_ziel": "#00FF00;#FF0000;#FF0000"}],
 "duesen_je_filament": [{"durchmesser_mm": 0.4, "filament": 1, "platz": 2}, {"durchmesser_mm": 0.4, "filament": 2, "platz": 0}],
 "ereignisse": [],
 "nicht_benutzt": {"andere_platten_ereignisse": 0, "eingebettete_profile": 0, "ereignisse_in_datei": 0, "project_settings": true, "project_settings_abweichend": ["layer_height", "sparse_infill_density"], "project_settings_schluessel": 3},
 "beim_lesen": {"ersetzt": [], "unbekannt": []},
 "profil_schluessel_entfernt": {"drucker": [], "filament": [], "prozess": []},
 "profil_werte_verworfen": [],
 "warnungen": ["Prüfung: Plate 1: Cool Plate does not support filament 1", "Prüfung: Plate 1: Cool Plate does not support filament 3"]
}
```

### `--projekt-aus-3mf` geprüft

Bis pp4 übernahm `--projekt-aus-3mf` die acht Projektwerte der 3MF (`flush_multiplier`, `flush_multiplier_fast`,
`prime_volume_mode`, `wipe_tower_x`, `wipe_tower_y`, `wipe_tower_rotation_angle`, `flush_volumes_matrix`,
`filament_colour`) unverändert und brach mit Exit 2 ab, wenn ihre Anzahl nicht zu den `--filament` passte. Eine 3MF aus
OrcaSlicer oder Bambu Studio hat aber meist mehr Filamente als der Druck nutzt, Farben und Spülmengen stehen in der
Reihenfolge der Filamente der Datei, und `wipe_tower_x/y` ist eine Liste je Platte. Jetzt (`rechne_projektwert_um`):

| Wert in der 3MF | pp4 | pp5 |
|---|---|---|
| `filament_colour` mit mehr Farben als `--filament` | Exit 2 | die ersten n, `umgerechnet` (`auf_filamente_gekuerzt`) |
| … mit `--koepfe`/`--duesen` | Farben in Filament- statt Kopf-Reihenfolge (still falsch) | auf die Köpfe umgestellt, freie Plätze wie Filament 1, `umgerechnet` (`filament_auf_kopf`) |
| … mit weniger Farben | Exit 2 | `verworfen` (`zu_wenige_werte`), Farben wie ohne Angabe |
| `flush_volumes_matrix` | Exit 2 bei anderer Größe | Teilmatrix der ersten n Filamente je Düse, auf die Köpfe umgestellt; für eine andere Zahl Düsen (`nozzle_diameter` der Datei) `verworfen` (`andere_duesenzahl`), dann aus den Farben gerechnet |
| `flush_multiplier[_fast]` mit anderer Zahl Werte | aufgefüllt, nicht gemeldet | ebenso, `umgerechnet` (`auf_duesenzahl`) |
| `wipe_tower_x/y` mit mehreren Platten | ganze Liste übernommen | Wert von Platte 1, `umgerechnet` (`nur_platte_1`) |
| derselbe Schlüssel in der `--process`-Datei | Prozessdatei geht vor | ebenso, `verworfen` (`prozessdatei_geht_vor`) |
| ohne `--projekt-aus-3mf` | nicht benutzt | ebenso, jeder Wert `verworfen` (`ohne_schalter`) |
| alle übrigen Projekt-Einstellungen der 3MF | nicht benutzt | ebenso; Zahl und abweichende Schlüssel unter `nicht_benutzt` |

Probe `orca/skripte/probe_bericht.py` (Schritt „Probe pp5 (Bericht, --projekt-aus-3mf)“, Lauf 52020707532: 13 Fälle,
alle in Ordnung). Die Dateien erzeugt die Probe selbst; geprüft wird der Bericht und unabhängig davon der
Einstellungsblock am Ende des G-Codes und die Schichthöhen je Schicht:

| Fall | Eingabe | Ergebnis |
|---|---|---|
| P1 | U1, 2 Filamente; 3MF mit 4 Farben, Spülmatrix 4 × 4 × 4 Düsen, Faktor 0,5 (ein Wert), Turm 30/200 und 30/200 je Platte, Platte „by object“ + „Textured PEI Plate“, Objekt 1 mit eigener Fülldichte 30 % | Farben `#FF0000;#00FF00` (gekürzt), Matrix 2 × 2 je Düse (im G-Code mit dem Faktor: `0,51,55,0`), Faktor `0.5` × 4, Turm x 30 (Platte 1), Platte `verworfen` (G-Code `by layer`), Fülldichte `angewandt`, `project_settings_abweichend` nennt `layer_height`, `sparse_infill_density` |
| P2 | wie P1, `--koepfe 3,1` | Farben `#00FF00;#FF0000;#FF0000` (Kopf 1 = Filament 2, Kopf 2 Platzhalter, Kopf 3 = Filament 1), `extruder` am Objekt 1 → 3 `umgerechnet`, Düsen je Filament Platz 2 und 0 |
| P3 | wie P1 ohne Schalter | alle Projektwerte der 3MF `verworfen` (`ohne_schalter`), Spülmengen aus den Farben |
| P4 | wie P1, Prozessdatei mit `filament_colour` und unbekanntem Schlüssel | 3MF-Farben `prozessdatei_geht_vor`, Prozessdatei-Farben im G-Code, unbekannter Schlüssel unter `profil_schluessel_entfernt.prozess` |
| P5 | Centauri Carbon (eine Düse) mit der U1-Datei | Matrix `verworfen` (`andere_duesenzahl`), Spülmengen aus den Farben, Farben gekürzt |
| P6 | 3MF mit einer Farbe, zwei Filamente | Exit 0 (pp4: Exit 2), `zu_wenige_werte` |
| S1 | Objekt 1 mit Schichthöhen-Profil (0,2 → 0,1 mm ab 10 mm), Objekt 2 mit Profil bis 15 mm (Objekt 20 mm) und Höhenbereich 5–10 mm zu 0,1 mm | Profil 1 `angewandt`; Profil 2 `verworfen` (`hoehe_passt_nicht`) mit Warnung; Bereich `angewandt`, `schichthoehe_ist` 0,1; G-Code hat Schichten zu 0,1 mm |
| S2 | Höhenbereich 30–40 mm am 20-mm-Würfel | `verworfen` (`ueber_objekt`) |
| F1–F3 | Druckerprofil fehlt; Filamentwechsel mit einem Filament; Modelldatei fehlt bei altem Bericht | Exit 3 / 6 / 2, Bericht mit `exit`, `fehler`, `fehler_grund` `nur_ein_filament`; der alte Bericht ist ersetzt |
| G1 | P1 ohne `--bericht` | G-Code Befehl für Befehl gleich |
| V | `--version` | beide Merktexte, Zeile `Hersteller:` mit Voron, Anycubic, Flashforge |

Mit dem Bericht aufgefallen: das Elegoo-Centauri-Carbon-Profil enthält drei Schlüssel, die OrcaSlicer v2.5.4 nicht
kennt (`auto_toolchange_command`, `bed_texture_area`, `support_multi_filament`); sie stehen unter
`profil_schluessel_entfernt.drucker`.

## 4. Merktexte

`printpi-slicer --version` (und `--help`) nennt die Fähigkeiten; ein aufrufendes Programm sucht dort nach festen
Wörtern. Neu in pp5:

| Merktext | Bedeutung |
|---|---|
| `printpi-orca-bericht-v1` | `--bericht DATEI` gibt es (Aufbau oben); `--projekt-aus-3mf` rechnet Farben und Spülmengen der 3MF auf die Filamente und Köpfe des Laufs um, statt bei abweichender Anzahl mit Exit 2 abzubrechen |
| `printpi-orca-hersteller-v1` | `--version` hat eine Zeile `Hersteller: …` mit den Herstellerordnern, deren Profile neben dem Programm liegen (`resources/profiles/*/machine`) |

Die Merktexte aus pp1–pp4 bleiben (`printpi-orca-v1`, `printpi-projektwerte-v1`, `printpi-koepfe-v1`,
`printpi-gcode-vorschau-v1`, `printpi-orca-duesen-v1`, `printpi-orca-je-duese-v1`, `printpi-orca-ereignisse-v1`,
`printpi-orca-bemalung-v1`). Beispiel:

```
printpi-slicer v2.5.4-pp5 (Variante orca, libslic3r aus OrcaSlicer 2.5.4)
Faehigkeiten: printpi-orca-v1 printpi-projektwerte-v1 printpi-koepfe-v1 printpi-gcode-vorschau-v1 printpi-orca-duesen-v1 printpi-orca-je-duese-v1 printpi-orca-ereignisse-v1 printpi-orca-bemalung-v1 printpi-orca-bericht-v1 printpi-orca-hersteller-v1
Hersteller: Anycubic Creality Elegoo Flashforge Prusa Qidi Snapmaker Sovol Voron
```

## 5. Ohne neue Schalter unverändert?

Im Lauf 52020707532 sind alle Proben der früheren Stufen weiter in Ordnung:

- pp1 (Schritt „Probe-Slices und Vergleich“): alle Pflichtfälle; alle Vergleiche mit dem amtlichen OrcaSlicer
  „identisch“ außer K2 (Referenz lehnt ab, wie seit pp1). **Neu identisch** sind die zweifarbigen Fälle ohne
  Farbangabe (Centauri Carbon, Centauri Carbon 2, Qidi Q2, X-Plus 4, SV08), die bis pp4 „nur Spülmenge“ abwichen.
- pp2/pp3 (Düsenplan) und pp4 (Ereignisse, Bemalung, Speicher): alle Pflichtfälle in Ordnung.

Was sich ohne neue Schalter ändert (alles Fälle, die vorher vom amtlichen Programm abwichen oder scheiterten):

| Fall | pp4 | pp5 |
|---|---|---|
| Prozessprofil nennt einen Projektwert (z. B. `wipe_tower_rotation_angle`), Turm-Vorgabe 15/220 liegt neben dem Bett | Exit 2, auch einfarbig | slict; die Position wird nur geprüft, wenn `wipe_tower_x/y` gesetzt ist und mehrere Filamente drucken |
| mehrere Filamente ohne `filament_colour` | fehlende Farben aus eigener Palette | `#FFFFFF` wie das Orca-CLI → andere (kleinere) Spülmengen, gleich dem amtlichen Programm |
| längliches Teil auf einem Drucker mit `printer_structure` = `i3` | quer, wie es in der Datei liegt | längs zur Y-Achse gedreht wie beim Orca-CLI |
| `--projekt-aus-3mf` mit mehr Farben/Spülmengen als `--filament`, mit `--koepfe`, mit Turm-Liste je Platte | Exit 2 bzw. still falsche Zuordnung | umgerechnet (Abschnitt 3) |
| stderr | – | zusätzliche Hinweise „ungültiger Wert verworfen (Profil): Schlüssel = Wert“ |

## 6. Was offen ist

- **An keinem Drucker getestet.** Für die neuen Hersteller heißt „identisch“ nur: derselbe G-Code wie OrcaSlicer.
- Das Ergebnis gilt für die Vorgabe-Profile und drei kleine Modelle. Andere Prozess- und Filamentprofile der
  Hersteller (insgesamt rund 1 800 Prozess- und 4 400 Filamentprofile) sind nicht einzeln geprobt; sie laufen durch
  denselben Lader, den die Probe „Profilnamen = flach“ an 565 Druckerprofilen belegt.
- Materialwechsler: geprobt ist nur, dass zwei Filamente denselben G-Code wie OrcaSlicer ergeben (Werkzeugbefehle,
  Turm, Spülmengen). Ob der Wechsel-G-Code der Hersteller an Gerät und Firmware (CFS, ACE, IFS, Qidi Box, MMU3, Canvas)
  funktioniert, ist ungeprüft. Mit mehr als zwei Filamenten ist nur der U1 geprobt (pp1–pp4).
- Wo das amtliche Programm ablehnt (K, N, P, A, B), slict printpi-slicer. Ob die Profilwerte (`retraction_distances_when_cut` 0/28/30,
  `filament_flush_temp` nicht gesetzt, Prozess trotz Bedingung) am Drucker taugen, sagt der Vergleich nicht.
- Kobra 3 (A): printpi-slicer prüft die Sperrfläche des Betts wie libslic3r; warum das amtliche CLI den Würfel beim
  eigenen Anordnen in den 2-mm-Rand legt, ist nicht weiter untersucht (Aufbereitung der Sperrfläche in den
  Plattenklassen der Oberfläche, die printpi-slicer nicht nutzt).
- Profilnamen ≠ flach (U): printpi-slicer folgt OrcaSlicers eigenem Laden der Systemprofile; das ist nicht gegen die
  OrcaSlicer-Oberfläche verglichen, nur am Quelltext (`parse_subfile` lädt jede Datei für sich und legt sie über das
  Elternprofil).
- Rundung (R): die Ursache ist eingegrenzt (Gleitkomma, nicht die Lage), aber nicht auf eine Zeile im Quelltext
  zurückgeführt.
- Bericht: geprobt mit selbst erzeugten 3MF-Dateien. Eine echte Projektdatei aus OrcaSlicer oder Bambu Studio mit
  Platten-Einstellungen, eingebetteten Profilen und gemalten Flächen ist nicht durch den Bericht gelaufen.
  `beim_lesen.ersetzt` und `beim_lesen.unbekannt` sind ohne Probefall.
- `--platte-aus-3mf` und `--platte N` der Bambu-Fassung gibt es hier weiter nicht; Einstellungen der Platte stehen
  nur als `verworfen` im Bericht.
- Die Wochenprüfung (`orca-wochenpruefung.yml`) läuft an Pull Requests gegen `main` nicht mehr (`branches-ignore`),
  damit bei diesem PR nur `orca` läuft; an gestapelten PRs bleibt der Trockenlauf.

## 7. Läufe (Workflow `orca`, PR #20)

| Lauf | Commit | Ergebnis |
|---|---|---|
| 52001642433 | `597a47b` | nur Versionsnummer, Paket mit 7 Ordnern (Vergleichsgröße). Abhängigkeiten neu gebaut (der Cache von PR #19 ist an PR #20 nicht sichtbar). pp1, pp2/pp3, pp4 grün |
| 52005284715 | `096d4db` | erster Stand: 10 Ordner, Bericht, Probe pp5. Bau grün, pp1/pp2/pp4 grün. pp5 rot: 93 Profile einfarbig Exit 2 (Turm-Prüfung, 2.4), 91 Stützen abweichend (Ausrichtung), 56 zweifarbig erst mit den Farben der Referenz identisch (Vorgabefarbe), Profilnamen ≠ flach; Bericht-Probe rot (Erwartung der Probe: Matrix im G-Code mit Faktor; Düsenzahl der Matrix aus der falschen Quelle; unbekannte Profilschlüssel nicht erfasst). Dauer pp5 17 min |
| 52011872277 | `8a47ce3` | Turm-Prüfung behoben: einfarbig 506 identisch. pp5 rot (Profilnamen ≠ flach, Ausrichtung, Vorgabefarbe); 29 min wegen `difflib` |
| 52016139731 | `f1b29d6` | Vorgabefarbe und Ausrichtung behoben: 506 / 477 / 171 identisch; pp1-Mehrfarb-Fälle ohne Farbangabe jetzt identisch. pp5 rot nur noch wegen Profilnamen ≠ flach (36 Profile) |
| 52018892295 | `c405c1d` | `profil_werte_verworfen`, Probe erklärt U und Z: **alle Schritte grün** |
| 52019073270, 52019100719 | `75b9ecc`, `b3bb8a6` | Gegenprobe für A, Anzeige der Gegenproben: alle Schritte grün |
| 52020551336 | `c299191` | Namen = flach nur bei G-Code beider: alle Schritte grün |
| **52020707532** | `dba7db9` | **Endstand des Programms**, Warnungen ohne Zeilenumbruch: **alle Schritte grün** (Bau, Paket, Referenz, pp1, pp2/pp3, pp4, pp5, Bericht). Zahlen dieses Berichts; pp5 in 3 min |

Größe (Lauf 52020707532): Programm 52 164 328 Byte (pp4: 52 066 224), Paket 14 654 632 Byte (pp4: 14 502 320).

## 8. Tabelle: Drucker, Profilname, Düsen, Ergebnis (Lauf 52020707532)

Je Zeile ein Druckerprofil; Prozess und Filament wie in 2.1. „identisch“ = Befehl für Befehl gleich dem amtlichen
OrcaSlicer v2.5.4. Kennbuchstaben siehe 2.3: R Rundung, Z Zufall im Startcode, K/N Wertebereich, P Prozess passt
laut Bedingung nicht, A Sperrrahmen beim Anordnen, B Brückenbreite, T Baumstützen an grober Düse, G fehlendes
`G92 E0`, W Turm ohne relative Extrusion, U Profilnamen ≠ flach wegen ungültiger Profilwerte. „zweifarbig“ fehlt
bei Geräten ohne Materialwechsler.

| Drucker | Profilname | Düsen | Ergebnis |
|---|---|---|---|
| Anycubic 4Max Pro | Anycubic 4Max Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic 4Max Pro 2 | Anycubic 4Max Pro 2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Anycubic Chiron | Anycubic Chiron 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Anycubic i3 Mega S | Anycubic i3 Mega S 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Anycubic Kobra | Anycubic Kobra 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Kobra 2 | Anycubic Kobra 2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Anycubic Kobra 2 Max | Anycubic Kobra 2 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Kobra 2 Neo | Anycubic Kobra 2 Neo 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Kobra 2 Plus | Anycubic Kobra 2 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Kobra 2 Pro | Anycubic Kobra 2 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Kobra 3 | Anycubic Kobra 3 0.2 nozzle | 0.2 | einfarbig Ref. lehnt ab (A), Gegenprobe identisch · Stützen Ref. lehnt ab (A) |
| Anycubic Kobra 3 | Anycubic Kobra 3 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (A), Gegenprobe identisch · Stützen Ref. lehnt ab (A) |
| Anycubic Kobra 3 | Anycubic Kobra 3 0.6 nozzle | 0.6 | einfarbig Ref. lehnt ab (A), Gegenprobe identisch · Stützen Ref. lehnt ab (A) |
| Anycubic Kobra 3 | Anycubic Kobra 3 0.8 nozzle | 0.8 | einfarbig Ref. lehnt ab (A), Gegenprobe identisch · Stützen beide scheitern (T) |
| Anycubic Kobra 3 Max | Anycubic Kobra 3 Max 0.4 nozzle | 0.4 | einfarbig gleichwertig (R) · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra 3 Max | Anycubic Kobra 3 Max 0.6 nozzle | 0.6 | einfarbig gleichwertig (R) · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra 3 Max | Anycubic Kobra 3 Max 0.8 nozzle | 0.8 | einfarbig gleichwertig (R) · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra 3 Max V2 | Anycubic Kobra 3 Max V2 0.25 nozzle | 0.25 | einfarbig Ref. lehnt ab (N), Gegenprobe identisch · Stützen Ref. lehnt ab (N), Gegenprobe identisch · zweifarbig Ref. lehnt ab (N), Gegenprobe identisch |
| Anycubic Kobra 3 Max V2 | Anycubic Kobra 3 Max V2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra 3 Max V2 | Anycubic Kobra 3 Max V2 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra 3 Max V2 | Anycubic Kobra 3 Max V2 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra 3 V2 | Anycubic Kobra 3 V2 0.2 nozzle | 0.2 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Anycubic Kobra 3 V2 | Anycubic Kobra 3 V2 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Anycubic Kobra 3 V2 | Anycubic Kobra 3 V2 0.6 nozzle | 0.6 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Anycubic Kobra 3 V2 | Anycubic Kobra 3 V2 0.8 nozzle | 0.8 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Anycubic Kobra Max | Anycubic Kobra Max 0.4 nozzle | 0.4 | einfarbig beide scheitern (G) · Stützen beide scheitern (G) |
| Anycubic Kobra Neo | Anycubic Kobra Neo 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Kobra Plus | Anycubic Kobra Plus 0.4 nozzle | 0.4 | einfarbig beide scheitern (G) · Stützen beide scheitern (G) |
| Anycubic Kobra S1 | Anycubic Kobra S1 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Anycubic Kobra S1 Max | Anycubic Kobra S1 Max 0.25 nozzle | 0.25 | einfarbig Ref. lehnt ab (N), Gegenprobe identisch · Stützen Ref. lehnt ab (N), Gegenprobe identisch · zweifarbig Ref. lehnt ab (N), Gegenprobe identisch |
| Anycubic Kobra S1 Max | Anycubic Kobra S1 Max 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Anycubic Kobra S1 Max | Anycubic Kobra S1 Max 0.6 nozzle | 0.6 | einfarbig Ref. lehnt ab (N), Gegenprobe identisch · Stützen Ref. lehnt ab (N), Gegenprobe identisch · zweifarbig Ref. lehnt ab (N), Gegenprobe identisch |
| Anycubic Kobra S1 Max | Anycubic Kobra S1 Max 0.8 nozzle | 0.8 | einfarbig Ref. lehnt ab (N), Gegenprobe identisch · Stützen beide scheitern (T) · zweifarbig Ref. lehnt ab (N), Gegenprobe identisch |
| Anycubic Kobra X | Anycubic Kobra X 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Anycubic Predator | Anycubic Predator 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Anycubic Vyper | Anycubic Vyper 0.4 nozzle | 0.4 | einfarbig beide scheitern (G) · Stützen beide scheitern (G) |
| Creality CR-10 | Creality CR-10 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-10 Max | Creality CR-10 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-10 SE | Creality CR-10 SE 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Creality CR-10 SE | Creality CR-10 SE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-10 SE | Creality CR-10 SE 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality CR-10 SE | Creality CR-10 SE 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality CR-10 Smart | Creality CR-10 Smart 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-10 Smart Pro | Creality CR-10 Smart Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-10 V2 | Creality CR-10 V2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality CR-10 V3 | Creality CR-10 V3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality CR-10 V3 | Creality CR-10 V3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality CR-10S Pro V2 | Creality CR-10S Pro V2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-20 Pro | Creality CR-20 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-6 Max | Creality CR-6 Max 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Creality CR-6 Max | Creality CR-6 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-6 Max | Creality CR-6 Max 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality CR-6 Max | Creality CR-6 Max 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality CR-6 SE | Creality CR-6 SE 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Creality CR-6 SE | Creality CR-6 SE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-6 SE | Creality CR-6 SE 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality CR-6 SE | Creality CR-6 SE 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality CR-M4 | Creality CR-M4 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality CR-M4 SE | Creality CR-M4 SE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-2 Pro | Creality Ender-2 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 | Creality Ender-3 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 | Creality Ender-3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 | Creality Ender-3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 | Creality Ender-3 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 Max | Creality Ender-3 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 Max Neo | Creality Ender-3 Max Neo 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 Neo | Creality Ender-3 Neo 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 Pro | Creality Ender-3 Pro 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 Pro | Creality Ender-3 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 Pro | Creality Ender-3 Pro 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 Pro | Creality Ender-3 Pro 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 | Creality Ender-3 S1 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 Plus | Creality Ender-3 S1 Plus 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 Plus | Creality Ender-3 S1 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 Plus | Creality Ender-3 S1 Plus 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 Plus | Creality Ender-3 S1 Plus 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 Pro | Creality Ender-3 S1 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-3 S1 Sonic | Creality Ender-3 S1 Sonic 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V2 | Creality Ender-3 V2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V2 Neo | Creality Ender-3 V2 Neo 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 | Creality Ender-3 V3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 | Creality Ender-3 V3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 | Creality Ender-3 V3 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 KE | Creality Ender-3 V3 KE 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 KE | Creality Ender-3 V3 KE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 KE | Creality Ender-3 V3 KE 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 KE | Creality Ender-3 V3 KE 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 Plus | Creality Ender-3 V3 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 Plus | Creality Ender-3 V3 Plus 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 Plus | Creality Ender-3 V3 Plus 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 SE | Creality Ender-3 V3 SE 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 SE | Creality Ender-3 V3 SE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 SE | Creality Ender-3 V3 SE 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V3 SE | Creality Ender-3 V3 SE 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality Ender-3 V4 | Creality Ender-3 V4 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Ender-5 | Creality Ender-5 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-5 Max | Creality Ender-5 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Max | Creality Ender-5 Max 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Max | Creality Ender-5 Max 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Plus | Creality Ender-5 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.3 nozzle | 0.3 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 Pro (2019) | Creality Ender-5 Pro (2019) 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Creality Ender-5 S1 | Creality Ender-5 S1 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-5 S1 Sonic | Creality Ender-5 S1 Sonic 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Ender-5S | Creality Ender-5S 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Ender-6 | Creality Ender-6 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Creality Hi | Creality Hi 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Hi | Creality Hi 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Hi | Creality Hi 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Hi | Creality Hi 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 | Creality K1 (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 | Creality K1 (0.6 nozzle) | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 | Creality K1 (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 Max | Creality K1 Max (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 Max | Creality K1 Max (0.6 nozzle) | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 Max | Creality K1 Max (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 Max_CFS-C | Creality K1 Max_CFS-C 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 SE | Creality K1 SE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 SE | Creality K1 SE 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 SE | Creality K1 SE 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1 SE_CFS-C | Creality K1 SE_CFS-C 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1_CFS-C | Creality K1_CFS-C 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1C | Creality K1C 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1C | Creality K1C 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1C | Creality K1C 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K1C_CFS-C | Creality K1C_CFS-C 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 | Creality K2 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 | Creality K2 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Creality K2 | Creality K2 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 | Creality K2 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Plus | Creality K2 Plus 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Plus | Creality K2 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Plus | Creality K2 Plus 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Plus | Creality K2 Plus 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Pro | Creality K2 Pro 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Pro | Creality K2 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Pro | Creality K2 Pro 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 Pro | Creality K2 Pro 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality K2 SE | Creality K2 SE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Sermoon D3 | Creality Sermoon D3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Sermoon D3 Pro | Creality Sermoon D3 Pro 0.4 nozzle | 0.4,0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Sermoon M300 | Creality Sermoon M300 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Creality Sermoon M300 | Creality Sermoon M300 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Sermoon M300 | Creality Sermoon M300 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality Sermoon V1 | Creality Sermoon V1 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Creality Sermoon V1 Pro | Creality Sermoon V1 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Creality SPARKX i7 | Creality SPARKX i7 0.2 nozzle | 0.2 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Creality SPARKX i7 | Creality SPARKX i7 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Creality SPARKX i7 | Creality SPARKX i7 0.6 nozzle | 0.6 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Creality SPARKX i7 | Creality SPARKX i7 0.8 nozzle | 0.8 | einfarbig Ref. lehnt ab (K), Gegenprobe identisch · Stützen Ref. lehnt ab (K), Gegenprobe identisch · zweifarbig Ref. lehnt ab (K), Gegenprobe identisch |
| Elegoo Centauri | Elegoo Centauri 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Centauri | Elegoo Centauri 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Centauri | Elegoo Centauri 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Centauri | Elegoo Centauri 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Centauri 2 | Elegoo Centauri 2 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri 2 | Elegoo Centauri 2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri 2 | Elegoo Centauri 2 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri 2 | Elegoo Centauri 2 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon | Elegoo Centauri Carbon 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon | Elegoo Centauri Carbon 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon | Elegoo Centauri Carbon 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon | Elegoo Centauri Carbon 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon 2 | Elegoo Centauri Carbon 2 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon 2 | Elegoo Centauri Carbon 2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon 2 | Elegoo Centauri Carbon 2 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Centauri Carbon 2 | Elegoo Centauri Carbon 2 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Neptune | Elegoo Neptune 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune | Elegoo Neptune 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune | Elegoo Neptune 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 2 | Elegoo Neptune 2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 2 | Elegoo Neptune 2 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 2 | Elegoo Neptune 2 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 2D | Elegoo Neptune 2D 0.4 nozzle | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Neptune 2D | Elegoo Neptune 2D 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Neptune 2D | Elegoo Neptune 2D 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Elegoo Neptune 2S | Elegoo Neptune 2S 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 2S | Elegoo Neptune 2S 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 2S | Elegoo Neptune 2S 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 | Elegoo Neptune 3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 | Elegoo Neptune 3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 | Elegoo Neptune 3 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Max | Elegoo Neptune 3 Max 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Max | Elegoo Neptune 3 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Max | Elegoo Neptune 3 Max 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Max | Elegoo Neptune 3 Max 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Max | Elegoo Neptune 3 Max 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Plus | Elegoo Neptune 3 Plus 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Plus | Elegoo Neptune 3 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Plus | Elegoo Neptune 3 Plus 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Plus | Elegoo Neptune 3 Plus 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Plus | Elegoo Neptune 3 Plus 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Pro | Elegoo Neptune 3 Pro 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Pro | Elegoo Neptune 3 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Pro | Elegoo Neptune 3 Pro 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Pro | Elegoo Neptune 3 Pro 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 3 Pro | Elegoo Neptune 3 Pro 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 | Elegoo Neptune 4 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 | Elegoo Neptune 4 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 | Elegoo Neptune 4 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 | Elegoo Neptune 4 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 | Elegoo Neptune 4 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Max | Elegoo Neptune 4 Max 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Max | Elegoo Neptune 4 Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Max | Elegoo Neptune 4 Max 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Max | Elegoo Neptune 4 Max 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Max | Elegoo Neptune 4 Max 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Plus | Elegoo Neptune 4 Plus 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Plus | Elegoo Neptune 4 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Plus | Elegoo Neptune 4 Plus 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Plus | Elegoo Neptune 4 Plus 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Plus | Elegoo Neptune 4 Plus 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Pro | Elegoo Neptune 4 Pro 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Pro | Elegoo Neptune 4 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Pro | Elegoo Neptune 4 Pro 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Pro | Elegoo Neptune 4 Pro 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune 4 Pro | Elegoo Neptune 4 Pro 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune X | Elegoo Neptune X 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune X | Elegoo Neptune X 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo Neptune X | Elegoo Neptune X 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo OrangeStorm Giga | Elegoo OrangeStorm Giga 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Elegoo OrangeStorm Giga | Elegoo OrangeStorm Giga 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Elegoo OrangeStorm Giga | Elegoo OrangeStorm Giga 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Elegoo OrangeStorm Giga | Elegoo OrangeStorm Giga 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Flashforge AD5X | Flashforge AD5X 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge AD5X | Flashforge AD5X 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge AD5X | Flashforge AD5X 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge AD5X | Flashforge AD5X 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Adventurer 3 Series | Flashforge Adventurer 3 Series 0.4 Nozzle | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig beide scheitern (W) |
| Flashforge Adventurer 3 Series | Flashforge Adventurer 3 Series 0.6 Nozzle | 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig beide scheitern (W) |
| Flashforge Adventurer 4 Series | Flashforge Adventurer 4 Series 0.3 Nozzle | 0.3 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 4 Series | Flashforge Adventurer 4 Series 0.4 Nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 4 Series | Flashforge Adventurer 4 Series 0.6 Nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 4 Series | Flashforge Adventurer 4 Series HS Nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M | Flashforge Adventurer 5M 0.25 Nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M | Flashforge Adventurer 5M 0.4 Nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M | Flashforge Adventurer 5M 0.6 Nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M | Flashforge Adventurer 5M 0.8 Nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M Pro | Flashforge Adventurer 5M Pro 0.25 Nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M Pro | Flashforge Adventurer 5M Pro 0.4 Nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M Pro | Flashforge Adventurer 5M Pro 0.6 Nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer 5M Pro | Flashforge Adventurer 5M Pro 0.8 Nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer A5 | Flashforge Adventurer A5 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer A5 | Flashforge Adventurer A5 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer A5 | Flashforge Adventurer A5 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Flashforge Adventurer A5 | Flashforge Adventurer A5 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Flashforge Artemis | Flashforge Artemis 0.4 Nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Creator 5 | Flashforge Creator 5 0.25 nozzle | 0.25 / 0.25 / 0.25 / 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Creator 5 | Flashforge Creator 5 0.4 nozzle | 0.4 / 0.4 / 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Creator 5 | Flashforge Creator 5 0.6 nozzle | 0.6 / 0.6 / 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Creator 5 | Flashforge Creator 5 0.8 nozzle | 0.8 / 0.8 / 0.8 / 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Flashforge Creator 5 Pro | Flashforge Creator 5 Pro 0.25 nozzle | 0.25 / 0.25 / 0.25 / 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Creator 5 Pro | Flashforge Creator 5 Pro 0.4 nozzle | 0.4 / 0.4 / 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Creator 5 Pro | Flashforge Creator 5 Pro 0.6 nozzle | 0.6 / 0.6 / 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Creator 5 Pro | Flashforge Creator 5 Pro 0.8 nozzle | 0.8 / 0.8 / 0.8 / 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Flashforge Guider 2s | Flashforge Guider 2s 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Flashforge Guider 3 Ultra | Flashforge Guider 3 Ultra 0.4 Nozzle | 0.4 | einfarbig abweichend (Z) · Stützen abweichend (Z) · zweifarbig abweichend (Z) |
| Flashforge Guider 3 Ultra | Flashforge Guider 3 Ultra 0.6 Nozzle | 0.6 | einfarbig abweichend (Z) · Stützen abweichend (Z) · zweifarbig abweichend (Z) |
| Flashforge Guider 3 Ultra | Flashforge Guider 3 Ultra 0.8 Nozzle | 0.8 | einfarbig abweichend (Z) · Stützen abweichend (Z) · zweifarbig abweichend (Z) |
| Flashforge Guider4 | Flashforge Guider4 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 | Flashforge Guider4 0.4 HF nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 | Flashforge Guider4 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 | Flashforge Guider4 0.6 HF nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 | Flashforge Guider4 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 | Flashforge Guider4 0.8 HF nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 Pro | Flashforge Guider4 Pro 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 Pro | Flashforge Guider4 Pro 0.4 HF nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 Pro | Flashforge Guider4 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 Pro | Flashforge Guider4 Pro 0.6 HF nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 Pro | Flashforge Guider4 Pro 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Flashforge Guider4 Pro | Flashforge Guider4 Pro 0.8 HF nozzle | 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa CORE One | Prusa CORE One 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa CORE One | Prusa CORE One 0.3 nozzle | 0.3 | einfarbig identisch · Stützen identisch |
| Prusa CORE One | Prusa CORE One 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa CORE One | Prusa CORE One 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Prusa CORE One | Prusa CORE One 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa CORE One | Prusa CORE One 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa CORE One HF | Prusa CORE One HF 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One HF | Prusa CORE One HF 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Prusa CORE One HF | Prusa CORE One HF 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa CORE One HF | Prusa CORE One HF 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa CORE One INDX 4T | Prusa CORE One INDX 4T HF 0.4 nozzle | 0.4 / 0.4 / 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa CORE One INDX 8T | Prusa CORE One INDX 8T HF 0.4 nozzle | 0.4 / 0.4 / 0.4 / 0.4 / 0.4 / 0.4 / 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa CORE One L | Prusa CORE One L 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa CORE One L | Prusa CORE One L 0.5 nozzle | 0.5 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One L | Prusa CORE One L 0.6 nozzle | 0.6 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One L | Prusa CORE One L 0.8 nozzle | 0.8 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One L HF | Prusa CORE One L HF 0.4 nozzle | 0.4 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One L HF | Prusa CORE One L HF 0.5 nozzle | 0.5 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One L HF | Prusa CORE One L HF 0.6 nozzle | 0.6 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One L HF | Prusa CORE One L HF 0.8 nozzle | 0.8 | einfarbig Ref. lehnt ab (P), Gegenprobe identisch · Stützen Ref. lehnt ab (P), Gegenprobe identisch |
| Prusa CORE One MMU3 | Prusa CORE One MMU3 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa CORE One MMU3 | Prusa CORE One MMU3 0.3 nozzle | 0.3 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa CORE One MMU3 | Prusa CORE One MMU3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa CORE One MMU3 | Prusa CORE One MMU3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa MINI | Prusa MINI 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa MINI | Prusa MINI 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MINI | Prusa MINI 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MINI | Prusa MINI 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MINI IS | Prusa MINIIS 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa MINI IS | Prusa MINIIS 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MINI IS | Prusa MINIIS 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MINI IS | Prusa MINIIS 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MK3.5 | Prusa MK3.5 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa MK3.5 | Prusa MK3.5 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MK3.5 | Prusa MK3.5 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MK3.5 | Prusa MK3.5 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MK3S | Prusa MK3S 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa MK3S | Prusa MK3S 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MK3S | Prusa MK3S 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MK3S | Prusa MK3S 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MK4 | Prusa MK4 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa MK4 | Prusa MK4 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MK4 | Prusa MK4 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MK4 | Prusa MK4 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MK4 MMU3 | Prusa MK4 MMU3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa MK4 MMU3 | Prusa MK4 MMU3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa MK4 MMU3 HF | Prusa MK4 MMU3 HF0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa MK4S | Prusa MK4S 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa MK4S | Prusa MK4S 0.3 nozzle | 0.3 | einfarbig identisch · Stützen identisch |
| Prusa MK4S | Prusa MK4S 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MK4S | Prusa MK4S 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Prusa MK4S | Prusa MK4S 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MK4S | Prusa MK4S 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MK4S HF | Prusa MK4S HF0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa MK4S HF | Prusa MK4S HF0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Prusa MK4S HF | Prusa MK4S HF0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa MK4S HF | Prusa MK4S HF0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa MK4S MMU3 | Prusa MK4S MMU3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa MK4S MMU3 | Prusa MK4S MMU3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa MK4S MMU3 HF | Prusa MK4S MMU3 HF0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa XL | Prusa XL 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Prusa XL | Prusa XL 0.3 nozzle | 0.3 | einfarbig identisch · Stützen identisch |
| Prusa XL | Prusa XL 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Prusa XL | Prusa XL 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Prusa XL | Prusa XL 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Prusa XL | Prusa XL 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Prusa XL 5T | Prusa XL 5T 0.25 nozzle | 0.25 / 0.25 / 0.25 / 0.25 / 0.25 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa XL 5T | Prusa XL 5T 0.3 nozzle | 0.3 / 0.3 / 0.3 / 0.3 / 0.3 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa XL 5T | Prusa XL 5T 0.4 nozzle | 0.4 / 0.4 / 0.4 / 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa XL 5T | Prusa XL 5T 0.5 nozzle | 0.5 / 0.5 / 0.5 / 0.5 / 0.5 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa XL 5T | Prusa XL 5T 0.6 nozzle | 0.6 / 0.6 / 0.6 / 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Prusa XL 5T | Prusa XL 5T 0.8 nozzle | 0.8 / 0.8 / 0.8 / 0.8 / 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q1 Pro | Qidi Q1 Pro 0.2 nozzle | 0.2 | einfarbig identisch · Stützen gleichwertig (R) |
| Qidi Q1 Pro | Qidi Q1 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen gleichwertig (R) |
| Qidi Q1 Pro | Qidi Q1 Pro 0.6 nozzle | 0.6 | einfarbig identisch · Stützen gleichwertig (R) |
| Qidi Q1 Pro | Qidi Q1 Pro 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) |
| Qidi Q2 | Qidi Q2 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q2 | Qidi Q2 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q2 | Qidi Q2 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q2 | Qidi Q2 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Qidi Q2C | Qidi Q2C 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q2C | Qidi Q2C 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q2C | Qidi Q2C 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi Q2C | Qidi Q2C 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Qidi X-CF Pro | Qidi X-CF Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Qidi X-Max | Qidi X-Max 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Qidi X-Max 3 | Qidi X-Max 3 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Qidi X-Max 3 | Qidi X-Max 3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Qidi X-Max 3 | Qidi X-Max 3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Qidi X-Max 3 | Qidi X-Max 3 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) |
| Qidi X-Max 4 | Qidi X-Max 4 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Max 4 | Qidi X-Max 4 0.4 nozzle | 0.4 | einfarbig gleichwertig (R) · Stützen identisch · zweifarbig identisch |
| Qidi X-Max 4 | Qidi X-Max 4 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Max 4 | Qidi X-Max 4 0.8 nozzle | 0.8 | einfarbig gleichwertig (R) · Stützen beide scheitern (T) · zweifarbig identisch |
| Qidi X-Plus | Qidi X-Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Qidi X-Plus 3 | Qidi X-Plus 3 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Qidi X-Plus 3 | Qidi X-Plus 3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Qidi X-Plus 3 | Qidi X-Plus 3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Qidi X-Plus 3 | Qidi X-Plus 3 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) |
| Qidi X-Plus 4 | Qidi X-Plus 4 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Plus 4 | Qidi X-Plus 4 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Plus 4 | Qidi X-Plus 4 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Plus 4 | Qidi X-Plus 4 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Qidi X-Plus 5 | Qidi X-Plus 5 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Plus 5 | Qidi X-Plus 5 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Plus 5 | Qidi X-Plus 5 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Plus 5 | Qidi X-Plus 5 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Qidi X-Smart 3 | Qidi X-Smart 3 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Qidi X-Smart 3 | Qidi X-Smart 3 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Qidi X-Smart 3 | Qidi X-Smart 3 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Qidi X-Smart 3 | Qidi X-Smart 3 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) |
| Qidi X-Smart 5 | Qidi X-Smart 5 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Smart 5 | Qidi X-Smart 5 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Smart 5 | Qidi X-Smart 5 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Qidi X-Smart 5 | Qidi X-Smart 5 0.8 nozzle | 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Snapmaker A250 | Snapmaker A250 (0.2 nozzle) | 0.2 | einfarbig identisch · Stützen identisch |
| Snapmaker A250 | Snapmaker A250 (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen identisch |
| Snapmaker A250 | Snapmaker A250 (0.6 nozzle) | 0.6 | einfarbig identisch · Stützen identisch |
| Snapmaker A250 | Snapmaker A250 (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen identisch |
| Snapmaker A250 BKit | Snapmaker A250 BKit (0.2 nozzle) | 0.2 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A250 BKit | Snapmaker A250 BKit (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A250 BKit | Snapmaker A250 BKit (0.6 nozzle) | 0.6 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A250 BKit | Snapmaker A250 BKit (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A250 Dual | Snapmaker A250 Dual (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual | Snapmaker A250 Dual (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual | Snapmaker A250 Dual (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual | Snapmaker A250 Dual (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual BKit | Snapmaker A250 Dual BKit (0.2 nozzle) | 0.2 / 0.2 | einfarbig gleichwertig (R) · Stützen identisch · zweifarbig identisch |
| Snapmaker A250 Dual BKit | Snapmaker A250 Dual BKit (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A250 Dual BKit | Snapmaker A250 Dual BKit (0.6 nozzle) | 0.6 / 0.6 | einfarbig gleichwertig (R) · Stützen identisch · zweifarbig identisch |
| Snapmaker A250 Dual BKit | Snapmaker A250 Dual BKit (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A250 Dual QS+B Kit | Snapmaker A250 Dual QS+B Kit (0.2 nozzle) | 0.2 / 0.2 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QS+B Kit | Snapmaker A250 Dual QS+B Kit (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QS+B Kit | Snapmaker A250 Dual QS+B Kit (0.6 nozzle) | 0.6 / 0.6 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QS+B Kit | Snapmaker A250 Dual QS+B Kit (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QSKit | Snapmaker A250 Dual QSKit (0.2 nozzle) | 0.2 / 0.2 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QSKit | Snapmaker A250 Dual QSKit (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QSKit | Snapmaker A250 Dual QSKit (0.6 nozzle) | 0.6 / 0.6 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 Dual QSKit | Snapmaker A250 Dual QSKit (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A250 QS+B Kit | Snapmaker A250 QS+B Kit (0.2 nozzle) | 0.2 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A250 QS+B Kit | Snapmaker A250 QS+B Kit (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A250 QS+B Kit | Snapmaker A250 QS+B Kit (0.6 nozzle) | 0.6 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A250 QS+B Kit | Snapmaker A250 QS+B Kit (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A250 QSKit | Snapmaker A250 QSKit (0.2 nozzle) | 0.2 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A250 QSKit | Snapmaker A250 QSKit (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A250 QSKit | Snapmaker A250 QSKit (0.6 nozzle) | 0.6 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A250 QSKit | Snapmaker A250 QSKit (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A350 | Snapmaker A350 (0.2 nozzle) | 0.2 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 | Snapmaker A350 (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 | Snapmaker A350 (0.6 nozzle) | 0.6 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 | Snapmaker A350 (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 BKit | Snapmaker A350 BKit (0.2 nozzle) | 0.2 | einfarbig gleichwertig (R) · Stützen identisch |
| Snapmaker A350 BKit | Snapmaker A350 BKit (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 BKit | Snapmaker A350 BKit (0.6 nozzle) | 0.6 | einfarbig gleichwertig (R) · Stützen identisch |
| Snapmaker A350 BKit | Snapmaker A350 BKit (0.8 nozzle) | 0.8 | einfarbig gleichwertig (R) · Stützen identisch |
| Snapmaker A350 Dual | Snapmaker A350 Dual (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual | Snapmaker A350 Dual (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual | Snapmaker A350 Dual (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual | Snapmaker A350 Dual (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual BKit | Snapmaker A350 Dual BKit (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual BKit | Snapmaker A350 Dual BKit (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual BKit | Snapmaker A350 Dual BKit (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual BKit | Snapmaker A350 Dual BKit (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual QS+B Kit | Snapmaker A350 Dual QS+B Kit (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual QS+B Kit | Snapmaker A350 Dual QS+B Kit (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual QS+B Kit | Snapmaker A350 Dual QS+B Kit (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual QS+B Kit | Snapmaker A350 Dual QS+B Kit (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen gleichwertig (R) · zweifarbig identisch |
| Snapmaker A350 Dual QSKit | Snapmaker A350 Dual QSKit (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual QSKit | Snapmaker A350 Dual QSKit (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual QSKit | Snapmaker A350 Dual QSKit (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 Dual QSKit | Snapmaker A350 Dual QSKit (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker A350 QS+B Kit | Snapmaker A350 QS+B Kit (0.2 nozzle) | 0.2 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 QS+B Kit | Snapmaker A350 QS+B Kit (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 QS+B Kit | Snapmaker A350 QS+B Kit (0.6 nozzle) | 0.6 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 QS+B Kit | Snapmaker A350 QS+B Kit (0.8 nozzle) | 0.8 | einfarbig identisch · Stützen identisch |
| Snapmaker A350 QSKit | Snapmaker A350 QSKit (0.2 nozzle) | 0.2 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A350 QSKit | Snapmaker A350 QSKit (0.4 nozzle) | 0.4 | einfarbig identisch · Stützen gleichwertig (R) |
| Snapmaker A350 QSKit | Snapmaker A350 QSKit (0.6 nozzle) | 0.6 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker A350 QSKit | Snapmaker A350 QSKit (0.8 nozzle) | 0.8 | einfarbig gleichwertig (R) · Stützen gleichwertig (R) |
| Snapmaker Artisan | Snapmaker Artisan (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker Artisan | Snapmaker Artisan (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker Artisan | Snapmaker Artisan (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker Artisan | Snapmaker Artisan (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker J1 | Snapmaker J1 (0.2 nozzle) | 0.2 / 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker J1 | Snapmaker J1 (0.4 nozzle) | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker J1 | Snapmaker J1 (0.6 nozzle) | 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker J1 | Snapmaker J1 (0.8 nozzle) | 0.8 / 0.8 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker U1 | Snapmaker U1 (0.2 nozzle) | 0.2 / 0.2 / 0.2 / 0.2 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker U1 | Snapmaker U1 (0.4 nozzle) | 0.4 / 0.4 / 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker U1 | Snapmaker U1 (0.4+0.6 nozzle) | 0.4 / 0.4 / 0.6 / 0.6 | einfarbig Ref. lehnt ab (B) · Stützen Ref. lehnt ab (B) · zweifarbig Ref. lehnt ab (B) |
| Snapmaker U1 | Snapmaker U1 (0.6 nozzle) | 0.6 / 0.6 / 0.6 / 0.6 | einfarbig identisch · Stützen identisch · zweifarbig identisch |
| Snapmaker U1 | Snapmaker U1 (0.8 nozzle) | 0.8 / 0.8 / 0.8 / 0.8 | einfarbig identisch · Stützen beide scheitern (T) · zweifarbig identisch |
| Sovol SV01 | Sovol SV01 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Sovol SV01 Pro | Sovol SV01 Pro 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Sovol SV02 | Sovol SV02 0.4 nozzle | 0.4 / 0.4 | einfarbig identisch · Stützen identisch · zweifarbig identisch · Namen ≠ flach (U) |
| Sovol SV05 | Sovol SV05 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Sovol SV06 | Sovol SV06 0.4 High-Speed nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol SV06 | Sovol SV06 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Sovol SV06 ACE | Sovol SV06 ACE 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Sovol SV06 ACE | Sovol SV06 ACE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol SV06 ACE | Sovol SV06 ACE 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Sovol SV06 ACE | Sovol SV06 ACE 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Sovol SV06 Plus | Sovol SV06 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Sovol SV06 Plus ACE | Sovol SV06 Plus ACE 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol SV07 | Sovol SV07 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol SV07 Plus | Sovol SV07 Plus 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch · Namen ≠ flach (U) |
| Sovol SV08 | Sovol SV08 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Sovol SV08 | Sovol SV08 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol SV08 | Sovol SV08 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Sovol SV08 | Sovol SV08 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Sovol SV08 MAX | Sovol SV08 MAX 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Sovol SV08 MAX | Sovol SV08 MAX 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol SV08 MAX | Sovol SV08 MAX 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Sovol SV08 MAX | Sovol SV08 MAX 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Sovol SV08 MAX | Sovol SV08 MAX 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.2 Hardened Steel nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.4 Hardened Steel nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.6 Hardened Steel nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.8 Hardened Steel nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 1.0 Hardened Steel nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Sovol Zero | Sovol Zero 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron 0.1 | Voron 0.1 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron 2.4 250 | Voron 2.4 250 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron 2.4 300 | Voron 2.4 300 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron 2.4 350 | Voron 2.4 350 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron Switchwire 250 | Voron Switchwire 250 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron Trident 250 | Voron Trident 250 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron Trident 300 | Voron Trident 300 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.15 nozzle | 0.15 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.2 nozzle | 0.2 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.25 nozzle | 0.25 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.4 nozzle | 0.4 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.5 nozzle | 0.5 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.6 nozzle | 0.6 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 0.8 nozzle | 0.8 | einfarbig identisch · Stützen identisch |
| Voron Trident 350 | Voron Trident 350 1.0 nozzle | 1.0 | einfarbig identisch · Stützen identisch |
