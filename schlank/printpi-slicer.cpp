// printpi-slicer – schlankes Kommandozeilenprogramm zum Slicen für Bambu-Lab-Drucker.
// Nutzt nur libslic3r aus Bambu Studio (ohne wxWidgets, GTK, OpenGL, ffmpeg).
// Lizenz: AGPL-3.0 (wie Bambu Studio). Quelltext: https://github.com/thal236/printpi-slicer-bau
//
// Aufruf:
//   printpi-slicer --profile-dir <resources/profiles/BBL> --machine <name[.json]> --process <name[.json]>
//                  --filament <name[.json]> [--filament …] --out <datei.gcode|datei.gcode.3mf> <modell.stl|.3mf>
//
// Version 1: Platte 1 bzw. alle Objekte, Modell mittig aufs Bett, slicen, G-Code bzw. .gcode.3mf schreiben.
// In die .gcode.3mf kommen Vorschaubilder aus dem eigenen Software-Renderer (vorschau.cpp, ohne OpenGL);
// abschaltbar mit --ohne-vorschau.
// --duesen <plan.json>: Düsen am H2C (links + Lager rechts) je Platz belegen – gleiche Größe mit eigener Düse je
// Filament oder automatisch (wenig Spülen); pp4: mehrere Größen ("modus": "mehrdurchmesser", Patch 0001), Typen
// Standard/High Flow je Düse, Filamentweiche. Siehe duesen.hpp, docs/T86_MEHR_GROESSEN.md, docs/PP4_BERICHT.md.
// Ohne --duesen verhält sich das Programm wie bisher.
// --version zeigt die Merktexte der Fähigkeiten (z. B. printpi-duesen-gleich-v1, printpi-duesen-mix-v1).
// Projektwerte (printpi-projektwerte-v1): Spülmengen-Faktor (flush_multiplier) und Turm-Position (wipe_tower_x/y)
// sind in Bambu keine Prozess-, sondern Projektwerte. Sie dürfen in der --process-Datei stehen (früher als „ungültige
// Schlüssel“ verworfen) oder kommen mit --projekt-aus-3mf aus Metadata/project_settings.config der 3MF.
// Studio-Daten am Modell (pp7, printpi-studio-v1): --bericht, --ereignisse, --schichtprofil, --platte-aus-3mf,
// --platte N. Schichthöhen-Profil, Höhenbereiche und Ereignisse je Schicht wirken oder der Lauf endet mit Exit 6 und
// klarem Grund; der Bericht nennt, was angewandt oder verworfen wurde. Siehe bericht.hpp, docs/PP7.md.
// pp8 (printpi-studio-v2, printpi-duesen-wechsel-v1): Filamentwechsel je Schicht auch an Druckern mit mehreren Düsen
// (H2C, H2D, H2D Pro, X2D, H3C, P3C), mit und ohne Düsenplan; Düsenplan an H2D/H2D Pro/X2D; Modus mehrdurchmesser an
// H3C/P3C und H2D/H2D Pro. Siehe docs/PP8.md.

#include "libslic3r/libslic3r.h"
#include "libslic3r/Config.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/ModelArrange.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/BuildVolume.hpp"
#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/GCode/ToolOrdering.hpp"
#include "libslic3r/CustomGCode.hpp"
#include "libslic3r/Slicing.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/Platform.hpp"
#include "libslic3r/Log.hpp"
#include "libslic3r/LocalesUtils.hpp"

#include "nlohmann/json.hpp"

#include "vorschau.hpp"
#include "duesen.hpp"
#include "bericht.hpp"

#include <boost/filesystem.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/nowide/iostream.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Slic3r;
namespace fs = boost::filesystem;

namespace {

// Exitcodes
enum Exit { OK = 0, E_PARAM = 2, E_PROFIL = 3, E_MODELL = 4, E_BETT = 5, E_PRUEFUNG = 6, E_SLICEN = 7, E_EXPORT = 8, E_DUESENPLAN_FEHLT = 9 };

struct Fehler : std::runtime_error {
    int         code;
    std::string grund; // festes Wort für den Bericht (fehler_grund), leer = keines
    Fehler(int c, const std::string &m, const std::string &g = std::string()) : std::runtime_error(m), code(c), grund(g) {}
};

// Bericht (--bericht). Global, damit main() ihn auch bei Abbruch schreiben kann.
printpi::Bericht g_bericht;

// Merktexte der Fähigkeiten, fest im Programm (printpi sucht sie im Programmtext oder in --version/--help).
const char *const FAEHIGKEITEN[] = {"printpi-duesen-v1", printpi::MERKTEXT_DUESEN_GLEICH, printpi::MERKTEXT_DUESEN_MIX,
                                    "printpi-projektwerte-v1", printpi::MERKTEXT_WERKZEUG,
                                    printpi::MERKTEXT_STUDIO, printpi::MERKTEXT_DUESEN_WECHSEL};

// Projektwerte (PresetBundle s_project_options), die printpi setzen darf. Sie stehen nicht im Prozessprofil; Bambu
// Studio speichert sie im Projekt (project_settings.config). Spülmengen-Faktor je Extruder (Print.cpp: Spülmenge ×
// flush_multiplier[Extruder], bei prime_volume_mode Fast flush_multiplier_fast), Turm-Ecke vorn links je Platte.
const char *const PROJEKT_SCHLUESSEL[] = {"flush_multiplier", "flush_multiplier_fast", "prime_volume_mode",
                                          "wipe_tower_x", "wipe_tower_y", "wipe_tower_rotation_angle"};

bool ist_projekt_schluessel(const std::string &k)
{
    for (const char *p : PROJEKT_SCHLUESSEL)
        if (k == p) return true;
    return false;
}

// Einstellungen je Platte aus Metadata/model_settings.config (<plate>), die --platte-aus-3mf anwendet. Alles andere
// an der Platte (filament_map …) wird für den Zieldrucker neu bestimmt und nie übernommen.
const char *const PLATTEN_SCHLUESSEL[] = {"curr_bed_type", "print_sequence", "first_layer_print_sequence",
                                          "other_layers_print_sequence", "other_layers_print_sequence_nums", "spiral_mode"};

bool ist_platten_schluessel(const std::string &k)
{
    for (const char *p : PLATTEN_SCHLUESSEL)
        if (k == p) return true;
    return false;
}

std::string slicer_version() { return std::string("v") + SLIC3R_VERSION + "-" + printpi::PP_STAND; }

std::string faehigkeiten_text()
{
    std::string t;
    for (const char *f : FAEHIGKEITEN) t += (t.empty() ? "" : " ") + std::string(f);
    return t;
}

void version()
{
    std::cout << "printpi-slicer (libslic3r aus Bambu Studio)\n"
              << "Version: " << slicer_version() << "\n"
              << "Faehigkeiten: " << faehigkeiten_text() << "\n";
}

void hilfe()
{
    std::cout <<
        "printpi-slicer – schlanker Slicer auf Basis von libslic3r (Bambu Studio), AGPL-3.0\n"
        "\n"
        "Aufruf:\n"
        "  printpi-slicer --profile-dir <resources/profiles/BBL> --machine <name[.json]>\n"
        "                 --process <name[.json]> --filament <name[.json]> [--filament ...]\n"
        "                 --out <datei.gcode|datei.gcode.3mf> <modell.stl|modell.3mf>\n"
        "\n"
        "Optionen:\n"
        "  --profile-dir DIR   Herstellerordner mit machine/, process/, filament/\n"
        "  --resources DIR     resources-Ordner (Standard: zwei Ebenen über --profile-dir)\n"
        "  --machine NAME      Druckerprofil (Dateiname, Pfad oder Profilname)\n"
        "  --process NAME      Prozessprofil\n"
        "  --filament NAME     Filamentprofil, mehrfach möglich (Filament 1, 2, ...)\n"
        "  --out DATEI         Ziel: .gcode oder .gcode.3mf\n"
        "  --ohne-vorschau     keine Vorschaubilder in die .gcode.3mf schreiben\n"
        "  --projekt-aus-3mf   Projektwerte aus Metadata/project_settings.config der 3MF übernehmen (Spülmengen-Faktor\n"
        "                      flush_multiplier[_fast], prime_volume_mode, Turm-Position wipe_tower_x/y, Drehung); Werte\n"
        "                      aus der --process-Datei gehen vor\n"
        "  --duesen DATEI      Düsenplan (JSON): Düsen je Platz mit Durchmesser/Typ (Standard, High Flow), Filament ->\n"
        "                      Düse, optional Teile aus eigenen Dateien (dann kein Modell nötig), Schichthöhe, Feinbereich.\n"
        "                      \"modus\": je_filament (Standard; gleiche Größe, eigene Düse je Filament), auto_spuelen\n"
        "                      (gleiche Größe, Bambu wählt mit wenig Spülen), mehrdurchmesser (mehrere Größen, nur\n"
        "                      ausdrücklich). \"filamentweiche\": true = Track Switch eingebaut und bereit.\n"
        "                      Werkzeugwechsler (H3C/P3C): Düsen ohne \"seite\", \"platz\" = Werkzeug 0..8 (P3C 0..6),\n"
        "                      \"filamente\" = Werkzeug je Filament; ohne --duesen wie das Bambu-CLI (alle Werkzeuge);\n"
        "                      mehrdurchmesser dort mit genau einem Filament je Werkzeug. H2D/H2D Pro/X2D (je Seite eine\n"
        "                      Düse): \"seite\" links/rechts, je_filament oder (H2D, H2D Pro) mehrdurchmesser\n"
        "  --bericht DATEI     JSON-Bericht: was aus dem Modell angewandt oder verworfen wurde (je mit Grund), auch\n"
        "                      bei Abbruch (dann mit \"exit\" und \"fehler\")\n"
        "  --ereignisse DATEI  Ereignisse je Schicht der geslicten Platte als JSON wie Bambu Studio:\n"
        "                      {\"mode\": \"MultiAsSingle\", \"gcodes\": [{\"type\": \"PausePrint\", \"print_z\": 5.0,\n"
        "                      \"extruder\": 1, \"color\": \"\", \"extra\": \"\"}]}; type: PausePrint, ToolChange, Custom,\n"
        "                      Template, ColorChange. Ersetzt die Ereignisse aus der 3MF, leere Liste = keine. Ohne\n"
        "                      --ereignisse werden Ereignisse aus der 3MF nicht benutzt (Bericht: ereignisse_in_datei).\n"
        "                      ToolChange (Filament ab dieser Höhe) geht auch an Druckern mit mehreren Düsen; der\n"
        "                      Bericht nennt je Wechsel die Düse (Platz wie group_id in slice_info.config)\n"
        "  --schichtprofil M   streng (Standard): Schichthöhen-Profil passt nicht zu Düse/erster Schicht = Exit 6;\n"
        "                      verwerfen: ohne Profil slicen wie Bambu Studio, mit Warnung und im Bericht\n"
        "  --platte-aus-3mf    Einstellungen der geslicten Platte anwenden (Plattentyp curr_bed_type, print_sequence,\n"
        "                      first_layer_/other_layers_print_sequence, spiral_mode); steht der Schlüssel in der\n"
        "                      --process-Datei selbst, geht sie vor; filament_map der Platte nie\n"
        "  --platte N          Platte N der 3MF slicen statt Platte 1 (Teile, Lage, Turm-Lage, Einstellungen dieser\n"
        "                      Platte); die Ausgabe enthält sie als Platte 1\n"
        "  --log N             Protokollstufe 0..5 (Standard 1 = nur Fehler)\n"
        "  --version           Version und Fähigkeiten (Merktexte)\n"
        "  --help              diese Hilfe\n"
        "\n"
        "Ausgabe (stdout): Fertig, Geschaetzte Druckzeit, Filament, Rechenzeit; mit Turm zusätzlich\n"
        "  \"Turm: x0 x1 y0 y1\" (Grundfläche mit Rand, mm). Gesetzte Turm-Position auf einem Teil oder neben dem\n"
        "  Bett = Exit 6\n"
        "\n"
        "Exitcodes: 0 ok, 2 Parameter/Plan ungültig, 3 Profil, 4 Modell, 5 Bett/Platz, 6 Prüfung (Plan, Schichtprofil,\n"
        "Höhenbereich oder Ereignis passt nicht zu Drucker/Profil/Modell), 7 Slicen, 8 Export, 9 H2C mit mehreren Filamenten ohne --duesen\n"
        "Fähigkeiten: " << faehigkeiten_text() << "\n";
}

// ---------------------------------------------------------------------------------------------
// Profile laden und Vererbung ("inherits", "include") auflösen – wie PresetBundle::parse_subfile
// ---------------------------------------------------------------------------------------------
struct Profil {
    std::string        name;
    std::string        filament_id;
    DynamicPrintConfig config;
};

class ProfilLader {
public:
    ProfilLader(const fs::path &dir, PresetBundle &bundle) : m_dir(dir), m_bundle(bundle) {}

    static const char *unterordner(Preset::Type t)
    {
        switch (t) {
        case Preset::TYPE_PRINTER: return "machine";
        case Preset::TYPE_PRINT: return "process";
        default: return "filament";
        }
    }

    const DynamicPrintConfig &standard(Preset::Type t) const
    {
        switch (t) {
        case Preset::TYPE_PRINTER: return m_bundle.printers.default_preset().config;
        case Preset::TYPE_PRINT: return m_bundle.prints.default_preset().config;
        default: return m_bundle.filaments.default_preset().config;
        }
    }

