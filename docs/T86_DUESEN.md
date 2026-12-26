# T86 – Gemischte Düsen am H2C: Machbarkeit in der Slicer-Engine

Stand 14.12.2026. **Nur Quellcode-Analyse und Slice-Tests, kein Druck.**
Quelle: Bambu Studio `v02.09.02.65`, Commit `7aff212e8ab491fb29065973e65de5e5fe0918b8` (07.12.2026), geholt wie in
`bau.yml` (`git clone --depth 1 --branch <tag>`). Pfade unten beziehen sich auf diesen Stand.
Auftrag: mcp-bambu `docs/ENTSCHEIDUNGEN.md` „T86 Düsen je Seite frei wählbar“.

Gefragt:
1. Standard und High Flow je Seite bei gleicher Größe (z. B. links 0,4 Standard, rechts 0,4 High Flow).
2. Verschiedene Düsengrößen je Seite (z. B. links 0,2 für eine Beschriftung als eigenes Teil, rechts 0,6 für den Körper).

## Kurzantwort

| Frage | Engine (libslic3r) | Bambu-CLI `voll` | `printpi-slicer` (schlank) |
|---|---|---|---|
| (1) Std/HF je Seite | **vorgesehen** und Teil des normalen H2C-Wegs | ja: `--nozzle-volume-type "Standard,High Flow"` | **noch nicht**: setzt beide Seiten auf Standard |
| (2) 0,2 links / 0,6 rechts | **nur teilweise**: es gibt einen echten Mehrdurchmesser-Modus, der ist für den **H2C aber nicht freigeschaltet** | slict, aber rechnet Linienbreiten für **alle** Filamente mit der Bezugsdüse (0,4) | slict, Zuordnung Filament → Seite aber nicht steuerbar |

Fazit: (1) ist machbar und reiner Profil-/Parameterweg. (2) ist für den H2C heute **kein sauberer Weg**: Ohne
Mehrdurchmesser-Modus gibt es eine gemeinsame Schichthöhe und gemeinsame (absolute) Linienbreiten für beide Düsen.
Mit kleinen Zusätzen in printpi (eigene Linienbreiten je Teil, Schichthöhe in der Schnittmenge, eigene
Düsenprüfung) lässt sich ein brauchbarer G-Code erzeugen. Ob der H2C ihn annimmt und sauber druckt, klärt nur ein
Probedruck.

## Befunde aus dem Quellcode

### Grundlagen H2C-Profil

`resources/profiles/BBL/machine/Bambu Lab H2C 0.4 nozzle.json`:

- `nozzle_diameter = [0.4, 0.4]` – **ein Wert je Extruder** (Vektor). Extruder 1 = links (Druckbereich x 0–325),
  Extruder 2 = rechts (x 25–330), siehe `extruder_printable_area`.
- `extruder_variant_list`: links `Standard, High Flow, E3D High Flow`, rechts `Standard, High Flow`.
- Werte, die von der Variante abhängen, stehen fünfmal da (`printer_extruder_id = [1,1,1,2,2]`,
  `printer_extruder_variant = [L-Std, L-HF, L-E3D, R-Std, R-HF]`), z. B. `nozzle_volume`, `retraction_length`.
- `extruder_max_nozzle_count = [1, 6]` – laut Profil hat Extruder 2 ein Wechselsystem für bis zu 6 Düsen.
  (Nicht an echter Hardware geprüft.)
- Für jeden Düsendurchmesser gibt es ein **eigenes** Druckerprofil (`H2C 0.2/0.4/0.6/0.8 nozzle`), immer mit
  gleichen Durchmessern auf beiden Seiten (`[0.2,0.2]` usw.). Ein Systemprofil „links 0,2, rechts 0,6“ gibt es nicht.
- Prozessprofile geben Linienbreiten **absolut** an (`0.20mm Standard @BBL H2C`: Wand 0,42, Füllung 0,45,
  erste Schicht 0,5). Filamentprofile gibt es je Düse (`Bambu PLA Basic @BBL H2C 0.2 nozzle`: max. Volumenstrom
  2 mm³/s; `… H2C` (0,4): 25 Std / 40 HF; `… 0.6 nozzle`: 30 Std / 40 HF).

