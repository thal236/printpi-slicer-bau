// printpi-slicer (Variante orca) – schlankes Kommandozeilenprogramm zum Slicen mit libslic3r aus OrcaSlicer.
// Nutzt nur libslic3r (ohne wxWidgets, GTK, OpenGL, ffmpeg, ohne Netz).
// Lizenz: AGPL-3.0 (wie OrcaSlicer). Quelltext: https://github.com/thal236/printpi-slicer-bau (Ordner orca/)
// OrcaSlicer: https://github.com/OrcaSlicer/OrcaSlicer
//
// Angepasste Kopie von schlank/printpi-slicer.cpp (Bambu Studio). Gleiche Aufrufform und gleiche Exitcodes:
//   printpi-slicer --profile-dir <resources/profiles/Hersteller> --machine <name[.json]> --process <name[.json]>
//                  --filament <name[.json]> [--filament …] --out <datei.gcode|datei.gcode.3mf> <modell.stl|.3mf>
//
// Unterschiede zur Bambu-Fassung:
//   - kein --duesen (Düsenplan für Bambu H2C/H3C/P3C); dafür --koepfe 1,2,… (Druckkopf je Filament, Werkzeugwechsler
//     wie Snapmaker U1). Ohne --koepfe: Filament n druckt auf Kopf n. OrcaSlicer kennt bei Nicht-Bambu-Druckern keine
//     freie Zuordnung: der Werkzeugbefehl T<n> ist immer der Filamentplatz n. --koepfe belegt darum die Filamentplätze
//     um (Platz = Kopf) und stellt die Teile des Modells auf den neuen Platz um.
//   - Spülmengen (flush_volumes_matrix) rechnet das Programm wie OrcaSlicer aus den Filamentfarben; die Farben kommen
//     als Projektwert filament_colour aus der --process-Datei (sonst Vorgabefarben), eine fertige Matrix geht auch.
//   - mehrere Filamente ohne gesetzte Turm-Position: liegt Orcas Vorgabe-Position neben dem Bett, wird der Turm
//     ins Bett geschoben (das amtliche Programm platziert ihn über die Oberfläche).
//   - Filamentprofile dürfen von der Orca-Filamentbibliothek erben (Ordner OrcaFilamentLibrary neben --profile-dir).
//   - Vorschaubilder auch im G-Code (Kommentarblock „thumbnail begin“), in den Größen aus dem Druckerprofil
//     (Einstellung thumbnails); Klipper-Drucker zeigen sie so an. In der .gcode.3mf wie bei der Bambu-Fassung.
// Der Vorschau-Renderer (vorschau.cpp/.hpp) ist derselbe wie in schlank/ und wird beim Bau von dort kopiert.

// nanosvg-Implementierung für libslic3r (NSVGUtils); muss vor allen libslic3r-Headern stehen (wie in Orcas
// OrcaSlicer_profile_validator.cpp). Lizenz nanosvg: zlib.
#define NANOSVG_IMPLEMENTATION
#include "nanosvg/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvg/nanosvgrast.h"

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
#include "libslic3r/GCode/ThumbnailData.hpp"
#include "libslic3r/GCode/WipeTower.hpp"
#include "libslic3r/GCode/WipeTowerEstimate.hpp"
#include "libslic3r/FlushVolCalc.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Arrange.hpp"
#include "libslic3r_version.h"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/Platform.hpp"
#include "libslic3r/LocalesUtils.hpp"

#include "nlohmann/json.hpp"

#include "vorschau.hpp"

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

// libslic3r/FlushVolCalc.cpp (Spülmenge aus zwei Farben) ruft RGB2HSV auf, das OrcaSlicer nur in der GUI-Bibliothek
// hat (slic3r/Utils/ColorSpaceConvert.cpp, zieht wxWidgets nach). Darum hier dieselbe Funktion, unverändert übernommen
// (AGPL-3.0, OrcaSlicer). Zieht eine spätere Orca-Version sie nach libslic3r um, meldet der Linker ein doppeltes
// Symbol; dann diesen Block löschen.
void RGB2HSV(float r, float g, float b, float *h, float *s, float *v)
{
    float Cmax  = std::max(std::max(r, g), b);
    float Cmin  = std::min(std::min(r, g), b);
    float delta = Cmax - Cmin;

    if (std::abs(delta) < 0.001) {
        *h = 0.f;
    } else if (Cmax == r) {
        *h = 60.f * fmod((g - b) / delta, 6.f);
    } else if (Cmax == g) {
        *h = 60.f * ((b - r) / delta + 2);
    } else {
        *h = 60.f * ((r - g) / delta + 4);
    }

    if (std::abs(Cmax) < 0.001) {
        *s = 0.f;
    } else {
        *s = delta / Cmax;
    }

    *v = Cmax;
}

