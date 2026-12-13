// printpi-schema – gibt das Einstellungs-Schema von libslic3r (Bambu Studio) als JSON aus.
// Liest nur die Definitionen (print_config_def): Schlüssel, Beschriftung, Tooltip, Kategorie, Typ, Einheit,
// Min/Max, Auswahlwerte, Standardwert, Stufe (Simple/Advanced/Develop) und ein Kennzeichen „gefaehrlich“
// für G-Code und Skripte. Slict nichts, lädt keine Profile, kein Netz.
// Lizenz: AGPL-3.0 (wie Bambu Studio). Quelltext: https://github.com/thal236/printpi-slicer-bau
//
// Aufruf:
//   printpi-schema                  wichtige Einstellungen (Liste schlank/wichtige_einstellungen.txt, eingebaut)
//   printpi-schema --alle           alle Einstellungen für FDM-Drucker
//   printpi-schema --liste DATEI    eigene Liste statt der eingebauten
//   printpi-schema --out DATEI      in Datei statt auf die Standardausgabe

#include "libslic3r/libslic3r.h"
#include "libslic3r/Config.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/Utils.hpp"

#include "nlohmann/json.hpp"

#include <boost/algorithm/string.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>

#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// Wird beim Bau aus wichtige_einstellungen.txt erzeugt (CMakeLists.txt): const char *WICHTIGE_EINSTELLUNGEN.
#include "wichtige_einstellungen.h"

using namespace Slic3r;
using json = nlohmann::json;