    // Angabe vom Benutzer: Pfad, Dateiname im Unterordner oder Profilname.
    fs::path finde_angabe(Preset::Type t, const std::string &angabe)
    {
        fs::path p(angabe);
        if (fs::is_regular_file(p)) return p;
        fs::path q = m_dir / unterordner(t) / angabe;
        if (fs::is_regular_file(q)) return q;
        q = m_dir / unterordner(t) / (angabe + ".json");
        if (fs::is_regular_file(q)) return q;
        fs::path r = finde_name(t, boost::algorithm::ends_with(angabe, ".json") ? angabe.substr(0, angabe.size() - 5) : angabe);
        if (!r.empty()) return r;
        throw Fehler(E_PROFIL, std::string("Profil nicht gefunden (") + unterordner(t) + "): " + angabe);
    }

    // Vollständig aufgelöstes Profil als Preset (für construct_full_config).
    Preset lade_preset(Preset::Type t, const std::string &angabe)
    {
        fs::path datei = finde_angabe(t, angabe);
        Profil   p     = lade_datei(t, datei, 0);
        DynamicPrintConfig cfg = p.config;
        // Projektwerte in der Prozessdatei: nicht als „ungültig“ verwerfen, sondern getrennt merken (projektwerte()).
        if (t == Preset::TYPE_PRINT)
            for (const std::string &k : cfg.keys())
                if (ist_projekt_schluessel(k)) {
                    m_projekt.set_key_value(k, cfg.option(k)->clone());
                    cfg.erase(k);
                }
        if (t == Preset::TYPE_PRINT) {
            // Für --platte-aus-3mf: Schlüssel, die in der Prozessdatei selbst stehen (nicht geerbt), gehen vor der Platte.
            try {
                boost::nowide::ifstream ifs(datei.string());
                nlohmann::json          j;
                ifs >> j;
                if (j.is_object()) {
                    for (auto it = j.begin(); it != j.end(); ++it) m_prozess_schluessel.insert(it.key());
                    // Bambus eigene Profile tragen "from": "system" (pp8: Erstschicht-Linienbreite im Mehrdurchmesser-Modus).
                    auto von = j.find("from");
                    m_prozess_system = von != j.end() && von->is_string() && von->get<std::string>() == "system";
                }
            } catch (...) {}
            // Platten-Einstellungen, die keine Prozesswerte sind (curr_bed_type …): merken, gelten nur mit --platte-aus-3mf.
            for (const char *k : PLATTEN_SCHLUESSEL)
                if (cfg.has(k) && !standard(t).has(k)) m_platte_prozess.set_key_value(k, cfg.option(k)->clone());
        }
        Preset::normalize(cfg);
        for (const std::string &k : cfg.keys())
            if (!standard(t).has(k)) m_entfernt[t == Preset::TYPE_PRINTER ? "drucker" : t == Preset::TYPE_PRINT ? "prozess" : "filament"].push_back(k);
        std::string falsch = Preset::remove_invalid_keys(cfg, standard(t));
        if (!falsch.empty())
            boost::nowide::cerr << "Hinweis: ungültige Schlüssel entfernt (" << p.name << "): " << falsch << std::endl;
        Preset preset(t, p.name);
        preset.config      = std::move(cfg);
        preset.filament_id = p.filament_id;
        preset.is_system   = true;
        preset.loaded      = true;
        if (t == Preset::TYPE_FILAMENT && p.filament_id.empty())
            boost::nowide::cerr << "Hinweis: keine filament_id für " << p.name << std::endl;
        return preset;
    }

    // Projektwerte aus der Prozessdatei (leer, wenn keine darin stehen).
    const DynamicPrintConfig &projektwerte() const { return m_projekt; }
    // Schlüssel, die in der --process-Datei selbst stehen (oberste Datei).
    const std::set<std::string> &prozess_schluessel() const { return m_prozess_schluessel; }
    // Die --process-Datei ist ein Systemprofil von Bambu ("from": "system").
    bool prozess_ist_system() const { return m_prozess_system; }
    // Platten-Einstellungen aus der Prozessdatei, die keine Prozesswerte sind.
    const DynamicPrintConfig &platte_prozess() const { return m_platte_prozess; }
    // Unbekannte Schlüssel, die aus den Profilen entfernt wurden (für den Bericht).
    const std::map<std::string, std::vector<std::string>> &entfernt() const { return m_entfernt; }

private:
    // Name -> Datei: erst <name>.json im Unterordner, sonst alle Dateien (auch Unterordner) durchsuchen.
    fs::path finde_name(Preset::Type t, const std::string &name)
    {
        fs::path basis = m_dir / unterordner(t);
        fs::path direkt = basis / (name + ".json");
        if (fs::is_regular_file(direkt) && name_in_datei(direkt) == name) return direkt;
        auto &index = m_index[t];
        if (index.empty() && fs::is_directory(basis)) {
            for (fs::recursive_directory_iterator it(basis), end; it != end; ++it) {
                if (!fs::is_regular_file(it->path()) || it->path().extension() != ".json") continue;
                std::string n = name_in_datei(it->path());
                if (!n.empty()) index.emplace(n, it->path());
            }
        }
        auto f = index.find(name);
        return f == index.end() ? fs::path() : f->second;
    }

    static std::string name_in_datei(const fs::path &p)
    {
        try {
            boost::nowide::ifstream ifs(p.string());
            nlohmann::json j;
            ifs >> j;
            auto it = j.find("name");
            if (it != j.end() && it->is_string()) return it->get<std::string>();
        } catch (...) {}
        return {};
    }

    const Profil &lade_name(Preset::Type t, const std::string &name, int tiefe)
    {
        std::string schluessel = std::string(unterordner(t)) + "/" + name;
        auto it = m_cache.find(schluessel);
        if (it != m_cache.end()) return it->second;
        fs::path datei = finde_name(t, name);
        if (datei.empty()) throw Fehler(E_PROFIL, std::string("Elternprofil nicht gefunden (") + unterordner(t) + "): " + name);
        Profil p = lade_datei(t, datei, tiefe);
        return m_cache.emplace(schluessel, std::move(p)).first->second;
    }

    Profil lade_datei(Preset::Type t, const fs::path &datei, int tiefe)
    {
        if (tiefe > 30) throw Fehler(E_PROFIL, "Vererbung zu tief oder zyklisch: " + datei.string());
        DynamicPrintConfig                 src;
        std::map<std::string, std::string> kv;
        std::string                        grund;
        ConfigSubstitutionContext          ctx(ForwardCompatibilitySubstitutionRule::EnableSilent);
        int ret = src.load_from_json(datei.string(), ctx, false, kv, grund);
        if (ret != 0 || !grund.empty())
            throw Fehler(E_PROFIL, "Profil nicht lesbar: " + datei.string() + (grund.empty() ? "" : " (" + grund + ")"));

        Profil p;
        p.name = kv[BBL_JSON_KEY_NAME];
        if (p.name.empty()) p.name = datei.stem().string();
        if (auto f = kv.find(BBL_JSON_KEY_FILAMENT_ID); f != kv.end()) p.filament_id = f->second;

        auto inh = kv.find(BBL_JSON_KEY_INHERITS);
        if (inh != kv.end() && !inh->second.empty()) {
            const Profil &eltern = lade_name(t, inh->second, tiefe + 1);
            p.config = eltern.config;
            if (p.filament_id.empty()) p.filament_id = eltern.filament_id;
        } else {
            p.config = standard(t);
        }

        // "include": Liste (oder einzelner Name) von Vorlagen; nur Abweichungen vom Standard übernehmen.
        auto inc = kv.find(BBL_JSON_KEY_INCLUDES);
        if (inc != kv.end() && !inc->second.empty()) {
            std::vector<std::string> namen;
            try {
                nlohmann::json j = nlohmann::json::parse(inc->second);
                if (j.is_array()) {
                    for (auto &e : j)
                        if (e.is_string()) namen.push_back(e.get<std::string>());
                } else if (j.is_string())
                    namen.push_back(j.get<std::string>());
            } catch (...) {
                boost::nowide::cerr << "Hinweis: include nicht lesbar in " << datei.string() << std::endl;
            }
            for (const std::string &n : namen) {
                const Profil &vorlage = lade_name(t, n, tiefe + 1);
                std::vector<std::string> keys = vorlage.config.diff(standard(t));
                p.config.apply_only(vorlage.config, keys);
            }
        }

        p.config.apply(src);
        return p;
    }

