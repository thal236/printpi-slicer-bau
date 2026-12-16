// vorschau – kleiner Software-Renderer für die Vorschaubilder der .gcode.3mf (ohne OpenGL).
// Teil von printpi-slicer. Lizenz: AGPL-3.0 (wie Bambu Studio). Nur Standardbibliothek.
//
// Kamera, Bildausschnitt und Licht folgen Bambu Studio v02.09.02.65:
//   - Camera::set_iso_orientation(Iso_3): Blick von vorn rechts oben, Richtung zur Kamera (0.5, -0.5, 0.707)
//   - GLCanvas3D::_render_thumbnail_internal: Hüllquader der Teile, x/y je Seite +10 %, z je Seite +20 %,
//     Camera::zoom_to_box mit Rand 1.025; Draufsicht: ganzes Bett, Zoom = min(Breite/Bettbreite, Höhe/Betttiefe)
//   - Shader thumbnail.vs/.fs: zwei Richtungslichter im Kameraraum, Umgebungslicht 0.3, Emission 0.1,
//     Glanzlicht nur vom oberen Licht; Fragmente mit Welt-z < 0 werden verworfen
//   - adjust_color_for_rendering: fast durchsichtig -> weiß mit Alpha 0.3, fast schwarz -> 0.2 grau
//   - flache Schattierung (eine Normale je Dreieck), Rückseiten weggelassen (außer beim Pick-Bild)

#include "vorschau.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace printpi::vorschau {

namespace {

struct V3 {
    double x = 0, y = 0, z = 0;
};
inline V3     operator-(const V3 &a, const V3 &b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline double dot(const V3 &a, const V3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3     cross(const V3 &a, const V3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

constexpr double EPS = 1e-4; // BuildVolume::SceneEpsilon (= EPSILON)
constexpr unsigned MAX_KANTE = 2048; // größte Bildkante in Pixeln (Bambu braucht 512)

// Licht aus thumbnail.vs (Kameraraum)
const V3      LICHT_OBEN{-0.4574957, 0.4574957, 0.7624929};
const V3      LICHT_VORN{0.6985074, 0.1397015, 0.6985074};
constexpr double KORREKTUR      = 0.6;
constexpr double OBEN_DIFFUS    = 0.8 * KORREKTUR;
constexpr double OBEN_GLANZ     = 0.125 * KORREKTUR;
constexpr double GLANZ_EXPONENT = 20.0;
constexpr double VORN_DIFFUS    = 0.3 * KORREKTUR;
constexpr double UMGEBUNG       = 0.3;
constexpr double EMISSION       = 0.1;

inline V3 welt(const double *m, const float *p)
{
    return {m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
            m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]};
}

inline bool endlich(const V3 &p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }

inline double det3(const double *m)
{
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
}

inline uint8_t byte(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    return uint8_t(std::lround(v * 255.0));
}

Farbe angepasst(Farbe f) // adjust_color_for_rendering
{
    if (f.a < 0.1f) return {1.f, 1.f, 1.f, 0.3f};
    if (f.r < 0.2f && f.g < 0.2f && f.b < 0.2f) return {0.2f, 0.2f, 0.2f, f.a};
    return f;
}

struct Kamera {
    V3     rechts, oben, zur_kamera; // Zeilen der Blickrotation
    V3     mitte;                    // Welt-Punkt in der Bildmitte
    double zoom = 1;                 // Pixel je mm (in Abtastauflösung)
};

bool huelle(const Szene &s, V3 &mn, V3 &mx)
{
    const double inf = std::numeric_limits<double>::infinity();
    mn = {inf, inf, inf};
    mx = {-inf, -inf, -inf};
    bool etwas = false;
    for (const Netz &n : s.netze) {
        if (!n.ecken) continue;
        for (size_t i = 0; i < n.anz_ecken; ++i) {
            V3 p = welt(n.matrix, n.ecken + 3 * i);
            if (!endlich(p)) continue; // kaputte Ecke (NaN/Inf) darf den Ausschnitt nicht zerstören
            mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)};
            mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)};
            etwas = true;
        }
    }
    return etwas;
}

} // namespace

