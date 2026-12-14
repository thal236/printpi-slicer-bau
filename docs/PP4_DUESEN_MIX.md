# pp4 – Düsen-Mix am H2C: Recherche (Orca-Alpha, Bambu-Studio-Stand)

Stand **14.12.2026**. Nur Recherche, kein Code, kein Druck, kein Release.
Auftrag: Nutzerentscheidung 14.12.2026 – pp4 soll am Bambu H2C verschiedene Größen (0,2/0,4/0,6/0,8) und Arten
(Standard/High Flow) in **einem** Druck slicen: links ≠ rechts **und** mehrere verschiedene Düsen im Vortek-Lager
rechts (bis 6). Dazu kommen Vorschaubilder (PR #3, nicht Teil dieser Recherche).

Bezug: `docs/T86_MEHR_GROESSEN.md` (Zweig `claude/t86-bereit`, Commit `66e8003`), Patch-Satz `patches/t86-mehr/`
(0001 H2C-Regelsatz, 0002 Durchmesser über `filament_map`).

Kennzeichnung:
- **[gelesen]** = im Quelltext bzw. in Git-Daten selbst gelesen (Datei:Zeile oder Commit angegeben).
- **[vermutet]** = Schluss daraus, nicht im Code belegt oder nur am Drucker prüfbar.

## Kurzantwort

1. **Bambu Studio hat den H2C bis heute nicht freigegeben.** [gelesen] Neuester Tag ist weiterhin `v02.09.02.65`
   (`7aff212e`, 07.12.2026). `master` (`211e4497`, 14.12.2026) liegt nur 3 Fehlerkorrekturen dahinter (Schnitt,
   Baumstützen, LAN-Prüfung), nichts zu Düsen. `resources/info/multi_nozzle_rules.json` enthält auf beiden Ständen nur
   **H3C, P3C, H2D, H2D Pro** – kein H2C. Weg (a) gibt es also nicht.
2. **OrcaSlicer kann den H2C-Lager-Mix nicht.** [gelesen] Neuester Stand: `main` `c880a524` (14.12.2026),
   Nightly-Tag `nightly-builds` → `4ef8f910` (14.12.2026), letzte Version `v2.5.3` (`40c05129`, 28.11.2026), letzte
   Alpha `v2.5.0-alpha` (`3880f2c5`, 16.10.2026). In `main` hat jede Seite **einen** Durchmesser
   (`nozzle_diameter[Extruder]`); das Lager rechts ist dort immer eine Größe. Orca kann am H2D/X2D **links ≠ rechts** (#14125); ob das am H2C
   genauso geht, ist [vermutet] (die Funktion fragt nur `filament_map`, nicht das Modell) – mehr kann Orca nicht.
3. **Die einzige Orca-Arbeit am echten Mehrdurchmesser-Modus** ist PR **#18241/#18242** („P3C: rack nozzle inventory,
   BS rack prime tower and multi-diameter engine“, 09.12.2026, nicht in `main`). Das ist eine **Portierung von
   Bambus Engine** – und schaltet ausdrücklich **nur den P3C** frei; „H3C and dual-extruder modes require separate
   engine and GUI handling“. Für den H2C bringt sie nichts, was Bambu 02.09.02.65 nicht schon hat.
4. **Empfehlung für pp4: Weg (c) – Bambu 02.09.02.65 + eigener Patch 0001 (+ 0002) + `--duesen`**, wie in T86
   vorbereitet, aber **zuerst mit Prüf-Slices absichern** (Liste unten) und am Drucker in kleinen Schritten testen.
   Orca-Code nicht übernehmen (außer der kleinen Funktion aus #14125, schon Patch 0002).
5. **Wichtigster neuer Befund zum Risiko** [gelesen + vermutet]: Bambu gibt den Modus nur für zwei Bauformen frei –
   *ein Extruder mit Lager* (H3C, P3C, `handle_hotend_as_extruder = 1`) und *zwei Extruder mit je einer Düse*
   (H2D). Der H2C ist die dritte, **nie freigegebene** Bauform: zwei Extruder, rechts ein Lager,
   `handle_hotend_as_extruder = 0`. Patch 0001 schaltet damit einen Code-Pfad frei, den Bambu selbst nie ausliefert
   (Bambu-Kommentar `bbs_3mf.cpp:9184`: „no printer offering the mode has such an extruder yet“).

## Teil 1 – Was gibt es neu?

### 1.1 Bambu Studio (github.com/bambulab/BambuStudio)

Geholt per `git clone --filter=blob:none` und `git ls-remote --tags`. Die Release-Seite (API und `releases.atom`)
war in dieser Sitzung gesperrt (HTTP 403) – **Beta-Builds ohne Git-Tag konnte ich nicht sehen**.

| Was | Stand [gelesen] |
|---|---|
| neueste Tags | `v02.09.01.70`, `v02.09.02.62`, **`v02.09.02.65`** – nichts danach |
| `v02.09.02.65` | Commit `7aff212e8ab491fb29065973e65de5e5fe0918b8`, 07.12.2026 (= Zweig `release/20261207`) |
| `master` | `211e4497b37cabce91e8cc64bf078f20ea7ec844`, 14.12.2026. Gegenüber dem Tag 9 Dateien, +37/−37: `211e4497` Schnitt/Teilen, `23880bf6` Baumstützen, `58a36385` LAN-IP-Prüfung. Keine Änderung an `multi_nozzle_rules.json`, `PrintConfig.cpp` (Düsen) oder H2C-Profilen. |
| `multi_nozzle_rules.json` (Tag und master) | Zeilen 4 „Bambu Lab H3C“, 70 „Bambu Lab P3C“, 136 „Bambu Lab H2D“, 202 „Bambu Lab H2D Pro“. **Kein H2C.** |
| Freischaltung | `src/libslic3r/PrintConfig.cpp:293–296` `supports_multi_nozzle_diameter_mode()` = „Regelsatz vorhanden“. Ohne Eintrag: CLI schaltet ab (`src/BambuStudio.cpp:3467–3474`), libslic3r wirft (`PrintConfig.cpp:268`). |
| Ohne Modus | `src/libslic3r/GCode/ToolOrdering.cpp:1986–1993`: jede Düse ≠ Profilgröße wird `installed = false`. |
| Mit Modus | `ToolOrdering.cpp:1994–1998` + `PrintConfig.cpp:129–145` `has_authoritative_per_slot_nozzle_diameters`: Durchmesser je Platz zählt, wenn `extruder_nozzle_diameter` vollständig ist – ausdrücklich auch für Maschinen **ohne** `handle_hotend_as_extruder` (Kommentar 138–140). `ToolOrdering.cpp:2573–2577`: „An extruder with several nozzles contributes all of them, and the exact nozzle is picked by the nozzle-level manual grouping path.“ |

Bauformen in den Bambu-Profilen (`resources/profiles/BBL/machine/Bambu Lab … 0.4 nozzle.json`) [gelesen]:

| Drucker | `nozzle_diameter` | `extruder_max_nozzle_count` | `handle_hotend_as_extruder` | Regelsatz |
|---|---|---|---|---|
| H3C | `[0.4]` | `[9]` | 1 | ja |
| P3C | `[0.4]` | `[7]` | 1 | ja |
| H2D | `[0.4, 0.4]` | – (je 1) | – | ja |
| **H2C** | `[0.4, 0.4]` | **`[1, 6]`** | – (aus) | **nein** |

[vermutet] Bambu hat den Modus für Lager (H3C/P3C) und für „zwei Seiten“ (H2D) gebaut und getestet. Der H2C
kombiniert beides. Der Code ist dafür vorbereitet (Kommentare oben), aber Bambu liefert ihn dafür nicht aus –
vermutlich, weil Firmware, Wechsel-G-Code oder Gruppierung für diesen Fall noch nicht fertig/geprüft sind. Das
Issue bambulab/BambuStudio#8051 konnte ich auch diesmal nicht lesen (API gesperrt).

### 1.2 OrcaSlicer (github.com/OrcaSlicer/OrcaSlicer)

Geholt per `git clone --filter=blob:none`, gezielter Checkout einzelner Dateien und `git fetch` der PR-Refs
`refs/pull/15000…18393/head` (2263 Refs). Die GitHub-API war gesperrt: **ob ein nicht gemergter PR offen oder
geschlossen ist, konnte ich nicht sehen.** „Nicht in `main`“ heißt nur: kein Commit mit dieser PR-Nummer in `main`.

| Was | Stand [gelesen] |
|---|---|
| `main` | `c880a52410342668e8a1dd7c15fc6473a35c82ba`, 14.12.2026 |
| Nightly (Pre-Release-Tag) | `nightly-builds` → `4ef8f91024bd8ed6262485348325ecf012350b14`, 14.12.2026 |
| letzte Version | `v2.5.3` → `40c05129`, 28.11.2026 |
| letzte Alpha | `v2.5.0-alpha` → `3880f2c5`, 16.10.2026 (danach nur `-beta`, `-rc`, Versionen) |

**In `main` gemergt (H2C/H2D-Düsen):**

| Commit | Datum | Inhalt [gelesen] |
|---|---|---|
| `25216998b3e6` (#14685) | 14.07.2026 | „Add Bambu H2C and A2L machine support“: Profile, Gerät, Lager-UI, Mehrdüsen-Gruppierung (Portierung aus Bambu, alter Stand mit `extruder_nozzle_stats`) |
| `7db0a59cc` (#14800) | 22.07.2026 | H2C-Lager: Spülverfolgung je Lagerplatz (`NozzleStatusRecorder` aus Bambu) |
| `7d44b60ae404` (#14125) | 08.10.2026 | „H2D X2D Multi Nozzle Size Printing Support“: **links ≠ rechts**, `nozzle_diameter_for_filament()` (`src/libslic3r/PrintConfig.cpp:148` in `main`), GUI-Sperre entfernt |
| `c03f4925a` | 01.10.2026 | Kühlung/Ramming/Temperaturbereich je Düsen-Variante bei Lager-Slices |
| `506dd497d` (#16612) | 19.10.2026 | H2C-Lager: Filament-IDs im MQTT-Auftrag (`cate`, `fila_id`) übersetzen – nur Druckerkommunikation |
| `478cc90ae` (#17440) | 11.11.2026 | CLI schreibt einen `nozzle_volume_type` je Düse |
| `bc2749f9a` | 30.11.2026 | CLI: kurze `filament_map` → Düse 1 (Portierung von Bambu `bdfd004d`) |

**Wie Orca das Lager modelliert** (`main` `c880a524`) [gelesen]:

- `src/libslic3r/GCode/ToolOrdering.cpp:1555–1576` `build_nozzle_groups`: je Extruder **ein** Durchmesser
  `nozzle_diameter[idx]`; Anzahl je **Typ** aus `extruder_nozzle_stats` („Standard#3|High Flow#2“). Typen im Lager
  mischen geht, Größen nicht.
- `ToolOrdering.cpp:1858–1870` Modus `Nozzle Manual`: Durchmesser = `nozzle_diameter.front()` für **alle** Düsen.
- In `main` gibt es **keine** der Bambu-Schlüssel `extruder_nozzle_diameter`, `extruder_nozzle_slot`,
  `filament_diameter_map`, `multi_nozzle_diameter_mode`, `layer_grid_nozzle_diameter` und keine Datei
  `multi_nozzle_rules.json`, `NozzleInventory`, `AdaptiveLayerMerge` (per `grep`/`git ls-tree` geprüft).
- Folge: Orca-H2C = höchstens **2 Größen** (links eine, ganzes Lager eine), Arten im Lager frei mischbar.

**Nicht in `main` (Status offen/geschlossen unbekannt):**

| PR | Kopf-Commit | Datum | Inhalt [gelesen] | Nutzen für H2C-Lager-Mix |
|---|---|---|---|---|
| **#18241** | `21ec7b3ddf` | 09.12.2026 | „P3C: rack nozzle inventory, BS rack prime tower and multi-diameter engine“, 16 Commits, 326 Dateien, +52 514. Portiert `NozzleInventory`, `AdaptiveLayerMerge`, `WipeTowerMultiDiameter` (8 733 Zeilen), `multi_nozzle_rules.json` (nur „Bambu Lab P3C“), Schlüssel `extruder_nozzle_*`. Commit-Text: „Supports and rafts are refused in multi-diameter mode for now.“ Freischaltung `PrintConfig.cpp:1329–1335` (im PR): `printer_model == "Bambu Lab P3C" && is_single_extruder_rack()`; Kommentar „H3C and dual-extruder modes require separate engine and GUI handling.“ | **keiner direkt** – H2C absichtlich ausgeschlossen. Zeigt aber, dass Bambus Engine portierbar ist. |
| #18242 | `d63f5462f8` | 09.12.2026 | dasselbe + GUI („rack and multi-diameter GUI“) | GUI, für uns egal |
| #18030 / #18032 / #18053 | `555718d555` … | 03.–14.12.2026 | H3C-Profile, Lager-Anzeige, Nozzle-Mapping im Sendedialog | nur H3C |
| #17272 | `1a6b2b9991` | 14.12.2026 | „multi-extruder layer heights“: Schichthöhe je Werkzeug in Höhenbereichen, Turm für gemischte Höhen | eigener Ansatz, nicht Bambu-kompatibel; nicht H2C-spezifisch |
| #16034 | `66c505d27c` | 07.12.2026 | Turm-Linienbreite bei gemischten Durchmessern (links ≠ rechts) | Bambu hat eigenen Turm je Düse |
| #16184, #16276 | `e7c1718ed5`, `bf3633d321` | 05./07.10.2026 | G-Code-Kopf/Metadaten und Brückenbreite bei links ≠ rechts (Issue #16138) | Orca-eigene Folgefehler von #14125 |
| #17005 | `e46721e0d5` | 28.10.2026 | Arachne: Wände/Füllung mit dem Durchmesser der beteiligten Düse | Orca-intern |

[vermutet] Der Commit-Text von #18241 nennt einen KI-Co-Autor; Umfang (+52 000 Zeilen) und „Supports refused“
sprechen dafür, dass der Port noch nicht reif ist. Selbst gemergt würde er den H2C nicht freischalten.

## Teil 2 – Wege für pp4

### (a) Bambu-Studio-Version mit offizieller H2C-Unterstützung

- **Stand:** gibt es nicht (Teil 1.1). Weder Tag noch `master` haben H2C im Regelsatz.
- **Zu tun:** nur beobachten – bei jedem neuen Bambu-Tag `multi_nozzle_rules.json` auf „Bambu Lab H2C“ prüfen (der
  Workflow `neue-version.yml` könnte das als Zeile im Bericht ausgeben).
- **Risiko G-Code:** am kleinsten (von Bambu getestet, Firmware passend).
- **Lizenz:** AGPL-3.0, wie bisher.
- **Aufwand:** klein (Versionssprung wie pp2→pp3), aber **Termin unbekannt**.

### (b) Orca-Änderungen übernehmen

- **Was es gäbe:** #14125 (links ≠ rechts, Durchmesser über `filament_map`) – schon als Patch 0002 übernommen.
  #18241 ist ein Rückport *von* Bambu, unser Bambu-Stand hat dieselbe Engine bereits nativ (`AdaptiveLayerMerge.cpp`,
  `NozzleInventory`, `multi_nozzle_rules.json`, `set_per_nozzle_tower_params`).
- **Zu tun:** nichts Weiteres. Ein Wechsel der Basis auf Orca würde den Lager-Mix **verlieren** (Orca `main` =
  eine Größe je Seite).
- **Risiko G-Code:** hoch, wenn man Teile von Orca in Bambu einbaut (zwei Code-Linien, gleiche Funktionsnamen mit
  anderem Verhalten, z. B. `nozzle_diameter_for_filament`).
- **Lizenz:** OrcaSlicer ist AGPL-3.0 → übernehmbar mit Herkunftsangabe (wie Patch 0002).
- **Aufwand:** groß bei mehr als 0002, Nutzen keiner.

### (c) Eigener Patch 0001 (H2C-Regelsatz) + 0002 + `--duesen` (Stand T86)

- **Was er macht:** trägt „Bambu Lab H2C“ mit den Werten des H2D in `multi_nozzle_rules.json` ein → Modus frei.
  Die CLI (`schlank/duesen.cpp`) liefert die Düsenliste je Platz (`extruder_nozzle_diameter`, `_slot`,
  `_volume_type`), `filament_map`, `filament_volume_map`, `filament_diameter_map`, `filament_nozzle_map`.
- **Was noch zu tun ist (für pp4):**
  1. Patch 0001 und 0002 von `patches/t86-mehr/` nach `patches/` heben (dann im normalen Bau), oder pp4 aus
     `t86-mehr.yml` bauen.
  2. **Prüf-Slices ohne Drucker** (Workflow, kein Release) mit Auswertung des G-Codes:
     - nur links ≠ rechts (0,4 links, 0,6 rechts) – Vergleich mit Orca `main` als Gegenprobe;
     - links 0,4 + Lager 0,2 und 0,6 (drei Größen) – Schichtraster 0,10, Bänder je Düse;
     - gemischte Arten im Lager (Standard + High Flow gleicher Größe);
     - sechs Lagerdüsen, davon zwei gleich – Zuordnung bleibt stabil (bei `Manual` wählt Bambu evtl. die andere
       gleiche Düse, siehe T86 Teil 3);
     - mit Stützen und mit Reinigungsturm (bei P3C-Port in Orca sind Stützen im Modus gesperrt – bei Bambu prüfen,
       ob sie gehen).
     Prüfpunkte im G-Code: `M620 … H…`/`T… H…` mit richtiger Düse, `M620.10 … H{Durchmesser}`, Rückzug je
     Durchmesser, Linienbreite, Z-Werte (Bänder), Spülmengen, `slice_info.config` (`<nozzle>` je Düse,
     `group_id`, `nozzle_diameters`).
  3. Am Drucker (später, nicht Teil dieser Recherche): erst ein Probestück mit **zwei** Größen im Lager.
- **Risiko G-Code:**
  - [gelesen] Der Pfad „mehrere Durchmesser an *einem* Extruder **und** zwei Extruder“ ist in Bambu vorbereitet
    (`ToolOrdering.cpp:2573–2577`, `PrintConfig.cpp:138–140`), aber nie ausgeliefert (`bbs_3mf.cpp:9184`).
  - [gelesen] `nozzle_diameters` in `slice_info.config` hat einen Wert je Extruder – bei mehreren Größen rechts steht
    dort nur eine (`bbs_3mf.cpp:9183–9185`). Die `<nozzle>`-Zeilen je Düse sind vollständig.
  - [vermutet] Die Werte des H2D passen mechanisch (gleiche Kopfbauart, Direct Drive). Lagerspezifisches
    (`hotend_cooling_rate_on_rack`, Vorheizen) kommt aus dem H2C-Profil, nicht aus dem Regelsatz.
  - [vermutet] Größtes Risiko liegt **nicht im Slicer**, sondern in der Firmware: ob der H2C eine Datei mit
    `multi_nozzle_diameter_mode = 1` und verschiedenen Lagergrößen annimmt und das `nozzle_mapping` richtig deutet.
    Bambus GUI fragt dafür den Drucker (`get_auto_nozzle_mapping`); printpi baut es aus `group_id`.
  - Mittel, wenn die Prüf-Slices sauber sind und der Drucker die Datei abweist (dann kein Schaden, nur kein Druck);
    hoch, wenn er sie mit falscher Düsenzuordnung druckt → **erste Drucke beobachten**.
- **Lizenz:** eigene Änderung an AGPL-3.0-Code, Patch offen im Repo – passt. Patch 0002 trägt Orca-Herkunft im Kopf.
- **Aufwand:** klein bis mittel (Code liegt vor; Arbeit = Prüf-Workflow + Auswertung, dann Gerätetest).

### Vergleich

| | (a) Bambu offiziell | (b) Orca übernehmen | (c) Patch 0001 (+0002) |
|---|---|---|---|
| verfügbar heute | nein | nur links ≠ rechts | ja (ungetestet) |
| Lager mit mehreren Größen | – | nein | ja (Slicer-seitig) |
| Arten im Lager mischen | – | ja | ja (geht auch ohne Modus) |
| Risiko G-Code | klein | hoch | mittel |
| Aufwand | klein, Termin offen | groß | klein–mittel |
| Lizenz | AGPL-3.0 | AGPL-3.0 | AGPL-3.0 |

## Empfehlung

**pp4 = Weg (c)**, mit klarem Schalter und Rückfall:

1. pp4 baut auf Bambu `v02.09.02.65` (bzw. dem nächsten Tag, falls vorher einer erscheint) mit Patch 0001 + 0002.
2. Mehrdurchmesser nur, wenn der Plan `"modus": "mehrdurchmesser"` sagt; gleiche Größe bleibt beim erprobten
   `je_filament`/`auto_spuelen` ohne Modus. So ändert sich für bisherige Drucke nichts.
3. Vor dem Release: Prüf-Slices aus Teil 2 (c) Schritt 2 als Workflow, G-Code-Auswertung im Bericht.
4. In der Ausgabe von `--version` einen neuen Merktext (z. B. `printpi-duesen-mix-v1`), damit der Pi erkennt, ob
   der Slicer den Lager-Mix kann.
5. Bei jedem neuen Bambu-Tag prüfen, ob „Bambu Lab H2C“ in `multi_nozzle_rules.json` steht. Dann Patch 0001
   streichen und Bambus Werte nehmen (Weg a).
6. Orca nicht als Basis nehmen; #18241 beobachten (falls dort später H2C kommt, Werte vergleichen).

## Offene Punkte (nur am Gerät prüfbar)

- Nimmt die H2C-Firmware Dateien mit `multi_nozzle_diameter_mode = 1` an?
- Deutet sie `group_id`/`nozzle_mapping` als Lagerplatz, oder braucht sie die Antwort auf `get_auto_nozzle_mapping`?
- Prüft sie Größe/Typ der Lagerdüsen gegen `<nozzle>`-Zeilen, und was passiert bei Abweichung?
- Wechselzeit und Temperaturen beim Lagerwechsel mit verschiedenen Größen.

## Quellen

- Bambu Studio: https://github.com/bambulab/BambuStudio – Tag `v02.09.02.65` (`7aff212e8ab491fb29065973e65de5e5fe0918b8`),
  `master` `211e4497b37cabce91e8cc64bf078f20ea7ec844`.
  - https://github.com/bambulab/BambuStudio/blob/v02.09.02.65/resources/info/multi_nozzle_rules.json
  - https://github.com/bambulab/BambuStudio/blob/v02.09.02.65/src/libslic3r/PrintConfig.cpp#L129-L145 , #L268 , #L293-L296
  - https://github.com/bambulab/BambuStudio/blob/v02.09.02.65/src/libslic3r/GCode/ToolOrdering.cpp#L1986-L1998 , #L2570-L2580
  - https://github.com/bambulab/BambuStudio/blob/v02.09.02.65/src/BambuStudio.cpp#L3467-L3474
  - https://github.com/bambulab/BambuStudio/blob/v02.09.02.65/src/libslic3r/Format/bbs_3mf.cpp#L9183-L9185
  - Profile `resources/profiles/BBL/machine/Bambu Lab {H2C,H2D,H3C,P3C} 0.4 nozzle.json` (Tag `v02.09.02.65`)
- OrcaSlicer: https://github.com/OrcaSlicer/OrcaSlicer – `main` `c880a52410342668e8a1dd7c15fc6473a35c82ba`,
  `nightly-builds` `4ef8f91024bd8ed6262485348325ecf012350b14`, `v2.5.3` `40c05129f566f3aef354ef4f9a6b3761fc678365`.
  - https://github.com/OrcaSlicer/OrcaSlicer/blob/c880a52410342668e8a1dd7c15fc6473a35c82ba/src/libslic3r/GCode/ToolOrdering.cpp#L1555-L1576
  - https://github.com/OrcaSlicer/OrcaSlicer/blob/c880a52410342668e8a1dd7c15fc6473a35c82ba/src/libslic3r/PrintConfig.cpp#L148
  - Commits `25216998b3e65404fff916dfa91bd07057a5490f` (#14685), `7d44b60ae4042b4de8c3844eb9dd2671c2d2d873` (#14125),
    `506dd497dbd9512342326cad2cd8bfca896a2b36` (#16612), `478cc90ae7b26da950a38d14cb0579a55198015e` (#17440),
    `c03f4925a9a71a301efade7af21f8de7aced334a`, `bc2749f9a9d7d82010d9033aee0960ac4f44e163`
  - PRs https://github.com/OrcaSlicer/OrcaSlicer/pull/18241 (Kopf `21ec7b3ddf`), /pull/18242 (`d63f5462f8`),
    /pull/18030, /pull/18053, /pull/17272, /pull/16034, /pull/16184, /pull/16276, /pull/17005
  - im PR #18241: `resources/info/multi_nozzle_rules.json` (nur P3C), `src/libslic3r/PrintConfig.cpp:1329–1335`
- Eigenes: `docs/T86_MEHR_GROESSEN.md`, `patches/t86-mehr/` (Zweig `claude/t86-bereit`, `66e8003`).

Nicht erreichbar in dieser Sitzung: GitHub-API und Release-Seiten beider Projekte (HTTP 403) → keine Aussage zu
Beta-Binaries ohne Tag und zum offen/geschlossen-Status der Orca-PRs; Issue bambulab/BambuStudio#8051 nicht gelesen.