### (1) Standard/High Flow je Seite

- `nozzle_volume_type` ist ein Vektor je Extruder (`PrintConfig.cpp`, Definition bei Zeile ~5908, Werte
  Standard, High Flow, Hybrid, TPU High Flow, TPU285, E3D High Flow).
- `Print::apply` (`PrintApply.cpp` ~1435–1480) wählt mit `update_values_to_printer_extruders` je Extruder die
  passende Spalte der Varianten-Werte aus Drucker- und Prozessprofil; Filamentwerte je Variante über
  `filament_extruder_variant`/`filament_self_index` (`update_values_to_printer_extruders_for_multiple_filaments`).
  Damit bekommt die High-Flow-Seite ihre eigenen Werte (Düsenvolumen, Rückzug, max. Volumenstrom des Filaments).
- `get_process_config_idx` / `get_filament_config_idx` (`PrintConfig.cpp` ~690) nutzen `filament_volume_map` und
  den Extruder des Filaments. **`filament_volume_map` muss zur Seite passen**, sonst greift die falsche Spalte.
- Wechsel-G-Code (`… template change_filament_gcode.json`) bekommt `nozzle_volume_types[…]` und
  `nozzle_diameter_at_nozzle_id[…]` je Düse; im 3MF stehen `nozzle_volume_type` und je Filament `volume_type`
  (`bbs_3mf.cpp` ~880 und ~9160).
- Bambu-CLI: `--nozzle-volume-type "Standard,High Flow"` wird übernommen (`BambuStudio.cpp` ~4067–4080, ~4554).
- `printpi-slicer` Version 1: `ergaenze_extruder()` setzt `nozzle_volume_type` und `filament_volume_map`
  **für alle auf den Wert der ersten Seite**; `nozzle_volume_type` aus dem Druckerprofil wird als
  Projekt-Schlüssel von `remove_invalid_keys` entfernt. → Für (1) braucht `printpi-slicer` zwei neue Schalter.

**Ergebnis (1):** In der Engine vollständig vorgesehen; das ist der Normalfall, den auch Bambu Studio nutzt
(der Drucker meldet die eingebauten Düsen, Studio setzt die Typen je Seite).

### (2) Verschiedene Durchmesser je Seite

**a) Es gibt einen Mehrdurchmesser-Modus – aber nicht für den H2C.**

- Schalter `multi_nozzle_diameter_mode` (Projekt-Schlüssel, `PrintConfig.cpp` ~6086) und
  `filament_diameter_map` (gewählter Durchmesser je Filament, ~6081).
- Freigeschaltet wird er nur für Modelle in `resources/info/multi_nozzle_rules.json`
  (`supports_multi_nozzle_diameter_mode`, `PrintConfig.cpp` ~293). Dort stehen **H3C, P3C, H2D, H2D Pro –
  nicht H2C**.
- Die Bambu-CLI schaltet den Modus für andere Modelle hart ab und protokolliert
  „multi_nozzle_diameter_mode=1, but machine preset … does not offer multi-diameter mode, slicing in
  single-diameter mode“ (`BambuStudio.cpp` ~3466). Dasselbe tut die GUI beim Öffnen.
