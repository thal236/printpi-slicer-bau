# Pilz-Abweichung: Ursache und Änderung

Stand 13.12.2026, Bambu Studio `v02.09.02.65`. Nur gelesen, nicht gebaut – der Nachweis kommt aus `bau.yml` +
`nachvergleich.yml`.

## Kurz

**Das Original dreht den Pilz beim Anordnen um 3,75° um die Z-Achse, printpi-slicer nicht.**
Das Original-CLI ordnet auch ein einzelnes STL-Objekt mit dem Anordner (libnest2d) an, und dort ist
`allow_rotations` standardmäßig **an**. Der Anordner probiert die Drehung mit der kleinsten umschließenden Box.
printpi-slicer hat ein Einzelobjekt bisher nur in die Bettmitte verschoben (`center_instances_around_point`).

Beim Würfel fällt das nicht auf (kleinste Box = Drehung 0°). Beim Pilz schon: Er ist durch die Welle
(`1 + 0,02·sin(24·θ)`) nicht kreisrund, sondern hat 24 Wellenberge. Seine Box hängt also von der Drehung ab.

## Nachrechnung mit den Zahlen aus dem Vergleich

`G29 A X.. Y.. I.. J..` = Box der ersten Schicht, inkl. der XY-Box des ganzen Objekts
(`GCode::first_layer_projection`, `src/libslic3r/GCode.cpp:1982`, genutzt in Z. 3004–3025).
Die größte Ausdehnung hat der Hut bei z = 36 mm (r = 40 mm × Welle).

| | Mitte | Breite (I/J) | Pilz nachgerechnet (1200 Punkte, Welle) |
|---|---|---|---|
| voll | 87,5217 + 80,9566/2 = **128,0000** | **80,9566** | gedreht um **3,750°**: 80,9566 (Minimum) |
| schlank | 87,2818 + 81,4364/2 = **128,0000** | **81,4364** | ungedreht (0°): 81,4364 |

Beide Werte passen auf 4 Nachkommastellen. Die Mitte ist gleich (128/128), also kein Verschiebungs-, sondern ein
Drehungsunterschied. 3,75° ist genau die Drehung mit der kleinsten Box (Periode der Box: 15°). Gedrehtes Netz ⇒
andere Schnittpolygone in jeder Schicht ⇒ andere Baumstützen, andere Wege (~409 000 Zeilen), etwas anderes
Filament (+0,06 %) und Zeit (−23 s), andere erste Fahrten.

## Code-Stellen

### Original (BambuStudio `src/BambuStudio.cpp`, `CLI::run`)

- Z. 1925: `bool allow_rotations = true, …` – Vorgabe; nur per CLI-Option `--allow-rotations` änderbar
  (`src/libslic3r/PrintConfig.cpp:11825`, Standard `true`).
- Z. 2381–2433: STL geladen ⇒ `need_arrange = true`, `o->ensure_on_bed()`.
- Z. 6472 ff.: `else if (need_arrange)` – mit `plate_to_slice == 0` (`--slice 0`) „global arrange“ (Z. 6532):
  - `get_instance_arrange_poly(minst, m_print_config)` je Instanz (konvexe Hülle, Brim-/Baumstützen-Breite)
  - `partplate_list.preprocess_exclude_areas(unselected, …)` – `bed_exclude_area` (X1C: 0..18 × 0..28) als Hindernis
  - Wischturm als Hindernis nur, wenn `used_filament_set` nicht leer ist (bei STL ohne `--load-filament-ids` leer)
- Z. 6747–6768: `arrange_cfg.allow_rotations = allow_rotations; … min_obj_distance = 0;`
  `update_arrange_params`, `update_selected_items_inflation`, `update_unselected_items_inflation`,
  `get_shrink_bedpts`, `excluded_regions` (Aufweitung 1 mm).
- Z. 6781: `arrangement::arrange(selected, unselected, beds, arrange_cfg);`
- Z. 6830 ff.: `ap.apply()` ⇒ `ModelInstance::apply_arrange_result(offset, rotation)` – **setzt die Drehung**.

### Anordner (`src/libslic3r/Arrange.cpp`, `_arrange`, Z. 950 ff.)

