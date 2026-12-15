// vorschau – kleiner Software-Renderer für die Vorschaubilder der .gcode.3mf (ohne OpenGL).
// Teil von printpi-slicer. Lizenz: AGPL-3.0 (wie Bambu Studio).
//
// Nur Standardbibliothek. Ahmt die Bilder nach, die Bambu Studio im Kommandozeilenmodus mit OpenGL rendert
// (GLCanvas3D::_render_thumbnail_internal, Shader resources/shaders/110/thumbnail.*):
//   Licht      -> Metadata/plate_N.png          (Iso-Ansicht von vorn rechts, beleuchtet)
//   OhneLicht  -> Metadata/plate_no_light_N.png (Iso, Filamentfarbe ohne Licht, Alpha = 255 - (Extruder-1))
//   Licht+Oben -> Metadata/top_N.png            (Draufsicht auf das ganze Bett, beleuchtet)
//   Pick       -> Metadata/pick_N.png           (Draufsicht, RGB = Objekt-ID, Alpha 255)
// Die Pixel liegen wie bei OpenGL zeilenweise von UNTEN nach oben vor (store_bbs_3mf dreht sie beim PNG-Schreiben).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace printpi::vorschau {

struct Farbe {
    float r = 1.f, g = 1.f, b = 1.f, a = 1.f;
};

// "#RRGGBB" oder "#RRGGBBAA" wie BitmapCache::parse_color4; ungültig -> schwarz, deckend (wie Bambu).
Farbe lies_farbe(const std::string &text);

// Ein Dreiecksnetz, das NICHT kopiert wird: Zeiger auf die Daten des Aufrufers (z. B. indexed_triangle_set).
struct Netz {
    const float   *ecken      = nullptr; // x,y,z je Ecke (lokal)
    size_t         anz_ecken  = 0;
    const int32_t *dreiecke   = nullptr; // 3 Eckindizes je Dreieck
    size_t         anz_dreiecke = 0;
    double         matrix[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; // lokal -> Welt, 3x4 zeilenweise (mm)
    int            extruder   = 1;        // 1-basiert, wählt die Filamentfarbe
    uint32_t       objekt_id  = 0;        // für das Pick-Bild (nur die unteren 24 Bit)
};

struct Szene {
    std::vector<Netz>  netze;
    std::vector<Farbe> filamentfarben;        // Index 0 = Filament 1
    double bett_min_x = 0, bett_min_y = 0;    // Druckbereich (printable_area) für die Draufsicht
    double bett_max_x = 256, bett_max_y = 256;
};

enum class Ansicht { Iso, Oben };
enum class Modus { Licht, OhneLicht, Pick };

struct Bild {
    unsigned             breite = 0, hoehe = 0;
    std::vector<uint8_t> rgba; // breite*hoehe*4, Zeilen von unten nach oben
};

// Rendert die Szene. supersampling 1 = ohne Kantenglättung, 2 = 2x2 Abtastwerte je Pixel.
// Für Pick und OhneLicht wird immer ohne Glättung gerendert (die Werte sind Kennungen, keine Farben).
// Speicher: (breite*supersampling) * (hoehe*supersampling) * 8 Byte vorübergehend, plus das Ergebnis.
// Kanten über 2048 Pixel oder 0 ergeben ein leeres Bild (0x0). Ecken mit NaN/Inf und Dreiecke außerhalb des Bildes
// werden übersprungen; wirft außer std::bad_alloc nichts.
Bild rendere(const Szene &szene, Ansicht ansicht, Modus modus, unsigned breite, unsigned hoehe, unsigned supersampling = 2);

} // namespace printpi::vorschau
