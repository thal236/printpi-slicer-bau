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

    bool geschrieben = schreibe_png(ordner + "/plate_1.png", iso) && schreibe_png(ordner + "/plate_no_light_1.png", nolig) &&
                       schreibe_png(ordner + "/top_1.png", top) && schreibe_png(ordner + "/pick_1.png", pick);
    pruefe(geschrieben, "PNG-Dateien geschrieben");

    std::printf("%s\n", fehler ? "TEST FEHLGESCHLAGEN" : "alle Prüfungen bestanden");
    return fehler ? 1 : 0;
}