    fs::path                                               m_dir;
    PresetBundle                                          &m_bundle;
    std::map<std::string, Profil>                          m_cache;
    std::map<Preset::Type, std::map<std::string, fs::path>> m_index;
    DynamicPrintConfig                                     m_projekt;
    DynamicPrintConfig                                     m_platte_prozess;
    std::set<std::string>                                  m_prozess_schluessel;
    bool                                                   m_prozess_system = false;
    std::map<std::string, std::vector<std::string>>        m_entfernt;
};

// Projektwerte setzen (nach Düsenplan, vor dem Slicen). Spülmengen-Faktor: ein Wert gilt für alle Extruder (Bambu
// rechnet je Extruder, H2C/H2D haben zwei; ToolOrdering füllt fehlende sonst mit 1). Bereich wie Bambus
// Spül-Dialog 0 … 3. Turm-Ecke (vorn links) muss auf dem Bett liegen.
void wende_projektwerte_an(DynamicPrintConfig &cfg, const DynamicPrintConfig &werte, const std::string &quelle)
{
    if (werte.empty()) return;
    const auto  *nd        = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter");
    const size_t extruder  = nd && !nd->values.empty() ? nd->values.size() : 1;
    std::string  text;
    for (const std::string &k : werte.keys()) {
        cfg.set_key_value(k, werte.option(k)->clone());
        if (k == "flush_multiplier" || k == "flush_multiplier_fast") {
            auto &v = cfg.option<ConfigOptionFloats>(k)->values;
            if (v.empty()) throw Fehler(E_PARAM, "Projektwert " + k + " ohne Zahl (" + quelle + ")");
            for (double f : v)
                if (!(f > 0. && f <= 3.)) throw Fehler(E_PARAM, "Projektwert " + k + " außerhalb 0 … 3: " + werte.opt_serialize(k) + " (" + quelle + ")");
            v.resize(extruder, v.back());
        }
        text += (text.empty() ? "" : ", ") + k + "=" + cfg.opt_serialize(k);
    }
    if (cfg.opt_bool("enable_prime_tower")) {
        BoundingBoxf bett(cfg.option<ConfigOptionPoints>("printable_area")->values);
        const auto  *x = cfg.option<ConfigOptionFloats>("wipe_tower_x");
        const auto  *y = cfg.option<ConfigOptionFloats>("wipe_tower_y");
        if (x && y && !x->values.empty() && !y->values.empty()) {
            const double px = x->get_at(0), py = y->get_at(0);
            if (px < bett.min.x() || px > bett.max.x() || py < bett.min.y() || py > bett.max.y())
                throw Fehler(E_PARAM, "Turm-Position wipe_tower_x/y = " + float_to_string_decimal_point(px) + "/" +
                                          float_to_string_decimal_point(py) + " liegt nicht auf dem Bett (" + quelle + ")");
        }
    }
    boost::nowide::cerr << "Projektwerte (" << quelle << "): " << text << std::endl;
}

// ---------------------------------------------------------------------------------------------
// Modell laden und aufs Bett stellen
// ---------------------------------------------------------------------------------------------
// Was die 3MF außer dem Modell enthält (für Plattenwahl, Platten-Einstellungen und den Bericht).
struct DateiInfo {
    size_t                          platten              = 0;
    std::vector<DynamicPrintConfig> platten_cfg;          // Einstellungen je Platte (<plate> in model_settings.config)
    std::vector<std::set<size_t>>   platten_ids;          // identify_id der Teile je Platte
    size_t                          eingebettete_profile = 0;
    bool                            project_settings     = false;
    Pointfs                         bett_quelle;          // printable_area des Druckers der Datei (leer = unbekannt)
    bool                            hinweis_platte_1     = true;
};

Model lade_modell(const std::string &pfad, bool &hat_platten, DynamicPrintConfig *projekt_3mf, DateiInfo &info)
{
    std::string klein = boost::algorithm::to_lower_copy(pfad);
    Model       model;
    hat_platten = false;
    try {
        if (boost::algorithm::ends_with(klein, ".3mf")) {
            DynamicPrintConfig        datei_cfg;
            ConfigSubstitutionContext ctx(ForwardCompatibilitySubstitutionRule::EnableSilent);
            PlateDataPtrs             platten;
            std::vector<Preset *>     projekt_presets;
            bool                      ist_bbl = false;
            Semver                    version;
            model = Model::read_from_file(pfad, &datei_cfg, &ctx,
                                          LoadStrategy::LoadModel | LoadStrategy::LoadConfig | LoadStrategy::AddDefaultInstances,
                                          &platten, &projekt_presets, &ist_bbl, &version);
            // Bambu-Projekt mit Plattenblock (model_settings.config <plate>): Lage aus der Datei übernehmen wie das
            // Original-CLI (need_arrange = false). Achtung: der Leser füllt PlateData::objects_and_instances nicht
            // (nur obj_inst_map mit Datei-IDs); welche Teile auf Platte 1 liegen, entscheidet nur_platte_1() nach Lage.
            hat_platten = !platten.empty();
            if (projekt_3mf)
                for (const char *k : PROJEKT_SCHLUESSEL)
                    if (datei_cfg.has(k)) projekt_3mf->set_key_value(k, datei_cfg.option(k)->clone());
            if (platten.size() > 1 && info.hinweis_platte_1)
                boost::nowide::cerr << "Hinweis: 3MF hat " << platten.size() << " Platten, ohne --platte N wird nur Platte 1 geslict." << std::endl;
            info.platten              = platten.size();
            info.project_settings     = !datei_cfg.empty();
            info.eingebettete_profile = projekt_presets.size();
            if (const auto *pa = datei_cfg.option<ConfigOptionPoints>("printable_area")) info.bett_quelle = pa->values;
            for (const PlateData *p : platten) {
                info.platten_cfg.push_back(p->config);
                std::set<size_t> ids;
                for (const auto &e : p->obj_inst_map)
                    if (e.second.second > 0) ids.insert(size_t(e.second.second));
                info.platten_ids.push_back(std::move(ids));
            }
            release_PlateData_list(platten);
            for (Preset *p : projekt_presets) delete p;
        } else {
            model = Model::read_from_file(pfad, nullptr, nullptr, LoadStrategy::LoadModel | LoadStrategy::AddDefaultInstances);
        }
    } catch (const std::exception &e) {
        throw Fehler(E_MODELL, std::string("Modell nicht lesbar: ") + pfad + " (" + e.what() + ")");
    }
    if (model.objects.empty()) throw Fehler(E_MODELL, "Modell enthält keine Objekte: " + pfad);
    return model;
}

BoundingBoxf bett_flaeche(const DynamicPrintConfig &cfg)
{
    const auto *flaeche = cfg.option<ConfigOptionPoints>("printable_area");
    if (!flaeche || flaeche->values.empty()) throw Fehler(E_BETT, "Druckerprofil ohne printable_area");
    return BoundingBoxf(flaeche->values);
}

// Nur Teile auf Platte 1 behalten. Bambu legt Platte n im Raster ab (Abstand Breite·(1+1/5), PartPlate.cpp
// LOGICAL_PART_PLATE_GAP); Platte 1 liegt im Ursprung. Ein Teil gehört zu Platte 1, wenn die Mitte seines
// Umrisses höchstens den halben Plattenabstand neben dem Bett liegt.
void nur_platte_1(Model &model, const DynamicPrintConfig &cfg)
{
    BoundingBoxf bett  = bett_flaeche(cfg);
    Vec2d        rand  = bett.size() * (0.5 / 5.0);
    size_t       weg   = 0;
    for (int o = int(model.objects.size()) - 1; o >= 0; --o) {
        ModelObject *obj = model.objects[o];
        for (int i = int(obj->instances.size()) - 1; i >= 0; --i) {
            Vec3d m = obj->instance_bounding_box(size_t(i)).center();
            bool  auf_1 = m.x() >= bett.min.x() - rand.x() && m.x() <= bett.max.x() + rand.x() &&
                         m.y() >= bett.min.y() - rand.y() && m.y() <= bett.max.y() + rand.y();
            if (!auf_1) {
                obj->delete_instance(size_t(i));
                ++weg;
            }
        }
        if (obj->instances.empty()) model.delete_object(size_t(o));
    }
    if (weg > 0) boost::nowide::cerr << "Hinweis: " << weg << " Teil(e) liegen nicht auf Platte 1 und werden nicht geslict." << std::endl;
    if (model.objects.empty()) throw Fehler(E_BETT, "Platte 1 ist leer (kein Teil im Bereich des Betts)");
}

// Ohne Lage aus der Datei: eine Instanz mittig, sonst anordnen wie das Original-CLI (BambuStudio.cpp, Anordnen je
// Platte): get_instance_arrange_poly (bed_idx 0, Temperaturen, Rand je Stützenart), update_arrange_params,
// update_selected_items_inflation, get_shrink_bedpts, arrange, ap.apply(). Nicht arrange_objects(): dessen
// get_arrange_polys lässt bed_idx auf UNARRANGED (-1) = libnest2d BIN_ID_UNFIT, dann wird jedes Teil
// übersprungen und throw_if_out_of_bed meldet „Objects could not fit on the bed“ (schon bei 3 Würfeln à 20 mm).
void platziere(Model &model, const DynamicPrintConfig &cfg)
{
    BoundingBoxf bett = bett_flaeche(cfg);
    for (ModelObject *o : model.objects) o->ensure_on_bed();
    if (model.objects.size() == 1 && model.objects.front()->instances.size() == 1) {
        model.center_instances_around_point(bett.center());
    } else {
        arrangement::ArrangePolygons teile;
        for (ModelObject *o : model.objects)
            for (ModelInstance *i : o->instances) {
                arrangement::ArrangePolygon ap = get_instance_arrange_poly(i, cfg);
                ap.itemid                      = int(teile.size());
                teile.emplace_back(std::move(ap));
            }
        arrangement::ArrangeParams params;
        params.min_obj_distance = 0;
        params.allow_rotations  = false;
        if (const auto *ps = cfg.option<ConfigOptionEnum<PrintSequence>>("print_sequence"))
            params.is_seq_print = ps->value == PrintSequence::ByObject;
        try {
            arrangement::update_arrange_params(params, cfg, teile);
            arrangement::update_selected_items_inflation(teile, cfg, params);
            Points bett_pkt = arrangement::get_shrink_bedpts(cfg, params);
            arrangement::arrange(teile, bett_pkt, params);
        } catch (const std::exception &e) {
            throw Fehler(E_BETT, std::string("Anordnen fehlgeschlagen: ") + e.what());
        }
        size_t draussen = 0;
        for (auto &ap : teile)
            if (ap.bed_idx != 0) ++draussen;
        if (draussen > 0)
            throw Fehler(E_BETT, "Objekte passen nicht auf das Bett: " + std::to_string(draussen) + " von " +
                                     std::to_string(teile.size()) + " Teil(en) ohne Platz auf Platte 1");
        for (auto &ap : teile) ap.apply();
    }
    for (ModelObject *o : model.objects) o->ensure_on_bed();
}

// Turm nach dem Slicen prüfen (Grundfläche mit Rand aus Print::first_layer_wipe_tower_corners, Bettkoordinaten).
// Bambu prüft das beim Slicen nach Schichten nicht (nur die Oberfläche beim Verschieben); ohne Prüfung druckt der
// Turm still durch ein Teil. Ausgabe „Turm: x0 x1 y0 y1“ (mm) auf stdout, damit printpi den Platz kennt.
// Turm-Position vom Benutzer (turm_gesetzt): Turm außerhalb des Betts oder auf einem Teil = Exit 6; sonst nur Hinweis.
void pruefe_turm(const Print &print, const Model &model, const DynamicPrintConfig &cfg, bool turm_gesetzt)
{
    const std::vector<Point> ecken = print.first_layer_wipe_tower_corners();
    if (ecken.empty()) return;
    BoundingBoxf turm;
    for (const Point &p : ecken) turm.merge(Vec2d(unscale<double>(p.x()), unscale<double>(p.y())));
    std::printf("Turm: %.1f %.1f %.1f %.1f\n", turm.min.x(), turm.max.x(), turm.min.y(), turm.max.y());
    auto melde = [turm_gesetzt](const std::string &t) {
        if (turm_gesetzt) throw Fehler(E_PRUEFUNG, t);
        boost::nowide::cerr << "Hinweis: " << t << std::endl;
    };
    const BoundingBoxf bett  = bett_flaeche(cfg);
    const double       toler = 0.1;
    if (turm.min.x() < bett.min.x() - toler || turm.max.x() > bett.max.x() + toler || turm.min.y() < bett.min.y() - toler ||
        turm.max.y() > bett.max.y() + toler)
        melde("Turm ragt über das Bett (Turm X " + float_to_string_decimal_point(turm.min.x(), 1) + "–" +
              float_to_string_decimal_point(turm.max.x(), 1) + ", Y " + float_to_string_decimal_point(turm.min.y(), 1) + "–" +
              float_to_string_decimal_point(turm.max.y(), 1) + " mm)");
    for (const ModelObject *o : model.objects)
        for (size_t i = 0; i < o->instances.size(); ++i) {
            if (!o->instances[i]->is_printable()) continue;
            const BoundingBoxf3 b = o->instance_bounding_box(i); // in Bettkoordinaten
            if (b.min.x() < turm.max.x() && b.max.x() > turm.min.x() && b.min.y() < turm.max.y() && b.max.y() > turm.min.y())
                melde("Turm liegt auf Teil \"" + o->name + "\" (Turm X " + float_to_string_decimal_point(turm.min.x(), 1) + "–" +
                      float_to_string_decimal_point(turm.max.x(), 1) + ", Y " + float_to_string_decimal_point(turm.min.y(), 1) + "–" +
                      float_to_string_decimal_point(turm.max.y(), 1) + " mm)");
        }
}

// ---------------------------------------------------------------------------------------------
// Einstellungen wie im Bambu-CLI ergänzen (Einzel-Extruder-Fall)
// ---------------------------------------------------------------------------------------------
void ergaenze_extruder(DynamicPrintConfig &cfg, size_t filamente)
{
    const auto *duesen = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter");
    size_t extruder = duesen ? duesen->values.size() : 1;
    if (extruder == 0) extruder = 1;

    if (!cfg.has("nozzle_volume_type"))
        cfg.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values.resize(extruder, int(nvtStandard));
    auto &nvt = cfg.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values;
    if (nvt.empty()) nvt.resize(extruder, int(nvtStandard));

    auto &fmap = cfg.option<ConfigOptionInts>("filament_map", true)->values;
    auto &vmap = cfg.option<ConfigOptionInts>("filament_volume_map", true)->values;
    if (fmap.size() < filamente) fmap.resize(filamente, 1);
    if (vmap.size() < filamente) vmap.resize(filamente, nvt[0]);
    if (extruder == 1) {
        for (size_t i = 0; i < filamente; ++i) {
            fmap[i] = 1;
            vmap[i] = nvt[0];
        }
    } else {
        boost::nowide::cerr << "Hinweis: Drucker mit " << extruder
                            << " Extrudern – Version 1 nutzt die Zuordnung aus dem Profil (filament_map), ungetestet." << std::endl;
    }
}

// ---------------------------------------------------------------------------------------------
// Vorschaubilder wie Bambu Studio im Kommandozeilenmodus (BambuStudio.cpp, Abschnitt "thumbnails"), aber ohne OpenGL:
//   plate_1.png (512x512, Iso, beleuchtet; store_bbs_3mf macht daraus selbst plate_1_small.png 128x128),
//   plate_no_light_1.png (Iso, ohne Licht, Alpha = Filament), top_1.png und pick_1.png (Draufsicht aufs Bett).
// Nur Modellteile (keine Modifier), Farbe je Teil aus filament_colour nach Extruder-Zuordnung, gemalte
// Mehrfarb-Flächen (mmu_segmentation_facets) je Filament wie GLVolume::simple_render.
// Die Netze werden nicht kopiert; nur gemalte Flächen brauchen eigene Dreieckslisten.
// Gezeichnet werden nur Instanzen, die auch gedruckt werden (is_printable: druckbar und ganz im Druckraum), wie bei
// Bambu (is_volume_in_plate_boundingbox). Ein Teil neben dem Bett würde sonst den Bildausschnitt verzerren.
// Pick-Kennung = inst->id().id: dieselbe Zahl schreibt store_bbs_3mf als identify_id (ohne SaveStrategy::UseLoadedId)
// und der G-Code als Objekt-Label (get_labeled_id, use_loaded_id_for_label bleibt hier false).
// ---------------------------------------------------------------------------------------------
struct Vorschaubilder {
    ThumbnailData no_light, top, pick;
};

static_assert(sizeof(stl_vertex) == 3 * sizeof(float), "stl_vertex muss 3 float sein");
static_assert(sizeof(stl_triangle_vertex_indices) == 3 * sizeof(int32_t), "Dreiecksindizes müssen 3 int32 sein");

void als_thumbnail(printpi::vorschau::Bild &&bild, ThumbnailData &td)
{
    td.width  = bild.breite;
    td.height = bild.hoehe;
    td.pixels = std::move(bild.rgba); // Zeilen von unten nach oben wie glReadPixels
}

void rendere_vorschau(const Model &model, const DynamicPrintConfig &cfg, ThumbnailData &platte, Vorschaubilder &vb)
{
    namespace vs = printpi::vorschau;
    vs::Szene szene;
    if (const auto *farben = cfg.option<ConfigOptionStrings>("filament_colour"))
        for (const std::string &f : farben->values) szene.filamentfarben.push_back(vs::lies_farbe(f));
    if (const auto *flaeche = cfg.option<ConfigOptionPoints>("printable_area"); flaeche && !flaeche->values.empty()) {
        BoundingBoxf bett(flaeche->values);
        szene.bett_min_x = bett.min.x(), szene.bett_min_y = bett.min.y();
        szene.bett_max_x = bett.max.x(), szene.bett_max_y = bett.max.y();
    }

    auto netz = [](const indexed_triangle_set &its, const Transform3d &m, int extruder, uint32_t id) {
        vs::Netz n;
        n.ecken        = its.vertices.empty() ? nullptr : its.vertices.front().data();
        n.anz_ecken    = its.vertices.size();
        n.dreiecke     = its.indices.empty() ? nullptr : its.indices.front().data();
        n.anz_dreiecke = its.indices.size();
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) n.matrix[4 * r + c] = m(r, c);
        n.extruder  = extruder;
        n.objekt_id = id & 0x00FFFFFF;
        return n;
    };