- Was der Modus kann (nur zur Einordnung, was dem H2C fehlt):
  - Schichtraster fest an der 0,2-Düse (`layer_grid_nozzle_diameter`, `PrintConfig.cpp` ~461); gröbere Düsen
    drucken **zusammengefasste Schichten** (`AdaptiveLayerMerge.cpp`, `adaptive_layer_band_size`: 0,6-Düse auf
    0,2-Raster = 3 Schichten in einem Zug, innerhalb ihres Fensters 0,2–0,7 × Durchmesser).
  - Linienbreiten werden von der Bezugsdüse auf die echte Düse **umgerechnet**
    (`Flow::extrusion_width_for_nozzle`, `Flow.cpp` ~96: 0,42 bei 0,4 → 0,21 bei 0,2 → 0,63 bei 0,6).
  - Werte je Durchmesser aus der Regeltabelle: Wandanzahl, Deckschichten, Rückzug, Stützabstand,
    Reinigungsturm-Linienbreite (`multi_nozzle_*`, `PrintConfig.hpp` ~2305).
  - Reinigungsturm mit Werten je Düse (`set_per_nozzle_tower_params`, `Print.cpp` ~4223).
  - Im 3MF meldet `slice_info.config` den tatsächlich genutzten Durchmesser je Extruder (`bbs_3mf.cpp` ~9188).

**b) Ohne den Modus (Einzeldurchmesser-Weg, das ist der H2C heute):**

- `nozzle_diameter` darf zwar `[0.2, 0.6]` sein – keine Prüfung in `Print::validate` verbietet das.
- **Schichthöhe:** eine gemeinsame `layer_height` für alle. `validate` prüft nur „Layer height cannot exceed
  nozzle diameter“ gegen die **Bezugsdüse** (`printer_variant`, sonst kleinste Düse; `Print.cpp` ~1760–1771).
  `min/max_layer_height` je Extruder begrenzen nur variable/adaptive Schichthöhen; die feste Schichthöhe wird
  danach wieder zugelassen (`Slicing.cpp` ~150: `max_layer_height = max(max_layer_height, layer_height)`).
  → 0,20 mm Schicht mit 0,2-Düse (Fenster 0,04–0,14) wird **ohne Fehler** geslict.
- **Linienbreiten:** absolute Werte aus dem Prozessprofil gelten unverändert für jede Düse
  (`extrusion_width_for_nozzle` gibt ohne Modus den Wert zurück). Die Prüfung „Too large line width“ vergleicht
  mit 2,5 × **Bezugsdüse** (`Print.cpp` ~1697–1715). → Mit dem 0,4-Prozess druckt die 0,2-Düse 0,42–0,5 mm breite
  Linien (gut doppelt so breit wie die Düse), die 0,6-Düse nur 0,42 (eher zu schmal).
- **Welcher Durchmesser gilt für ein Filament?** `nozzle_diameter_for_filament` (`PrintConfig.cpp` ~621):
  zuerst `filament_diameter_map`, sonst `nozzle_diameter[Filament-Nummer − 1]` – **nach Filament-Nummer, nicht
  über `filament_map`**. Ebenso `min/max_layer_height_from_nozzle` (`Slicing.cpp` ~31–45). Passt nur, wenn
  Filament 1 links und Filament 2 rechts liegt. Bei anderer Zuordnung oder mehr als zwei Filamenten falsch.
- Bambu-CLI ohne Modus: setzt `filament_diameter_map` für **alle** Filamente auf den Durchmesser der
  Bezugsdüse (`printer_variant`; `BambuStudio.cpp` ~3477–3492). → Ohne weitere Angabe rechnet libslic3r in `voll`
  für beide Seiten mit 0,4. Ein per Schalter übergebenes `--filament-diameter-map` wird später wieder darüber
  gelegt (`m_print_config.apply(m_extra_config)`, ~4767); Fall C3 zeigt, ob das so wirkt.
- `printpi-slicer`: `filament_diameter_map` bleibt leer → es gilt `nozzle_diameter[Filament-Nummer − 1]`.
  `voll` und `schlank` liefern bei (2) daher **unterschiedlichen G-Code** (Auto-Breiten, Brücken, Lücken-Füllung).
- **Wechsel-G-Code und Düsenliste** kommen trotzdem richtig: Die Düsenliste je Extruder nimmt
  `nozzle_diameter[e]` (`MultiNozzleUtils.cpp` ~80–95, ~230), daraus `nozzle_diameter_at_nozzle_id` im Wechsel- und
  Start-G-Code (z. B. `M620.10 … H{…}` für Spülen, `M1015.4 … H{…}` Luftdruck-Erkennung). Die Firmware bekommt also
  0,2 bzw. 0,6 mitgeteilt.