namespace {

enum Exit { OK = 0, E_PARAM = 2, E_LISTE = 3, E_AUSGABE = 8 };

void hilfe(std::ostream &o = std::cout)
{
    o <<
        "printpi-schema – Einstellungs-Schema von libslic3r (Bambu Studio) als JSON, AGPL-3.0\n"
        "\n"
        "Aufruf:\n"
        "  printpi-schema [--alle] [--liste DATEI] [--out DATEI]\n"
        "\n"
        "Optionen:\n"
        "  (ohne)          nur die wichtigen Einstellungen (eingebaute Liste)\n"
        "  --alle          alle Einstellungen für FDM-Drucker\n"
        "  --liste DATEI   eigene Liste: ein Schlüssel je Zeile, [Gruppe] als Überschrift, # Kommentar\n"
        "  --out DATEI     JSON in Datei schreiben (Standard: Standardausgabe)\n"
        "  --help          diese Hilfe\n"
        "\n"
        "Exitcodes: 0 ok, 2 Parameter, 3 Liste nicht lesbar, 8 Ausgabe nicht schreibbar\n";
}

struct Eintrag {
    std::string schluessel;
    std::string gruppe;
};

// Liste lesen: Schlüssel je Zeile, "[Gruppe]" setzt die Gruppe, "#" Kommentar.
std::vector<Eintrag> lies_liste(std::istream &in)
{
    std::vector<Eintrag> out;
    std::string          gruppe, zeile;
    while (std::getline(in, zeile)) {
        auto raute = zeile.find('#');
        if (raute != std::string::npos) zeile.erase(raute);
        boost::algorithm::trim(zeile);
        if (zeile.empty()) continue;
        if (zeile.front() == '[' && zeile.back() == ']') {
            gruppe = boost::algorithm::trim_copy(zeile.substr(1, zeile.size() - 2));
            continue;
        }
        out.push_back({zeile, gruppe});
    }
    return out;
}

const char *typ_name(ConfigOptionType t)
{
    switch (t) {
    case coFloat: return "float";
    case coFloats: return "floats";
    case coInt: return "int";
    case coInts: return "ints";
    case coString: return "string";
    case coStrings: return "strings";
    case coPercent: return "percent";
    case coPercents: return "percents";
    case coFloatOrPercent: return "float_or_percent";
    case coFloatsOrPercents: return "floats_or_percents";
    case coPoint: return "point";
    case coPoints: return "points";
    case coPoint3: return "point3";
    case coBool: return "bool";
    case coBools: return "bools";
    case coEnum: return "enum";
    case coEnums: return "enums";
    case coPointsGroups: return "points_groups";
    case coIntsGroups: return "ints_groups";
    default: return "unbekannt";
    }
}

const char *stufe_name(ConfigOptionMode m)
{
    switch (m) {
    case comSimple: return "simple";
    case comAdvanced: return "advanced";
    case comDevelop: return "develop";
    default: return "unbekannt";
    }
}

// G-Code und Skripte: werden unverändert an den Drucker gegeben bzw. auf dem Rechner ausgeführt.
// Solche Felder darf printpi nicht frei bearbeitbar anbieten.
std::string gefaehrlich_grund(const ConfigOptionDef &def)
{
    const std::string &k = def.opt_key;
    if (k == "post_process") return "skript";
    if (boost::algorithm::ends_with(k, "_gcode")) return "gcode";
    if (def.is_code) return "code";
    return {};
}

// Standardwert: als Text (wie in Profil-JSON) und – wo sinnvoll – typisiert.
void standard_eintragen(json &j, const ConfigOptionDef &def)
{
    if (!def.default_value) {
        j["standard"] = nullptr;
        return;
    }
    // Wie DynamicConfig: create_default_option() hängt bei Auswahl-Typen die Werteliste (enum_keys_map) an.
    // Der rohe default_value von coEnums hat keine – serialize() darauf stürzt ab.
    std::unique_ptr<ConfigOption> kopie(def.create_default_option());
    const ConfigOption           *opt = kopie.get();
    if (opt == nullptr) {
        j["standard"] = nullptr;
        return;
    }
    const ConfigOptionType typ = opt->type();
    if ((typ == coEnum || typ == coEnums) && def.enum_keys_map == nullptr) {
        // Ohne Werteliste nur die Zahlen ausgeben.
        if (typ == coEnum) j["standard"] = static_cast<const ConfigOptionInt *>(opt)->value;
        else j["standard"] = static_cast<const ConfigOptionInts *>(opt)->values;
        return;
    }
    try {
        j["standard_text"] = opt->serialize();
        switch (typ) {
        case coFloat: j["standard"] = static_cast<const ConfigOptionFloat *>(opt)->value; break;
        case coPercent: j["standard"] = static_cast<const ConfigOptionPercent *>(opt)->value; break;
        case coInt: j["standard"] = static_cast<const ConfigOptionInt *>(opt)->value; break;
        case coBool: j["standard"] = static_cast<const ConfigOptionBool *>(opt)->value; break;
        default:
            if (opt->is_vector()) {
                if (const auto *v = dynamic_cast<const ConfigOptionVectorBase *>(opt))
                    j["standard"] = v->vserialize();
                else
                    j["standard"] = opt->serialize();
            } else {
                j["standard"] = opt->serialize();
            }
        }
    } catch (const std::exception &e) {
        j["standard"] = nullptr;
        j["standard_fehler"] = e.what();
    }
}

json beschreibe(const ConfigOptionDef &def, const std::map<std::string, std::string> &bereich)
{
    json j;
    j["schluessel"] = def.opt_key;
    j["beschriftung"] = def.label;
    if (!def.full_label.empty() && def.full_label != def.label) j["beschriftung_voll"] = def.full_label;
    j["tooltip"]   = def.tooltip;
    j["kategorie"] = def.category;
    auto b = bereich.find(def.opt_key);
    j["bereich"] = b == bereich.end() ? json(nullptr) : json(b->second);
    j["typ"]     = typ_name(def.type);
    j["vektor"]  = (def.type & coVectorType) != 0;
    if (def.nullable) j["nullable"] = true;
    j["einheit"] = def.sidetext;
    if (def.min != ConfigOptionDef::min_default) j["min"] = def.min;
    if (def.max != ConfigOptionDef::max_default) j["max"] = def.max;
    if (!def.ratio_over.empty()) j["bezug"] = def.ratio_over; // Prozentwert bezieht sich auf diese Einstellung
    if (!def.enum_values.empty()) {
        json auswahl = json::array();
        for (size_t i = 0; i < def.enum_values.size(); ++i) {
            json w;
            w["wert"]         = def.enum_values[i];
            w["beschriftung"] = i < def.enum_labels.size() ? def.enum_labels[i] : def.enum_values[i];
            auswahl.push_back(std::move(w));
        }
        j["auswahl"] = std::move(auswahl);
        // Offene Auswahl: Zahl darf auch etwas anderes als die Vorschläge sein.
        if (def.gui_type == ConfigOptionDef::GUIType::i_enum_open || def.gui_type == ConfigOptionDef::GUIType::f_enum_open)
            j["auswahl_offen"] = true;
    }
    standard_eintragen(j, def);
    j["stufe"] = stufe_name(def.mode);
    if (def.multiline) j["mehrzeilig"] = true;
    if (def.readonly) j["nur_lesen"] = true;
    std::string grund = gefaehrlich_grund(def);
    j["gefaehrlich"]  = !grund.empty();
    if (!grund.empty()) j["gefaehrlich_grund"] = grund;
    return j;
}

int lauf(int argc, char **argv)
{
    bool        alle = false;
    std::string liste_datei, ziel;
    for (int i = 1; i < argc; ++i) {
        std::string a    = argv[i];
        auto        wert = [&](const char *name) -> std::string {
            if (i + 1 >= argc) {
                boost::nowide::cerr << "FEHLER: Wert fehlt für " << name << std::endl;
                throw int(E_PARAM);
            }
            return argv[++i];
        };
        if (a == "--help" || a == "-h") { hilfe(); return OK; }
        else if (a == "--alle") alle = true;
        else if (a == "--liste") liste_datei = wert("--liste");
        else if (a == "--out") ziel = wert("--out");
        else {
            boost::nowide::cerr << "FEHLER: Unbekannte Option: " << a << std::endl;
            hilfe(boost::nowide::cerr);
            return E_PARAM;
        }
    }

    // In welchem Profil steht die Einstellung? (Prozess, Filament, Drucker)
    std::map<std::string, std::string> bereich;
    for (const std::string &k : Preset::printer_options()) bereich[k] = "drucker";
    for (const std::string &k : Preset::filament_options()) bereich[k] = "filament";
    for (const std::string &k : Preset::print_options()) bereich[k] = "prozess";

    json einstellungen = json::array();
    json fehlend       = json::array();
    std::string auswahl_art;

    if (alle) {
        auswahl_art = "alle";
        size_t sla = 0;
        for (const auto &[key, def] : print_config_def.options) {
            if (def.printer_technology == ptSLA) { ++sla; continue; } // Bambu-Drucker sind FDM
            einstellungen.push_back(beschreibe(def, bereich));
        }
        if (sla > 0) boost::nowide::cerr << "Hinweis: " << sla << " SLA-Einstellungen ausgelassen." << std::endl;
    } else {
        std::vector<Eintrag> liste;
        if (liste_datei.empty()) {
            auswahl_art = "wichtig";
            std::istringstream in(WICHTIGE_EINSTELLUNGEN);
            liste = lies_liste(in);
        } else {
            auswahl_art = "liste:" + liste_datei;
            boost::nowide::ifstream in(liste_datei);
            if (!in) {
                boost::nowide::cerr << "FEHLER: Liste nicht lesbar: " << liste_datei << std::endl;
                return E_LISTE;
            }
            liste = lies_liste(in);
        }
        std::set<std::string> gesehen;
        for (const Eintrag &e : liste) {
            if (!gesehen.insert(e.schluessel).second) continue; // doppelt
            const ConfigOptionDef *def = print_config_def.get(e.schluessel);
            if (def == nullptr) {
                boost::nowide::cerr << "Warnung: unbekannte Einstellung in der Liste: " << e.schluessel << std::endl;
                fehlend.push_back(e.schluessel);
                continue;
            }
            json j = beschreibe(*def, bereich);
            j["gruppe"] = e.gruppe;
            einstellungen.push_back(std::move(j));
        }
    }

    json out;
    out["programm"]       = "printpi-schema";
    out["libslic3r"]      = SLIC3R_VERSION;
    out["auswahl"]        = auswahl_art;
    out["anzahl"]         = einstellungen.size();
    out["einstellungen"]  = std::move(einstellungen);
    if (!fehlend.empty()) out["fehlend"] = std::move(fehlend);

    // Ungültiges UTF-8 in Texten ersetzen statt abbrechen.
    std::string text = out.dump(1, ' ', false, json::error_handler_t::replace);
    if (ziel.empty()) {
        std::cout << text << std::endl;
        if (!std::cout) return E_AUSGABE;
    } else {
        boost::nowide::ofstream f(ziel, std::ios::binary);
        f << text << '\n';
        if (!f) {
            boost::nowide::cerr << "FEHLER: Datei nicht schreibbar: " << ziel << std::endl;
            return E_AUSGABE;
        }
    }
    boost::nowide::cerr << "printpi-schema: " << out["anzahl"].get<size_t>() << " Einstellungen (" << auswahl_art << ")"
                        << std::endl;
    return OK;
}

} // namespace

int main(int argc, char **argv)
{
    try {
        return lauf(argc, argv);
    } catch (int code) {
        return code;
    } catch (const std::exception &e) {
        boost::nowide::cerr << "FEHLER: " << e.what() << std::endl;
        return 1;
    }
}