    const size_t anz_farben = szene.filamentfarben.size();
    std::list<std::vector<indexed_triangle_set>> gemalt; // muss bis nach dem Rendern leben (list: Adressen bleiben fest)
    for (const ModelObject *obj : model.objects) {
        for (const ModelVolume *vol : obj->volumes) {
            if (!vol->is_model_part()) continue;
            int ext = vol->extruder_id();
            if (ext <= 0) ext = 1;
            const std::vector<indexed_triangle_set> *teile = nullptr;
            const bool wird_gedruckt = std::any_of(obj->instances.begin(), obj->instances.end(),
                                                   [](const ModelInstance *i) { return i->is_printable(); });
            if (!wird_gedruckt) continue;
            if (!vol->mmu_segmentation_facets.empty() && anz_farben > 1) {
                gemalt.emplace_back();
                vol->mmu_segmentation_facets.get_facets(*vol, gemalt.back());
                teile = &gemalt.back();
            }
            for (const ModelInstance *inst : obj->instances) {
                if (!inst->is_printable()) continue;
                const Transform3d m  = inst->get_matrix() * vol->get_matrix();
                const uint32_t    id = uint32_t(inst->get_labeled_id()); // = identify_id in slice_info und Objekt-Label im G-Code
                if (!teile) {
                    szene.netze.push_back(netz(vol->mesh().its, m, ext, id));
                    continue;
                }
                // Index 0 = ungemalt (Teil-Extruder), Index k = Filament k (zu groß -> Filament 1), wie GLVolume::simple_render
                for (size_t k = 0; k < teile->size(); ++k) {
                    if ((*teile)[k].indices.empty()) continue;
                    int e = (k == 0) ? (size_t(ext) <= anz_farben ? ext : 1) : (k <= anz_farben ? int(k) : 1);
                    szene.netze.push_back(netz((*teile)[k], m, e, id));
                }
            }
        }
    }

    als_thumbnail(vs::rendere(szene, vs::Ansicht::Iso, vs::Modus::Licht, 512, 512, 2), platte);
    als_thumbnail(vs::rendere(szene, vs::Ansicht::Iso, vs::Modus::OhneLicht, 512, 512), vb.no_light);
    als_thumbnail(vs::rendere(szene, vs::Ansicht::Oben, vs::Modus::Licht, 512, 512, 2), vb.top);
    als_thumbnail(vs::rendere(szene, vs::Ansicht::Oben, vs::Modus::Pick, 512, 512), vb.pick);
}

void schreibe_3mf(const std::string &ziel, const std::string &gcode, Model &model, DynamicPrintConfig &cfg, Print &print,
                  GCodeProcessorResult &result, bool mit_vorschau)
{
    PlateData *pd = new PlateData();
    pd->plate_index = 0;
    for (size_t o = 0; o < model.objects.size(); ++o)
        for (size_t i = 0; i < model.objects[o]->instances.size(); ++i)
            pd->objects_and_instances.emplace_back(int(o), int(i));
    pd->filament_maps    = cfg.option<ConfigOptionInts>("filament_map", true)->values;
    pd->gcode_file       = gcode;
    pd->is_sliced_valid  = true;
    pd->gcode_prediction = std::to_string(
        int(result.print_statistics.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time));
    pd->toolpath_outside        = result.toolpath_outside;
    pd->timelapse_warning_code  = result.timelapse_warning_code;
    pd->is_label_object_enabled = result.label_object_enabled;
    pd->limit_filament_maps     = result.limit_filament_maps;
    pd->layer_filaments         = result.layer_filaments;
    pd->filament_change_sequence = result.filament_change_sequence;
    pd->nozzle_change_sequence   = result.nozzle_change_sequence;
    pd->optimal_assignment       = result.optimal_assignment;
    pd->pause_printing           = result.pause_printing;
    const PrintStatistics &ps = print.print_statistics();
    if (ps.total_weight != 0.0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.2f", ps.total_weight);
        pd->gcode_weight = buf;
    }
    pd->is_support_used                 = print.is_support_used();
    pd->support_material_on_wipe_tower  = print.support_material_on_wipe_tower();
    pd->parse_filament_info(&result);

    StoreParams    sp;
    Vorschaubilder vb;
    if (mit_vorschau) {
        try {
            rendere_vorschau(model, cfg, pd->plate_thumbnail, vb);
            // Kennzeichen wie im Bambu-CLI: store_bbs_3mf trägt die Dateien dann in model_settings.config ein.
            pd->no_light_thumbnail_file = "valid_no_light";
            pd->top_file                = "valid_top";
            pd->pick_file               = "valid_pick";
            sp.thumbnail_data           = {&pd->plate_thumbnail};
            sp.no_light_thumbnail_data  = {&vb.no_light};
            sp.top_thumbnail_data       = {&vb.top};
            sp.pick_thumbnail_data      = {&vb.pick};
        } catch (const std::exception &e) {
            pd->plate_thumbnail.reset();
            boost::nowide::cerr << "Hinweis: Vorschaubilder nicht erzeugt (" << e.what() << ")" << std::endl;
        }
    }
    sp.path            = ziel.c_str();
    sp.model           = &model;
    sp.plate_data_list = {pd};
    sp.config          = &cfg;
    sp.export_plate_idx = 0;
    sp.strategy        = SaveStrategy::Silence | SaveStrategy::WithGcode | SaveStrategy::SplitModel | SaveStrategy::ShareMesh |
                  SaveStrategy::SkipModel;
    bool ok = store_bbs_3mf(sp);
    release_PlateData_list(sp.plate_data_list);
    if (!ok) throw Fehler(E_EXPORT, "3MF konnte nicht geschrieben werden: " + ziel);
}

// ---------------------------------------------------------------------------------------------
// pp7: Studio-Daten am Modell – Plattenwahl, Platten-Einstellungen, Ereignisse, Schichtprofil, Höhenbereiche
// ---------------------------------------------------------------------------------------------

// Spaltenzahl des Plattenrasters wie Bambu Studio (PartPlate.hpp compute_colum_count).
int spalten_wie_studio(int anzahl)
{
    const float wert = std::sqrt(float(anzahl)), rund = std::round(wert);
    return std::max(1, int(wert > rund ? rund + 1 : rund));
}

// --platte N: nur die Teile von Platte N behalten und an die Stelle von Platte 1 schieben. Zuordnung über die
// Kennung der Teile in der Datei (identify_id je Platte = ModelInstance::loaded_id); fehlt sie, nach Lage im
// Plattenraster (Platte n liegt um Spalte·Breite·1,2 / −Zeile·Tiefe·1,2 versetzt, PartPlate.cpp
// compute_shape_position). Das Raster rechnet mit dem Bett des Druckers der Datei (printable_area aus
// project_settings.config), sonst mit dem Zielbett.
void waehle_platte(Model &model, const DynamicPrintConfig &cfg, const DateiInfo &info, int platte)
{
    if (platte < 1 || size_t(platte) > info.platten)
        throw Fehler(E_PARAM, "--platte " + std::to_string(platte) + ": die Datei hat " + std::to_string(info.platten) + " Platte(n)");
    const BoundingBoxf bett    = info.bett_quelle.empty() ? bett_flaeche(cfg) : BoundingBoxf(info.bett_quelle);
    const int          spalten = spalten_wie_studio(int(info.platten));
    const int          zeile = (platte - 1) / spalten, spalte = (platte - 1) % spalten;
    const Vec2d        ursprung(spalte * bett.size().x() * 1.2, -zeile * bett.size().y() * 1.2);
    const Vec2d        rand = bett.size() * (0.5 / 5.0);
    std::map<size_t, int> platte_von;
    for (size_t p = 0; p < info.platten_ids.size(); ++p)
        for (size_t id : info.platten_ids[p]) platte_von[id] = int(p) + 1;
    size_t weg = 0, nach_lage = 0;
    for (int o = int(model.objects.size()) - 1; o >= 0; --o) {
        ModelObject *obj = model.objects[o];
        for (int i = int(obj->instances.size()) - 1; i >= 0; --i) {
            ModelInstance *inst = obj->instances[i];
            bool           auf  = false;
            auto           f    = inst->loaded_id > 0 ? platte_von.find(inst->loaded_id) : platte_von.end();
            if (f != platte_von.end()) {
                auf = f->second == platte;
            } else {
                const Vec3d m = obj->instance_bounding_box(size_t(i)).center();
                auf = m.x() >= bett.min.x() + ursprung.x() - rand.x() && m.x() <= bett.max.x() + ursprung.x() + rand.x() &&
                      m.y() >= bett.min.y() + ursprung.y() - rand.y() && m.y() <= bett.max.y() + ursprung.y() + rand.y();
                ++nach_lage;
            }
            if (!auf) {
                obj->delete_instance(size_t(i));
                ++weg;
            } else if (platte > 1) {
                inst->set_offset(inst->get_offset() - Vec3d(ursprung.x(), ursprung.y(), 0.));
            }
        }
        if (obj->instances.empty())
            model.delete_object(size_t(o));
        else
            obj->invalidate_bounding_box();
    }
    boost::nowide::cerr << "Platte " << platte << " von " << info.platten << ": " << weg << " Teil(e) anderer Platten nicht geslict"
                        << (nach_lage > 0 ? " (Zuordnung nach Lage für " + std::to_string(nach_lage) + " Teil(e))" : std::string()) << std::endl;
    if (model.objects.empty()) throw Fehler(E_BETT, "Platte " + std::to_string(platte) + " ist leer");
}

// Platten-Einstellungen anwenden (mit --platte-aus-3mf) bzw. im Bericht als verworfen nennen. Vorlage: Bambu-CLI
// new_print_config.apply(*part_plate->config()). Reihenfolge: Platte, dann Prozessdatei (geht vor).
void wende_platte_an(DynamicPrintConfig &cfg, const DynamicPrintConfig &platte_cfg, const ProfilLader &lader, bool schalter)
{
    auto &liste = g_bericht.j["platte"]["einstellungen"];
    for (const std::string &k : platte_cfg.keys()) {
        nlohmann::json e = {{"schluessel", k}, {"wert", platte_cfg.opt_serialize(k)}};
        if (cfg.has(k)) e["wert_ziel"] = cfg.opt_serialize(k);
        std::string grund;
        bool        vorgabe = false; // „wie global“ an der Platte: nichts zu übernehmen
        if (k == "print_sequence")
            vorgabe = platte_cfg.option<ConfigOptionEnum<PrintSequence>>(k)->value == PrintSequence::ByDefault;
        else if (k == "curr_bed_type")
            vorgabe = platte_cfg.option<ConfigOptionEnum<BedType>>(k)->value == btDefault;
        if (!ist_platten_schluessel(k))
            grund = "neu_bestimmt";
        else if (vorgabe) {
            e["stand"] = printpi::NICHT_VORHANDEN;
            liste.push_back(e);
            continue;
        } else if (!schalter)
            grund = "ohne_schalter";
        else if (lader.prozess_schluessel().count(k) > 0)
            grund = "prozessdatei_geht_vor";
        if (grund.empty()) {
            cfg.set_key_value(k, platte_cfg.option(k)->clone());
            e["stand"] = printpi::ANGEWANDT;
            boost::nowide::cerr << "Platte: " << k << "=" << platte_cfg.opt_serialize(k) << " angewandt" << std::endl;
        } else {
            e["stand"] = printpi::VERWORFEN;
            e["grund"] = grund;
            if (ist_platten_schluessel(k))
                boost::nowide::cerr << "Hinweis: Platten-Einstellung " << k << "=" << platte_cfg.opt_serialize(k) << " nicht benutzt ("
                                    << grund << ")" << std::endl;
        }
        liste.push_back(e);
    }
}

const char *ereignis_typ(CustomGCode::Type t)
{
    switch (t) {
    case CustomGCode::ColorChange: return "ColorChange";
    case CustomGCode::PausePrint: return "PausePrint";
    case CustomGCode::ToolChange: return "ToolChange";
    case CustomGCode::Template: return "Template";
    case CustomGCode::Custom: return "Custom";
    default: return "Unknown";
    }
}

