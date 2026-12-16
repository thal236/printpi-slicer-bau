// Eigenständiger Test für schlank/vorschau.cpp – ohne libslic3r, nur Standardbibliothek.
// Lizenz: AGPL-3.0 (wie printpi-slicer).
//
//   g++ -std=c++17 -O2 -Wall -Wextra -I schlank schlank/vorschau.cpp schlank/test/vorschau_test.cpp -o vorschau_test
//   ./vorschau_test [ausgabeordner]
//
// Rendert einen 20-mm-Würfel (Filament 1, orange) und einen kleinen Quader (Filament 2, schwarz) auf einem
// 256x256-Bett, prüft einige Pixel und schreibt die vier Bilder als PNG (unkomprimiert, eigener Mini-Schreiber).

#include "vorschau.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace printpi::vorschau;

namespace {

// --- Mini-PNG (Deflate "stored", keine Kompression) – nur zum Anschauen der Testbilder ---------------
uint32_t crc_tab[256];
void     crc_init()
{
    for (uint32_t n = 0; n < 256; ++n) {
        uint32_t c = n;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
        crc_tab[n] = c;
    }
}
uint32_t crc(const uint8_t *p, size_t n, uint32_t c = 0xffffffffu)
{
    for (size_t i = 0; i < n; ++i) c = crc_tab[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c;
}
void be32(std::vector<uint8_t> &v, uint32_t x)
{
    for (int i = 3; i >= 0; --i) v.push_back(uint8_t(x >> (8 * i)));
}
void chunk(std::vector<uint8_t> &out, const char *typ, const std::vector<uint8_t> &daten)
{
    be32(out, uint32_t(daten.size()));
    std::vector<uint8_t> td(typ, typ + 4);
    td.insert(td.end(), daten.begin(), daten.end());
    out.insert(out.end(), td.begin(), td.end());
    be32(out, crc(td.data(), td.size()) ^ 0xffffffffu);
}
bool schreibe_png(const std::string &pfad, const Bild &b)
{
    // Zeilen von unten nach oben -> PNG von oben nach unten
    std::vector<uint8_t> roh;
    for (unsigned y = 0; y < b.hoehe; ++y) {
        roh.push_back(0);
        const uint8_t *z = &b.rgba[size_t(b.hoehe - 1 - y) * b.breite * 4];
        roh.insert(roh.end(), z, z + size_t(b.breite) * 4);
    }
    std::vector<uint8_t> z{0x78, 0x01};
    for (size_t pos = 0; pos < roh.size();) {
        size_t n = std::min<size_t>(65535, roh.size() - pos);
        z.push_back(pos + n == roh.size() ? 1 : 0);
        z.push_back(uint8_t(n)), z.push_back(uint8_t(n >> 8));
        z.push_back(uint8_t(~n)), z.push_back(uint8_t(~n >> 8));
        z.insert(z.end(), roh.begin() + pos, roh.begin() + pos + n);
        pos += n;
    }
    uint32_t a = 1, s = 0;
    for (uint8_t c : roh) a = (a + c) % 65521, s = (s + a) % 65521;
    be32(z, (s << 16) | a);

    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<uint8_t> ihdr;
    be32(ihdr, b.breite), be32(ihdr, b.hoehe);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
    chunk(out, "IHDR", ihdr);
    chunk(out, "IDAT", z);
    chunk(out, "IEND", {});
    FILE *f = std::fopen(pfad.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    return std::fclose(f) == 0 && ok;
}

// --- Testgeometrie --------------------------------------------------------------------------------
struct Quader {
    std::vector<float>   ecken;
    std::vector<int32_t> dreiecke;
    Quader(float x0, float y0, float z0, float x1, float y1, float z1)
    {
        for (int i = 0; i < 8; ++i) {
            ecken.push_back((i & 1) ? x1 : x0);
            ecken.push_back((i & 2) ? y1 : y0);
            ecken.push_back((i & 4) ? z1 : z0);
        }
        // nach außen zeigend, gegen den Uhrzeigersinn
        dreiecke = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4,
                    2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    }
    Netz netz(int extruder, uint32_t id) const
    {
        Netz n;
        n.ecken = ecken.data(), n.anz_ecken = ecken.size() / 3;
        n.dreiecke = dreiecke.data(), n.anz_dreiecke = dreiecke.size() / 3;
        n.extruder = extruder, n.objekt_id = id;
        return n;
    }
};

int fehler = 0;
void pruefe(bool ok, const char *was)
{
    std::printf("%s %s\n", ok ? "ok    " : "FEHLER", was);
    if (!ok) ++fehler;
}
const uint8_t *px(const Bild &b, unsigned x, unsigned y) { return &b.rgba[4 * (size_t(y) * b.breite + x)]; }

} // namespace

int main(int argc, char **argv)
{
    crc_init();
    std::string ordner = argc > 1 ? argv[1] : ".";

    // Würfel 20 mm, lokal um den Ursprung, per Matrix auf (128,128) gestellt; zweites Objekt direkt in Weltkoordinaten.
    Quader wuerfel(-10, -10, 0, 10, 10, 20);
    Quader klotz(150, 120, 0, 160, 136, 8);
    Szene  s;
    Netz   n1 = wuerfel.netz(1, 0x123456);
    n1.matrix[3] = 128, n1.matrix[7] = 128;
    s.netze = {n1, klotz.netz(2, 77)};
    s.filamentfarben = {lies_farbe("#FF8000"), lies_farbe("#000000FF")};

    Bild iso   = rendere(s, Ansicht::Iso, Modus::Licht, 512, 512, 2);
    Bild nolig = rendere(s, Ansicht::Iso, Modus::OhneLicht, 512, 512);
    Bild top   = rendere(s, Ansicht::Oben, Modus::Licht, 512, 512, 2);
    Bild pick  = rendere(s, Ansicht::Oben, Modus::Pick, 512, 512);

    pruefe(iso.rgba.size() == 512u * 512u * 4u, "Bildgröße 512x512 RGBA");
    pruefe(px(iso, 0, 0)[3] == 0 && px(iso, 511, 511)[3] == 0, "Ecken durchsichtig");
    size_t deckend = 0, halb = 0;
    for (size_t i = 3; i < iso.rgba.size(); i += 4) deckend += iso.rgba[i] == 255, halb += (iso.rgba[i] > 0 && iso.rgba[i] < 255);
    pruefe(deckend > 512 * 512 / 10, "Iso-Bild: Objekte füllen > 10 % der Fläche");
    pruefe(halb > 100, "Iso-Bild: geglättete Kantenpixel vorhanden");

    // Würfel steht in der Draufsicht bei (128,128) mm -> Pixel (256,256); 2 mm je Pixel? nein: 512/256 = 2 px je mm.
    const uint8_t *p = px(pick, 256, 256);
    pruefe(p[0] == 0x56 && p[1] == 0x34 && p[2] == 0x12 && p[3] == 255, "Pick: Würfelmitte trägt Objekt-ID 0x123456");
    p = px(pick, 2 * 155, 2 * 128);
    pruefe(p[0] == 77 && p[1] == 0 && p[2] == 0 && p[3] == 255, "Pick: Klotz trägt Objekt-ID 77");
    pruefe(px(pick, 10, 10)[3] == 0, "Pick: Hintergrund 0,0,0,0");
    p = px(top, 256, 256);
    pruefe(p[3] == 255 && p[0] > p[1] && p[1] > p[2], "Draufsicht: Würfeloberseite orange");

    // ohne Licht: Alpha = 255 - (Extruder - 1), Farbe unbeleuchtet; Schwarz wird zu 0.2 grau (51)
    size_t a255 = 0, a254 = 0, sonst = 0;
    bool   farbe_ok = true;
    for (size_t i = 0; i < nolig.rgba.size(); i += 4) {
        uint8_t a = nolig.rgba[i + 3];
        if (a == 255) {
            ++a255;
            farbe_ok &= nolig.rgba[i] == 255 && nolig.rgba[i + 1] == 128 && nolig.rgba[i + 2] == 0;
        } else if (a == 254) {
            ++a254;
            farbe_ok &= nolig.rgba[i] == 51 && nolig.rgba[i + 1] == 51 && nolig.rgba[i + 2] == 51;
        } else if (a != 0)
            ++sonst;
    }
    pruefe(a255 > 0 && a254 > 0 && sonst == 0, "Ohne Licht: Alpha nur 0, 255 (Filament 1) und 254 (Filament 2)");
    pruefe(farbe_ok, "Ohne Licht: reine Filamentfarben");

    // Iso: drei sichtbare Würfelseiten verschieden hell (oben am hellsten)
    std::vector<double> hell;
    for (size_t i = 0; i < iso.rgba.size(); i += 4)
        if (iso.rgba[i + 3] == 255) hell.push_back(iso.rgba[i] + iso.rgba[i + 1] + iso.rgba[i + 2]);
    std::sort(hell.begin(), hell.end());
    hell.erase(std::unique(hell.begin(), hell.end()), hell.end());
    pruefe(hell.size() >= 3, "Iso: mehrere Helligkeitsstufen (Licht wirkt)");

    // Leere Szene: gültiges, ganz durchsichtiges Bild
    Szene leer;
    Bild  e = rendere(leer, Ansicht::Iso, Modus::Licht, 64, 64, 2);
    bool  alles0 = e.rgba.size() == 64u * 64u * 4u;
    for (uint8_t c : e.rgba) alles0 &= c == 0;
    pruefe(alles0, "Leere Szene: durchsichtiges Bild");

    // Zeilenreihenfolge: Zeile 0 ist UNTEN (wie glReadPixels; store_bbs_3mf dreht beim PNG-Schreiben).
    {
        Quader vorn(100, 20, 0, 120, 40, 10); // y = 20..40 mm -> Zeilen 40..80 (von unten gezählt)
        Szene  z;
        z.netze          = {vorn.netz(1, 5)};
        z.filamentfarben = {lies_farbe("#FF8000")};
        Bild pk = rendere(z, Ansicht::Oben, Modus::Pick, 512, 512);
        pruefe(px(pk, 220, 60)[0] == 5 && px(pk, 220, 511 - 60)[3] == 0, "Draufsicht: kleines y steht in den ersten Zeilen (Zeile 0 unten)");
        // Iso: die helle Oberseite des Quaders liegt im Bild über den Seiten -> größere Zeilennummer
        Bild   li = rendere(z, Ansicht::Iso, Modus::Licht, 256, 256, 1);
        int    max_hell = 0;
        for (size_t i = 0; i < li.rgba.size(); i += 4)
            if (li.rgba[i + 3] == 255) max_hell = std::max(max_hell, int(li.rgba[i]));
        double zeile_hell = 0, zeile_rest = 0;
        size_t n_hell = 0, n_rest = 0;
        for (unsigned y = 0; y < 256; ++y)
            for (unsigned x = 0; x < 256; ++x) {
                const uint8_t *q = px(li, x, y);
                if (q[3] != 255) continue;
                if (q[0] == max_hell) zeile_hell += y, ++n_hell;
                else zeile_rest += y, ++n_rest;
            }
        pruefe(n_hell > 0 && n_rest > 0 && zeile_hell / n_hell > zeile_rest / n_rest, "Iso: Oberseite liegt oben (Zeile 0 unten)");
    }

    // Robustheit: kaputte und riesige Eingaben dürfen weder abstürzen noch das Bild der guten Teile zerstören.
    {
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        std::vector<float>   kaputt_e{nan, 0, 0, 10, inf, 0, 0, 10, 5, 1e30f, -1e30f, 3, 0, 0, 1e30f};
        std::vector<int32_t> kaputt_d{0, 1, 2, 2, 3, 4, 0, 2, 4, 0, 1, 99, -1, 0, 1};
        Netz                 k;
        k.ecken = kaputt_e.data(), k.anz_ecken = kaputt_e.size() / 3;
        k.dreiecke = kaputt_d.data(), k.anz_dreiecke = kaputt_d.size() / 3;
        k.objekt_id = 9;
        Szene z = s;
        z.netze.push_back(k);
        Netz kaputte_matrix = n1;
        kaputte_matrix.matrix[3] = std::numeric_limits<double>::quiet_NaN();
        z.netze.push_back(kaputte_matrix);
        Netz leer_netz; // Zeiger null
        leer_netz.anz_ecken = 5, leer_netz.anz_dreiecke = 5;
        z.netze.push_back(leer_netz);
        Bild pk = rendere(z, Ansicht::Oben, Modus::Pick, 512, 512);
        const uint8_t *q = px(pk, 256, 256);
        pruefe(q[0] == 0x56 && q[1] == 0x34 && q[2] == 0x12, "Kaputte Ecken (NaN/Inf/1e30): Draufsicht bleibt richtig");
        Bild li = rendere(z, Ansicht::Iso, Modus::Licht, 512, 512, 2); // Hülle ist riesig -> Teile winzig, aber kein Absturz
        pruefe(li.rgba.size() == 512u * 512u * 4u, "Kaputte Ecken: Iso-Bild ohne Absturz");

        // Teil weit neben dem Bett: Draufsicht zeigt weiter nur das Bett
        Quader fern(5000, 5000, 0, 5020, 5020, 20);
        Szene  f = s;
        f.netze.push_back(fern.netz(1, 8));
        Bild ft = rendere(f, Ansicht::Oben, Modus::Pick, 512, 512);
        pruefe(ft.rgba == pick.rgba, "Teil neben dem Bett: Draufsicht unverändert");

        // Bett ohne Fläche und übergroße Bilder: leeres Ergebnis statt Absturz
        Szene b0 = s;
        b0.bett_max_x = b0.bett_min_x - 1;
        Bild bt = rendere(b0, Ansicht::Oben, Modus::Licht, 64, 64, 2);
        bool leer_ok = bt.rgba.size() == 64u * 64u * 4u;
        for (uint8_t c : bt.rgba) leer_ok &= c == 0;
        pruefe(leer_ok, "Bett ohne Fläche: durchsichtiges Bild");
        Bild gross = rendere(s, Ansicht::Iso, Modus::Licht, 100000, 100000, 4);
        pruefe(gross.breite == 0 && gross.rgba.empty(), "Übergroßes Bild: leeres Ergebnis (0x0)");

        // Sehr viele winzige Dreiecke (kleiner als ein Pixel): läuft durch, Fläche bleibt geschlossen
        const int N = 700; // 700 x 700 Felder = 980.000 Dreiecke auf 100 x 100 mm
        std::vector<float>   ge;
        std::vector<int32_t> gd;
        ge.reserve(size_t(N + 1) * (N + 1) * 3), gd.reserve(size_t(N) * N * 6);
        for (int j = 0; j <= N; ++j)
            for (int i = 0; i <= N; ++i) ge.insert(ge.end(), {78.f + 100.f * i / N, 78.f + 100.f * j / N, 5.f});
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                int a = j * (N + 1) + i, b = a + 1, c = a + N + 1, d = c + 1;
                gd.insert(gd.end(), {a, b, d, a, d, c});
            }
        Netz g;
        g.ecken = ge.data(), g.anz_ecken = ge.size() / 3, g.dreiecke = gd.data(), g.anz_dreiecke = gd.size() / 3;
        g.objekt_id = 3;
        Szene gs;
        gs.netze          = {g};
        gs.filamentfarben = {lies_farbe("#00AE42")};
        Bild   gp = rendere(gs, Ansicht::Oben, Modus::Pick, 512, 512);
        size_t gesetzt = 0, soll = 0;
        for (unsigned y = 160; y < 352; ++y)
            for (unsigned x = 160; x < 352; ++x) ++soll, gesetzt += px(gp, x, y)[0] == 3;
        pruefe(gesetzt == soll, "980.000 winzige Dreiecke: Fläche ohne Löcher");
        Bild gl = rendere(gs, Ansicht::Iso, Modus::Licht, 512, 512, 2);
        size_t voll = 0;
        for (size_t i = 3; i < gl.rgba.size(); i += 4) voll += gl.rgba[i] == 255;
        pruefe(voll > 512 * 512 / 5, "980.000 winzige Dreiecke: Iso-Bild gefüllt");
    }

    bool geschrieben = schreibe_png(ordner + "/plate_1.png", iso) && schreibe_png(ordner + "/plate_no_light_1.png", nolig) &&
                       schreibe_png(ordner + "/top_1.png", top) && schreibe_png(ordner + "/pick_1.png", pick);
    pruefe(geschrieben, "PNG-Dateien geschrieben");

    std::printf("%s\n", fehler ? "TEST FEHLGESCHLAGEN" : "alle Prüfungen bestanden");
    return fehler ? 1 : 0;
}
