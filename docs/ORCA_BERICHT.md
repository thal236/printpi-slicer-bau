# Orca-Variante von printpi-slicer (v2.5.4-pp1) – Bericht

Stand: 25.12.2026, Zweig `claude/orca-schlank`, PR #15. **Nichts davon ist an einem Drucker getestet.**
Alle Aussagen hier stützen sich auf den Quelltext von OrcaSlicer v2.5.4 oder auf die genannten Actions-Läufe.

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
   (1-basiert, Reihenfolge wie `--filament`). Ohne `--koepfe` druckt Filament n auf Kopf n.
4. **Vorschaubild**: bei `--out x.gcode` steht es jetzt im G-Code selbst (Block `; thumbnail begin BxH …`), in den
   Größen aus dem Druckerprofil. Klipper/Moonraker lesen das so. `--out x.gcode.3mf` geht weiter und enthält die Bilder
   wie bei Bambu; ob ein Nicht-Bambu-Drucker eine `.gcode.3mf` annimmt, ist Sache des Druckers – für die Drucker hier ist
   `.gcode` das übliche Format.
5. **Merktexte** in `--version`: `printpi-orca-v1`, `printpi-projektwerte-v1`, `printpi-koepfe-v1`,
   `printpi-gcode-vorschau-v1`. Die Bambu-Merktexte (`printpi-duesen-…`, `printpi-werkzeug-v1`) fehlen hier absichtlich.
6. Die stdout-Zeilen (`Fertig:`, `Geschaetzte Druckzeit:`, `Filament:`, `Rechenzeit:`, `Turm:`) sind gleich.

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

Eine automatische Wochenprüfung wie `neue-version.yml` gibt es für Orca noch nicht (offen, siehe unten).