```cpp
if (params.allow_rotations) {
    auto angle = min_area_boundingbox_rotation(itm.transformedShape());
    …
    allowed_angles = {0., angle, angle + PI * 0.25, angle + PI * 0.5, angle + PI * 0.75};
```

Der Platzierer wählt unter diesen Winkeln; beim Pilz gewinnt der Winkel mit kleinster Box.

### printpi-slicer vorher (`schlank/printpi-slicer.cpp`, `platziere()`)

```cpp
if (model.objects.size() == 1 && model.objects.front()->instances.size() == 1) {
    model.center_instances_around_point(bett.center());   // nur verschieben, keine Drehung
} else {
    params.min_obj_distance = coord_t(scale_(6.0));      // auch hier: keine Drehung, anderer Abstand
    arrange_objects(model, bett_s, params);
}
```

## Andere Verdächtige – geprüft, nicht die Ursache

- **Zentrierung** (Bounding-Box vs. konvexe Hülle, Plattenmitte vs. `printable_area`-Mitte): Mitte ist in beiden
  G29-Zeilen exakt 128,0000. Kein Versatz.
- **Netz-Reparatur/Vereinfachung**: Breite schlank = exakt die ungedrehte Rohgeometrie; voll = exakt dieselbe
  Geometrie um 3,75° gedreht. Kein anderes Netz nötig, um die Zahlen zu erklären.
- **Platten-Ursprung**: Platte 1 hat im CLI den Ursprung (0, 0); `postprocess_arrange_polygon` verschiebt für
  `bed_idx 0` nichts. printpi-slicer nutzt `set_plate_origin(0,0,0)`.
- **Standardwerte**: Würfel ist gleichwertig, also passen die Profile; der Unterschied ist geometrisch.

## Änderung (nur `schlank/printpi-slicer.cpp`)

`platziere()` läuft jetzt wie der CLI-Zweig „global arrange“, für ein und für mehrere Objekte:

1. `ensure_on_bed()` je Objekt
2. `get_instance_arrange_poly()` je Instanz (druckbar ⇒ ausgewählt, sonst eigener Lauf)
3. `bed_exclude_area` (je 4 Punkte ⇒ Box) und ggf. `wrapping_exclude_area` als feste Hindernisse
4. `ArrangeParams` wie im CLI: `allow_rotations = true`, `allow_multi_materials_on_same_plate = true`,
   `avoid_extrusion_cali_region = false`, Freiräume/Höhen aus dem Profil, `min_obj_distance = 0`,
   Druckreihenfolge `ByObject` ⇒ `is_seq_print`, `align_to_y_axis` bei `psI3`
5. `update_arrange_params` / `update_selected_items_inflation` / `update_unselected_items_inflation`,
   `get_shrink_bedpts`, `excluded_regions` mit 1 mm
6. `arrangement::arrange(...)`, Ergebnis mit `ap.apply()` übernehmen (Verschiebung **und Drehung**)

Alles sind libslic3r-Funktionen; am Bambu-Code ändert sich nichts. Bewusst weggelassen: Wischturm-Hindernis
(kommt bei STL ohne Filament-Zuordnung im Original nicht vor), Kopien/`--clone-objects`, Plattenlogik für mehrere
Platten.

Nebenwirkung: Mehrere Objekte bekommen jetzt den CLI-Abstand (Brim-/Stützenbreite statt fest 6 mm) und dürfen
gedreht werden – wie im Original.

## Prüfen

1. `bau.yml` auf dem Zweig laufen lassen (schlank neu bauen).
2. `nachvergleich.yml`: Pilz schlank gegen voll.
   - Erwartet: G29-Zeile gleich `G29 A X87.5217 Y87.5217 I80.9566 J80.9566`.
   - Zeilenunterschied in der Größenordnung voll gegen voll (~2000, Rauschen der Baumstützen), nicht mehr ~409 000.
   - Filament und Druckzeit wie voll.
3. Würfel muss gleichwertig bleiben (Drehung 0°, Mitte 128/128).

Falls die G29-Zeile stimmt, aber noch viele Zeilen abweichen: Drehrichtung prüfen (Winkel `angle` vs.
`angle + 45°` – gleiche Box, andere Lage); das entscheidet derselbe Anordner, sollte also gleich sein.