// --ereignisse: JSON im Format von Bambu Studio (CustomGCode::Info::from_json, wie --load-custom-gcodes des
// Bambu-CLI). "color" und "extruder" dürfen fehlen. Fehler in der Datei = Exit 2.
CustomGCode::Info lese_ereignisse(const std::string &datei)
{
    CustomGCode::Info info;
    try {
        boost::nowide::ifstream ifs(datei);
        if (!ifs) throw std::runtime_error("Datei nicht lesbar");
        nlohmann::json j;
        ifs >> j;
        if (!j.is_object() || !j.contains("gcodes") || !j["gcodes"].is_array()) throw std::runtime_error("\"gcodes\" (Liste) fehlt");
        for (auto &e : j["gcodes"]) {
            if (!e.is_object()) throw std::runtime_error("Eintrag in \"gcodes\" ist kein Objekt");
            if (!e.contains("color")) e["color"] = "";
            if (!e.contains("extruder")) e["extruder"] = 1;
        }
        info.from_json(j);
    } catch (const std::exception &e) {
        throw Fehler(E_PARAM, "--ereignisse nicht lesbar: " + datei + " (" + e.what() + ")");
    }
    for (const CustomGCode::Item &it : info.gcodes) {
        if (it.type == CustomGCode::Unknown)
            throw Fehler(E_PARAM, "--ereignisse: unbekannter \"type\" (erlaubt: PausePrint, ToolChange, Custom, Template, ColorChange)");
        if (!std::isfinite(it.print_z) || it.print_z <= 0.)
            throw Fehler(E_PARAM, "--ereignisse: \"print_z\" muss größer 0 sein");
        if ((it.type == CustomGCode::ToolChange || it.type == CustomGCode::ColorChange) && it.extruder < 1)
            throw Fehler(E_PARAM, "--ereignisse: \"extruder\" (Filamentnummer ab 1) fehlt bei " + std::string(ereignis_typ(it.type)));
    }
    std::stable_sort(info.gcodes.begin(), info.gcodes.end());
    if (info.mode == CustomGCode::Undef) CustomGCode::check_mode_for_custom_gcode_per_print_z(info);
    return info;
}

std::string mm(double v) { return float_to_string_decimal_point(v, 3); }

// Vor dem Slicen (nach print.apply): Schichthöhen-Profil, Höhenbereiche und Ereignisse prüfen und in den Bericht
// schreiben. Bambu verwirft ein unpassendes Profil still (PrintObject::update_layer_height_profile) und lässt
// Ereignisse in mehreren Fällen still weg (GCode.cpp/ToolOrdering.cpp); hier endet der Lauf stattdessen mit Exit 6
// (der erste Verstoß wird gemeldet, der Bericht nennt alle). nr_von_id: laufende Nummer des Objekts in der Datei.
void pruefe_vor_slicen(const Print &print, const std::map<size_t, int> &nr_von_id, bool profil_streng, size_t filamente,
                       const CustomGCode::Info &ereignisse)
{
    std::string erster, erster_grund;
    auto merke = [&erster, &erster_grund](const std::string &grund, const std::string &text) {
        if (erster.empty()) {
            erster       = text;
            erster_grund = grund;
        }
    };
    double oben = 0.;
    for (const PrintObject *po : print.objects()) {
        const ModelObject       &mo = *po->model_object();
        const SlicingParameters &sp = po->slicing_parameters();
        oben = std::max(oben, double(sp.object_print_z_max));
        nlohmann::json o;
        o["name"] = mo.name;
        auto nr   = nr_von_id.find(mo.id().id);
        o["nr"]   = nr == nr_von_id.end() ? 0 : nr->second;
        o["hoehe_mm"] = sp.object_print_z_height();

        // Schichthöhen-Profil: Gründe in der Reihenfolge des Kerns (Höhe, Düsengrenzen, erste Schicht).
        std::vector<coordf_t> p  = mo.layer_height_profile.get();
        nlohmann::json        sj = {{"in_datei", !p.empty()}, {"stand", p.empty() ? printpi::NICHT_VORHANDEN : printpi::ANGEWANDT}};
        if (!p.empty()) {
            for (size_t i = 1; i < p.size(); i += 2) p[i] = sp.to_base_layer_height(p[i]);
            double pmin = 1e9, pmax = 0.;
            for (size_t i = 1; i < p.size(); i += 2) {
                pmin = std::min(pmin, double(p[i]));
                pmax = std::max(pmax, double(p[i]));
            }
            sj["min_max_mm"] = {pmin, pmax};
            sj["grenzen_mm"] = {sp.min_layer_height, sp.max_layer_height};
            std::string grund, text;
            if (p.size() < 2 || (p.size() & 1) != 0 || std::abs(p[p.size() - 2] - sp.object_print_z_height()) > 1e-3) {
                grund = "hoehe_passt_nicht";
                text  = "Profil endet bei " + (p.size() < 2 ? std::string("?") : mm(p[p.size() - 2])) + " mm, das Objekt ist " +
                       mm(sp.object_print_z_height()) + " mm hoch";
            } else if (pmin < sp.min_layer_height - EPSILON || pmax > sp.max_layer_height + EPSILON) {
                grund = "ausserhalb_duese";
                const double schlimm = (sp.min_layer_height - pmin > pmax - sp.max_layer_height) ? pmin : pmax;
                sj["schlimmster_wert_mm"] = schlimm;
                text = "Schichthöhen " + mm(pmin) + " bis " + mm(pmax) + " mm, die Zieldüse erlaubt " + mm(sp.min_layer_height) +
                       " bis " + mm(sp.max_layer_height) + " mm (schlimmster Wert " + mm(schlimm) + " mm)";
            } else if (!sp.has_raft() && p[1] != sp.first_object_layer_height) {
                grund = "erste_schicht";
                sj["erste_schicht_profil_mm"] = p[1];
                sj["erste_schicht_ziel_mm"]   = sp.first_object_layer_height;
                text = "erste Schicht im Profil " + mm(p[1]) + " mm, im Zielprofil " + mm(sp.first_object_layer_height) + " mm";
            }
            // Gegenprobe mit dem Kern selbst: bleibt das Profil dort nicht unverändert, wurde es verworfen.
            std::vector<coordf_t> kern;
            bool                  reset = false;
            PrintObject::update_layer_height_profile(mo, sp, kern, reset);
            if (grund.empty() && kern != p) {
                grund = "vom_kern_verworfen";
                text  = "der Slicer-Kern übernimmt das Profil nicht";
            }
            if (!grund.empty()) {
                sj["stand"] = printpi::VERWORFEN;
                sj["grund"] = grund;
                text = "Schichthöhen-Profil von \"" + mo.name + "\" passt nicht (" + grund + "): " + text;
                if (profil_streng)
                    merke(grund, text + "; --schichtprofil verwerfen slict ohne das Profil");
                else {
                    boost::nowide::cerr << "Warnung: " << text << " – Profil verworfen, gleichmäßige Schichten" << std::endl;
                    g_bericht.warnung(text + " – Profil verworfen");
                }
            }
        }
        o["schichtprofil"] = sj;

        // Höhenbereiche: layer_height gegen die Düsengrenzen, Filamentnummern gegen die Filamentzahl.
        nlohmann::json bj = nlohmann::json::array();
        for (const auto &r : mo.layer_config_ranges) {
            const DynamicPrintConfig &rc    = r.second.get();
            nlohmann::json            werte = nlohmann::json::object();
            for (const std::string &k : rc.keys()) werte[k] = rc.opt_serialize(k);
            nlohmann::json b = {{"z_von", r.first.first}, {"z_bis", r.first.second}, {"stand", printpi::ANGEWANDT}, {"werte", werte}};
            std::string    grund, text;
            if (rc.has("layer_height")) {
                const double h = rc.opt_float("layer_height");
                if (h < sp.min_layer_height - EPSILON || h > sp.max_layer_height + EPSILON) {
                    grund = "ausserhalb_duese";
                    b["grenzen_mm"] = {sp.min_layer_height, sp.max_layer_height};
                    text = "layer_height " + mm(h) + " mm, die Zieldüse erlaubt " + mm(sp.min_layer_height) + " bis " +
                           mm(sp.max_layer_height) + " mm";
                }
            }
            for (const char *k : {"extruder", "wall_filament", "sparse_infill_filament", "solid_infill_filament",
                                  "support_filament", "support_interface_filament"})
                if (grund.empty() && rc.has(k) && rc.opt_int(k) > int(filamente)) {
                    grund = "filament_fehlt";
                    text  = std::string(k) + " = " + std::to_string(rc.opt_int(k)) + ", es gibt nur " + std::to_string(filamente) + " Filament(e)";
                }
            if (!grund.empty()) {
                b["stand"] = printpi::VERWORFEN;
                b["grund"] = grund;
                merke(grund, "Höhenbereich " + mm(r.first.first) + "–" + mm(r.first.second) + " mm von \"" + mo.name + "\" passt nicht (" +
                                 grund + "): " + text);
            }
            bj.push_back(b);
        }
        o["bereiche"] = bj;

        bool farbe = false, stuetzen = false, naht = false, fuzzy = false;
        for (const ModelVolume *v : mo.volumes) {
            farbe    = farbe || !v->mmu_segmentation_facets.empty();
            stuetzen = stuetzen || !v->supported_facets.empty();
            naht     = naht || !v->seam_facets.empty();
            fuzzy    = fuzzy || !v->fuzzy_skin_facets.empty();
        }
        o["bemalung"]   = {{"farbe", farbe}, {"stuetzen", stuetzen}, {"naht", naht}, {"fuzzy", fuzzy}};
        o["haftpunkte"] = mo.brim_points.size();
        g_bericht.j["objekte"].push_back(o);
    }

    // Ereignisse: Fälle, in denen Bambu sie still weglässt.
    auto &ej = g_bericht.j["ereignisse"];
    // Filament vor dem ersten Wechsel (nur sinnvoll, wenn alle Objekte genau ein Filament nutzen).
    const std::vector<unsigned int> objekt_filamente = print.object_extruders();
    int                             filament_davor   = objekt_filamente.size() == 1 ? int(objekt_filamente.front()) + 1 : 0;
    for (size_t i = 0; i < ereignisse.gcodes.size(); ++i) {
        const CustomGCode::Item &it = ereignisse.gcodes[i];
        std::string              grund, text;
        if (print.is_sequential_print()) {
            grund = "nach_objekt";
            text  = "bei „nacheinander drucken“ (print_sequence by object) gibt Bambu keine Ereignisse je Schicht aus";
        } else if (it.print_z > oben + EPSILON) {
            grund = "ueber_objekt";
            text  = "Höhe " + mm(it.print_z) + " mm liegt über dem höchsten Objekt (" + mm(oben) + " mm)";
        } else if (it.type == CustomGCode::ToolChange) {
            if (!CustomGCode::tool_changes_active(print.full_print_config())) {
                grund = "gemischte_duesen";
                text  = "Filamentwechsel je Schicht ist bei gemischten Düsengrößen abgeschaltet";
            } else if (print.is_dynamic_group_reorder()) {
                // Filamentweiche + auto_spuelen: ein Filament darf je Schicht auf einer anderen Düse liegen
                // (Print::is_dynamic_group_reorder) – dann gibt es keine „richtige Düse je Filament“.
                grund = "dynamische_zuordnung";
                text  = "Filamentwechsel je Schicht geht nicht mit dynamischer Düsenzuordnung (Filamentweiche mit auto_spuelen)";
            } else if (print.object_extruders().size() != 1) {
                grund = "mehrfarbiges_objekt";
                text  = "Filamentwechsel je Schicht geht nur, wenn alle Objekte genau ein Filament nutzen";
            } else if (ereignisse.mode != CustomGCode::MultiAsSingle) {
                grund = "modus_passt_nicht";
                text  = "Filamentwechsel je Schicht braucht \"mode\": \"MultiAsSingle\"";
            } else if (it.extruder == filament_davor) {
                // Wechsel auf das Filament, das an dieser Stelle schon druckt: wirkungslos.
                grund = "gleiches_filament";
                text  = "Filament " + std::to_string(it.extruder) + " druckt an dieser Stelle schon";
            }
            if (grund.empty()) filament_davor = it.extruder;
        }
        if (!grund.empty()) {
            ej[i]["grund"] = grund;
            merke(grund, std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + mm(it.print_z) + " mm geht nicht (" + grund + "): " + text);
        }
    }
    if (!erster.empty()) throw Fehler(E_PRUEFUNG, erster, erster_grund);
}

// Nach dem Slicen: jedes Ereignis im Ergebnis belegen. Pause und eigener Text über die Marken im G-Code
// (GCodeProcessor::reserved_tag Pause_Print / Custom_Code, Schicht aus „; CHANGE_LAYER“/„; Z_HEIGHT“), Filamentwechsel
// über die Filamente je Schicht (ToolOrdering). Rückgabe: leer = alles belegt, sonst Text des ersten Fehlers.
std::string duesentyp_text(NozzleVolumeType t)
{
    for (const auto &[n, v] : ConfigOptionEnum<NozzleVolumeType>::get_enum_values())
        if (NozzleVolumeType(v) == t) return n;
    return "?";
}

nlohmann::json duese_json(const MultiNozzleUtils::NozzleInfo &n)
{
    return {{"platz", n.group_id}, {"durchmesser_mm", string_to_double_decimal_point(n.diameter)}, {"typ", duesentyp_text(n.volume_type)},
            {"extruder", n.extruder_id + 1}};
}

// pp8: Düse je benutztem Filament aus Bambus Gruppierung (dieselbe Quelle wie group_id in slice_info.config) in den
// Bericht. Nur an Druckern mit mehreren Düsen oder mit Düsenplan.
void berichte_duesen(const GCodeProcessorResult &result, size_t filamente, const std::set<unsigned int> &benutzt)
{
    const auto *gr = result.nozzle_group_result.get();
    if (!gr) return;
    nlohmann::json liste = nlohmann::json::array();
    for (size_t f = 0; f < filamente; ++f)
        if (benutzt.count(unsigned(f)) > 0) // für ein Filament, das nicht druckt, nennt die Gruppierung Düse 0
        for (const MultiNozzleUtils::NozzleInfo &n : gr->get_nozzles_for_filament(int(f))) {
            nlohmann::json e = duese_json(n);
            e["filament"]    = f + 1;
            liste.push_back(e);
        }
    g_bericht.j["duesen_je_filament"] = liste;
}