namespace {

// Exitcodes
enum Exit { OK = 0, E_PARAM = 2, E_PROFIL = 3, E_MODELL = 4, E_BETT = 5, E_PRUEFUNG = 6, E_SLICEN = 7, E_EXPORT = 8, E_DUESENPLAN_FEHLT = 9 };

struct Fehler : std::runtime_error {
    int code;
    Fehler(int c, const std::string &m) : std::runtime_error(m), code(c) {}
};

// Merktexte der Fähigkeiten, fest im Programm (printpi sucht sie im Programmtext oder in --version/--help).
const char *const FAEHIGKEITEN[] = {"printpi-orca-v1", "printpi-projektwerte-v1", "printpi-koepfe-v1", "printpi-gcode-vorschau-v1"};

#ifndef PRINTPI_VERSION
#define PRINTPI_VERSION "unbekannt"
#endif

// Projektwerte (PresetBundle s_project_options), die printpi setzen darf. Sie stehen nicht im Prozessprofil; Orca
// speichert sie im Projekt (project_settings.config). Spülmengen-Faktor je Extruder (Print.cpp: Spülmenge ×
// flush_multiplier[Extruder], bei prime_volume_mode Fast flush_multiplier_fast), Turm-Ecke vorn links je Platte.
// Nur in der Orca-Fassung: flush_volumes_matrix (Spülmenge je Wechsel von Filament i nach j, mm³ vor dem Faktor
// flush_multiplier, zeilenweise, je Extruder ein Block) und filament_colour. Ohne Matrix rechnet das Programm sie wie
// OrcaSlicer aus den Farben (berechne_spuelmengen).
const char *const PROJEKT_SCHLUESSEL[] = {"flush_multiplier", "flush_multiplier_fast", "prime_volume_mode",
                                          "wipe_tower_x", "wipe_tower_y", "wipe_tower_rotation_angle",
                                          "flush_volumes_matrix", "filament_colour"};

bool ist_projekt_schluessel(const std::string &k)
{
    for (const char *p : PROJEKT_SCHLUESSEL)
        if (k == p) return true;
    return false;
}

std::string faehigkeiten_text()
{
    std::string t;
    for (const char *f : FAEHIGKEITEN) t += (t.empty() ? "" : " ") + std::string(f);
    return t;
}

void version()
{
    std::cout << "printpi-slicer " << PRINTPI_VERSION << " (Variante orca, libslic3r aus OrcaSlicer " << SoftFever_VERSION << ")\n"
              << "Faehigkeiten: " << faehigkeiten_text() << "\n";
}

void hilfe()
{
    std::cout <<
        "printpi-slicer (Variante orca) – schlanker Slicer auf Basis von libslic3r (OrcaSlicer), AGPL-3.0\n"
        "\n"
        "Aufruf:\n"
        "  printpi-slicer --profile-dir <resources/profiles/Hersteller> --machine <name[.json]>\n"
        "                 --process <name[.json]> --filament <name[.json]> [--filament ...]\n"
        "                 --out <datei.gcode|datei.gcode.3mf> <modell.stl|modell.3mf>\n"
        "\n"
        "Optionen:\n"
        "  --profile-dir DIR   Herstellerordner mit machine/, process/, filament/ (z. B. profiles/Snapmaker)\n"
        "  --resources DIR     resources-Ordner (Standard: zwei Ebenen über --profile-dir)\n"
        "  --machine NAME      Druckerprofil (Dateiname, Pfad oder Profilname)\n"
        "  --process NAME      Prozessprofil\n"
        "  --filament NAME     Filamentprofil, mehrfach möglich (Filament 1, 2, ...)\n"
        "  --out DATEI         Ziel: .gcode oder .gcode.3mf\n"
        "  --koepfe LISTE      Druckkopf je Filament, 1-basiert, mit Komma (z. B. 2,1,4,3 oder 3 für ein Filament auf\n"
        "                      Kopf 3); nur Drucker mit mehreren Köpfen (Werkzeugwechsler), jeder Kopf höchstens einmal.\n"
        "                      Ohne Angabe: Filament n auf Kopf n. Nicht mit gemalten Mehrfarb-Flächen\n"
        "  --ohne-vorschau     keine Vorschaubilder (weder im G-Code noch in der .gcode.3mf)\n"
        "  --projekt-aus-3mf   Projektwerte aus Metadata/project_settings.config der 3MF übernehmen (Spülmengen-Faktor\n"
        "                      flush_multiplier[_fast], prime_volume_mode, Turm-Position wipe_tower_x/y, Drehung,\n"
        "                      Spülmengen flush_volumes_matrix, filament_colour); Werte aus der --process-Datei gehen vor\n"
        "  --log N             Protokollstufe 0..5 (Standard 1 = nur Fehler)\n"
        "  --version           Version und Fähigkeiten (Merktexte)\n"
        "  --help              diese Hilfe\n"
        "\n"
        "Ausgabe (stdout): Fertig, Geschaetzte Druckzeit, Filament, Rechenzeit; mit Turm zusätzlich\n"
        "  \"Turm: x0 x1 y0 y1\" (Grundfläche mit Rand, mm). Gesetzte Turm-Position auf einem Teil oder neben dem\n"
        "  Bett = Exit 6\n"
        "\n"
        "Exitcodes: 0 ok, 2 Parameter ungültig, 3 Profil, 4 Modell, 5 Bett/Platz, 6 Prüfung, 7 Slicen, 8 Export\n"
        "(9 gibt es nur in der Bambu-Fassung)\n"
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
    ProfilLader(const fs::path &dir, PresetBundle &bundle) : m_dir(dir), m_bundle(bundle)
    {
        // Orca: Filamentprofile der Hersteller erben oft von der gemeinsamen Bibliothek („Generic PLA @System“).
        fs::path bib = fs::absolute(dir).lexically_normal();
        if (bib.filename() == "." || bib.filename().empty()) bib = bib.parent_path();
        bib = bib.parent_path() / "OrcaFilamentLibrary";
        if (fs::is_directory(bib / "filament")) m_bibliothek = bib;
    }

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
        Preset::normalize(cfg);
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

private:
    // Name -> Datei: erst <name>.json im Unterordner, sonst alle Dateien (auch Unterordner) durchsuchen; Filamente
    // auch in der Orca-Filamentbibliothek (der Hersteller geht vor). Dateien vom Typ machine_model zählen nicht.
    fs::path finde_name(Preset::Type t, const std::string &name)
    {
        fs::path basis = m_dir / unterordner(t);
        fs::path direkt = basis / (name + ".json");
        if (fs::is_regular_file(direkt) && name_in_datei(direkt) == name) return direkt;
        auto &index = m_index[t];
        if (index.empty()) {
            std::vector<fs::path> orte;
            if (t == Preset::TYPE_FILAMENT && !m_bibliothek.empty()) orte.push_back(m_bibliothek / "filament");
            orte.push_back(basis); // zuletzt, überschreibt gleichnamige Einträge der Bibliothek
            for (const fs::path &ort : orte) {
                if (!fs::is_directory(ort)) continue;
                for (fs::recursive_directory_iterator it(ort), end; it != end; ++it) {
                    if (!fs::is_regular_file(it->path()) || it->path().extension() != ".json") continue;
                    std::string n = name_in_datei(it->path());
                    if (!n.empty()) index[n] = it->path();
                }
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
            auto typ = j.find("type");
            if (typ != j.end() && typ->is_string() && typ->get<std::string>() == "machine_model") return {};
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
    fs::path                                               m_bibliothek;
    PresetBundle                                          &m_bundle;
    std::map<std::string, Profil>                          m_cache;
    std::map<Preset::Type, std::map<std::string, fs::path>> m_index;
    DynamicPrintConfig                                     m_projekt;
};

// Projektwerte setzen (vor dem Slicen). Spülmengen-Faktor: ein Wert gilt für alle Extruder. Bereich wie im
// Spül-Dialog 0 … 3. Turm-Ecke (vorn links) muss auf dem Bett liegen.
void wende_projektwerte_an(DynamicPrintConfig &cfg, const DynamicPrintConfig &werte, const std::string &quelle, size_t plaetze)
{
    if (werte.empty()) return;
    const auto  *nd        = cfg.option<ConfigOptionFloats>("nozzle_diameter");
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
        if (k == "flush_volumes_matrix") {
            const auto &v = cfg.option<ConfigOptionFloats>(k)->values;
            if (v.size() != plaetze * plaetze * extruder)
                throw Fehler(E_PARAM, "Projektwert flush_volumes_matrix hat " + std::to_string(v.size()) + " Werte, nötig sind " +
                                          std::to_string(plaetze * plaetze * extruder) + " (Filamente² × Extruder) (" + quelle + ")");
            for (double f : v)
                if (!(f >= 0. && f <= 2000.)) throw Fehler(E_PARAM, "Projektwert flush_volumes_matrix außerhalb 0 … 2000 mm³ (" + quelle + ")");
        }
        if (k == "filament_colour" && cfg.option<ConfigOptionStrings>(k)->values.size() != plaetze)
            throw Fehler(E_PARAM, "Projektwert filament_colour braucht " + std::to_string(plaetze) + " Farben (" + quelle + ")");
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
Model lade_modell(const std::string &pfad, bool &hat_platten, DynamicPrintConfig *projekt_3mf = nullptr)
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
            if (platten.size() > 1)
                boost::nowide::cerr << "Hinweis: 3MF hat " << platten.size() << " Platten, Version 1 slict nur Platte 1." << std::endl;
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

// Ohne Lage aus der Datei: eine Instanz mittig, sonst anordnen wie das Original-CLI (OrcaSlicer.cpp, Anordnen je
// Platte): get_instance_arrange_poly, update_arrange_items, get_shrink_bedpts, arrange, ap.apply(). Nicht arrange_objects(): dessen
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
            arrangement::ArrangePolygons fest; // keine festen Teile
            arrangement::update_arrange_items(teile, fest, &cfg, params);
            Points bett_pkt = arrangement::get_shrink_bedpts(&cfg, params);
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
    const Points ecken = print.first_layer_wipe_tower_corners();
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
// Einstellungen wie im Orca-CLI ergänzen
// ---------------------------------------------------------------------------------------------
// Mehrere Filamente: Projektwerte je Filament (Farbe, Spülmatrix) auffüllen, sonst zählt libslic3r nur 1 Filament.
// Gleiche Vorgabe wie in schlank/duesen.cpp (ergaenze_projekt_je_filament).
void ergaenze_projekt_je_filament(DynamicPrintConfig &cfg, size_t n)
{
    if (n == 0) return;
    static const char *const farben[] = {"#FFFFFF", "#000000", "#C12E1F", "#0A2989", "#F4EE2A", "#00AE42", "#FF6A13", "#8E9089"};
    auto &farbe = cfg.option<ConfigOptionStrings>("filament_colour", true)->values;
    auto &art   = cfg.option<ConfigOptionStrings>("filament_colour_type", true)->values;
    for (size_t i = farbe.size(); i < n; ++i) farbe.push_back(farben[i % 8]);
    farbe.resize(n);
    art.resize(n, "1");
    if (print_config_def.has("filament_multi_colour")) {
        auto &mehr = cfg.option<ConfigOptionStrings>("filament_multi_colour", true)->values;
        for (size_t i = mehr.size(); i < n; ++i) mehr.push_back(farbe[i]);
        mehr.resize(n);
    }
    const auto  *nd     = cfg.option<ConfigOptionFloats>("nozzle_diameter");
    const size_t duesen = nd && !nd->values.empty() ? nd->values.size() : 1;
    cfg.option<ConfigOptionFloats>("flush_multiplier", true)->values.resize(duesen, 1.);
    cfg.option<ConfigOptionFloats>("flush_multiplier_fast", true)->values.resize(duesen, 1.2);
    auto &vektor = cfg.option<ConfigOptionFloats>("flush_volumes_vector", true)->values;
    vektor.resize(2 * n, 140.);
    auto &matrix = cfg.option<ConfigOptionFloats>("flush_volumes_matrix", true)->values;
    if (matrix.size() != n * n * duesen) {
        matrix.assign(n * n * duesen, 0.);
        for (size_t d = 0; d < duesen; ++d)
            for (size_t i = 0; i < n; ++i)
                for (size_t j = 0; j < n; ++j)
                    matrix[d * n * n + i * n + j] = i == j ? 0. : vektor[2 * i] + vektor[2 * j + 1];
    }
}

// Zuordnung Filamentplatz -> Extruder (Druckkopf). Ein Extruder: alles auf 1. Mehrere Extruder (Werkzeugwechsler):
// Platz n = Kopf n, fest vorgegeben (filament_map_mode Manual). OrcaSlicer schreibt bei Nicht-Bambu-Druckern den
// Werkzeugbefehl T<Platz-1>; filament_map wählt dort nur die Variante der Filamentwerte (Standard/High Flow je Kopf).
// Eine andere Zuordnung (--koepfe) setzt lauf() durch Umbelegen der Plätze um, nicht hier.
void ergaenze_extruder(DynamicPrintConfig &cfg, size_t plaetze)
{
    const auto *duesen = cfg.option<ConfigOptionFloats>("nozzle_diameter");
    size_t extruder = duesen ? duesen->values.size() : 1;
    if (extruder == 0) extruder = 1;

    auto &nvt = cfg.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values;
    if (nvt.size() < extruder) nvt.resize(extruder, int(nvtStandard));

    auto &fmap = cfg.option<ConfigOptionInts>("filament_map", true)->values;
    auto &vmap = cfg.option<ConfigOptionInts>("filament_volume_map", true)->values;
    fmap.assign(plaetze, 1);
    vmap.resize(plaetze, nvt[0]);
    if (extruder > 1) {
        for (size_t i = 0; i < plaetze; ++i) {
            fmap[i] = int(std::min(i, extruder - 1)) + 1;
            vmap[i] = nvt[size_t(fmap[i] - 1)];
        }
        cfg.set_key_value("filament_map_mode", new ConfigOptionEnum<FilamentMapMode>(fmmManual));
    }
}

// --koepfe: Teile des Modells vom Filament (Reihenfolge wie --filament) auf den Filamentplatz = Kopf umstellen.
// koepfe[i] = Kopf für Filament i+1. Gemalte Mehrfarb-Flächen tragen die Filamentnummer in den Dreiecksdaten; das
// stellt dieses Programm nicht um und lehnt es ab (Exit 6).
void stelle_modell_auf_koepfe_um(Model &model, const std::vector<int> &koepfe)
{
    auto neu = [&koepfe](int alt, const std::string &wo) -> int {
        if (alt <= 0) alt = 1;
        if (size_t(alt) > koepfe.size())
            throw Fehler(E_PRUEFUNG, wo + " nutzt Filament " + std::to_string(alt) + ", angegeben sind nur " + std::to_string(koepfe.size()));
        return koepfe[size_t(alt) - 1];
    };
    for (ModelObject *o : model.objects) {
        for (ModelVolume *v : o->volumes) {
            if (!v->mmu_segmentation_facets.empty())
                throw Fehler(E_PRUEFUNG, "--koepfe geht nicht mit gemalten Mehrfarb-Flächen (Objekt \"" + o->name + "\")");
            const int ziel = neu(v->extruder_id(), "Objekt \"" + o->name + "\"");
            v->config.set_key_value("extruder", new ConfigOptionInt(ziel));
        }
        const ConfigOption *oe = o->config.option("extruder");
        o->config.set_key_value("extruder", new ConfigOptionInt(neu(oe ? oe->getInt() : 1, "Objekt \"" + o->name + "\"")));
        for (auto &bereich : o->layer_config_ranges)
            if (const ConfigOption *e = bereich.second.option("extruder"); e && e->getInt() > 0)
                bereich.second.set_key_value("extruder", new ConfigOptionInt(neu(e->getInt(), "Höhenbereich in \"" + o->name + "\"")));
    }
}

// Spülmengen aus den Filamentfarben, wie OrcaSlicer sie rechnet. OrcaSlicer tut das in der Oberfläche und im CLI
// (OrcaSlicer.cpp, Abschnitt „computing“ um Zeile 3940–4040; Mindestmenge aus Plater.cpp get_min_flush_volumes), nicht
// in libslic3r; libslic3r liefert nur FlushVolCalculator. Hier dieselbe Rechnung:
//   Mindestmenge je Filament = nozzle_volume − Querschnitt · Rückzug beim Schneiden (nur wenn Drucker und Filament
//   den langen Rückzug eingeschaltet haben); Menge(i→j) = FlushVolCalculator(Mindestmenge i).calc_flush_vol(Farbe i, Farbe j);
//   Wechsel auf Stützfilament 230 mm³, von Stützfilament mindestens 700 mm³ (Orcas Festwerte).
// Vereinfachung: nozzle_flush_dataset wird je Extruder gelesen (Index = Extruder), nicht über die Variantenliste.
// Ohne diese Rechnung stünde die Bambu-Vorgabe 280 mm³ je Wechsel in der Matrix, bei Orcas Faktor 0,3 also 84 mm³.
void rgba_aus_text(const std::string &t, unsigned char *rgba) // wie BitmapCache::parse_color4
{
    rgba[0] = rgba[1] = rgba[2] = 0;
    rgba[3] = 255;
    if ((t.size() != 7 && t.size() != 9) || t.front() != '#') return;
    auto ziffer = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return 10 + c - 'A';
        if (c >= 'a' && c <= 'f') return 10 + c - 'a';
        return -1;
    };
    for (size_t i = 0; i < t.size() / 2; ++i) {
        const int a = ziffer(t[1 + 2 * i]), b = ziffer(t[2 + 2 * i]);
        if (a < 0 || b < 0) return;
        rgba[i] = static_cast<unsigned char>(a * 16 + b);
    }
}

void berechne_spuelmengen(DynamicPrintConfig &cfg, size_t plaetze)
{
    if (plaetze < 2) return;
    const auto  *nd       = cfg.option<ConfigOptionFloats>("nozzle_diameter");
    const size_t extruder = nd && !nd->values.empty() ? nd->values.size() : 1;
    // Werte je Index aus Zahlen- und Schalterlisten, gleich ob „Nullable“ oder nicht; fehlt etwas, gilt der Vorgabewert.
    auto zahl = [&cfg](const char *key, size_t i, double vorgabe) -> double {
        const ConfigOption *o = cfg.option(key);
        if (const auto *f = dynamic_cast<const ConfigOptionFloats *>(o); f && !f->values.empty()) return f->get_at(i);
        if (const auto *f = dynamic_cast<const ConfigOptionFloatsNullable *>(o); f && !f->values.empty())
            return f->is_nil(std::min(i, f->values.size() - 1)) ? vorgabe : f->get_at(i);
        if (const auto *n = dynamic_cast<const ConfigOptionInts *>(o); n && !n->values.empty()) return n->get_at(i);
        if (const auto *n = dynamic_cast<const ConfigOptionIntsNullable *>(o); n && !n->values.empty())
            return n->is_nil(std::min(i, n->values.size() - 1)) ? vorgabe : n->get_at(i);
        return vorgabe;
    };
    auto schalter = [&cfg](const char *key, size_t i) -> bool {
        const ConfigOption *o = cfg.option(key);
        if (const auto *b = dynamic_cast<const ConfigOptionBools *>(o); b && !b->values.empty()) return b->get_at(i) != 0;
        if (const auto *b = dynamic_cast<const ConfigOptionBoolsNullable *>(o); b && !b->values.empty())
            return !b->is_nil(std::min(i, b->values.size() - 1)) && b->get_at(i) != 0;
        return false;
    };
    const int stufe = cfg.has("enable_long_retraction_when_cut") ? cfg.opt_int("enable_long_retraction_when_cut") : 0;
    const auto &farben = cfg.option<ConfigOptionStrings>("filament_colour", true)->values;
    auto &matrix = cfg.option<ConfigOptionFloats>("flush_volumes_matrix", true)->values;
    matrix.assign(plaetze * plaetze * extruder, 0.);
    for (size_t e = 0; e < extruder; ++e) {
        const int  duesenvolumen   = int(zahl("nozzle_volume", e, 0.));
        const bool drucker_aktiv   = schalter("long_retractions_when_cut", e);
        const int  datensatz       = int(zahl("nozzle_flush_dataset", e, 0.));
        std::vector<int> mindest(plaetze, duesenvolumen);
        for (size_t i = 0; i < plaetze; ++i) {
            int rueckzug = stufe && drucker_aktiv ? int(zahl("retraction_distances_when_cut", e, 18.)) : 0;
            if (!schalter("filament_long_retractions_when_cut", i))
                rueckzug = 0;
            else if (stufe == int(LongRectrationLevel::EnableFilament))
                rueckzug = int(zahl("filament_retraction_distances_when_cut", i, zahl("retraction_distances_when_cut", e, 18.)));
            mindest[i] = int(duesenvolumen - PI * 1.75 * 1.75 / 4 * rueckzug);
        }
        for (size_t von = 0; von < plaetze; ++von) {
            unsigned char a[4];
            rgba_aus_text(von < farben.size() ? farben[von] : std::string(), a);
            for (size_t nach = 0; nach < plaetze; ++nach) {
                if (von == nach) continue;
                int menge = 0;
                if (schalter("filament_is_support", nach)) {
                    menge = g_flush_volume_to_support;
                } else {
                    unsigned char b[4];
                    rgba_aus_text(nach < farben.size() ? farben[nach] : std::string(), b);
                    FlushVolCalculator rechner(mindest[von], g_max_flush_volume, datensatz);
                    menge = rechner.calc_flush_vol(a[3], a[0], a[1], a[2], b[3], b[0], b[1], b[2]);
                    if (schalter("filament_is_support", von)) menge = std::max(g_min_flush_volume_from_support, menge);
                }
                matrix[e * plaetze * plaetze + von * plaetze + nach] = menge;
            }
        }
    }
    boost::nowide::cerr << "Spülmengen aus den Farben (" << cfg.opt_serialize("filament_colour") << "), mm³ vor dem Faktor "
                        << cfg.opt_serialize("flush_multiplier") << ": " << cfg.opt_serialize("flush_volumes_matrix") << std::endl;
}

// Mehrere Filamente, Turm an, Turm-Position nicht vom Benutzer gesetzt: Orcas Vorgabe (x 15, y 220) liegt auf kleineren
// Betten neben der Druckfläche, die Prüfung lehnt den Druck dann ab („Prime tower is partially outside …“). Wie
// Orcas Profil-Prüfprogramm (OrcaSlicer_profile_validator.cpp, place_wipe_tower): Grundfläche schätzen und mit Rand
// ins Bett schieben. Liegt der Turm schon im Bett, bleibt er, wo er ist.
void schiebe_turm_ins_bett(DynamicPrintConfig &cfg, const Model &model, size_t plaetze)
{
    if (plaetze < 2 || !cfg.opt_bool("enable_prime_tower")) return;
    const auto *flaeche = cfg.option<ConfigOptionPoints>("printable_area");
    auto       *x = cfg.option<ConfigOptionFloats>("wipe_tower_x", true);
    auto       *y = cfg.option<ConfigOptionFloats>("wipe_tower_y", true);
    if (!flaeche || flaeche->values.size() < 3 || x->values.empty() || y->values.empty()) return;
    double hoehe = 0.;
    for (const ModelObject *o : model.objects)
        for (size_t i = 0; i < o->instances.size(); ++i) hoehe = std::max(hoehe, o->instance_bounding_box(i).max.z());
    std::vector<unsigned int> ids;
    for (size_t i = 0; i < plaetze; ++i) ids.push_back(unsigned(i));
    const WipeTowerFootprint f = estimate_wipe_tower_footprint(cfg, resolve_wipe_tower_type(cfg), ids, cfg.opt_float("layer_height"), hoehe);
    if (f.depth < EPSILON || f.width < EPSILON) return;
    const double   rand = WIPE_TOWER_MARGIN + f.brim_width;
    Slic3r::Polygon kasten({Point::new_scale(0., 0.), Point::new_scale(f.width, 0.), Point::new_scale(f.width, f.depth), Point::new_scale(0., f.depth)});
    kasten.rotate(Geometry::deg2rad(cfg.opt_float("wipe_tower_rotation_angle")));
    kasten.translate(Point::new_scale(x->get_at(0), y->get_at(0)));
    const Polygons bett{Slic3r::Polygon::new_scale(flaeche->values)};
    const Vec2f    weg = WipeTower::move_box_inside_polygon(get_extents(kasten), bett, scaled<coord_t>(rand));
    const double   dx = weg.x(), dy = weg.y(); // schon in mm
    if (std::abs(dx) < 0.01 && std::abs(dy) < 0.01) return;
    x->values.assign(1, x->get_at(0) + dx);
    y->values.assign(1, y->get_at(0) + dy);
    boost::nowide::cerr << "Hinweis: Turm-Vorgabe lag neben dem Bett, verschoben nach x " << float_to_string_decimal_point(x->get_at(0), 1)
                        << ", y " << float_to_string_decimal_point(y->get_at(0), 1) << " (Grundfläche geschätzt "
                        << float_to_string_decimal_point(f.width, 1) << " x " << float_to_string_decimal_point(f.depth, 1) << " mm)" << std::endl;
}

// ---------------------------------------------------------------------------------------------
// Vorschaubilder wie OrcaSlicer/Bambu Studio im Kommandozeilenmodus (Abschnitt "thumbnails"), aber ohne OpenGL:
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

// Szene für den Renderer: Zeiger auf die Netze des Modells (nicht kopiert); gemalte Flächen liegen in „gemalt“,
// das so lange leben muss wie die Szene (list: Adressen bleiben fest).
struct VorschauSzene {
    printpi::vorschau::Szene                     szene;
    std::list<std::vector<indexed_triangle_set>> gemalt;
};

void baue_szene(const Model &model, const DynamicPrintConfig &cfg, VorschauSzene &ziel)
{
    namespace vs = printpi::vorschau;
    vs::Szene &szene  = ziel.szene;
    auto      &gemalt = ziel.gemalt;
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

}

void rendere_vorschau(const Model &model, const DynamicPrintConfig &cfg, ThumbnailData &platte, Vorschaubilder &vb)
{
    namespace vs = printpi::vorschau;
    VorschauSzene vsz;
    baue_szene(model, cfg, vsz);
    const vs::Szene &szene = vsz.szene;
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
    const PrintStatistics &ps = print.print_statistics();
    if (ps.total_weight != 0.0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.2f", ps.total_weight);
        pd->gcode_weight = buf;
    }
    pd->is_support_used                 = print.is_support_used();
    pd->parse_filament_info(&result);

    StoreParams    sp;
    Vorschaubilder vb;
    if (mit_vorschau) {
        try {
            rendere_vorschau(model, cfg, pd->plate_thumbnail, vb);
            // Kennzeichen wie im Orca-/Bambu-CLI: store_bbs_3mf trägt die Dateien dann in model_settings.config ein.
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
    sp.path            = ziel;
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

int lauf(int argc, char **argv)
{
    std::string              profil_dir, resources, maschine, prozess, ziel, eingabe, koepfe_text;
    std::vector<std::string> filamente;
    int                      log_stufe = 1;
    bool                     mit_vorschau = true;
    bool                     projekt_aus_3mf = false;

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
        else if (a == "--koepfe") koepfe_text = wert("--koepfe");
        else if (a == "--duesen") throw Fehler(E_PARAM, "--duesen gibt es nur in der Bambu-Fassung; hier --koepfe (Druckkopf je Filament)");
        else if (!a.empty() && a[0] == '-') throw Fehler(E_PARAM, "Unbekannte Option: " + a);
        else if (eingabe.empty()) eingabe = a;
        else throw Fehler(E_PARAM, "Version 1 nimmt nur eine Modelldatei: " + a);
    }
    std::vector<int> koepfe;
    if (!koepfe_text.empty()) {
        std::vector<std::string> teile;
        boost::algorithm::split(teile, koepfe_text, boost::algorithm::is_any_of(","));
        for (std::string t : teile) {
            boost::algorithm::trim(t);
            size_t pos = 0;
            int    k   = 0;
            try {
                k = std::stoi(t, &pos);
            } catch (const std::exception &) {
                pos = std::string::npos;
            }
            if (t.empty() || pos != t.size()) throw Fehler(E_PARAM, "--koepfe: keine Zahl: \"" + t + "\"");
            koepfe.push_back(k);
        }
    }
    if (profil_dir.empty() || maschine.empty() || prozess.empty() || filamente.empty() || ziel.empty() || eingabe.empty()) {
        hilfe();
        throw Fehler(E_PARAM, "Pflichtangaben fehlen (--profile-dir, --machine, --process, --filament, --out, Modell)");
    }
    if (!fs::is_directory(profil_dir)) throw Fehler(E_PARAM, "Profilordner fehlt: " + profil_dir);
    if (!fs::is_regular_file(eingabe)) throw Fehler(E_PARAM, "Modelldatei fehlt: " + eingabe);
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
    // Druckköpfe: Filamentplatz n = Kopf n. Mit --koepfe die Filamentprofile auf die Plätze ihrer Köpfe legen;
    // nicht belegte Plätze davor bekommen das erste Filament als Platzhalter (wird nicht gedruckt, nicht geheizt).
    size_t extruder = 1;
    if (const auto *nd = drucker.config.option<ConfigOptionFloats>("nozzle_diameter")) extruder = std::max<size_t>(1, nd->values.size());
    if (!koepfe.empty()) {
        if (extruder == 1) throw Fehler(E_PARAM, "--koepfe: der Drucker hat nur einen Druckkopf");
        if (koepfe.size() != filament_p.size())
            throw Fehler(E_PARAM, "--koepfe: " + std::to_string(koepfe.size()) + " Angaben für " + std::to_string(filament_p.size()) + " Filament(e)");
        std::set<int> belegt;
        for (int k : koepfe) {
            if (k < 1 || size_t(k) > extruder)
                throw Fehler(E_PARAM, "--koepfe: Kopf " + std::to_string(k) + " gibt es nicht (Drucker hat " + std::to_string(extruder) + ")");
            if (!belegt.insert(k).second) throw Fehler(E_PARAM, "--koepfe: Kopf " + std::to_string(k) + " doppelt belegt");
        }
        std::vector<Preset> plaetze(size_t(*belegt.rbegin()), filament_p.front());
        std::string         t;
        for (size_t i = 0; i < koepfe.size(); ++i) {
            plaetze[size_t(koepfe[i]) - 1] = filament_p[i];
            t += (i ? ", " : "") + std::to_string(i + 1) + "->" + std::to_string(koepfe[i]);
        }
        filament_p = std::move(plaetze);
        boost::nowide::cerr << "Köpfe (Filament->Kopf): " << t << std::endl;
    } else if (extruder > 1) {
        if (filament_p.size() > extruder)
            throw Fehler(E_PRUEFUNG, std::to_string(filament_p.size()) + " Filamente, aber nur " + std::to_string(extruder) + " Druckköpfe");
        std::string t;
        for (size_t i = 0; i < filament_p.size(); ++i) t += (i ? ", " : "") + std::to_string(i + 1) + "->" + std::to_string(i + 1);
        boost::nowide::cerr << "Köpfe (Filament->Kopf): " << t << std::endl;
    }
    DynamicPrintConfig cfg;
    try {
        // Zuordnung Platz -> Kopf muss schon beim Zusammensetzen bekannt sein: Orca wählt danach die Variante der
        // Filamentwerte (z. B. Standard/High Flow je Kopf am Snapmaker U1).
        std::optional<std::vector<int>> karte;
        if (extruder > 1) {
            std::vector<int> k(filament_p.size(), 1);
            for (size_t i = 0; i < k.size(); ++i) k[i] = int(std::min(i, extruder - 1)) + 1;
            karte = k;
        }
        cfg = PresetBundle::construct_full_config(drucker, prozess_p, bundle.project_config, filament_p, true, karte, std::nullopt);
        cfg.normalize_fdm();
        if (filament_p.size() > 1) ergaenze_projekt_je_filament(cfg, filament_p.size());
        ergaenze_extruder(cfg, filament_p.size());
    } catch (const Fehler &) {
        throw;
    } catch (const std::exception &e) {
        throw Fehler(E_PROFIL, std::string("Einstellungen nicht kombinierbar: ") + e.what());
    }
    // construct_full_config füllt filament_ids nur bei einem Filament (PresetBundle.cpp 489). Das amtliche CLI schreibt
    // je Filament die filament_id (im G-Code-Kopf der Referenz zu sehen, Lauf 51846652309). Wie dort auffüllen.
    if (filament_p.size() > 1) {
        auto &ids = cfg.option<ConfigOptionStrings>("filament_ids", true)->values;
        ids.clear();
        for (const Preset &f : filament_p) ids.push_back(f.filament_id);
    }
    boost::nowide::cerr << "Profile: " << drucker.name << " | " << prozess_p.name;
    for (auto &f : filament_p) boost::nowide::cerr << " | " << f.name;
    boost::nowide::cerr << std::endl;

    // Modell
    bool               hat_platten = false;
    Model              model;
    DynamicPrintConfig projekt_3mf;
    model = lade_modell(eingabe, hat_platten, projekt_aus_3mf ? &projekt_3mf : nullptr);
    if (!koepfe.empty()) stelle_modell_auf_koepfe_um(model, koepfe);
    if (hat_platten)
        nur_platte_1(model, cfg);
    else
        platziere(model, cfg);
    // Projektwerte: erst aus der 3MF (nur mit --projekt-aus-3mf), dann aus der Prozessdatei (geht vor).
    if (projekt_aus_3mf && projekt_3mf.empty())
        boost::nowide::cerr << "Hinweis: --projekt-aus-3mf, aber keine Projektwerte in der Datei" << std::endl;
    {
        DynamicPrintConfig werte = projekt_3mf;
        for (const std::string &k : lader.projektwerte().keys()) werte.erase(k);
        wende_projektwerte_an(cfg, werte, "3MF", filament_p.size());
        wende_projektwerte_an(cfg, lader.projektwerte(), "Prozessdatei", filament_p.size());
        // Spülmengen: eine mitgegebene Matrix gilt, sonst aus den Farben rechnen (filament_colour vom Aufrufer oder Vorgabe).
        if (!werte.has("flush_volumes_matrix") && !lader.projektwerte().has("flush_volumes_matrix")) {
            try {
                berechne_spuelmengen(cfg, filament_p.size());
            } catch (const std::exception &e) {
                throw Fehler(E_PROFIL, std::string("Spülmengen nicht berechenbar: ") + e.what());
            }
        }
    }
    if (!(projekt_3mf.has("wipe_tower_x") || projekt_3mf.has("wipe_tower_y") || lader.projektwerte().has("wipe_tower_x") ||
          lader.projektwerte().has("wipe_tower_y")))
        schiebe_turm_ins_bett(cfg, model, filament_p.size());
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
    // Wie im Orca-CLI vor der Prüfung setzen: die Prüfung hängt davon ab.
    std::string modell_name = cfg.opt_string("printer_model");
    print.is_BBL_printer() = modell_name.compare(0, 9, "Bambu Lab") == 0;
    std::vector<StringObjectException> warnungen;
    StringObjectException              fehler = print.validate(&warnungen);
    for (const auto &w : warnungen)
        if (!w.string.empty()) boost::nowide::cerr << "Warnung: " << w.string << std::endl;
    if (!fehler.string.empty()) throw Fehler(E_PRUEFUNG, "Prüfung fehlgeschlagen: " + fehler.string);
    if (print.empty()) throw Fehler(E_BETT, "Nichts zu slicen (kein Objekt im Druckraum)");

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
        // Zuordnung Filament -> Extruder, wie libslic3r sie beim Slicen festgelegt hat, in cfg übernehmen (wie das
        // Original-CLI in die Platte), damit filament_maps in slice_info.config dazu passt.
        if (!print.get_filament_maps().empty()) cfg.option<ConfigOptionInts>("filament_map", true)->values = print.get_filament_maps();
        // Vorschaubilder im G-Code (Nicht-Bambu-Drucker, Einstellung thumbnails des Druckerprofils): libslic3r ruft
        // je Größe zurück; gerendert wird mit dem eigenen Software-Renderer (Iso-Ansicht, durchsichtiger Hintergrund).
        VorschauSzene               gszene;
        bool                        szene_fertig = false;
        ThumbnailsGeneratorCallback bilder       = nullptr;
        if (mit_vorschau)
            bilder = [&](const ThumbnailsParams &p) -> ThumbnailsList {
                namespace vs = printpi::vorschau;
                ThumbnailsList liste;
                try {
                    if (!szene_fertig) {
                        baue_szene(model, cfg, gszene);
                        szene_fertig = true;
                    }
                    for (const Vec2d &g : p.sizes) {
                        const unsigned b = unsigned(std::lround(g.x())), h = unsigned(std::lround(g.y()));
                        if (b == 0 || h == 0 || b > 2048 || h > 2048) continue;
                        ThumbnailData td;
                        als_thumbnail(vs::rendere(gszene.szene, vs::Ansicht::Iso, vs::Modus::Licht, b, h, 2), td);
                        if (td.is_valid()) liste.push_back(std::move(td));
                    }
                } catch (const std::exception &e) {
                    boost::nowide::cerr << "Hinweis: Vorschaubild im G-Code nicht erzeugt (" << e.what() << ")" << std::endl;
                }
                return liste;
            };
        gcode_pfad = print.export_gcode(gcode_pfad, &result, bilder);
    } catch (const Fehler &) {
        throw;
    } catch (const std::exception &e) {
        throw Fehler(E_SLICEN, std::string("Slicen fehlgeschlagen: ") + e.what());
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
    return OK;
}

} // namespace

int main(int argc, char **argv)
{
    try {
        return lauf(argc, argv);
    } catch (const Fehler &f) {
        boost::nowide::cerr << "FEHLER: " << f.what() << std::endl;
        return f.code;
    } catch (const std::exception &e) {
        boost::nowide::cerr << "FEHLER: " << e.what() << std::endl;
        return E_SLICEN;
    } catch (...) {
        boost::nowide::cerr << "FEHLER: unbekannter Fehler" << std::endl;
        return E_SLICEN;
    }
}