- **3MF:** `slice_info.config` schreibt ohne Modus `nozzle_diameters` = `nozzle_diameter` des Profils
  (`0.2,0.6`), je Filament `nozzle_diameter` aus der Düsengruppe (`bbs_3mf.cpp` ~876–895).
- **Reinigungsturm:** ohne Modus eine Turm-Einstellung für beide Düsen (Linienbreite 0 = aus dem Durchmesser
  abgeleitet), Spülmengen je Wechsel aus `nozzle_volume`/Flush-Tabellen.
- **Kalibrierung:** GUI meldet „Flow calibration does not support multiple nozzle diameters at the same time“
  (`CalibUtils.cpp` ~2046) – Kalibrieren nur je Durchmesser getrennt.

**c) „Cannot mix filaments using different nozzle diameters“** gehört **nicht** zu dieser Frage: Die Meldung steht
nur in der GUI (`Plater.cpp` ~8546, `MixedFilamentDialog.cpp` ~2139) und betrifft *Mischfilamente* (ein
Farbverlauf aus zwei Filamenten, `FilamentMixer`). In libslic3r und der CLI gibt es keine solche Sperre.

## Testfälle (Workflow `t86-duesen.yml`)

Würfel 20 mm (Filament 2, rechts) + Schriftzug „T86“ (Klötzchenschrift, Striche 0,8 mm, 1,2 mm hoch, Filament 1,
links). Bambu-CLI mit `--load-assemble-list` (Filament je Objekt), `--filament-map-mode Manual --filament-map 1,2`.
Profile flach (Vererbung aufgelöst wie `profil_flach.py`).

| Fall | Einstellung | Erwartung aus dem Quellcode |
|---|---|---|
| A | beide 0,4 Standard | Referenz, plausibel |
| B | links 0,4 Std, rechts 0,4 High Flow | plausibel; rechts HF-Werte (Düsenvolumen, Volumenstrom 40) |
| C1 | Druckerprofil aus H2C 0.4: `nozzle_diameter [0.2,0.6]`, Schichthöhen-/Rückzugswerte je Seite aus 0.2/0.6-Profil; Prozess 0,20 unverändert; Filament links „@H2C 0.2 nozzle“, rechts „@H2C 0.6 nozzle“ | slict ohne Fehler; Schicht 0,2 außerhalb Fenster der 0,2-Düse; links Linien ~0,42 (zu breit); Volumenstrom links durch 2 mm³/s begrenzt (langsam) |
| C2 | wie C1, Schichthöhe 0,12 (Schnittmenge 0,12–0,14) | Schichthöhe passt für beide; Linienbreiten weiter 0,42 für beide |
| C3 | wie C2 + `--multi-nozzle-diameter-mode 1 --filament-diameter-map "0.2;0.6"` | Modus wird abgeschaltet (Warnung im Protokoll); `filament_diameter_map` vom Schalter bleibt evtl. stehen → Auto-Breiten/Brücken nach echter Düse, Linienbreiten weiter absolut |
| C4 | wie C3, im Paket H2C in `multi_nozzle_rules.json` eingetragen (Werte H2D) | Modus aktiv: Raster 0,2, rechts zusammengefasste Schichten, Linienbreiten umgerechnet. **Nur Engine-Test, nicht für echte Drucke** |
| D | wie C2, Schrift als Teil oben auf dem Würfel (ein Objekt, zwei Düsen) | wie C2, Düsenwechsel nur in den Schrift-Schichten |

`schlank` läuft für A und C1 mit, Modell = 3MF aus dem `voll`-Lauf (Filament je Objekt bleibt erhalten).
Erwartung: Zuordnung Filament → Seite nicht steuerbar (Auto-Gruppierung), Fall B nicht abbildbar.