Farbe lies_farbe(const std::string &text)
{
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    unsigned char w[4] = {0, 0, 0, 255};
    if ((text.size() == 7 || text.size() == 9) && text[0] == '#') {
        for (size_t i = 0; i < text.size() / 2; ++i) {
            int a = hex(text[1 + 2 * i]), b = hex(text[2 + 2 * i]);
            if (a < 0 || b < 0) {
                w[0] = w[1] = w[2] = 0;
                w[3] = 255;
                break;
            }
            w[i] = (unsigned char) (a * 16 + b);
        }
    }
    return {w[0] / 255.f, w[1] / 255.f, w[2] / 255.f, w[3] / 255.f};
}

Bild rendere(const Szene &szene, Ansicht ansicht, Modus modus, unsigned breite, unsigned hoehe, unsigned supersampling)
{
    Bild bild;
    // Größe begrenzen: schützt vor Überlauf und vor zu viel Speicher (4096² * 2² * 8 Byte wäre schon 512 MB).
    if (breite == 0 || hoehe == 0 || breite > MAX_KANTE || hoehe > MAX_KANTE) return bild; // 0x0 = ungültig
    bild.breite = breite;
    bild.hoehe  = hoehe;
    bild.rgba.assign(size_t(breite) * hoehe * 4, 0); // durchsichtiger Hintergrund (0,0,0,0)

    const unsigned ss = (modus == Modus::Licht) ? std::clamp(supersampling, 1u, 4u) : 1u;
    const unsigned W = breite * ss, H = hoehe * ss;

    // --- Kamera -----------------------------------------------------------------------------------
    Kamera k;
    if (ansicht == Ansicht::Oben) {
        k.rechts     = {1, 0, 0};
        k.oben       = {0, 1, 0};
        k.zur_kamera = {0, 0, 1};
        double bx = (szene.bett_max_x - szene.bett_min_x) + 2 * EPS;
        double by = (szene.bett_max_y - szene.bett_min_y) + 2 * EPS;
        if (!(bx > 0 && by > 0) || !std::isfinite(bx) || !std::isfinite(by)) return bild;
        k.mitte = {(szene.bett_min_x + szene.bett_max_x) / 2, (szene.bett_min_y + szene.bett_max_y) / 2, 0};
        k.zoom  = std::min(std::min(double(breite) / bx, double(hoehe) / by), 250.0) * ss; // Camera::max_zoom
    } else {
        // Rx(-45°) * Rz(315°), siehe Camera::set_iso_orientation
        const double h = std::sqrt(0.5);
        k.rechts       = {h, h, 0};
        k.oben         = {-0.5, 0.5, h};
        k.zur_kamera   = {0.5, -0.5, h};
        V3 mn, mx;
        if (!huelle(szene, mn, mx)) return bild;
        mn.z = -EPS;
        double dx = mx.x - mn.x, dy = mx.y - mn.y, dz = mx.z - mn.z;
        mn.x -= dx * 0.1, mx.x += dx * 0.1;
        mn.y -= dy * 0.1, mx.y += dy * 0.1;
        mn.z -= dz * 0.2, mx.z += dz * 0.2;
        k.mitte = {(mn.x + mx.x) / 2, (mn.y + mx.y) / 2, (mn.z + mx.z) / 2};
        // Camera::calc_zoom_to_bounding_box_factor
        double lo_x = 1e300, lo_y = 1e300, hi_x = -1e300, hi_y = -1e300;
        for (int i = 0; i < 8; ++i) {
            V3 p{(i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z};
            V3 d = p - k.mitte;
            lo_x = std::min(lo_x, dot(d, k.rechts)), hi_x = std::max(hi_x, dot(d, k.rechts));
            lo_y = std::min(lo_y, dot(d, k.oben)), hi_y = std::max(hi_y, dot(d, k.oben));
        }
        double bx = (hi_x - lo_x) * 1.025, by = (hi_y - lo_y) * 1.025;
        if (!(bx > 0 && by > 0)) return bild;
        k.zoom = std::min(double(breite) / bx, double(hoehe) / by) * ss;
    }
    if (!std::isfinite(k.zoom) || k.zoom <= 0 || !endlich(k.mitte)) return bild;

    // --- Puffer: 4 Byte Farbe + 4 Byte Tiefe je Abtastwert ------------------------------------------
    std::vector<uint8_t> farbe(size_t(W) * H * 4, 0);
    std::vector<float>   tiefe(size_t(W) * H, -std::numeric_limits<float>::infinity());

    const double cx = W * 0.5, cy = H * 0.5;
    const size_t anz_farben = szene.filamentfarben.size();

    for (const Netz &netz : szene.netze) {
        if (!netz.ecken || !netz.dreiecke) continue;
        const bool spiegel = det3(netz.matrix) < 0;

        int ext = netz.extruder;
        if (ext <= 0 || size_t(ext) > anz_farben) ext = 1;
        Farbe f = anz_farben ? szene.filamentfarben[size_t(ext) - 1] : Farbe{0.f, 1.f, 0.f, 1.f}; // Bambu: #00FF00
        f       = angepasst(f);

        uint8_t fest[4] = {0, 0, 0, 255}; // Farbe ohne Licht bzw. Pick-Kennung
        if (modus == Modus::OhneLicht) {
            fest[0] = byte(f.r), fest[1] = byte(f.g), fest[2] = byte(f.b);
            fest[3] = uint8_t(std::clamp(255 - (netz.extruder <= 0 ? 0 : netz.extruder - 1), 0, 255));
        } else if (modus == Modus::Pick) {
            fest[0] = uint8_t(netz.objekt_id & 0xFF);
            fest[1] = uint8_t((netz.objekt_id >> 8) & 0xFF);
            fest[2] = uint8_t((netz.objekt_id >> 16) & 0xFF);
        }

        for (size_t t = 0; t < netz.anz_dreiecke; ++t) {
            const int32_t *idx = netz.dreiecke + 3 * t;
            if (idx[0] < 0 || idx[1] < 0 || idx[2] < 0 || size_t(idx[0]) >= netz.anz_ecken || size_t(idx[1]) >= netz.anz_ecken ||
                size_t(idx[2]) >= netz.anz_ecken)
                continue;
            V3 p[3];
            for (int i = 0; i < 3; ++i) p[i] = welt(netz.matrix, netz.ecken + 3 * size_t(idx[i]));
            if (!endlich(p[0]) || !endlich(p[1]) || !endlich(p[2])) continue;

            V3     n   = cross(p[1] - p[0], p[2] - p[0]);
            double len = std::sqrt(dot(n, n));
            if (len <= 0) continue;
            if (spiegel) len = -len;
            n = {n.x / len, n.y / len, n.z / len};
            V3 ne{dot(n, k.rechts), dot(n, k.oben), dot(n, k.zur_kamera)}; // Normale im Kameraraum
            if (modus != Modus::Pick && ne.z <= 0) continue;              // Rückseite

            uint8_t px[4];
            if (modus == Modus::Licht) {
                double nl    = std::max(dot(ne, LICHT_OBEN), 0.0);
                double licht = UMGEBUNG + nl * OBEN_DIFFUS + std::max(dot(ne, LICHT_VORN), 0.0) * VORN_DIFFUS;
                // Glanz: reflect(-L, N) gegen Blickrichtung (0,0,1) der Parallelprojektion
                double rz    = -LICHT_OBEN.z + 2 * dot(ne, LICHT_OBEN) * ne.z;
                double glanz = OBEN_GLANZ * std::pow(std::max(rz, 0.0), GLANZ_EXPONENT);
                px[0] = byte(glanz + f.r * (licht + EMISSION));
                px[1] = byte(glanz + f.g * (licht + EMISSION));
                px[2] = byte(glanz + f.b * (licht + EMISSION));
                px[3] = byte(f.a);
            } else {
                std::copy(fest, fest + 4, px);
            }

            // Bildschirm (y nach oben, Zeile 0 unten), Tiefe (größer = näher), Welt-z zum Verwerfen unter dem Bett
            double sx[3], sy[3], sz[3], wz[3];
            for (int i = 0; i < 3; ++i) {
                V3 d  = p[i] - k.mitte;
                sx[i] = cx + k.zoom * dot(d, k.rechts);
                sy[i] = cy + k.zoom * dot(d, k.oben);
                sz[i] = dot(p[i], k.zur_kamera);
                wz[i] = p[i].z;
            }
            double flaeche = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
            if (!std::isfinite(flaeche) || flaeche == 0) continue;
            // Erst in double auf das Bild begrenzen, dann nach int: riesige Koordinaten (Teil weit neben dem Bett)
            // wären bei der Umwandlung sonst undefiniert.
            const double lx = std::min({sx[0], sx[1], sx[2]}), hx = std::max({sx[0], sx[1], sx[2]});
            const double ly = std::min({sy[0], sy[1], sy[2]}), hy = std::max({sy[0], sy[1], sy[2]});
            if (hx < 0 || hy < 0 || lx > double(W) || ly > double(H)) continue; // ganz außerhalb des Bildes
            const int    x0  = int(std::floor(std::max(lx, 0.0)));
            const int    x1  = int(std::min(std::ceil(hx), double(W) - 1));
            const int    y0  = int(std::floor(std::max(ly, 0.0)));
            const int    y1  = int(std::min(std::ceil(hy), double(H) - 1));
            if (x0 > x1 || y0 > y1) continue;
            const double inv = 1.0 / flaeche;
            if (!std::isfinite(inv)) continue;

            for (int y = y0; y <= y1; ++y) {
                double py = y + 0.5;
                for (int x = x0; x <= x1; ++x) {
                    double px_ = x + 0.5;
                    // baryzentrische Gewichte, auf positive Fläche normiert
                    double w0 = ((sx[1] - px_) * (sy[2] - py) - (sx[2] - px_) * (sy[1] - py)) * inv;
                    double w1 = ((sx[2] - px_) * (sy[0] - py) - (sx[0] - px_) * (sy[2] - py)) * inv;
                    double w2 = 1.0 - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    if (w0 * wz[0] + w1 * wz[1] + w2 * wz[2] < 0) continue; // unter dem Bett
                    float  z  = float(w0 * sz[0] + w1 * sz[1] + w2 * sz[2]);
                    size_t i  = size_t(y) * W + size_t(x);
                    if (!(z > tiefe[i])) continue;
                    tiefe[i] = z;
                    std::copy(px, px + 4, &farbe[4 * i]);
                }
            }
        }
    }
    std::vector<float>().swap(tiefe);

    // --- Verkleinern: Mittelwert mit vormultipliziertem Alpha (Kanten werden weich, nicht dunkel) ----------
    if (ss == 1) {
        bild.rgba.swap(farbe);
        return bild;
    }
    const unsigned n = ss * ss;
    for (unsigned y = 0; y < hoehe; ++y)
        for (unsigned x = 0; x < breite; ++x) {
            unsigned r = 0, g = 0, b = 0, a = 0;
            for (unsigned j = 0; j < ss; ++j)
                for (unsigned i = 0; i < ss; ++i) {
                    const uint8_t *q = &farbe[4 * ((size_t(y) * ss + j) * W + size_t(x) * ss + i)];
                    r += q[0] * q[3], g += q[1] * q[3], b += q[2] * q[3], a += q[3];
                }
            uint8_t *z = &bild.rgba[4 * (size_t(y) * breite + x)];
            if (a == 0) continue;
            z[0] = uint8_t((r + a / 2) / a);
            z[1] = uint8_t((g + a / 2) / a);
            z[2] = uint8_t((b + a / 2) / a);
            z[3] = uint8_t((a + n / 2) / n);
        }
    return bild;
}

} // namespace printpi::vorschau