std::string belege_ereignisse(const std::string &gcode_pfad, const Print &print, const GCodeProcessorResult &result,
                              const CustomGCode::Info &ereignisse, bool mehrere_duesen, std::string &fehler_grund)
{
    fehler_grund = "nicht_im_gcode";
    if (ereignisse.gcodes.empty()) return {};
    printpi::GcodeMarken gm =
        printpi::suche_marken(gcode_pfad, ";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Layer_Change),
                              ";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Pause_Print),
                              ";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Custom_Code));
    const std::vector<LayerTools> &lts = print.tool_ordering().layer_tools();
    auto       &ej = g_bericht.j["ereignisse"];
    std::string erster;
    auto merke = [&erster, &fehler_grund](const std::string &grund, const std::string &text) {
        if (erster.empty()) {
            erster       = text;
            fehler_grund = grund;
        }
    };
    size_t      pausen = 0;
    // Erste Schicht je Filamentwechsel: der Wechsel gilt ab der ersten Schicht mit print_z >= Höhe
    // (ToolOrdering::collect_extruders). Liegen zwei Wechsel in derselben Schicht, bleibt nur der letzte.
    auto erste_schicht = [&lts](const CustomGCode::Item &it) {
        return std::find_if(lts.begin(), lts.end(), [&it](const LayerTools &l) { return it.print_z < l.print_z + EPSILON; });
    };
    std::vector<size_t> wechsel;
    for (size_t i = 0; i < ereignisse.gcodes.size(); ++i)
        if (ereignisse.gcodes[i].type == CustomGCode::ToolChange) wechsel.push_back(i);
    // Nächstliegende Schicht je Pause/eigenem Text: zwei in derselben Schicht -> nur eines bleibt (assign_custom_gcodes).
    std::map<int, size_t> schicht_belegt;
    for (size_t i = 0; i < ereignisse.gcodes.size(); ++i) {
        const CustomGCode::Item &it = ereignisse.gcodes[i];
        bool        ok = false;
        std::string grund = "nicht_im_gcode";
        double      z_ist = 0.;
        int         schicht = 0;
        if (it.type == CustomGCode::ToolChange) {
            auto lt = erste_schicht(it);
            auto w  = std::find(wechsel.begin(), wechsel.end(), i);
            const bool ueberholt = w + 1 != wechsel.end() && erste_schicht(ereignisse.gcodes[*(w + 1)]) == lt;
            if (ueberholt)
                grund = "gleiche_schicht";
            else if (lt != lts.end() && lt->extruder_override == unsigned(it.extruder) && lt->has_extruder(unsigned(it.extruder - 1))) {
                ok      = true;
                z_ist   = lt->print_z;
                schicht = int(lt - lts.begin()) + 1;
            }
            // Düse des neuen Filaments (Bambus Gruppierung = group_id in slice_info.config).
            if (ok) {
                const auto *gr = result.nozzle_group_result.get();
                std::vector<MultiNozzleUtils::NozzleInfo> ns;
                if (gr) ns = gr->get_nozzles_for_filament(it.extruder - 1);
                if (ns.size() == 1)
                    ej[i]["duese"] = duese_json(ns.front());
                else if (ns.size() > 1) {
                    ok    = false;
                    grund = "dynamische_zuordnung";
                } else if (mehrere_duesen) {
                    ok    = false;
                    grund = "duese_fehlt";
                }
            }
        } else {
            const std::string art = it.type == CustomGCode::PausePrint ? "pause" : "eigen";
            if (it.type == CustomGCode::PausePrint) ++pausen;
            const int s = printpi::naechste_schicht(gm.schicht_z, it.print_z);
            auto [vorher, neu] = schicht_belegt.emplace(s, i);
            if (!neu) {
                // Bambu behält je Schicht nur ein Ereignis (das mit der größeren Höhe); beide gelten als nicht belegt.
                grund = "gleiche_schicht";
                if (ej[vorher->second].value("stand", "") == printpi::ANGEWANDT) {
                    ej[vorher->second]["stand"] = printpi::VERWORFEN;
                    ej[vorher->second]["grund"] = "gleiche_schicht";
                }
                merke(grund, std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + mm(it.print_z) + " mm fällt in dieselbe Schicht wie das Ereignis bei " +
                                 mm(ereignisse.gcodes[vorher->second].print_z) + " mm (gleiche_schicht): Bambu gibt je Schicht nur eines aus");
            } else
                for (printpi::Marke &m : gm.marken)
                    if (!m.benutzt && m.art == art && m.schicht == s + 1) {
                        m.benutzt = true;
                        ok        = true;
                        z_ist     = m.z;
                        schicht   = m.schicht;
                        break;
                    }
        }
        if (ok) {
            ej[i]["stand"]   = printpi::ANGEWANDT;
            ej[i]["z_ist"]   = std::round(z_ist * 1e6) / 1e6; // ohne Rechenrest (9.999999999999996)
            ej[i]["schicht"] = schicht;
            ej[i].erase("grund");
            boost::nowide::cerr << "Ereignis " << ereignis_typ(it.type) << ": Soll " << mm(it.print_z) << " mm, Ist " << mm(z_ist)
                                << " mm (Schicht " << schicht << ")" << std::endl;
        } else {
            ej[i]["grund"] = grund;
            std::string text = std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + mm(it.print_z) + " mm ";
            if (grund == "gleiche_schicht")
                text += "fällt in dieselbe Schicht wie ein weiteres Ereignis (gleiche_schicht): nur eines bliebe";
            else if (grund == "dynamische_zuordnung")
                text += "Filament " + std::to_string(it.extruder) + " liegt auf mehreren Düsen (dynamische_zuordnung)";
            else if (grund == "duese_fehlt")
                text += "Filament " + std::to_string(it.extruder) + " hat in Bambus Gruppierung keine Düse (duese_fehlt)";
            else
                text += "steht nicht im Ergebnis (nicht_im_gcode)";
            merke(grund, text);
        }
    }
    // pp8: jede Schicht druckt genau das erwartete der Wechsel-Filamente – der Wechsel sitzt in der richtigen Schicht
    // und es gibt keinen weiteren. Andere Filamente (z. B. eigenes Stützfilament) zählen hier nicht.
    if (!wechsel.empty() && print.object_extruders().size() == 1) {
        const unsigned      start = print.object_extruders().front() + 1;
        std::set<unsigned>  beteiligt{start};
        for (size_t i : wechsel) beteiligt.insert(unsigned(ereignisse.gcodes[i].extruder));
        nlohmann::json folge = nlohmann::json::array();
        unsigned       zuletzt = 0;
        for (size_t l = 0; l < lts.size(); ++l) {
            unsigned soll = start;
            for (size_t i : wechsel)
                if (ereignisse.gcodes[i].print_z < lts[l].print_z + EPSILON) soll = unsigned(ereignisse.gcodes[i].extruder);
            for (unsigned e : lts[l].extruders)
                if (e + 1 != soll && beteiligt.count(e + 1) > 0)
                    merke("falsche_schicht", "Schicht " + std::to_string(l + 1) + " (" + mm(lts[l].print_z) + " mm) druckt Filament " +
                                                 std::to_string(e + 1) + ", erwartet ist Filament " + std::to_string(soll) + " (falsche_schicht)");
            if (soll != zuletzt) {
                folge.push_back({{"ab_schicht", l + 1}, {"z", std::round(lts[l].print_z * 1e6) / 1e6}, {"filament", soll}});
                zuletzt = soll;
            }
        }
        g_bericht.j["filament_folge"] = folge;
    }
    if (erster.empty() && result.pause_printing.size() != pausen)
        merke("nicht_im_gcode", "Pausen im Ergebnis: " + std::to_string(result.pause_printing.size()) + ", erwartet " + std::to_string(pausen));
    size_t fremd = 0;
    for (const printpi::Marke &m : gm.marken)
        if (!m.benutzt) ++fremd;
    if (fremd > 0) g_bericht.warnung(std::to_string(fremd) + " Marke(n) für Pause/eigenen G-Code im Ergebnis ohne zugehöriges Ereignis");
    return erster;
}

// Schritt-Warnungen des Kerns (z. B. „variable layer height profile has been reset“, PrintObjectSlice.cpp) auf
// stderr und in den Bericht; bisher gingen sie verloren.
void melde_schritt_warnungen(const Print &print)
{
    auto melde = [](const std::string &wer, const std::string &text) {
        if (text.empty()) return;
        const std::string t = wer.empty() ? text : wer + ": " + text;
        boost::nowide::cerr << "Warnung (Schritt): " << t << std::endl;
        g_bericht.warnung(t);
    };
    for (const PrintObject *po : print.objects())
        for (int s = 0; s < int(posCount); ++s)
            for (const auto &w : po->step_state_with_warnings(PrintObjectStep(s)).warnings) melde(po->model_object()->name, w.message);
    for (int s = 0; s < int(psCount); ++s)
        for (const auto &w : print.step_state_with_warnings(PrintStep(s)).warnings) melde("", w.message);
}

int lauf(int argc, char **argv)
{
    std::string              profil_dir, resources, maschine, prozess, ziel, eingabe, duesen_datei;
    std::vector<std::string> filamente;
    int                      log_stufe = 1;
    bool                     mit_vorschau = true;
    bool                     projekt_aus_3mf = false;
    std::string              bericht_datei, ereignisse_arg, schichtprofil = "streng";
    bool                     ereignisse_gegeben = false, platte_aus_3mf = false;
    int                      platte = 0; // 0 = nicht angegeben (Platte 1 wie bisher)

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto wert = [&](const char *name) -> std::string {
            if (i + 1 >= argc) throw Fehler(E_PARAM, std::string("Wert fehlt für ") + name);
            return argv[++i];
        };
        if (a == "--help" || a == "-h") { hilfe(); return OK; }
        else if (a == "--version") { version(); return OK; }
        else if (a == "--profile-dir") profil_dir = wert("--profile-dir");
        else if (a == "--resources") resources = wert("--resources");
        else if (a == "--machine") maschine = wert("--machine");
        else if (a == "--process") prozess = wert("--process");
        else if (a == "--filament") filamente.push_back(wert("--filament"));
        else if (a == "--out") ziel = wert("--out");
        else if (a == "--log") log_stufe = std::stoi(wert("--log"));
        else if (a == "--ohne-vorschau") mit_vorschau = false;
        else if (a == "--projekt-aus-3mf") projekt_aus_3mf = true;
        else if (a == "--duesen") duesen_datei = wert("--duesen");
        else if (a == "--bericht") bericht_datei = wert("--bericht");
        else if (a == "--ereignisse") { ereignisse_arg = wert("--ereignisse"); ereignisse_gegeben = true; }
        else if (a == "--schichtprofil") schichtprofil = wert("--schichtprofil");
        else if (a == "--platte-aus-3mf") platte_aus_3mf = true;
        else if (a == "--platte") {
            const std::string w = wert("--platte");
            if (w.empty() || w.size() > 4 || w.find_first_not_of("0123456789") != std::string::npos || std::stoi(w) < 1)
                throw Fehler(E_PARAM, "--platte braucht eine Nummer ab 1: " + w);
            platte = std::stoi(w);
        }
        else if (!a.empty() && a[0] == '-') throw Fehler(E_PARAM, "Unbekannte Option: " + a);
        else if (eingabe.empty()) eingabe = a;
        else throw Fehler(E_PARAM, "Version 1 nimmt nur eine Modelldatei: " + a);
    }
    if (!bericht_datei.empty()) {
        // Kein alter Bericht bleibt stehen; ab hier schreibt main() ihn auch bei Abbruch.
        boost::system::error_code ec;
        fs::remove(bericht_datei, ec);
        g_bericht.datei       = bericht_datei;
        g_bericht.j["slicer"] = slicer_version();
    }
    if (schichtprofil != "streng" && schichtprofil != "verwerfen")
        throw Fehler(E_PARAM, "--schichtprofil kennt nur streng und verwerfen: " + schichtprofil);
    if (ereignisse_gegeben && !fs::is_regular_file(ereignisse_arg)) throw Fehler(E_PARAM, "Ereignis-Datei fehlt: " + ereignisse_arg);
    std::optional<printpi::DuesenPlan> plan;
    if (!duesen_datei.empty()) {
        try {
            plan = printpi::lese_duesenplan(duesen_datei);
        } catch (const std::exception &e) {
            throw Fehler(E_PARAM, e.what());
        }
    }
    const bool teile_aus_plan = plan && !plan->teile.empty();
    if (profil_dir.empty() || maschine.empty() || prozess.empty() || filamente.empty() || ziel.empty() ||
        (eingabe.empty() && !teile_aus_plan)) {
        hilfe();
        throw Fehler(E_PARAM, "Pflichtangaben fehlen (--profile-dir, --machine, --process, --filament, --out, Modell)");
    }
    if (teile_aus_plan && !eingabe.empty()) throw Fehler(E_PARAM, "Modell entweder als Datei oder als \"teile\" im Düsenplan, nicht beides");
    if (!fs::is_directory(profil_dir)) throw Fehler(E_PARAM, "Profilordner fehlt: " + profil_dir);
    if (!teile_aus_plan && !fs::is_regular_file(eingabe)) throw Fehler(E_PARAM, "Modelldatei fehlt: " + eingabe);
    std::string klein_ziel = boost::algorithm::to_lower_copy(ziel);
    bool        als_3mf    = boost::algorithm::ends_with(klein_ziel, ".3mf");
    if (!als_3mf && !boost::algorithm::ends_with(klein_ziel, ".gcode"))
        throw Fehler(E_PARAM, "--out muss auf .gcode oder .gcode.3mf enden: " + ziel);
    {
        // Keine alte Zieldatei stehen lassen: bricht dieser Lauf ab, gibt es danach keine Datei.
        boost::system::error_code ec;
        fs::remove(ziel, ec);
    }

    set_logging_level(unsigned(std::max(0, log_stufe)));
    detect_platform();
    if (resources.empty()) resources = (fs::absolute(profil_dir) / ".." / "..").lexically_normal().string();
    set_resources_dir(resources);
    set_temporary_dir(fs::temp_directory_path().string());
    set_data_dir((fs::temp_directory_path() / "printpi-slicer").string());

    auto t0 = std::chrono::steady_clock::now();

    // Profile
    PresetBundle bundle; // nur für Standardwerte und Projektwerte, lädt nichts
    ProfilLader  lader(profil_dir, bundle);
    auto lade = [&lader](Preset::Type t, const std::string &angabe) -> Preset {
        try {
            return lader.lade_preset(t, angabe);
        } catch (const Fehler &) {
            throw;
        } catch (const std::exception &e) {
            throw Fehler(E_PROFIL, "Profilfehler (" + angabe + "): " + e.what());
        }
    };
    Preset              drucker   = lade(Preset::TYPE_PRINTER, maschine);
    Preset              prozess_p = lade(Preset::TYPE_PRINT, prozess);
    std::vector<Preset> filament_p;
    for (const auto &f : filamente) filament_p.push_back(lade(Preset::TYPE_FILAMENT, f));
    DynamicPrintConfig cfg;
    try {
        cfg = PresetBundle::construct_full_config(drucker, prozess_p, bundle.project_config, filament_p, true, std::nullopt, std::nullopt);
        cfg.normalize_fdm();
        if (!plan) {
            // Mehrere Filamente ohne Düsenplan (X1C, P1S, A1, H2D): Projektwerte je Filament (filament_colour,
            // Spülmatrix) auffüllen. Sonst zählt Bambu nur 1 Filament – Exit 7 „grouping result does not cover
            // filament 1 (old=2 new=1 used=2)“ bzw. Absturz am H2D (Mehrfarbig-Probe 22.12.2026, Lauf 51141228992).
            // Ein Filament bleibt unverändert (gleicher G-Code wie pp4).
            if (filament_p.size() > 1) printpi::ergaenze_projekt_je_filament(cfg, filament_p.size());
            ergaenze_extruder(cfg, filament_p.size());
        }
        // Werkzeugwechsler (H3C/P3C, ein Extruder mit Werkzeuglager) mit mehreren Filamenten ohne Düsenplan: wie das
        // Bambu-Studio-CLI alle Plätze des Lagers als Standard-Werkzeuge annehmen und Bambu verteilen lassen (Auto For
        // Flush). Welche Werkzeuge am Gerät stecken, weiß nur printpi – dafür --duesen (pp6).
        if (!plan && filament_p.size() > 1 && is_single_ext_multi_nozzle(cfg)) {
            plan = printpi::werkzeugplan_wie_bambu_cli(cfg);
            boost::nowide::cerr << "Hinweis: Werkzeugwechsler ohne --duesen: wie Bambu-CLI alle " << plan->duesen.size()
                                << " Werkzeuge (Standard), Auto For Flush" << std::endl;
        }
        // H2C (Düsenlager) mit mehreren Filamenten ohne Düsenplan: Bambu stürzt dabei ab (pp3 und pp4, core dump bei
        // „Detect overhangs for auto-lift“, 16.12.2026) – sauber abweisen.
        if (!plan && filament_p.size() > 1)
            if (const auto *lager = cfg.option<ConfigOptionIntsNullable>("extruder_max_nozzle_count"))
                for (size_t s = 0; s < lager->values.size(); ++s)
                    if (!lager->is_nil(s) && lager->values[s] > 1)
                        throw Fehler(E_DUESENPLAN_FEHLT, "Drucker mit Düsenlager (" + cfg.opt_string("printer_model") + ") und " +
                                                             std::to_string(filament_p.size()) + " Filamenten: nur mit --duesen (Düsenplan)");
    } catch (const Fehler &) {
        throw;
    } catch (const std::exception &e) {
        throw Fehler(E_PROFIL, std::string("Einstellungen nicht kombinierbar: ") + e.what());
    }
    if (plan && plan->modus == printpi::Modus::Mehrdurchmesser) {
        // Mehrdurchmesser: Bambus Regelsatz und Schichtraster gehen von der 0,4-Variante des Druckers aus
        // (multi_nozzle_rules.json, primary_nozzle_diameter); eine andere Variante ergäbe falsche Linienbreiten.
        const auto *nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter");
        if (nd == nullptr || nd->values.empty() || std::abs(nd->values.front() - 0.4) > 1e-3)
            throw Fehler(E_PARAM, "Düsenplan mehrdurchmesser: --machine muss die 0,4-Variante sein (z. B. \"Bambu Lab H2C 0.4 nozzle\"), "
                                  "nicht \"" + drucker.name + "\"; die Größen je Düse stehen im Plan");
    }
    if (plan) {
        // Nur Fehler aus dem Düsenplan (std::invalid_argument) sind Exit 6, alles andere bleibt Exit 3.
        try {
            printpi::pruefe_gegen_drucker(*plan, cfg, filament_p.size());
            // Typen außer Standard: Profilvarianten neu wählen lassen (Typ je Seite und je Filament vorab).
            DynamicPrintConfig projekt = bundle.project_config;
            std::vector<int>   seiten, typen;
            if (printpi::setze_typen_vorab(*plan, projekt, seiten, typen, filament_p.size())) {
                cfg = PresetBundle::construct_full_config(drucker, prozess_p, projekt, filament_p, true, seiten, typen);
                cfg.normalize_fdm();
            }
            printpi::wende_duesenplan_an(*plan, cfg, filament_p.size());
            // pp8: Werkzeugwechsler im Mehrdurchmesser-Modus: Bambu Studio (Oberfläche und CLI) setzt in den
            // Prozessprofilen die Linienbreiten der ersten Schicht auf 0,42 mm (PresetBundle::
            // update_multi_nozzle_process_values, BambuStudio.cpp apply_multi_nozzle_process_values) – bei Systemprofilen
            // immer (Bambus H3C-/P3C-Profile nennen initial_layer_infill_line_width selbst mit 0,6 mm), bei eigenen
            // Profilen nur, wenn der Schlüssel nicht in der --process-Datei selbst steht; sonst bleibt deren Wert und
            // es gibt eine Warnung (auch im Bericht).
            if (uses_multi_nozzle_initial_layer_line_width(cfg, plan->modus == printpi::Modus::Mehrdurchmesser))
                for (const char *k : multi_nozzle_initial_layer_line_width_keys) {
                    if (lader.prozess_ist_system() || lader.prozess_schluessel().count(k) == 0) {
                        cfg.set_key_value(k, new ConfigOptionFloat(multi_nozzle_initial_layer_line_width));
                        boost::nowide::cerr << "Mehrdurchmesser (Werkzeugwechsler): " << k << " = " << multi_nozzle_initial_layer_line_width
                                            << " mm wie Bambu Studio" << std::endl;
                    } else {
                        const std::string t = std::string("Mehrdurchmesser (Werkzeugwechsler): ") + k + " = " + cfg.opt_serialize(k) +
                                              " mm aus der --process-Datei bleibt; Bambu Studio setzt bei seinen Profilen 0,42 mm";
                        boost::nowide::cerr << "Warnung: " << t << std::endl;
                        g_bericht.warnung(t);
                    }
                }
            std::vector<std::vector<std::string>> kompatibel;
            for (const Preset &f : filament_p) {
                const auto *o = f.config.option<ConfigOptionStrings>("compatible_printers");
                kompatibel.push_back(o ? o->values : std::vector<std::string>());
            }
            for (const std::string &h : printpi::pruefe_filamentprofile(*plan, cfg, kompatibel))
                boost::nowide::cerr << "Hinweis: " << h << std::endl;
            printpi::pruefe_schichten(*plan, cfg);
        } catch (const std::invalid_argument &e) {
            throw Fehler(E_PRUEFUNG, e.what());
        } catch (const std::exception &e) {
            throw Fehler(E_PROFIL, std::string("Einstellungen nicht kombinierbar: ") + e.what());
        }
    }
    // Werkzeugwechsler (H3C/P3C): Bambus Start-G-Code liest filament_ids[…] (M1002 set_next_filament_id). Die statische
    // PresetBundle::construct_full_config füllt filament_ids nur bei 1 Filament (PresetBundle.cpp 376/475); die
    // Studio-Oberfläche füllt sie je Filament mit dessen filament_id (PresetBundle::full_fff_config, 5214/5257/5400).
    // Wie dort auffüllen. Nur am Werkzeugwechsler, damit andere Drucker unverändert bleiben (pp6-Gegenprobe).
    if (filament_p.size() > 1 && is_single_ext_multi_nozzle(cfg)) {
        auto &ids = cfg.option<ConfigOptionStrings>("filament_ids", true)->values;
        ids.clear();
        for (const Preset &f : filament_p) ids.push_back(f.filament_id);
    }
    boost::nowide::cerr << "Profile: " << drucker.name << " | " << prozess_p.name;
    for (auto &f : filament_p) boost::nowide::cerr << " | " << f.name;
    boost::nowide::cerr << std::endl;

    if (plan) boost::nowide::cerr << printpi::plan_text(*plan, cfg);

    g_bericht.j["drucker"] = drucker.name;
    if (const auto *nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter")) g_bericht.j["duese_mm"] = nd->values;
    try {
        g_bericht.j["schicht_min_max_mm"] = {Slicing::min_layer_height_from_nozzle(cfg, 1), Slicing::max_layer_height_from_nozzle(cfg, 1)};
    } catch (const std::exception &) {}
    for (const auto &e : lader.entfernt()) g_bericht.j["profil_schluessel_entfernt"][e.first] = e.second;

    // Modell
    bool               hat_platten = false;
    Model              model;
    DynamicPrintConfig projekt_3mf;
    DateiInfo          datei_info;
    datei_info.hinweis_platte_1 = platte == 0;
    try {
        model = teile_aus_plan ? printpi::lade_teile(*plan) : lade_modell(eingabe, hat_platten, projekt_aus_3mf ? &projekt_3mf : nullptr, datei_info);
    } catch (const std::invalid_argument &e) {
        throw Fehler(E_MODELL, e.what());
    }
    const int platte_nr = platte > 0 ? platte : 1, platte_idx = platte_nr - 1;
    if (platte > 1 && !hat_platten) throw Fehler(E_PARAM, "--platte " + std::to_string(platte) + ": die Datei hat keine Platten");
    // Laufende Nummer je Objekt in der Datei (Profil und Bereiche hängen in der 3MF an dieser Nummer).
    std::map<size_t, int> nr_von_id;
    for (size_t o = 0; o < model.objects.size(); ++o) nr_von_id[model.objects[o]->id().id] = int(o) + 1;
    g_bericht.j["platte"]["geslict"]  = platte_nr;
    g_bericht.j["platte"]["in_datei"] = datei_info.platten;
    g_bericht.j["nicht_benutzt"]["project_settings"]     = datei_info.project_settings;
    g_bericht.j["nicht_benutzt"]["eingebettete_profile"] = datei_info.eingebettete_profile;

    // Ereignisse je Schicht: nur aus --ereignisse. Die aus der 3MF werden nie benutzt, nur gezählt.
    CustomGCode::Info ereignisse;
    {
        size_t in_datei = 0, andere = 0;
        for (const auto &pg : model.plates_custom_gcodes) (pg.first == platte_idx ? in_datei : andere) += pg.second.gcodes.size();
        g_bericht.j["nicht_benutzt"]["ereignisse_in_datei"]       = in_datei;
        g_bericht.j["nicht_benutzt"]["andere_platten_ereignisse"] = andere;
        if (in_datei + andere > 0)
            boost::nowide::cerr << "Hinweis: " << in_datei << " Ereignis(se) je Schicht in der 3MF für Platte " << platte_nr << ", " << andere
                                << " für andere Platten – nicht benutzt (Ereignisse nur über --ereignisse)" << std::endl;
        if (ereignisse_gegeben) ereignisse = lese_ereignisse(ereignisse_arg);
        model.plates_custom_gcodes.clear();
        model.curr_plate_index = 0;
        if (!ereignisse.gcodes.empty()) model.plates_custom_gcodes[0] = ereignisse;
        auto &ej = g_bericht.j["ereignisse"];
        for (const CustomGCode::Item &it : ereignisse.gcodes) {
            nlohmann::json e = {{"typ", ereignis_typ(it.type)}, {"z_soll", it.print_z}, {"stand", printpi::VERWORFEN}, {"grund", "abbruch"}};
            if (it.type == CustomGCode::ToolChange || it.type == CustomGCode::ColorChange) {
                e["filament"] = it.extruder;
                if (it.extruder >= 1 && size_t(it.extruder) <= filament_p.size()) e["filament_profil"] = filament_p[size_t(it.extruder) - 1].name;
            }
            ej.push_back(e);
        }
        for (size_t i = 0; i < ereignisse.gcodes.size(); ++i) {
            const CustomGCode::Item &it = ereignisse.gcodes[i];
            if (it.type != CustomGCode::ToolChange && it.type != CustomGCode::ColorChange) continue;
            std::string grund;
            if (it.type == CustomGCode::ToolChange && filament_p.size() < 2) grund = "nur_ein_filament";
            else if (size_t(it.extruder) > filament_p.size()) grund = "filament_fehlt";
            if (grund.empty()) continue;
            ej[i]["grund"] = grund;
            throw Fehler(E_PRUEFUNG, std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + mm(it.print_z) + " mm: Filament " +
                                         std::to_string(it.extruder) + ", es gibt " + std::to_string(filament_p.size()) +
                                         " Filament(e) (" + grund + ")", grund);
        }
    }
    // Zuordnung Teil -> Filament passt nicht zum Modell: Plan-Prüfung (Exit 6), nicht Modellfehler.
    try {
        if (plan) printpi::ordne_teile_zu(*plan, model, filament_p.size());
    } catch (const std::invalid_argument &e) {
        throw Fehler(E_PRUEFUNG, e.what());
    }
    if (hat_platten && platte > 0)
        waehle_platte(model, cfg, datei_info, platte);
    else if (hat_platten)
        nur_platte_1(model, cfg);
    else
        platziere(model, cfg);
    if (plan) {
        try {
            for (const std::string &m : printpi::setze_feinbereich(*plan, model, cfg)) boost::nowide::cerr << m << std::endl;
        } catch (const std::invalid_argument &e) {
            throw Fehler(E_PRUEFUNG, e.what());
        }
        // Maschinenlesbar für printpi (Plan vor dem Slicen/Drucken anzeigen), auf stdout wie die Ergebniszeilen.
        if (plan->feinbereich_auto) std::printf("Feinbereich: %s\n", printpi::feinbereich_json(*plan).c_str());
    }
    // Projektwerte: erst aus der 3MF (nur mit --projekt-aus-3mf), dann aus der Prozessdatei (geht vor).
    if (projekt_aus_3mf && !teile_aus_plan && projekt_3mf.empty())
        boost::nowide::cerr << "Hinweis: --projekt-aus-3mf, aber keine Projektwerte in der Datei" << std::endl;
    {
        DynamicPrintConfig werte = projekt_3mf, aus_prozess = lader.projektwerte();
        for (const std::string &k : lader.projektwerte().keys()) werte.erase(k);
        // --platte N: Turm-Lage dieser Platte (wipe_tower_x/y sind Listen je Platte), geslict wird sie als Platte 1.
        if (platte_idx > 0)
            for (DynamicPrintConfig *w : {&werte, &aus_prozess})
                for (const char *k : {"wipe_tower_x", "wipe_tower_y"})
                    if (auto *o = w->option<ConfigOptionFloats>(k); o && !o->values.empty()) {
                        const double v = o->get_at(size_t(platte_idx));
                        o->values      = {v};
                    }
        wende_projektwerte_an(cfg, werte, "3MF");
        wende_projektwerte_an(cfg, aus_prozess, "Prozessdatei");
    }
    // Einstellungen der geslicten Platte (nur mit --platte-aus-3mf, sonst im Bericht als verworfen).
    if (hat_platten && size_t(platte_idx) < datei_info.platten_cfg.size())
        wende_platte_an(cfg, datei_info.platten_cfg[size_t(platte_idx)], lader, platte_aus_3mf);
    else if (platte_aus_3mf)
        boost::nowide::cerr << "Hinweis: --platte-aus-3mf, aber die Datei hat keine Platten" << std::endl;
    if (platte_aus_3mf)
        for (const std::string &k : lader.platte_prozess().keys()) {
            cfg.set_key_value(k, lader.platte_prozess().option(k)->clone());
            boost::nowide::cerr << "Platte (Prozessdatei): " << k << "=" << cfg.opt_serialize(k) << std::endl;
        }
    const bool turm_gesetzt = projekt_3mf.has("wipe_tower_x") || projekt_3mf.has("wipe_tower_y") ||
                              lader.projektwerte().has("wipe_tower_x") || lader.projektwerte().has("wipe_tower_y");

    {
        Pointfs bett = cfg.option<ConfigOptionPoints>("printable_area")->values;
        double  hoehe = cfg.opt_float("printable_height");
        std::vector<Pointfs> ex_flaechen;
        if (const auto *o = cfg.option<ConfigOptionPointsGroups>("extruder_printable_area"))
            for (const auto &g : o->values) ex_flaechen.push_back(g);
        std::vector<double> ex_hoehen;
        if (const auto *o = cfg.option<ConfigOptionFloatsNullable>("extruder_printable_height"))
            ex_hoehen = o->values;
        BuildVolume  bv(bett, hoehe, ex_flaechen, ex_hoehen);
        unsigned int innen = model.update_print_volume_state(bv);
        if (innen == 0) throw Fehler(E_BETT, "Kein Objekt liegt vollständig im Druckraum");
        for (ModelObject *o : model.objects)
            for (ModelInstance *i : o->instances)
                if (i->print_volume_state == ModelInstancePVS_Partly_Outside)
                    throw Fehler(E_BETT, "Objekt ragt aus dem Druckraum: " + o->name);
    }

    // Slicen
    Print print;
    print.set_plate_origin(Vec3d(0, 0, 0));
    print.apply(model, cfg);
    bool mehrere_duesen = plan.has_value() || is_single_ext_multi_nozzle(cfg);
    if (const auto *nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter")) mehrere_duesen = mehrere_duesen || nd->values.size() > 1;
    const bool hat_wechsel = std::any_of(ereignisse.gcodes.begin(), ereignisse.gcodes.end(),
                                         [](const CustomGCode::Item &it) { return it.type == CustomGCode::ToolChange; });
    pruefe_vor_slicen(print, nr_von_id, schichtprofil == "streng", filament_p.size(), ereignisse);
    std::vector<StringObjectException> warnungen;
    StringObjectException              fehler = print.validate(&warnungen);
    for (const auto &w : warnungen)
        if (!w.string.empty()) {
            boost::nowide::cerr << "Warnung: " << w.string << std::endl;
            g_bericht.warnung(w.string);
        }
    if (!fehler.string.empty()) throw Fehler(E_PRUEFUNG, "Prüfung fehlgeschlagen: " + fehler.string);
    if (print.empty()) throw Fehler(E_BETT, "Nichts zu slicen (kein Objekt im Druckraum)");

    std::string modell_name = cfg.opt_string("printer_model");
    print.set_BBL_Printer(modell_name.compare(0, 9, "Bambu Lab") == 0);
    Model::setExtruderParams(cfg, int(filament_p.size()));
    Model::setPrintSpeedTable(cfg, print.config());
    print.set_status_callback([](const PrintBase::SlicingStatus &s) {
        if (s.percent >= 0 && !s.text.empty()) boost::nowide::cerr << s.percent << "% " << s.text << std::endl;
    });

    GCodeProcessorResult result;
    std::string          gcode_pfad = als_3mf ? (fs::temp_directory_path() / fs::unique_path("printpi-%%%%%%%%.gcode")).string() : ziel;
    try {
        print.process();
        pruefe_turm(print, model, cfg, turm_gesetzt);
        // auto_spuelen: Bambus Gruppierung hat die Zuordnung Filament -> Extruder/Düse erst beim Slicen bestimmt.
        // In cfg übernehmen (wie das Original-CLI in die Platte), damit filament_maps in slice_info.config zu group_id passt.
        if (plan && plan->modus == printpi::Modus::AutoSpuelen) {
            cfg.option<ConfigOptionInts>("filament_map", true)->values        = print.get_filament_maps();
            cfg.option<ConfigOptionInts>("filament_volume_map", true)->values = print.get_filament_volume_maps();
            cfg.option<ConfigOptionInts>("filament_nozzle_map", true)->values = print.get_filament_nozzle_maps();
        }
        // pp8: Filamentwechsel je Schicht an einem Drucker mit mehreren Extrudern ohne Düsenplan (H2D, H2D Pro, X2D):
        // Bambus Gruppierung bestimmt die Seite je Filament. Wie das Original-CLI übernehmen, damit filament_maps in
        // slice_info.config zur Düse (group_id) passt. Ohne Wechsel-Ereignis bleibt es wie pp7.
        if (!plan && hat_wechsel && mehrere_duesen && !is_single_ext_multi_nozzle(cfg)) {
            const std::vector<int> maps = print.get_filament_maps();
            auto &fm = cfg.option<ConfigOptionInts>("filament_map", true)->values;
            if (maps.size() == fm.size() && maps != fm) {
                boost::nowide::cerr << "Hinweis: filament_map nach Bambus Gruppierung übernommen" << std::endl;
                fm = maps;
            }
        }
        gcode_pfad = print.export_gcode(gcode_pfad, &result, nullptr);
    } catch (const Fehler &) {
        throw;
    } catch (const std::exception &e) {
        throw Fehler(E_SLICEN, std::string("Slicen fehlgeschlagen: ") + e.what());
    }
    melde_schritt_warnungen(print);
    // Filamente, die wirklich drucken (0-basiert; bei „nacheinander drucken“ ohne Gesamt-Reihenfolge: aus den Objekten).
    std::set<unsigned int> benutzte_filamente;
    for (unsigned int f : print.tool_ordering().all_extruders()) benutzte_filamente.insert(f);
    if (benutzte_filamente.empty())
        for (unsigned int f : print.extruders()) benutzte_filamente.insert(f);
    {
        size_t i = 0;
        for (const PrintObject *po : print.objects()) {
            if (i < g_bericht.j["objekte"].size()) g_bericht.j["objekte"][i]["schichtprofil"]["schichten"] = po->layer_count();
            ++i;
        }
        // Ereignisse belegen; fehlt eines im Ergebnis, gibt es keine Zieldatei.
        if (mehrere_duesen) berichte_duesen(result, filament_p.size(), benutzte_filamente);
        std::string       fehlt_grund;
        const std::string fehlt = belege_ereignisse(gcode_pfad, print, result, ereignisse, mehrere_duesen, fehlt_grund);
        if (!fehlt.empty()) {
            boost::system::error_code ec;
            fs::remove(gcode_pfad, ec); // bei .gcode ist das die Zieldatei
            throw Fehler(E_PRUEFUNG, fehlt, fehlt_grund);
        }
    }
    if (plan) {
        // Hat Bambu je Filament die geplante Düse (Größe, Typ, Seite) genommen? Quelle wie group_id in slice_info.config.
        try {
            // pp8: mit Filamentwechsel je Schicht nur die Filamente prüfen, die drucken (geladene, aber unbenutzte
            // Filamente sind dabei üblich). Ohne Wechsel-Ereignis wie pp7 alle Filamente.
            for (const std::string &h : printpi::pruefe_ergebnis(*plan, result.nozzle_group_result.get(), filament_p.size(),
                                                                 hat_wechsel ? &benutzte_filamente : nullptr))
                boost::nowide::cerr << "Hinweis: " << h << std::endl;
        } catch (const std::invalid_argument &e) {
            boost::system::error_code ec;
            fs::remove(gcode_pfad, ec); // bei .gcode ist das die Zieldatei
            throw Fehler(E_PRUEFUNG, e.what());
        }
    }

    if (als_3mf) {
        schreibe_3mf(ziel, gcode_pfad, model, cfg, print, result, mit_vorschau);
        boost::system::error_code ec;
        fs::remove(gcode_pfad, ec);
    }

    double sek  = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    double zeit = result.print_statistics.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time;
    const PrintStatistics &ps = print.print_statistics();
    std::printf("Fertig: %s\n", ziel.c_str());
    std::printf("Geschaetzte Druckzeit: %d s\n", int(zeit));
    std::printf("Filament: %.2f mm, %.2f g\n", ps.total_used_filament, ps.total_weight);
    std::printf("Rechenzeit: %.1f s\n", sek);
    if (!g_bericht.schreibe(OK)) throw Fehler(E_EXPORT, "Bericht konnte nicht geschrieben werden: " + g_bericht.datei);
    return OK;
}

} // namespace

int main(int argc, char **argv)
{
    // Der Bericht (--bericht) wird auch bei Abbruch geschrieben, mit "exit", "fehler" und ggf. "fehler_grund".
    try {
        return lauf(argc, argv);
    } catch (const Fehler &f) {
        boost::nowide::cerr << "FEHLER: " << f.what() << std::endl;
        g_bericht.schreibe(f.code, f.what(), f.grund);
        return f.code;
    } catch (const std::exception &e) {
        boost::nowide::cerr << "FEHLER: " << e.what() << std::endl;
        g_bericht.schreibe(E_SLICEN, e.what());
        return E_SLICEN;
    } catch (...) {
        boost::nowide::cerr << "FEHLER: unbekannter Fehler" << std::endl;
        g_bericht.schreibe(E_SLICEN, "unbekannter Fehler");
        return E_SLICEN;
    }
}