Auswertung (`skripte/t86_auswerten.py`, Bericht `t86_bericht.md` im Artefakt `t86-bericht`): Exitcode,
Fehlermeldungen, Schichthöhen, Linienbreiten je Filament (Kommentar `LINE_WIDTH` und aus E-Werten
nachgerechnet), größter Volumenstrom gegen Filamentgrenze, T-Wechsel, `NOZZLE_CHANGE`-Blöcke, Temperaturbefehle,
`slice_info.config` (was Drucker/Firmware sehen).

Start (nur von Hand, kostet Actions-Minuten auf `ubuntu-24.04-arm`, geschätzt 10–20 min):
`gh workflow run t86-duesen.yml --ref claude/t86-duesen -f lauf=<grüner bau-Lauf> -f tag=v02.09.02.65`.
**Noch nicht gestartet** – Ergebnisse folgen nach dem Lauf in diesem Dokument.

## Risiken

1. **Firmware/Drucker lehnt die Datei ab oder warnt.** Studio und Drucker vergleichen die Düsen im 3MF
   (`nozzle_diameters`, je Filament `nozzle_diameter`/`volume_type`, `printer_model_id`) mit den eingebauten Düsen.
   Unser abgeleitetes Profil heißt weiter „H2C 0.4 nozzle“ (`printer_variant 0.4`), meldet aber `0.2,0.6`. Ob die
   Firmware das annimmt, ob sie „Düse passt nicht“ meldet oder abbricht, ist im Quellcode nicht sichtbar
   (Firmware ist geschlossen).
2. **Linienbreite/Fluss:** ohne Mehrdurchmesser-Modus absolute Breiten für beide Düsen. 0,2-Düse mit 0,42 mm
   Linien = Überdruck, Verstopfungsgefahr, unsaubere Kanten; 0,6-Düse mit 0,42 mm = schwach, langsam.
3. **Schichthöhe:** eine Schichthöhe für alle. Feinste Düse bestimmt die Obergrenze (0,2 → 0,14 mm), gröbste die
   Untergrenze (0,6 → 0,12 mm). Fenster 0,12–0,14 mm: Körper mit 0,6 wird langsam, Vorteil der großen Düse geht
   größtenteils verloren. 0,2 + 0,8 hat **keine** gemeinsame Schichthöhe (0,14 < 0,16).
4. **Index-Fehler bei Zuordnung:** Durchmesser je Filament nach Filament-Nummer statt Seite (siehe oben). Falsche
   Breiten/Grenzen, sobald Filament-Nummer ≠ Extruder-Nummer.
5. **Kalibrierung je Düse:** Druckausgleich (K-Wert) und Flussrate sind je Filament + Durchmesser + Düsentyp
   gespeichert. Für jede Kombination eigene Kalibrierung; Flow-Kalibrierung mit zwei Durchmessern gleichzeitig ist
   in Studio gesperrt.
6. **Spülen/Turm:** Spülmengen und Turm sind für gleiche Düsen abgestimmt; 0,2-Düse mit 2 mm³/s spült sehr langsam
   (Turm-Zeit). Pro Schicht mit Schrift ein Düsenwechsel → deutlich längere Druckzeit.
7. **Variable Schichthöhe nur im Feinteil** (Idee aus T86) ist ohne Modus eingeschränkt: Bei Reinigungsturm
   verlangt `validate` gleiche Schichthöhen für alle Objekte („The prime tower requires that all objects are
   sliced with the same layer heights“). Ein Teil eines Objekts kann keine eigene Schichthöhe haben.
8. **Mehrdurchmesser-Modus durch Eintrag in `multi_nozzle_rules.json` (C4)** würde zwar die Engine-Logik
   einschalten, ist aber eine Änderung an Bambus Ressourcen für ein Modell, das Bambu dafür nicht freigegeben hat.
   Firmware-Verhalten (zusammengefasste Schichten, Turm je Düse) dafür ungeprüft. **Nicht für echte Drucke ohne
   Freigabe.**

## Vorschlag für printpi

