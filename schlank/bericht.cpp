// Bericht und Marken-Suche für printpi-slicer, siehe bericht.hpp. Lizenz: AGPL-3.0 wie Bambu Studio.
#include "bericht.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace printpi {

const char *const MERKTEXT_STUDIO = "printpi-studio-v2";
const char *const PP_STAND        = "pp8";
const char *const ANGEWANDT       = "angewandt";
const char *const UMGERECHNET     = "umgerechnet";
const char *const VERWORFEN       = "verworfen";
const char *const NICHT_VORHANDEN = "nicht_vorhanden";

Bericht::Bericht()
{
    j = {{"version", 1},
         {"exit", -1},
         {"platte", {{"geslict", 1}, {"in_datei", 0}, {"einstellungen", nlohmann::json::array()}}},
         {"objekte", nlohmann::json::array()},
         {"ereignisse", nlohmann::json::array()},
         {"nicht_benutzt",
          {{"project_settings", false}, {"eingebettete_profile", 0}, {"ereignisse_in_datei", 0}, {"andere_platten_ereignisse", 0}}},
         {"profil_schluessel_entfernt", nlohmann::json::object()},
         {"warnungen", nlohmann::json::array()}};
}

void Bericht::warnung(const std::string &text)
{
    for (const auto &w : j["warnungen"])
        if (w.is_string() && w.get<std::string>() == text) return;
    j["warnungen"].push_back(text);
}

bool Bericht::schreibe(int exit_code, const std::string &fehler, const std::string &grund) noexcept
{
    if (datei.empty()) return true;
    try {
        j["exit"] = exit_code;
        if (!fehler.empty()) j["fehler"] = fehler;
        if (!grund.empty()) j["fehler_grund"] = grund;
        const std::string tmp = datei + ".teil";
        {
            std::ofstream aus(tmp, std::ios::binary | std::ios::trunc);
            if (!aus) return false;
            // Ungültiges UTF-8 (z. B. aus Objektnamen) ersetzen statt abbrechen.
            aus << j.dump(1, ' ', false, nlohmann::json::error_handler_t::replace) << "\n";
            aus.flush();
            if (!aus) {
                std::remove(tmp.c_str());
                return false;
            }
        }
        if (std::rename(tmp.c_str(), datei.c_str()) != 0) {
            std::remove(tmp.c_str());
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

GcodeMarken suche_marken(const std::string &gcode_pfad, const std::string &zeile_schicht, const std::string &zeile_pause,
                         const std::string &zeile_eigen)
{
    GcodeMarken   erg;
    std::ifstream ein(gcode_pfad, std::ios::binary);
    std::string   zeile;
    const std::string z_text = "; Z_HEIGHT: ";
    bool          hoehe_offen = false; // nach CHANGE_LAYER fehlt noch die Höhe
    while (std::getline(ein, zeile)) {
        if (zeile.empty() || zeile[0] != ';') continue;
        if (!zeile.empty() && zeile.back() == '\r') zeile.pop_back();
        if (zeile == zeile_schicht) {
            erg.schicht_z.push_back(erg.schicht_z.empty() ? 0. : erg.schicht_z.back());
            hoehe_offen = true;
        } else if (hoehe_offen && zeile.compare(0, z_text.size(), z_text) == 0) {
            erg.schicht_z.back() = std::strtod(zeile.c_str() + z_text.size(), nullptr);
            hoehe_offen          = false;
        } else if (zeile == zeile_pause || zeile == zeile_eigen) {
            Marke m;
            m.art     = zeile == zeile_pause ? "pause" : "eigen";
            m.schicht = int(erg.schicht_z.size());
            m.z       = erg.schicht_z.empty() ? 0. : erg.schicht_z.back();
            erg.marken.push_back(m);
        }
    }
    return erg;
}

int naechste_schicht(const std::vector<double> &schicht_z, double z)
{
    if (schicht_z.empty()) return -1;
    auto oben = std::upper_bound(schicht_z.begin(), schicht_z.end(), z);
    if (oben == schicht_z.begin()) return 0;
    auto unten = std::prev(oben);
    if (oben == schicht_z.end()) return z > *unten + 1e-6 ? -1 : int(unten - schicht_z.begin());
    return std::fabs(z - *unten) < std::fabs(z - *oben) ? int(unten - schicht_z.begin()) : int(oben - schicht_z.begin());
}

} // namespace printpi
