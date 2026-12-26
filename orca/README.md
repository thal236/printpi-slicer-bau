# orca/ – printpi-slicer auf Basis von OrcaSlicer (Variante `orca`)

Eigener kleiner Kommandozeilen-Slicer wie `schlank/`, aber mit `libslic3r` aus **OrcaSlicer**
(<https://github.com/OrcaSlicer/OrcaSlicer>, AGPL-3.0), festes Tag **v2.5.4**
(Commit `74449c731fb5ebcbb13dd950aa2016feef83a76c`).

Der Bambu-Bau (`schlank/`, `bau.yml`) bleibt unverändert. Gebaut wird hier nur über `.github/workflows/orca.yml`.

| Datei | Zweck |
|---|---|
| `programm/printpi-slicer.cpp`, `programm/CMakeLists.txt` | das Programm (angepasste Kopie von `schlank/printpi-slicer.cpp`) |
| `skripte/quelle.sh` | OrcaSlicer am festen Tag holen, Commit prüfen |
| `skripte/deps.sh` | Abhängigkeiten mit dem amtlichen `build_linux.sh -d` bauen (Cache) |
| `skripte/bauen.sh` | libslic3r und `printpi-slicer` bauen (ohne GUI) |
| `skripte/paket.sh` | Paket `tar.xz` mit Profilen, `quelle.txt`, Lizenzhinweisen; Größen messen |
| `skripte/referenz.sh` | amtliches AppImage (aarch64) holen, Prüfsumme, Start ohne Fenster |
| `skripte/modelle.py` | Testmodelle erzeugen (Würfel, Pilz mittel/groß, Mehrfarb-3MF) |
| `skripte/probe.py` | Probe-Slices je Drucker, Vergleich mit der Referenz, Messung, Bericht |
| `hersteller.txt` | Hersteller, deren Profile ins Paket kommen |
| `faelle.json` | Drucker der Probe |
| `referenz.txt` | Prüfsumme des amtlichen AppImage |
| `LIZENZHINWEISE.md` | kommt ins Paket |
| `skripte/probe_duesen.py` | Probe Düsenplan (pp2/pp3): gemischte Düsen am U1, Fehlerfälle, Vergleich, Speicher |
| `patches/` | Patches an OrcaSlicer: 0001 Füllung und Turm je Kopf, 0002 Füllreste an die feine Düse, 0003 Bewegungsliste des G-Code-Prozessors klein halten (Speicher); alle mit Schalter, Vorgabe aus |
| `skripte/probe_pp4.py` | Probe pp4: Ereignisse je Schicht (`--ereignisse`, aus der 3MF), bemalte Modelle mit Kopfzuordnung, Speicher |
| `skripte/kurzbericht.sh` | Kurzbericht eines Laufs (Ergebnis je Schritt, Pflichtfälle); liest die Wochenprüfung |
| `skripte/probe_pp5.py` | Probe pp5: jedes Druckerprofil der Hersteller im Paket (je Modell und Düse) einfarbig, mit Stützen und – bei Materialwechsler oder mehreren Köpfen – zweifarbig, Befehl für Befehl gegen das amtliche OrcaSlicer |
| `skripte/probe_bericht.py` | Probe pp5: Bericht `--bericht` (angewandt/umgerechnet/verworfen) und `--projekt-aus-3mf` |

Berichte: `docs/ORCA_BERICHT.md` (pp1), `docs/ORCA_PP2.md` (pp2/pp3: Düsenplan `--duesen`, gemischte Düsen, Schichthöhe je Düse, Speicher).
`docs/ORCA_PP4.md` (pp4: Ereignisse `--ereignisse`, Bemalung mit Kopfzuordnung, Speicher, Wochenprüfung).
`docs/ORCA_PP5.md` (pp5: Hersteller Voron, Anycubic, Flashforge dazu, Probe aller Druckerprofile gegen das amtliche Programm, Bericht `--bericht`, Merktexte `printpi-orca-bericht-v1` und `printpi-orca-hersteller-v1`).

Wochenprüfung: `.github/workflows/orca-wochenpruefung.yml` sieht montags nach einer neueren stabilen OrcaSlicer-Version,
baut probeweise damit (derselbe Ablauf wie `orca.yml`) und meldet das Ergebnis als Issue. Sie ändert nichts; die feste
Version (`ORCA_TAG`, `ORCA_COMMIT`, `PRINTPI_VERSION` in `orca.yml`, Prüfsumme in `referenz.txt`) stellt ein Mensch um.