**Stufe 1 – Standard/High Flow je Seite (bald machbar):**
- `printpi-slicer` um `--nozzle-volume-type L,R` und `--filament-map 1,2,…` (mit `filament_map_mode = Manual`)
  erweitern; `filament_volume_map` je Filament aus der Seite ableiten. Werte bevorzugt aus dem gemeldeten
  Druckerzustand (eingebaute Düsen), nicht frei eingegeben.
- Prüfung vor dem Slicen: Filament passt zum Düsentyp (`resources/info/nozzle_incompatibles.json`, z. B. CF nicht
  in 0,4 High Flow).
- Vergleichslauf `voll` ↔ `schlank` mit Fall B (G-Code identisch) als Freigabebedingung.

**Stufe 2 – verschiedene Durchmesser je Seite (nur als Versuch, hinter Schalter):**
- Profil-Erzeugung in printpi: aus „H2C 0.4 nozzle“ ableiten, `nozzle_diameter [L,R]`, `min/max_layer_height`,
  `retraction_length` je Seite aus den Bambu-Profilen der jeweiligen Düse; Filamentprofil je Seite aus
  „@BBL H2C <d> nozzle“ (Volumenstrom!).
- **Filament-Reihenfolge festlegen:** Filament-Nummer = Seite (Filament 1 links, 2 rechts), solange der
  Index-Fehler besteht; `filament_diameter_map` in `printpi-slicer` immer ausdrücklich setzen.
- **Linienbreiten je Teil** über Objekt-/Teil-Einstellungen (Overrides im 3MF bzw. per Teil im Assemble-Weg):
  Feinteil ~1,05 × 0,2 = 0,22 mm, Körper ~1,05 × 0,6 = 0,62 mm. Prozess dafür mit relativ kleiner Wandzahl.
- **Grenzen prüfen (harte Fehler in printpi):** gemeinsame Schichthöhe muss im Fenster jeder benutzten Düse liegen
  (0,2–0,7 × d bzw. Profilwerte); erste Schicht ebenso; Linienbreite je Teil 1,0–1,6 × d seiner Düse; gültige
  Paare z. B. 0,2+0,4 (0,08–0,14), 0,4+0,6 (0,12–0,28), 0,4+0,8 (0,16–0,28), 0,2+0,6 (0,12–0,14);
  **0,2+0,8 ablehnen**.
- Nach dem Slicen den G-Code mit `t86_auswerten.py` prüfen (Breiten je Werkzeug, Volumenstrom, T-Wechsel) und
  erst dann zum Drucker.
- Langfristig: Bambu schaltet den Mehrdurchmesser-Modus vielleicht für den H2C frei (Eintrag in
  `multi_nozzle_rules.json`). Dann entfällt die Handarbeit; printpi sollte das bei jeder neuen Bambu-Version
  prüfen (`neue-version.yml`: `jq '.printer_models | keys'`).

## Nur mit Probedruck klärbar (nach Freigabe, H2C)

- Nimmt der H2C eine Datei mit `nozzle_diameters 0.2,0.6` aus einem „0.4“-Profil an, warnt er oder bricht er ab?
- Spült/wechselt er korrekt (`M620.10 … H0.2`), stimmt die Luftdruck-/Verstopfungserkennung mit 0,2?
- Druckbild 0,2-Düse bei 0,12 mm Schicht und 0,22 mm Linie; Haftung Schrift auf Körper (Fall D).
- Druckzeit und Turm-Menge mit Düsenwechsel je Schicht.
- High Flow rechts (Fall B): Qualität, Zeitgewinn, ob die Firmware die gemeldeten Typen mit den eingebauten
  vergleicht.
- Kalibrierwerte (K-Faktor, Fluss) je Düse übernommen?

Reihenfolge: erst Fall B (geringes Risiko), dann D mit 0,4 + 0,6 (gemeinsames Fenster 0,12–0,28 mm, weniger
extrem als 0,2 + 0,6), erst danach 0,2 + 0,6. Jeder Druck nur nach Freigabe des Nutzers.
