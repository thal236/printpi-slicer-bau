# Orca-Variante von printpi-slicer (v2.5.4-pp1) – Bericht

Stand: 25.12.2026, Zweig `claude/orca-schlank`, PR #15. **Nichts davon ist an einem Drucker getestet.**
Alle Aussagen hier stützen sich auf den Quelltext von OrcaSlicer v2.5.4 oder auf die genannten Actions-Läufe
(Workflow `orca`, <https://github.com/thal236/printpi-slicer-bau/actions/workflows/orca.yml>). Die Zahlen stammen, wo
nichts anderes steht, aus dem Lauf **51849762801** (Commit `8493c76`); der ganze Probe-Bericht steht dort im Protokoll
des Schritts „Probe-Slices und Vergleich“ und in der Laufzusammenfassung. Zuletzt bestätigt (alle Pflichtfälle in
Ordnung) durch Lauf 51850886899 (Commit `99b6e67`, nur Beschreibungstexte geändert).

> Nachtrag pp5 (PR #20): Fehlende Filamentfarben füllt das Programm jetzt wie das Orca-CLI mit `#FFFFFF` auf (statt
> `#000000`, `#C12E1F` …, Punkt 7 in Abschnitt 2); damit sind auch die Mehrfarb-Vergleiche ohne Farbangabe identisch.
> Auf Druckern mit `printer_structure` = `i3` werden Teile längs zur Y-Achse gedreht wie beim CLI. Im Paket sind dazu
> Voron, Anycubic, Flashforge; alle 565 Druckerprofile der neun Hersteller sind gegen das amtliche Programm geprobt.
> Siehe `docs/ORCA_PP5.md`.
>
> Nachtrag pp2/pp3 (PR #17): `--duesen` gibt es inzwischen auch hier (Düsenplan für gemischte Düsen), `--koepfe`
> stellt auch gemalte Flächen um, es gibt zwei Patches an OrcaSlicer. Siehe `docs/ORCA_PP2.md`; dieser Bericht
> beschreibt den Stand pp1.

## Kurzfassung

| Frage | Antwort | Beleg |
|---|---|---|
| Baut es für arm64 ohne Fenster, GTK, OpenGL, Netz? | ja. Dynamisch gebunden nur libstdc++, libz, libm, libgcc_s, libc | Lauf 51849762801, Schritt „Paket schnüren“ |
| Slict ein Würfel? | ja, bei allen 9 Druckern der Probe | Lauf 51849762801 |
| Gleicher G-Code wie das amtliche OrcaSlicer v2.5.4? | einfarbig: Befehl für Befehl identisch bei allen 9 Druckern (K2 nur mit einem Wert im erlaubten Bereich, sonst lehnt das amtliche Programm das K2-Profil ab); auch das mittlere und das große Modell | Vergleichstabelle unten |
| Mehrfarbig? | geht bei allen 9 Druckern. Bei gleichen Filamentfarben identisch mit dem amtlichen Programm (U1 mit 2 und 4 Köpfen, Elegoo, CORE One, Qidi, SV08, K2 Plus) | Vergleichstabelle unten |
| Kopfzuordnung am U1? | ja: `--koepfe` legt fest, welcher Kopf welches Filament druckt; belegt an den T-Befehlen je Objekt. Nicht mit gemalten Mehrfarb-Flächen | Abschnitt 6 |
| Speicher unter 600 MB? | Würfel 47 MB, mittleres Modell rund 205 MB, **großes Modell (1,9 Mio. Dreiecke, Baumstützen) 774–784 MB – Ziel verfehlt** (amtliches Programm: 813–841 MB) | Abschnitt 7 |
| Größe | Programm 49,4 MB (ohne Symbole), Paket 13,8 MB (tar.xz), entpackt 82 MB | Abschnitt 7 |

- Grundlage: OrcaSlicer <https://github.com/OrcaSlicer/OrcaSlicer>, Tag `v2.5.4`,
  Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c` (13.12.2026), Lizenz AGPL-3.0.
- Programm: `orca/programm/printpi-slicer.cpp` (+ gemeinsamer Vorschau-Renderer `schlank/vorschau.cpp`, unverändert).
- Bau: `.github/workflows/orca.yml`, läuft nur bei Änderungen unter `orca/**` oder an sich selbst.
- Der Bambu-Bau (`schlank/`, `skripte/`, `bau.yml`) ist unverändert.

## 1. Unterschiede der libslic3r (Orca v2.5.4 gegen Bambu Studio, soweit `schlank/` sie benutzt)

Orca hat den Mehrdüsen-Unterbau von Bambu Studio übernommen (`filament_map`, `nozzle_volume_type`,
`MultiNozzleUtils`, `construct_full_config` mit denselben Parametern). Darum sind die Unterschiede klein.

| Bereich | Bambu Studio (wie in `schlank/` benutzt) | OrcaSlicer v2.5.4 | Folge für das Programm |
|---|---|---|---|
| Profile | JSON mit `inherits`/`include`, ein Hersteller (`BBL`) | gleiches Format; Filamente erben teils aus dem Nachbarordner `OrcaFilamentLibrary` („Generic PLA @System“); Profile liegen teils in Unterordnern (`Elegoo/machine/ECC/…`); Dateien vom Typ `machine_model` tragen denselben `name`-Schlüssel | Lader sucht Filament-Eltern auch in `OrcaFilamentLibrary`, überspringt `machine_model` |
| Profile | `nozzle_diameter` ist `ConfigOptionFloatsNullable` | `ConfigOptionFloats` | Typ angepasst |
| Profile | `PresetBundle::construct_full_config(…, filament_maps, filament_volume_maps)` | gleiche Signatur (`PresetBundle.hpp` 243) | unverändert; bei mehreren Köpfen wird die Zuordnung Filament→Kopf mitgegeben, weil danach die Filament-Variante gewählt wird (U1: Standard/High Flow je Kopf) |
| Profile | Düsenplan `--duesen` für H2C/H3C/P3C (`schlank/duesen.cpp`) | Bambu-Profile nicht im Paket | `--duesen` entfällt (Exit 2 mit Hinweis), dafür `--koepfe` |
| Anordnen | `update_arrange_params(params, cfg, …)`, `get_shrink_bedpts(cfg, …)` (Referenz) | Einstellungen als Zeiger; `update_arrange_items(selected, unselected, &cfg, params)` fasst die Schritte zusammen (`Arrange.hpp` 215–235), so ruft es auch das Orca-CLI (`OrcaSlicer.cpp` 6011) | Aufruf angepasst |
| 3MF lesen | `Model::read_from_file(…, PlateDataPtrs*, …)` | gleich (`Model.hpp` 1780) | unverändert |
| 3MF schreiben | `store_bbs_3mf(StoreParams&)`, `StoreParams::path` ist `const char*`; `PlateData` hat `support_material_on_wipe_tower`, `pause_printing` | `StoreParams::path` ist `std::string`; die beiden Felder gibt es nicht | drei Zeilen angepasst |
| Slicen | `print.set_BBL_Printer(bool)` | `print.is_BBL_printer() = bool`, und zwar **vor** `validate()` (Orca-CLI 7022–7041) | angepasst |
| Slicen | `first_layer_wipe_tower_corners()` liefert `std::vector<Point>` | liefert `Points` mit TBB-Allokator | Typ angepasst |
| Export | Vorschaubilder nur in der `.gcode.3mf` | zusätzlich im G-Code als Kommentarblock, wenn der Drucker kein Bambu ist und das Profil `thumbnails` setzt (`GCode.cpp` 4345–4357); das Orca-CLI selbst übergibt keinen Bild-Rückruf (`OrcaSlicer.cpp` 7225), sein G-Code hat also keine Bilder | Programm übergibt einen Rückruf mit dem eigenen Software-Renderer |
| Netz | libslic3r verweist auf `Http` und `BBL_Encrypt` (leere Platzhalter in `schlank/ohne_netz.cpp`) | libslic3r hat keine solchen Verweise (Suche nach `Http::`, `BBL_Encrypt`, `Http.hpp` und curl-Includes in `src/libslic3r`: kein Treffer; einziger Verweis nach `slic3r/`: `FlushVolCalc.cpp` nutzt `RGB2HSV` aus `slic3r/Utils/ColorSpaceConvert.cpp`; diese Datei ruft sonst niemand in libslic3r auf, sie wird nicht mitgelinkt) | `ohne_netz.cpp` entfällt, kein curl im Linkbefehl |
| Bau | `libslic3r/Log.hpp` | gibt es nicht | Include entfernt |
| Bau | nanosvg-Implementierung in eigener Datei | wie Orcas `OrcaSlicer_profile_validator.cpp`: `#define NANOSVG_IMPLEMENTATION` vor den libslic3r-Headern | ins Programm gezogen |
| Bau | Abhängigkeiten über `BuildLinux.sh`/`deps`, gcc, x86-Schalter-Filter nötig | amtliches `build_linux.sh -d`, clang + lld; Orca baut arm64 selbst (`build_all.yml`: `ubuntu-24.04-arm`), kein Filter nötig | eigene Skripte `orca/skripte/deps.sh`, `bauen.sh` |
| Bau | Kommandozeile des Originals braucht GUI-Klassen | ebenso (`OrcaSlicer.cpp` bindet `slic3r/GUI/PartPlate.hpp`, `GLCanvas3D.hpp`, `Plater.hpp` … ein) | eigenes Programm nötig, wie bei Bambu |

### Entscheidung: angepasste Kopie

`orca/programm/printpi-slicer.cpp` ist eine **angepasste Kopie** von `schlank/printpi-slicer.cpp`, kein gemeinsamer
Quelltext mit Weichen. Gründe:

- Der Bambu-Bau soll unverändert bleiben; gemeinsamer Code hieße, `schlank/` anzufassen.
- Mehr als die Hälfte von `schlank/` ist der Bambu-Düsenplan (`duesen.cpp`, 65 KB neben 53 KB Hauptprogramm), der hier
  nicht gebraucht wird.
- Die Unterschiede sind über die Datei verstreute Einzeiler; Weichen (`#ifdef`) machten beide Fassungen schwerer lesbar.
- Wirklich gemeinsam und ohne libslic3r ist nur der Vorschau-Renderer; der wird beim Bau unverändert aus `schlank/`
  kopiert (`orca/skripte/bauen.sh`).

Preis: Fehlerkorrekturen am gemeinsamen Teil (Profil-Lader, Platzieren, Turm-Prüfung) müssen in beiden Dateien
nachgezogen werden. `diff schlank/printpi-slicer.cpp orca/programm/printpi-slicer.cpp` zeigt den Abstand.

## 2. Aufruf: was printpi ändern muss

Gleich wie heute:

```
printpi-slicer --profile-dir <resources/profiles/Hersteller> [--resources <resources>] --machine <name> --process <name> \
  --filament <name> [--filament …] --out <datei.gcode|datei.gcode.3mf> [--log N] <modell.stl|modell.3mf>
```

Exitcodes wie heute: 0 ok, 2 Parameter, 3 Profil, 4 Modell, 5 Bett/Platz, 6 Prüfung, 7 Slicen, 8 Export.
Exit 9 (H2C ohne Düsenplan) kommt in dieser Fassung nicht vor.

Was sich ändert:

1. **`--profile-dir` ist der Ordner des Herstellers**, nicht mehr immer `…/profiles/BBL`:
   `…/profiles/Snapmaker`, `…/profiles/Elegoo`, `…/profiles/Prusa`, `…/profiles/Qidi`, `…/profiles/Sovol`,
   `…/profiles/Creality`. Daneben muss `…/profiles/OrcaFilamentLibrary` liegen (ist im Paket).
2. **Profilnamen sind die von OrcaSlicer**, z. B. `Snapmaker U1 (0.4 nozzle)`, `0.20 Standard @Snapmaker U1 (0.4 nozzle)`,
   `Snapmaker PLA`. Passenden Prozess und Filament nennt das Druckerprofil selbst (`default_print_profile`,
   `default_filament_profile`).
3. **`--duesen` gibt es nicht** (Exit 2). Für Drucker mit mehreren Köpfen: `--koepfe 1,2,3,4` = Kopf je Filament
   (1-basiert, Reihenfolge wie `--filament`), jeder Kopf höchstens einmal. `--filament X --koepfe 3` druckt einfarbig
   mit Kopf 3. Ohne `--koepfe` druckt Filament n auf Kopf n. Mehr Filamente als Köpfe: Exit 6.
4. **Vorschaubild**: bei `--out x.gcode` steht es jetzt im G-Code selbst (Block `; thumbnail begin BxH …`), in den
   Größen aus dem Druckerprofil. Klipper/Moonraker lesen das so. `--out x.gcode.3mf` geht weiter und enthält die Bilder
   wie bei Bambu; ob ein Nicht-Bambu-Drucker eine `.gcode.3mf` annimmt, ist Sache des Druckers – für die Drucker hier ist
   `.gcode` das übliche Format.
5. **Merktexte** in `--version`: `printpi-orca-v1`, `printpi-projektwerte-v1`, `printpi-koepfe-v1`,
   `printpi-gcode-vorschau-v1`. Die Bambu-Merktexte (`printpi-duesen-…`, `printpi-werkzeug-v1`) fehlen hier absichtlich.
6. Die stdout-Zeilen (`Fertig:`, `Geschaetzte Druckzeit:`, `Filament:`, `Rechenzeit:`, `Turm:`) sind gleich.
7. **Mehrfarbig: die Filamentfarben mitgeben.** OrcaSlicer rechnet die Spülmenge je Wechsel aus den beiden Farben. Das
   Programm tut dasselbe; die Farben kommen als Projektwert in der `--process`-Datei:
   `"filament_colour": ["#F2754E", "#FFFFFF"]` (eine Farbe je Filament, in der Reihenfolge der `--filament`; mit
   `--koepfe` in der Reihenfolge der Köpfe, also eine je Platz bis zum höchsten benutzten Kopf). Ohne Angabe gelten
   Vorgabefarben (`#F2754E`, `#000000`, `#C12E1F`, `#0A2989` …) – dann wird meist mehr gespült als nötig, nie gar nicht.
   Wer die Mengen selbst kennt, gibt stattdessen `"flush_volumes_matrix"` (mm³, zeilenweise von→nach, vor dem Faktor
   `flush_multiplier`, Filamente² × Extruder Werte) mit. Falsche Anzahl = Exit 2.
8. **Turm**: Liegt Orcas Vorgabe-Position neben dem Bett (CORE One), schiebt das Programm den Turm ins Bett und meldet
   das auf stderr. Eine eigene Position (`wipe_tower_x`/`wipe_tower_y` in der `--process`-Datei) wird wie in der
   Bambu-Fassung streng geprüft (Exit 2/6).
9. **3MF ohne Platte wird neu angeordnet**, 3MF mit Platte behält die Lage (wie in der Bambu-Fassung).

## 3. Pflege bei neuen Orca-Versionen

1. In `.github/workflows/orca.yml` `ORCA_TAG`, `ORCA_COMMIT` (aus `git ls-remote --tags`) und `PRINTPI_VERSION`
   (`<tag>-pp1`) ändern. Der Commit wird beim Holen geprüft; passt er nicht, bricht der Lauf ab.
2. `orca/referenz.txt`: Prüfsumme des neuen amtlichen AppImage eintragen (der erste Lauf mit leerer Datei hält sie in
   `ergebnis/referenz.md` fest).
3. Lauf abwarten. Der Abhängigkeits-Cache hängt am Tag und baut einmal neu (Dauer siehe Messwerte).
4. Bricht `printpi-slicer bauen` ab: die Meldung nennt die Zeile. Erfahrungsgemäß ändern sich Signaturen in
   `PresetBundle::construct_full_config`, `StoreParams`/`PlateData` (`Format/bbs_3mf.hpp`), `Arrange.hpp`, `Print.hpp`.
   Dieselben Stellen sind in der Tabelle oben aufgeführt.
5. Vergleichstabelle im Lauf lesen: jeder Drucker muss einfarbig slicen (Pflichtfall), der G-Code soll der Referenz
   gleichen.
6. Neue Hersteller: Ordnernamen in `orca/hersteller.txt` ergänzen, Drucker in `orca/faelle.json`.

7. Meldet der Linker `duplicate symbol RGB2HSV`: Orca hat die Funktion nach libslic3r gezogen; dann den Block am
   Anfang von `orca/programm/printpi-slicer.cpp` löschen.
8. Die Spülmengen-Rechnung (`berechne_spuelmengen`) ist Orcas Rechnung aus `OrcaSlicer.cpp` und `Plater.cpp`
   nachgebaut. Ändert Orca sie, zeigt das die Gegenprobe „mit den Farben der Referenz“ in der Vergleichstabelle.

Eine automatische Wochenprüfung wie `neue-version.yml` gibt es für Orca noch nicht (offen, siehe unten).

## 4. Bau in Actions

| Schritt | Dauer | Beleg |
|---|---|---|
| Abhängigkeiten (amtliches `build_linux.sh -d`, clang + lld), einmal je Orca-Tag, danach Cache (904 MB) | 37 min | Lauf 51833925705 |
| libslic3r ohne GUI, einmal je Bauskript/Tag, danach Cache | 10 min | Lauf 51836970396 |
| `printpi-slicer` übersetzen und linken | unter 1 min | Lauf 51849762801 |
| ganzer Lauf mit beiden Caches (Systempakete, Bau, Paket, Referenz holen, alle Probe-Slices) | rund 5 min | Lauf 51849762801 (21:21:14–21:25:57 UTC) |

Fehler unterwegs und ihre Behebung: falscher Include-Pfad der Versionsdatei (Lauf 51836970396), Paketskript brach ohne
Patches ab (51840036665), Programm hing über OpenCASCADE an libX11 (51840949384; seit `-Wl,--as-needed` nicht mehr),
Turm beim CORE One neben dem Bett (51840949384, Exit 6; seitdem wird er verschoben), `--koepfe` wirkte nicht auf die
T-Befehle (51840949384; seitdem belegt die Option die Filamentplätze um).

Orcas Quelltext wird nicht geändert, es gibt keine Patches. Dazu kommt nur eine Zeile `add_subdirectory(printpi-slicer)`
in `src/CMakeLists.txt` (macht `orca/skripte/bauen.sh`), gebaut wird mit `-DSLIC3R_GUI=OFF` nur das Ziel `printpi-slicer`.

## 5. Vergleich mit dem amtlichen OrcaSlicer

**Referenz**: `OrcaSlicer_Linux_AppImage_Ubuntu2404_aarch64_V2.5.4.AppImage` aus dem amtlichen Release v2.5.4,
196 995 592 Byte, SHA256 `e776090e702561546c2efb37f87de89622e966005c461285238417a09b072ec1` (selbst berechnet, gleich
der Angabe von GitHub; steht in `orca/referenz.txt`, der Lauf bricht bei Abweichung ab). Das AppImage lässt sich ohne
Fenster nutzen: entpackt mit `--appimage-extract`, Start über `squashfs-root/AppRun --slice 0 --load-settings … 
--load-filaments … --outputdir … --export-3mf …`, kein `DISPLAY` gesetzt (Lauf 51840949384 und alle späteren).

Beide Programme bekommen dieselben Profile (Vererbung vorher aufgelöst, `orca/skripte/probe.py`) und dasselbe Modell.
Verglichen werden alle Befehlszeilen ohne Kommentare, dazu Schichten, Filament, Zeit, Temperaturbefehle, Start- und
Endcode, Werkzeugwechsel. „identisch“ heißt: keine einzige Befehlszeile verschieden.

Lauf 51849762801, Angaben „printpi / Referenz“, wo sie sich unterscheiden:

| Fall | Schichten | Filament mm | Druckzeit s | Temperatur­befehle | Startcode Zeilen | Endcode Zeilen | Werkzeugwechsel | abweichende Befehlszeilen | Urteil |
|---|---|---|---|---|---|---|---|---|---|
| U1 Würfel | 100 | 1217,61 | 905 | 16 | 93 | 3 | T0×3 | 0 | identisch |
| U1 zweifarbig | 75 | 2719,30 | 1680 | 245 | 105 | 3 | T0×41, T1×38 | 0 | identisch |
| U1 vierfarbig | 75 | 6887,57 | 4705 | 917 | 105 | 3 | T0×78, T1×75, T2×38, T3×38 | 0 | identisch |
| U1 mittleres Modell | 250 | 8529,94 | 3940 | 16 | 92 | 3 | T0×3 | 0 | identisch |
| U1 großes Modell | 250 | 16159,98 | 9920 | 16 | 92 | 3 | T0×3 | 0 | identisch |
| Centauri Carbon Würfel | 100 | 1351,65 | 603 | 8 | 49 | 27 | T0×1 | 0 | identisch |
| Centauri Carbon zweifarbig, Vorgabefarben | 75 | 6456,73 / 6400,85 | 3923 / 3916 | 9 | 55 / 56 | 27 | T0×39, T1×38 | 269 | abweichend (nur Spülmenge, andere Vorgabefarbe) |
| Centauri Carbon zweifarbig, Farben der Referenz | 75 | 6400,85 | 3916 | 9 | 56 | 27 | T0×39, T1×38 | 0 | identisch |
| Centauri Carbon mittleres Modell | 250 | 8659,49 | 4045 | 8 | 48 | 27 | T0×1 | 0 | identisch |
| Centauri Carbon großes Modell | 250 | 16682,48 | 10268 | 8 | 48 | 27 | T0×1 | 0 | identisch |
| Centauri Carbon 2 Würfel | 100 | 1332,67 | 635 | 8 | 37 | 13 | T0×1 | 0 | identisch |
| Centauri Carbon 2 zweifarbig, Vorgabefarben | 75 | 6437,99 / 6382,12 | 6865 | 9 | 42 | 13 | T0×39, T1×38 | 150 | abweichend (nur Spülmenge) |
| Centauri Carbon 2 zweifarbig, Farben der Referenz | 75 | 6382,12 | 6865 | 9 | 42 | 13 | T0×39, T1×38 | 0 | identisch |
| CORE One Würfel | 100 | 1252,12 | 1147 | 12 | 64 | 11 | keine | 0 | identisch |
| CORE One zweifarbig | 75 | 2536,42 | 1675 | 13 | 71 | 11 | T0×38, T1×38 | 0 | identisch |
| Qidi Q2 Würfel | 100 | 1228,79 | 949 | 7 | 42 | 16 | T0×1 | 0 | identisch |
| Qidi Q2 zweifarbig, Vorgabefarben | 75 | 9666,28 / 9306,53 | 9796 / 9729 | 306 | 45 | 16 | T0×39, T1×38 | 17153 | abweichend (nur Spülmenge) |
| Qidi Q2 zweifarbig, Farben der Referenz | 75 | 9306,53 | 9729 | 306 | 45 | 16 | T0×39, T1×38 | 0 | identisch |
| Qidi X-Plus 4 Würfel | 100 | 1220,61 | 919 | 7 | 33 | 13 | T0×1 | 0 | identisch |
| Qidi X-Plus 4 zweifarbig, Vorgabefarben | 75 | 11968,74 / 11593,40 | 5481 / 5393 | 306 | 35 | 13 | T0×39, T1×38 | 1189 | abweichend (nur Spülmenge) |
| Qidi X-Plus 4 zweifarbig, Farben der Referenz | 75 | 11593,40 | 5393 | 306 | 35 | 13 | T0×39, T1×38 | 0 | identisch |
| Sovol SV08 Würfel | 100 | 1184,38 | 621 | 6 | 45 | 2 | keine | 0 | identisch |
| Sovol SV08 zweifarbig, Vorgabefarben | 75 | 4888,02 / 4484,32 | 3895 / 3751 | 8 | 43 | 2 | T0×38, T1×38 | 77537 | abweichend (nur Spülmenge, dadurch anderer Turm) |
| Sovol SV08 zweifarbig, Farben der Referenz | 75 | 4484,32 | 3751 | 8 | 43 | 2 | T0×38, T1×38 | 0 | identisch |
| Creality K2 Würfel | – | – | – | – | – | – | – | – | Referenz bricht ab (siehe unten); printpi-slicer slict |
| Creality K2 Würfel, ein Wert angepasst | 100 | 1209,16 | 658 | 5 | 27 | 2 | T0×1 | 0 | identisch |
| Creality K2 zweifarbig | – | – | – | – | – | – | – | – | Referenz bricht ab; printpi-slicer slict (75 Schichten, T0×39, T1×38) |
| Creality K2 Plus Würfel | 125 | 1208,91 | 658 | 5 | 28 | 2 | T0×1 | 0 | identisch |
| Creality K2 Plus zweifarbig | 93 | 2966,91 | 6711 | 99 | 32 | 2 | T0×48, T1×47 | 0 | identisch |

Was man dazu wissen muss (alles aus den Läufen belegt):

- **Creality K2**: Das amtliche Programm lehnt das mitgelieferte K2-Profil ab: `retraction_distances_when_cut: 30 not
  in range [10, 18]`, Exit 238 (= −18, „invalid values in 3mf/config“). `printpi-slicer` prüft diesen Bereich nicht und
  slict. Mit dem Wert 18 für beide ist der G-Code identisch. Ob 30 am Drucker richtig ist, sagt das nicht.
- **Vorgabefarben**: Ohne Farbangabe nimmt das amtliche Programm für das zweite Filament Weiß (`#FFFFFF`), unseres
  Schwarz (`#000000`). Daraus folgen andere Spülmengen (z. B. Centauri Carbon: 210/585 mm³ bei uns, rund 503/273 beim
  amtlichen, jeweils vor dem Faktor 0,3). Bekommt unser Programm dieselben Farben, ist alles identisch. Bei U1, CORE
  One und K2 Plus wirkt sich die Spülmenge auf den G-Code nicht aus, dort ist es schon ohne Angabe identisch.
- **Gleiche Lage**: Für den Mehrfarb-Vergleich bekommt unser Programm die 3MF mit Plattenblock, das amtliche dieselbe
  Geometrie ohne. Grund: das amtliche Programm übernimmt die Lage aus einer 3MF ohne Platte unverändert und verschiebt
  eine mit Platte um den halben Unterschied der Bettgröße (Läufe 51842360538, 51844692513); unseres ordnet eine 3MF
  ohne Platte neu an. So liegen die Teile bei beiden gleich.
- **Turm beim amtlichen Programm**: Es schaltet den Turm ab, wenn alle Filamentprofile denselben Namen tragen
  (`OrcaSlicer.cpp` 2556, Lauf 51843584217: „Turm ja / nein“). Im Vergleich hat darum jedes Filament eine Kopie mit
  eigenem Namen. Unser Programm lässt den Turm an, wie es das Prozessprofil sagt.
- **Vorschaubilder**: Der G-Code des amtlichen Kommandozeilenprogramms enthält keine (es übergibt keinen Bild-Rückruf,
  `OrcaSlicer.cpp` 7225). Unserer enthält sie; sie sind Kommentare und zählen im Vergleich nicht mit.
- Die Druckzeit im Kopf des G-Codes und alle `M73`-Fortschrittszeilen stimmen in den identischen Fällen ebenfalls
  (sie sind Befehlszeilen und wären sonst als Abweichung gezählt).

## 6. Drucker, einfarbig und mehrfarbig

Einfarbig, Würfel 20 mm, Prozess und Filament = Vorgabe des Druckerprofils, Aufruf mit Profil**namen** (Lauf 51849762801):

| Drucker | Prozess | Filament | G-Code-Art | Exit | Schichten | Druckzeit s | Vorschau im G-Code |
|---|---|---|---|---|---|---|---|
| Snapmaker U1 (0.4 nozzle) | 0.20 Standard @Snapmaker U1 (0.4 nozzle) | Snapmaker PLA | klipper | 0 | 100 | 905 | PNG 48×48, 300×300 |
| Elegoo Centauri Carbon 0.4 nozzle | 0.20mm Standard @Elegoo CC 0.4 nozzle | Elegoo PLA @ECC | klipper | 0 | 100 | 603 | PNG 144×144 |
| Elegoo Centauri Carbon 2 0.4 nozzle | 0.20mm Standard @Elegoo CC2 0.4 nozzle | Elegoo PLA @ECC2 | klipper | 0 | 100 | 635 | PNG 144×144 |
| Prusa CORE One 0.4 nozzle | 0.20mm SPEED @CORE One 0.4 | Prusament PLA @CORE One | marlin2 | 0 | 100 | 1147 | QOI 16×16, 313×173, 440×240, 480×240; PNG 640×480 |
| Qidi Q2 0.4 nozzle | 0.20mm Standard @Qidi Q2 | QIDI PLA Rapido @Qidi Q2 0.4 nozzle | klipper | 0 | 100 | 949 | PNG 150×150 |
| Qidi X-Plus 4 0.4 nozzle | 0.20mm Standard @Qidi XPlus4 | Generic PLA @Qidi X-Plus 4 0.4 nozzle | klipper | 0 | 100 | 919 | PNG 272×272, 96×96 |
| Sovol SV08 0.4 nozzle | 0.20mm Standard @Sovol SV08 0.4 nozzle | Generic PLA @Sovol SV08 | klipper | 0 | 100 | 621 | PNG 300×300, 400×300, 32×32 |
| Creality K2 0.4 nozzle | 0.20mm Standard @Creality K2 0.4 nozzle | Generic PLA @Creality K2-all | klipper | 0 | 100 | 658 | PNG 96×96, 300×300 |
| Creality K2 Plus 0.4 nozzle | 0.16mm Optimal @Creality K2 Plus 0.4 nozzle | Generic PLA @Creality K2-all | klipper | 0 | 125 | 658 | PNG 300×300, 96×96 |

- Bei allen neun ist der G-Code mit Profilnamen gleich dem mit vorab aufgelösten Profilen: der eigene Profil-Lader
  (Vererbung, `include`, Filamentbibliothek) löst richtig auf.
- Die Bildgrößen kommen aus der Einstellung `thumbnails` des Druckerprofils. Geprüft ist: Block vorhanden, Größe
  stimmt, PNG lesbar. Die QOI-Bilder des CORE One sind nur auf Vorhandensein geprüft. Ob das Druckerdisplay sie
  anzeigt, ist ungeprüft.
- `.gcode.3mf` geht bei allen neun und enthält `plate_1.png` (512×512) und die vier weiteren Bilder.
- Weitere Varianten dieser Hersteller (andere Düsen, K2 Pro/SE, CORE One L/MMU3/INDX, SV08 MAX, weitere Qidi) sind im
  Paket, aber nicht einzeln geslict.

### Mehrfarbig

Jeder der neun Drucker slict zwei Würfel mit zwei Filamenten (Exit 0, 75 bzw. 93 Schichten, Turm, Werkzeugbefehle
`T0`/`T1`). Bei den Druckern mit einem Kopf heißt `T<n>` „Filament n aus dem Wechsler“ (Elegoo, Qidi Box, Creality CFS,
Prusa MMU …); ob das Gerät einen Wechsler hat und was dessen Wechsel-G-Code braucht, steht im Druckerprofil und ist
hier nicht geprüft.

### Kopfzuordnung am Snapmaker U1 (vier Köpfe)

Befund aus dem Quelltext und Lauf 51840949384: OrcaSlicer kennt bei Nicht-Bambu-Druckern **keine freie Zuordnung
Filament→Kopf**. Der Werkzeugbefehl `T<n>` ist immer der Filamentplatz n; `filament_map` wählt dort nur die Variante
der Filamentwerte (Standard/High Flow je Kopf). Ein erster Versuch, `filament_map` zu setzen, änderte die T-Befehle
nicht. `--koepfe` belegt darum die Filamentplätze um (Platz = Kopf) und stellt die Teile des Modells auf den neuen
Platz um. Lauf 51849762801:

| Fall | `--koepfe` | Werkzeugbefehle im G-Code | Objekt gedruckt mit | Temperatur gesetzt für |
|---|---|---|---|---|
| zwei Würfel, 2 Filamente | – | T0×41, T1×38 | objekt_1: T0, objekt_2: T1 | T0, T1 |
| vier Würfel, 4 Filamente | – | T0×78, T1×75, T2×38, T3×38 | objekt_1: T0, objekt_2: T1, objekt_3: T2, objekt_4: T3 | T0–T3 |
| vier Würfel, 4 Filamente | `4,3,2,1` | T0×78, T1×75, T2×38, T3×38 | objekt_1: T3, objekt_2: T2, objekt_3: T1, objekt_4: T0 | T0–T3 |
| zwei Würfel, 2 Filamente | `3,1` | T0×41, T2×38 | objekt_1: T2, objekt_2: T0 | T0, T2 |
| ein Würfel (STL), 1 Filament | `3` | T2×4 | Würfel: T2 | nur T2 |

Was geht:

- Ohne `--koepfe`: Filament n druckt auf Kopf n; G-Code identisch mit dem amtlichen Programm (2 und 4 Köpfe).
- Mit `--koepfe`: jedes Filament auf einen frei gewählten Kopf, auch einfarbig auf einem bestimmten Kopf. Nicht
  benutzte Köpfe bekommen keinen Temperaturbefehl.
- Fehlerfälle: Kopf 5 (Exit 2), Kopf doppelt (Exit 2), falsche Anzahl (Exit 2), 5 Filamente (Exit 6), `--koepfe` am
  Drucker mit einem Kopf (Exit 2).

Was nicht geht oder ungeprüft ist:

- **Gemalte Mehrfarb-Flächen mit `--koepfe`**: abgelehnt (Exit 6). Die Filamentnummer steckt dort in den
  Dreiecksdaten; das stellt das Programm nicht um. Ohne `--koepfe` gehen gemalte Flächen wie in OrcaSlicer (nicht
  eigens geprobt).
- **Zwei Filamente auf demselben Kopf** (Filamentwechsel von Hand): nicht vorgesehen, Exit 2.
- **Verschiedene Düsen je Kopf** (`Snapmaker U1 (0.4+0.6 nozzle)`), High-Flow-Düsen je Kopf: Profile sind im Paket,
  nicht geprobt.
- Für `--koepfe` gibt es keinen Vergleich mit dem amtlichen Programm (es hat keine solche Option); belegt ist nur,
  welches Objekt mit welchem `T` gedruckt wird.
- Nicht belegte Plätze vor dem höchsten benutzten Kopf bekommen das erste Filament als Platzhalter. Im Kopf des
  G-Codes stehen sie mit; gedruckt und geheizt werden sie nicht (letzte Zeile der Tabelle).

## 7. Messwerte

Größe (Lauf 51849762801):

| Teil | Größe |
|---|---|
| Programm wie gebaut | 67 MB |
| Programm ohne Symbole (`strip`) | 49,4 MB (51 832 560 Byte) |
| Profile aller Hersteller in OrcaSlicer | 95 MB |
| Profile im Paket (7 Ordner aus `orca/hersteller.txt`, nur JSON) | 32 MB |
| – OrcaFilamentLibrary / Snapmaker / Elegoo / Prusa / Qidi / Sovol / Creality | 6,2 / 2,7 / 2,7 / 3,5 / 8,4 / 0,6 / 6,8 MB |
| `resources/info`, `flush`, `filament_mixing` | 0,3 MB |
| Paket entpackt | 82 MB |
| Paket `printpi-slicer-v2.5.4-pp1-orca-arm64.tar.xz` | 13,8 MB (14 422 428 Byte) |

Speicher und Zeit (größter Arbeitsspeicher des Prozesses, Wanduhr; GitHub-Läufer arm64 mit 4 Kernen, **nicht** ein
Raspberry Pi; Lauf 51849762801):

| Modell | Drucker | Speicher MB | Zeit s | Schichten | G-Code MB | amtliches Programm: Speicher MB / Zeit s |
|---|---|---|---|---|---|---|
| Würfel 20 mm (12 Dreiecke) | U1 | 47 | 0,1 | 100 | 0,4 | – |
| mittel (Pilz, 120 000 Dreiecke, 6 MB STL) | U1 | 201 | 3,3 | 250 | 8,2 | 266 / 3,3 |
| groß (Pilz, 1,92 Mio. Dreiecke, 96 MB STL, Baumstützen) | U1 | 784 | 12,9 | 250 | 32,0 | 813 / 17,6 |
| Würfel 20 mm | Centauri Carbon | 46 | 0,1 | 100 | 0,2 | – |
| mittel | Centauri Carbon | 206 | 2,5 | 250 | 6,8 | 267 / 2,9 |
| groß | Centauri Carbon | 774 | 12,6 | 250 | 15,9 | 841 / 17,7 |

- **Ziel 600 MB je Auftrag: für das große Modell nicht erreicht** (756–784 MB über vier Läufe). Würfel und mittleres
  Modell liegen weit darunter. Auf einem Pi 4 mit 2 GB passt das große Modell rechnerisch, aber nicht unter die Grenze.
  Nicht untersucht ist, woher der Bedarf kommt (Netz im Speicher, Stützen, Zahl der Rechenfäden) und wie er sich mit
  weniger Fäden ändert. Die Zeiten auf einem Pi sind nicht gemessen.
- Dynamisch gebunden: `libstdc++.so.6`, `libz.so.1`, `libm.so.6`, `libgcc_s.so.1`, `libc.so.6`. Keine Netz- und
  keine Fenster-Bibliothek. Gebaut auf Ubuntu 24.04; ob das glibc/libstdc++ des Pi-Systems dazu neu genug ist, ist
  nicht geprüft.

## 8. Paket und Lizenz

Artefakt `printpi-slicer-v2.5.4-pp1-orca-arm64` des Laufs (90 Tage), **kein Release**. Inhalt:

```
printpi-slicer/printpi-slicer            das Programm
printpi-slicer/resources/profiles/…      7 Herstellerordner (nur JSON)
printpi-slicer/resources/info, flush, filament_mixing
printpi-slicer/quelle.txt                Tag, Commit, Patches, Profile, Commit dieses Repos, Lauf
printpi-slicer/LICENSE.txt               AGPL-3.0 (aus OrcaSlicer)
printpi-slicer/LIZENZHINWEISE.md         Quelltext-Angabe, Marken
```

`quelle.txt` aus Lauf 51849762801: OrcaSlicer v2.5.4, Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c`, Patches: keine,
Profile: OrcaFilamentLibrary Snapmaker Elegoo Prusa Qidi Sovol Creality.

## 9. Was geht, was nicht

Geht (belegt durch Lauf 51849762801):

- Bau für arm64 ohne GUI, GTK, OpenGL, Netz; gleiche Aufrufform und Exitcodes wie `schlank`.
- Einfarbig bei allen neun Druckern, G-Code identisch mit dem amtlichen OrcaSlicer v2.5.4.
- Mehrfarbig bei allen neun Druckern; identisch mit dem amtlichen Programm, wenn die Farben gleich sind.
- Kopfzuordnung am U1 mit `--koepfe`.
- Vorschaubild im G-Code und in der `.gcode.3mf`.
- STL und 3MF (mit Platte: Lage aus der Datei; ohne: Anordnen), Projektwerte aus der Prozessdatei.

Geht nicht oder ist offen:

- **An keinem Drucker getestet.** „Identisch mit OrcaSlicer“ heißt nur: derselbe G-Code wie das amtliche Programm.
- Speicherziel 600 MB beim großen Modell verfehlt (Abschnitt 7).
- `--koepfe` nicht mit gemalten Mehrfarb-Flächen; keine zwei Filamente auf einem Kopf.
- Wertebereiche der Profile prüft das Programm nicht (K2: das amtliche Programm lehnt das Profil ab, unseres slict).
- Mehrere Platten einer 3MF: nur Platte 1 (wie `schlank`).
- Nicht geprobt: Stützen an anderen Druckern als U1/Centauri Carbon, andere Düsengrößen, gemalte Flächen,
  `--projekt-aus-3mf`, mehrere STL-Teile, Drucker mit ungewöhnlichem Bett (Delta, Bandförderer).
- Bambu-Drucker sind in dieser Fassung nicht vorgesehen (Profile `BBL` nicht im Paket); dafür bleibt `schlank`.
- Keine Wochenprüfung auf neue Orca-Versionen, kein Release-Schritt (laut Auftrag nur Artefakt).
- Der Workflow läuft nicht, wenn sich nur `schlank/vorschau.cpp` ändert (Auslöser sind `orca/**` und der Workflow selbst).
