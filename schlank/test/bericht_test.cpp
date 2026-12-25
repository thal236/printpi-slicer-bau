// Eigenständiger Test für bericht.cpp (ohne libslic3r):
//   g++ -std=c++17 -O2 -I schlank -I <Ordner mit nlohmann/json.hpp> schlank/bericht.cpp schlank/test/bericht_test.cpp
//   -o bericht_test && ./bericht_test
#include "bericht.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>

static int fehler = 0;
#define PRUEFE(b)                                                                     \
    do {                                                                              \
        if (!(b)) {                                                                   \
            std::cerr << "FALSCH Zeile " << __LINE__ << ": " << #b << std::endl;      \
            ++fehler;                                                                 \
        }                                                                             \
    } while (0)

int main()
{
    using namespace printpi;
    const std::string g = "bericht_test.gcode";
    {
        std::ofstream a(g);
        a << "; CHANGE_LAYER\n; Z_HEIGHT: 0.2\n; LAYER_HEIGHT: 0.2\nG1 X1\n"
             "; CHANGE_LAYER\n; Z_HEIGHT: 0.4\n; PAUSE_PRINTING\nM400 U1\n"
             "; CHANGE_LAYER\r\n; Z_HEIGHT: 0.6\r\n; CUSTOM_GCODE\r\nM117 PP7\r\n"
             "; Z_HEIGHT: 9\n";
    }
    GcodeMarken m = suche_marken(g, "; CHANGE_LAYER", "; PAUSE_PRINTING", "; CUSTOM_GCODE");
    std::remove(g.c_str());
    PRUEFE(m.schicht_z.size() == 3);
    PRUEFE(m.schicht_z.size() == 3 && m.schicht_z[2] == 0.6);
    PRUEFE(m.marken.size() == 2);
    PRUEFE(m.marken.size() == 2 && m.marken[0].art == "pause" && m.marken[0].schicht == 2 && m.marken[0].z == 0.4);
    PRUEFE(m.marken.size() == 2 && m.marken[1].art == "eigen" && m.marken[1].schicht == 3 && m.marken[1].z == 0.6);

    const std::vector<double> z = {0.2, 0.4, 0.6};
    PRUEFE(naechste_schicht(z, 0.05) == 0);
    PRUEFE(naechste_schicht(z, 0.29) == 0);
    PRUEFE(naechste_schicht(z, 0.31) == 1);
    PRUEFE(naechste_schicht(z, 0.4) == 1);
    PRUEFE(naechste_schicht(z, 0.6) == 2);
    PRUEFE(naechste_schicht(z, 0.61) == -1);
    PRUEFE(naechste_schicht({}, 1.) == -1);

    Bericht b;
    b.datei = "bericht_test.json";
    b.warnung("eins");
    b.warnung("eins");
    b.j["objekte"].push_back({{"name", std::string("kaputt\xff")}});
    PRUEFE(b.schreibe(6, "Grund", "ausserhalb_duese"));
    {
        std::ifstream  e(b.datei);
        nlohmann::json j;
        e >> j;
        PRUEFE(j["exit"] == 6 && j["fehler"] == "Grund" && j["fehler_grund"] == "ausserhalb_duese");
        PRUEFE(j["warnungen"].size() == 1 && j["version"] == 1);
    }
    PRUEFE(!std::ifstream(b.datei + ".teil").good());
    std::remove(b.datei.c_str());
    Bericht ohne;
    PRUEFE(ohne.schreibe(0));
    ohne.datei = "/gibt/es/nicht/bericht.json";
    PRUEFE(!ohne.schreibe(0));

    std::cout << (fehler == 0 ? "bericht_test: ok" : "bericht_test: FEHLER") << std::endl;
    return fehler == 0 ? 0 : 1;
}
