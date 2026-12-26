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
//   - --koepfe 1,2,… (Druckkopf je Filament, Werkzeugwechsler wie Snapmaker U1). Ohne --koepfe: Filament n druckt
//     auf Kopf n. OrcaSlicer kennt bei Nicht-Bambu-Druckern keine freie Zuordnung: der Werkzeugbefehl T<n> ist immer
//     der Filamentplatz n. --koepfe belegt darum die Filamentplätze um (Platz = Kopf) und stellt die Teile des
//     Modells (auch gemalte Flächen) auf den neuen Platz um.
//   - --duesen plan.json (pp2): Düsenplan für Drucker mit mehreren Köpfen, auch mit verschieden großen Düsen. Aufbau
//     wie der Plan der Bambu-Fassung (duesen, filamente, schichthoehe), dazu rollen. Das Maschinenprofil wird je Kopf
//     aus den Einzelprofilen der Düsengrößen zusammengesetzt; siehe Abschnitt „Düsenplan“ unten und docs/ORCA_PP2.md.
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
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/TriangleSelector.hpp"
#include "libslic3r/printpi.hpp" // aus orca/patches/0001 (Schalter für Füllung und Turm je Kopf)

#include "nlohmann/json.hpp"

#include "vorschau.hpp"

#include <boost/filesystem.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/nowide/iostream.hpp>
#include <boost/nowide/fstream.hpp>

#if defined(__GLIBC__)
#include <malloc.h>
#endif
#if defined(__linux__)
#include <sched.h>
#endif

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <list>
#include <map>
#include <memory>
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

// Arbeitsspeicher des Prozesses aus /proc/self/status (MB): jetzt (VmRSS) und bisherige Spitze (VmHWM). Nur Linux.
void speicher_mb(double &jetzt, double &spitze)
{
    jetzt = spitze = 0.;
    boost::nowide::ifstream ifs("/proc/self/status");
    std::string             z;
    while (std::getline(ifs, z)) {
        if (z.compare(0, 6, "VmRSS:") == 0) jetzt = std::atof(z.c_str() + 6) / 1024.;
        if (z.compare(0, 6, "VmHWM:") == 0) spitze = std::atof(z.c_str() + 6) / 1024.;
    }
}

// Freien Speicher an das System zurückgeben (glibc). Ändert nichts am Ergebnis.
void gib_speicher_zurueck()
{
#if defined(__GLIBC__)
    malloc_trim(0);
#endif
}

// Exitcodes
enum Exit { OK = 0, E_PARAM = 2, E_PROFIL = 3, E_MODELL = 4, E_BETT = 5, E_PRUEFUNG = 6, E_SLICEN = 7, E_EXPORT = 8, E_DUESENPLAN_FEHLT = 9 };

struct Fehler : std::runtime_error {
    int code;
    Fehler(int c, const std::string &m) : std::runtime_error(m), code(c) {}
};

// Merktexte der Fähigkeiten, fest im Programm (printpi sucht sie im Programmtext oder in --version/--help).
const char *const FAEHIGKEITEN[] = {"printpi-orca-v1", "printpi-projektwerte-v1", "printpi-koepfe-v1", "printpi-gcode-vorschau-v1",
                                    "printpi-orca-duesen-v1", "printpi-orca-je-duese-v1"};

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
        "                      Ohne Angabe: Filament n auf Kopf n\n"
        "  --duesen PLAN.json  Düsenplan für Drucker mit mehreren Köpfen: Düse je Kopf (0.2/0.4/0.6/0.8, auch gemischt),\n"
        "                      Platz je Filament, Schichthöhe (Zahl oder \"auto\"), Rollen (fein/grob). --machine ist dabei\n"
        "                      ein Profil mit gleicher Düse an allen Köpfen; die Werte je Kopf kommen aus dem Profil\n"
        "                      seiner Düsengröße. Nicht zusammen mit --koepfe. Ausgabe zusätzlich \"Duesenplan: {…}\"\n"
        "  --ohne-vorschau     keine Vorschaubilder (weder im G-Code noch in der .gcode.3mf)\n"
        "  --projekt-aus-3mf   Projektwerte aus Metadata/project_settings.config der 3MF übernehmen (Spülmengen-Faktor\n"
        "                      flush_multiplier[_fast], prime_volume_mode, Turm-Position wipe_tower_x/y, Drehung,\n"
        "                      Spülmengen flush_volumes_matrix, filament_colour); Werte aus der --process-Datei gehen vor\n"
        "  --threads N         Zahl der Rechenfäden (Vorgabe 0 = alle Kerne); weniger Fäden = weniger Speicher, mehr Zeit\n"
        "  --speicher          Arbeitsspeicher je Arbeitsschritt auf stderr melden (Messung)\n"
        "  --arenen N          Speicherbereiche der C-Bibliothek begrenzen (Vorgabe: wie das System), nur zur Messung\n"
        "  --ohne-freigabe     nach dem Slicen keinen freien Speicher ans System zurückgeben, nur zur Messung\n"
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

    // Alle Profile eines Typs: Name -> Datei (Filamente samt Bibliothek). Für den Düsenplan (Einzelprofil je
    // Düsengröße, Filamentprofil je Kopf).
    const std::map<std::string, fs::path> &alle(Preset::Type t)
    {
        finde_name(t, std::string());
        return m_index[t];
    }

    // Datei roh als JSON (ohne Vererbung); leer, wenn nicht lesbar.
    static nlohmann::json roh(const fs::path &p)
    {
        try {
            boost::nowide::ifstream ifs(p.string());
            nlohmann::json j;
            ifs >> j;
            return j;
        } catch (...) {}
        return nlohmann::json::object();
    }

private:
    // Name -> Datei: erst <name>.json im Unterordner, sonst alle Dateien (auch Unterordner) durchsuchen; Filamente
    // auch in der Orca-Filamentbibliothek (der Hersteller geht vor). Dateien vom Typ machine_model zählen nicht.
    fs::path finde_name(Preset::Type t, const std::string &name)
    {
        fs::path basis = m_dir / unterordner(t);
        fs::path direkt = basis / (name + ".json");
        if (!name.empty() && fs::is_regular_file(direkt) && name_in_datei(direkt) == name) return direkt;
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
// koepfe[i] = Kopf für Filament i+1. Gemalte Mehrfarb-Flächen werden mit umbelegt.
void stelle_modell_auf_koepfe_um(Model &model, const std::vector<int> &koepfe)
{
    auto neu = [&koepfe](int alt, const std::string &wo) -> int {
        if (alt <= 0) alt = 1;
        if (size_t(alt) > koepfe.size())
            throw Fehler(E_PRUEFUNG, wo + " nutzt Filament " + std::to_string(alt) + ", angegeben sind nur " + std::to_string(koepfe.size()));
        return koepfe[size_t(alt) - 1];
    };
    // Gemalte Mehrfarb-Flächen tragen die Filamentnummer als Zustand je Dreieck; libslic3r kann sie umbelegen
    // (FacetsAnnotation::remap_states, alle Einträge gleichzeitig).
    EnforcerBlockerStateMap zustand;
    for (size_t z = 0; z < zustand.size(); ++z) zustand[z] = EnforcerBlockerType(z);
    bool gleich = true;
    for (size_t i = 0; i < koepfe.size() && i + 1 < zustand.size(); ++i) {
        zustand[i + 1] = EnforcerBlockerType(koepfe[i]);
        gleich         = gleich && koepfe[i] == int(i) + 1;
    }
    for (ModelObject *o : model.objects) {
        for (ModelVolume *v : o->volumes) {
            if (!v->mmu_segmentation_facets.empty()) {
                for (size_t z = koepfe.size() + 1; z < zustand.size(); ++z)
                    if (v->mmu_segmentation_facets.has_facets(*v, EnforcerBlockerType(z)))
                        throw Fehler(E_PRUEFUNG, "Objekt \"" + o->name + "\" hat Flächen, die mit Filament " + std::to_string(z) +
                                                     " gemalt sind, angegeben sind nur " + std::to_string(koepfe.size()));
                if (!gleich) v->mmu_segmentation_facets.remap_states(*v, zustand);
            }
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

// ---------------------------------------------------------------------------------------------
// Düsenplan (--duesen plan.json) für Drucker mit mehreren Köpfen (Werkzeugwechsler wie Snapmaker U1).
// Aufbau wie der Plan der Bambu-Fassung (schlank/duesen.cpp), soweit er hier Sinn hat:
//   {
//     "duesen":    [ {"platz": 0, "durchmesser": 0.4, "typ": "Standard"}, {"platz": 2, "durchmesser": 0.6} ],
//     "filamente": [0, 2],                 // Platz (= Kopf, T<platz>) je --filament; fehlt: der Reihe nach
//     "schichthoehe": 0.2 | "auto",        // fehlt: Wert des Prozessprofils, muss ins Fenster passen
//     "rollen": {"aussenwand": "fein", "innenwand": "fein", "fuellung": "grob", "stuetzen": "grob",
//                "stuetzen_trennschicht": "fein"}   // "fein"/"grob" oder Filamentnummer (1 = erstes --filament)
//   }
// "platz" zählt ab 0 wie im Bambu-Plan und wie die Werkzeugbefehle T0…; --koepfe zählt ab 1.
// Köpfe, die nicht im Plan stehen, gelten als nicht benutzt und behalten die Werte des --machine-Profils.
// ---------------------------------------------------------------------------------------------
struct PlanDuese {
    int         platz = 0;
    double      durchmesser = 0.;
    std::string typ = "Standard";
};

struct DuesenPlan {
    enum class Schicht { Profil, Auto, Zahl };
    std::vector<PlanDuese>             duesen;
    std::vector<int>                   filament_platz; // leer: der Reihe nach
    Schicht                            schicht = Schicht::Profil;
    double                             schichthoehe = 0.;
    std::map<std::string, std::string> rollen; // Rolle -> "fein" | "grob" | Filamentnummer als Text
    // pp3 "schichthoehe_je_duese": die grobe Düse druckt die dünne Füllung nur jede N-te Schicht mit N-facher Höhe.
    // An = immer, Auto = nur wenn es laut Zeitschätzung schneller ist als die einfache Fassung.
    enum class JeDuese { Aus, An, Auto };
    JeDuese je_duese = JeDuese::Aus;
};

// Was aus Plan, Profilen und Modell bestimmt wurde (für die Prüfung nach dem Slicen und die Ausgabe).
struct KopfWerte {
    bool        geplant = false;
    bool        benutzt = false;
    double      durchmesser = 0.;
    double      min_schicht = 0., max_schicht = 0.; // Fenster dieses Kopfs
    double      max_profil = 0.;                   // max_layer_height des Kopfs (Grenze für zusammengefasste Füllung)
    std::string typ = "Standard";
    std::string maschine;                          // Einzelprofil, aus dem die Werte dieses Kopfs stammen
    std::string filament;                          // Filamentprofil auf diesem Kopf (leer: keins)
};

struct PlanErgebnis {
    std::vector<KopfWerte> koepfe;
    bool                   gemischt = false;
    double                 bezug = 0.;           // Düsendurchmesser des --machine-Profils
    double                 schichthoehe = 0., erste_schicht = 0.;
    double                 fenster_min = 0., fenster_max = 0.;
    double                 turm_breite = 0.;
    std::map<std::string, int> rollen;           // Einstellung -> Filamentplatz (1-basiert)
    int                    fein_platz1 = 0, grob_platz1 = 0; // erstes Filament an der kleinsten/größten Düse (0: gleich groß)
    std::vector<std::string>   hinweise;
};

bool etwa(double a, double b, double tol = 1e-6) { return std::abs(a - b) <= tol; }

std::string mm(double v, int stellen = 2)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f", stellen, v);
    std::string t(buf);
    if (t.find('.') != std::string::npos) {
        while (t.back() == '0') t.pop_back();
        if (t.back() == '.') t.pop_back();
    }
    return t;
}

[[noreturn]] void plan_fehler(const std::string &t) { throw Fehler(E_PARAM, "Düsenplan ungültig: " + t); }
[[noreturn]] void plan_passt_nicht(const std::string &t) { throw Fehler(E_PRUEFUNG, "Düsenplan passt nicht: " + t); }

DuesenPlan lese_duesenplan(const std::string &pfad)
{
    nlohmann::json j;
    try {
        boost::nowide::ifstream ifs(pfad);
        if (!ifs) plan_fehler("Datei nicht lesbar: " + pfad);
        ifs >> j;
    } catch (const nlohmann::json::exception &e) {
        plan_fehler(std::string("kein gültiges JSON (") + e.what() + ")");
    }
    if (!j.is_object()) plan_fehler("Wurzel muss ein JSON-Objekt sein");
    auto nur_bekannte = [](const nlohmann::json &o, std::initializer_list<const char *> bekannt, const std::string &wo) {
        for (auto it = o.begin(); it != o.end(); ++it) {
            bool ok = false;
            for (const char *b : bekannt) ok = ok || it.key() == b;
            if (!ok) plan_fehler("unbekannter Schlüssel \"" + it.key() + "\" " + wo);
        }
    };
    auto hat = [](const nlohmann::json &o, const char *k) { return o.contains(k) && !o[k].is_null(); };
    for (const char *nur_bambu : {"teile", "teile_einzeln", "zuordnung", "feinbereich", "filamentweiche"})
        if (hat(j, nur_bambu)) plan_fehler(std::string("\"") + nur_bambu + "\" gibt es nur in der Bambu-Fassung");
    nur_bekannte(j, {"duesen", "filamente", "schichthoehe", "schichthoehe_je_duese", "rollen", "modus", "teile", "teile_einzeln", "zuordnung", "feinbereich",
                     "filamentweiche"}, "im Plan");

    DuesenPlan plan;
    try {
        if (hat(j, "modus")) {
            if (!j["modus"].is_string()) plan_fehler("\"modus\" muss ein Text sein");
            const std::string m = j["modus"].get<std::string>();
            // Hier gibt es nur eine Art: jedes Filament hat seinen Kopf, die Köpfe dürfen verschieden groß sein.
            if (m != "mehrdurchmesser" && m != "je_filament")
                plan_fehler("\"modus\": \"" + m + "\" gibt es hier nicht (weglassen, \"je_filament\" oder \"mehrdurchmesser\")");
        }
        if (!hat(j, "duesen") || !j["duesen"].is_array() || j["duesen"].empty()) plan_fehler("\"duesen\" fehlt oder ist leer");
        std::set<int> belegt;
        int           naechster = 0;
        for (const auto &e : j["duesen"]) {
            if (!e.is_object()) plan_fehler("jeder Eintrag in \"duesen\" muss ein Objekt sein");
            nur_bekannte(e, {"platz", "durchmesser", "typ", "seite"}, "in \"duesen\"");
            if (hat(e, "seite")) plan_fehler("\"seite\" gibt es nur am Bambu H2C");
            PlanDuese d;
            if (!hat(e, "durchmesser") || !e["durchmesser"].is_number()) plan_fehler("\"durchmesser\" fehlt");
            d.durchmesser = e["durchmesser"].get<double>();
            bool erlaubt = false;
            for (double w : {0.2, 0.4, 0.6, 0.8}) erlaubt = erlaubt || etwa(w, d.durchmesser);
            if (!erlaubt) plan_fehler("Durchmesser " + mm(d.durchmesser) + " mm nicht erlaubt (0.2, 0.4, 0.6, 0.8)");
            if (hat(e, "typ")) {
                if (!e["typ"].is_string()) plan_fehler("\"typ\" muss ein Text sein");
                d.typ = e["typ"].get<std::string>();
                if (d.typ != "Standard" && d.typ != "High Flow") plan_fehler("\"typ\": \"" + d.typ + "\" unbekannt (Standard, High Flow)");
            }
            if (hat(e, "platz")) {
                if (!e["platz"].is_number_integer()) plan_fehler("\"platz\" muss eine ganze Zahl sein");
                const long long w = e["platz"].get<long long>();
                if (w < 0 || w > 99) plan_fehler("\"platz\" außerhalb 0 … 99");
                d.platz = int(w);
            } else {
                while (belegt.count(naechster)) ++naechster;
                d.platz = naechster;
            }
            if (!belegt.insert(d.platz).second) plan_fehler("Platz " + std::to_string(d.platz) + " doppelt");
            plan.duesen.push_back(d);
        }
        std::sort(plan.duesen.begin(), plan.duesen.end(), [](const PlanDuese &a, const PlanDuese &b) { return a.platz < b.platz; });

        if (hat(j, "filamente")) {
            if (!j["filamente"].is_array() || j["filamente"].empty()) plan_fehler("\"filamente\" muss eine nicht leere Liste sein");
            for (const auto &e : j["filamente"]) {
                long long w = -1;
                if (e.is_number_integer())
                    w = e.get<long long>();
                else if (e.is_object() && e.contains("platz") && e["platz"].is_number_integer()) {
                    nur_bekannte(e, {"platz"}, "in \"filamente\"");
                    w = e["platz"].get<long long>();
                } else
                    plan_fehler("Einträge in \"filamente\" sind Platznummern oder {\"platz\": n}");
                if (w < 0 || w > 99 || !belegt.count(int(w)))
                    plan_fehler("Filament " + std::to_string(plan.filament_platz.size() + 1) + ": keine Düse auf Platz " + std::to_string(w));
                plan.filament_platz.push_back(int(w));
            }
        }

        if (hat(j, "schichthoehe")) {
            if (j["schichthoehe"].is_string()) {
                if (j["schichthoehe"].get<std::string>() != "auto") plan_fehler("\"schichthoehe\" ist eine Zahl (mm) oder \"auto\"");
                plan.schicht = DuesenPlan::Schicht::Auto;
            } else if (j["schichthoehe"].is_number()) {
                plan.schicht      = DuesenPlan::Schicht::Zahl;
                plan.schichthoehe = j["schichthoehe"].get<double>();
                if (!(plan.schichthoehe > 0. && plan.schichthoehe <= 1.)) plan_fehler("\"schichthoehe\" in mm (0 < h <= 1)");
            } else
                plan_fehler("\"schichthoehe\" ist eine Zahl (mm) oder \"auto\"");
        }

        if (hat(j, "schichthoehe_je_duese")) {
            const auto &w = j["schichthoehe_je_duese"];
            if (w.is_boolean())
                plan.je_duese = w.get<bool>() ? DuesenPlan::JeDuese::An : DuesenPlan::JeDuese::Aus;
            else if (w.is_string() && w.get<std::string>() == "auto")
                plan.je_duese = DuesenPlan::JeDuese::Auto;
            else
                plan_fehler("\"schichthoehe_je_duese\" ist true, false oder \"auto\"");
        }

        if (hat(j, "rollen")) {
            if (!j["rollen"].is_object()) plan_fehler("\"rollen\" muss ein Objekt sein");
            nur_bekannte(j["rollen"], {"aussenwand", "innenwand", "fuellung", "stuetzen", "stuetzen_trennschicht"}, "in \"rollen\"");
            for (auto it = j["rollen"].begin(); it != j["rollen"].end(); ++it) {
                if (it.value().is_null()) continue;
                if (it.value().is_string()) {
                    const std::string w = it.value().get<std::string>();
                    if (w != "fein" && w != "grob") plan_fehler("Rolle \"" + it.key() + "\": \"fein\", \"grob\" oder eine Filamentnummer");
                    plan.rollen[it.key()] = w;
                } else if (it.value().is_number_integer() && it.value().get<long long>() >= 1 && it.value().get<long long>() <= 64)
                    plan.rollen[it.key()] = std::to_string(it.value().get<long long>());
                else
                    plan_fehler("Rolle \"" + it.key() + "\": \"fein\", \"grob\" oder eine Filamentnummer (ab 1)");
            }
        }
    } catch (const nlohmann::json::exception &e) {
        plan_fehler(std::string("falscher Wertetyp (") + e.what() + ")");
    }
    return plan;
}

std::vector<double> duesen_des_profils(const DynamicPrintConfig &cfg)
{
    const auto *nd = cfg.option<ConfigOptionFloats>("nozzle_diameter");
    return nd ? nd->values : std::vector<double>();
}

// Einzelprofil derselben Maschine (printer_model) mit dem Durchmesser d an allen Köpfen.
Preset finde_einzelprofil(ProfilLader &lader, const Preset &basis, double d)
{
    const std::string modell = basis.config.opt_string("printer_model");
    const size_t      anzahl = duesen_des_profils(basis.config).size();
    std::vector<Preset> treffer;
    for (const auto &[name, datei] : lader.alle(Preset::TYPE_PRINTER)) {
        const nlohmann::json roh = ProfilLader::roh(datei);
        if (roh.value("instantiation", std::string("true")) != "true") continue;
        if (roh.contains("printer_model") && roh["printer_model"].is_string() && roh["printer_model"].get<std::string>() != modell) continue;
        Preset p = lader.lade_preset(Preset::TYPE_PRINTER, datei.string());
        if (p.config.opt_string("printer_model") != modell) continue;
        const std::vector<double> nd = duesen_des_profils(p.config);
        if (nd.size() != anzahl || !std::all_of(nd.begin(), nd.end(), [d](double w) { return etwa(w, d); })) continue;
        treffer.push_back(std::move(p));
    }
    if (treffer.size() > 1) {
        // Mehrere Profile gleicher Größe: das mit printer_variant = Durchmesser gilt.
        std::vector<Preset> genau;
        for (Preset &p : treffer)
            if (p.config.has("printer_variant") && p.config.opt_string("printer_variant") == mm(d, 1)) genau.push_back(p);
        if (genau.size() == 1) treffer = genau;
    }
    if (treffer.empty())
        plan_passt_nicht("für \"" + modell + "\" gibt es kein Druckerprofil mit " + mm(d) + "-mm-Düsen an allen " + std::to_string(anzahl) + " Köpfen");
    if (treffer.size() > 1) {
        std::string liste;
        for (const Preset &p : treffer) liste += (liste.empty() ? "" : ", ") + p.name;
        plan_passt_nicht("mehrere Druckerprofile für \"" + modell + "\" mit " + mm(d) + " mm: " + liste);
    }
    return treffer.front();
}

// Maschinenprofil je Kopf zusammensetzen: Werte des Kopfs k kommen aus dem Einzelprofil seiner Düsengröße.
// Je Kopf sind Listen mit einem Eintrag je Kopf, je Kopf und Variante (printer_extruder_id) oder dem Doppelten
// davon (Paare). Alles andere muss in den beteiligten Profilen gleich sein; sonst Abbruch – außer Namen/Kennungen
// (egal) und der Resonanz-Vermeidung (gilt für die ganze Maschine, bleibt wie im --machine-Profil, mit Hinweis).
void setze_maschine_zusammen(Preset &basis, const std::map<int, Preset> &je_kopf, PlanErgebnis &erg)
{
    static const std::set<std::string> egal = {"printer_variant", "default_print_profile", "printer_settings_id", "setting_id",
                                               "inherits", "name", "renamed_from", "description", "printer_notes",
                                               "bed_custom_model", "bed_custom_texture", "upward_compatible_machine"};
    static const std::set<std::string> ganze_maschine = {"resonance_avoidance", "min_resonance_avoidance_speed", "max_resonance_avoidance_speed"};
    const size_t      koepfe = duesen_des_profils(basis.config).size();
    std::vector<int>  ids;
    if (const auto *o = basis.config.option<ConfigOptionInts>("printer_extruder_id")) ids = o->values;
    std::map<std::string, std::string> abweichend;
    std::set<std::string>              erledigt;
    for (const auto &[platz, quelle] : je_kopf) {
        if (quelle.name == basis.name) continue;
        const bool neu = erledigt.insert(quelle.name).second;
        for (const std::string &key : basis.config.keys()) {
            ConfigOption       *ziel = basis.config.option(key);
            const ConfigOption *src  = quelle.config.option(key);
            if (!src || *ziel == *src || egal.count(key)) continue;
            std::vector<size_t> stellen;
            if (ziel->is_vector()) {
                auto        *zv = static_cast<ConfigOptionVectorBase *>(ziel);
                const auto  *sv = static_cast<const ConfigOptionVectorBase *>(src);
                const size_t n  = zv->size();
                if (sv->size() == n) {
                    if (n == koepfe)
                        stellen.push_back(size_t(platz));
                    else if (!ids.empty() && n == ids.size()) {
                        for (size_t i = 0; i < n; ++i)
                            if (ids[i] == platz + 1) stellen.push_back(i);
                    } else if (!ids.empty() && n == 2 * ids.size()) {
                        for (size_t i = 0; i < ids.size(); ++i)
                            if (ids[i] == platz + 1) {
                                stellen.push_back(2 * i);
                                stellen.push_back(2 * i + 1);
                            }
                    }
                }
                for (size_t i : stellen) zv->set_at(src, i, i);
            }
            if (!stellen.empty()) continue;
            if (ganze_maschine.count(key)) {
                if (neu) abweichend[key] += (abweichend[key].empty() ? "" : ", ") + quelle.name + ": " + quelle.config.opt_serialize(key);
                continue;
            }
            plan_passt_nicht("die Einstellung " + key + " ist nicht je Kopf einstellbar und unterscheidet sich zwischen \"" + basis.name +
                             "\" und \"" + quelle.name + "\"");
        }
    }
    for (const auto &[key, andere] : abweichend)
        erg.hinweise.push_back(key + " gilt für die ganze Maschine; es bleibt der Wert aus --machine (" + basis.config.opt_serialize(key) +
                               "), abweichend in " + andere);
}

bool filament_passt(const Preset &f, const std::string &maschine)
{
    const auto *cp = f.config.option<ConfigOptionStrings>("compatible_printers");
    return !cp || cp->values.empty() || std::find(cp->values.begin(), cp->values.end(), maschine) != cp->values.end();
}

// Filamentprofil passend zur Düse des Kopfs: das angegebene, wenn es das Einzelprofil der Düsengröße in
// compatible_printers nennt; sonst das Profil derselben Sorte (gleiche filament_id) für diese Größe. Gibt es
// keins oder mehrere: Abbruch.
Preset filament_fuer_kopf(ProfilLader &lader, const Preset &f, const std::string &maschine, double d, int nummer, PlanErgebnis &erg)
{
    if (filament_passt(f, maschine)) return f;
    std::vector<Preset> treffer;
    if (!f.filament_id.empty())
        for (const auto &[name, datei] : lader.alle(Preset::TYPE_FILAMENT)) {
            const nlohmann::json roh = ProfilLader::roh(datei);
            if (roh.value("instantiation", std::string("true")) != "true" || !roh.contains("compatible_printers")) continue;
            bool nennt = false;
            for (const auto &e : roh["compatible_printers"]) nennt = nennt || (e.is_string() && e.get<std::string>() == maschine);
            if (!nennt) continue;
            Preset p = lader.lade_preset(Preset::TYPE_FILAMENT, datei.string());
            if (p.filament_id == f.filament_id) treffer.push_back(std::move(p));
        }
    const std::string wo = "Filament " + std::to_string(nummer) + " (\"" + f.name + "\") an der " + mm(d) + "-mm-Düse: ";
    if (treffer.empty())
        plan_passt_nicht(wo + "das Profil ist nicht für \"" + maschine + "\" freigegeben, und es gibt kein Profil derselben Sorte (filament_id " +
                         (f.filament_id.empty() ? "fehlt" : f.filament_id) + ") für diese Düse");
    if (treffer.size() > 1) {
        std::string liste;
        for (const Preset &p : treffer) liste += (liste.empty() ? "" : ", ") + p.name;
        plan_passt_nicht(wo + "mehrere Profile derselben Sorte für diese Düse: " + liste);
    }
    erg.hinweise.push_back(wo + "nehme das Profil derselben Sorte \"" + treffer.front().name + "\"");
    return treffer.front();
}

// Breiten des Prozessprofils in Prozent des Düsendurchmessers (Bezug: Düse des --machine-Profils), damit jede
// Düse ihre eigene Breite druckt. So macht es auch das fertige Profil „0.4+0.6“ von OrcaSlicer.
void breiten_in_prozent(DynamicPrintConfig &prozess, double bezug, PlanErgebnis &erg)
{
    std::string t;
    for (const std::string &key : prozess.keys()) {
        if (!boost::algorithm::ends_with(key, "line_width")) continue;
        auto *o = dynamic_cast<ConfigOptionFloatOrPercent *>(prozess.option(key));
        if (!o || o->percent || o->value <= 0.) continue;
        const double p = std::round(o->value / bezug * 100. * 1000.) / 1000.;
        t += (t.empty() ? "" : ", ") + key + " " + mm(o->value, 3) + " mm -> " + mm(p, 3) + " %";
        o->value   = p;
        o->percent = true;
    }
    if (!t.empty()) erg.hinweise.push_back("Breiten in Prozent der Düse (Bezug " + mm(bezug) + " mm): " + t);
}

// Rollen aus dem Plan auf Filamentplätze legen. "fein" = erstes --filament an der kleinsten Düse, "grob" = erstes an
// der größten; eine Zahl ist die Nummer des --filament.
void setze_rollen(DynamicPrintConfig &cfg, const DuesenPlan &plan, const std::vector<int> &platz_je_filament, PlanErgebnis &erg)
{
    static const std::map<std::string, const char *> schluessel = {{"aussenwand", "outer_wall_filament_id"},
                                                                    {"innenwand", "inner_wall_filament_id"},
                                                                    {"fuellung", "sparse_infill_filament_id"},
                                                                    {"stuetzen", "support_filament"},
                                                                    {"stuetzen_trennschicht", "support_interface_filament"}};
    int fein = -1, grob = -1;
    for (size_t i = 0; i < platz_je_filament.size(); ++i) {
        const double d = erg.koepfe[size_t(platz_je_filament[i])].durchmesser;
        if (fein < 0 || d < erg.koepfe[size_t(platz_je_filament[size_t(fein)])].durchmesser - 1e-6) fein = int(i);
        if (grob < 0 || d > erg.koepfe[size_t(platz_je_filament[size_t(grob)])].durchmesser + 1e-6) grob = int(i);
    }
    if (fein != grob && fein >= 0) {
        erg.fein_platz1 = platz_je_filament[size_t(fein)] + 1;
        erg.grob_platz1 = platz_je_filament[size_t(grob)] + 1;
    }
    for (const auto &[rolle, wert] : plan.rollen) {
        int filament = 0; // 0-basiert, Reihenfolge der --filament
        if (wert == "fein" || wert == "grob") {
            if (fein == grob)
                plan_passt_nicht("Rolle \"" + rolle + "\": \"" + wert + "\" braucht Filamente an verschieden großen Düsen");
            filament = wert == "fein" ? fein : grob;
        } else {
            filament = std::stoi(wert) - 1;
            if (filament < 0 || size_t(filament) >= platz_je_filament.size())
                plan_passt_nicht("Rolle \"" + rolle + "\": Filament " + wert + " gibt es nicht (" + std::to_string(platz_je_filament.size()) + " angegeben)");
        }
        const int platz1 = platz_je_filament[size_t(filament)] + 1;
        cfg.set_key_value(schluessel.at(rolle), new ConfigOptionInt(platz1));
        erg.rollen[schluessel.at(rolle)] = platz1;
    }
}

// Fenster der Schichthöhe eines Kopfs: 0,2 bis 0,7 x Düse, dazu min_/max_layer_height des Einzelprofils.
void fenster_je_kopf(const DynamicPrintConfig &cfg, PlanErgebnis &erg)
{
    const auto *mn = cfg.option<ConfigOptionFloats>("min_layer_height");
    const auto *mx = cfg.option<ConfigOptionFloats>("max_layer_height");
    for (size_t k = 0; k < erg.koepfe.size(); ++k) {
        KopfWerte   &kw = erg.koepfe[k];
        const double lo = mn && !mn->values.empty() ? mn->get_at(k) : 0.;
        const double hi = mx && !mx->values.empty() ? mx->get_at(k) : 0.;
        kw.max_profil   = hi > 0. ? hi : 0.75 * kw.durchmesser;
        kw.min_schicht  = std::max(0.2 * kw.durchmesser, lo);
        kw.max_schicht  = std::min(0.7 * kw.durchmesser, kw.max_profil);
    }
}

// Schichthöhe im gemeinsamen Fenster aller benutzten Köpfe. Setzt layer_height und initial_layer_print_height in cfg.
void waehle_schichthoehe(DynamicPrintConfig &cfg, const DuesenPlan &plan, PlanErgebnis &erg)
{
    double      lo = 0., hi = 1e9;
    std::string liste;
    for (size_t k = 0; k < erg.koepfe.size(); ++k) {
        const KopfWerte &kw = erg.koepfe[k];
        if (!kw.benutzt) continue;
        lo = std::max(lo, kw.min_schicht);
        hi = std::min(hi, kw.max_schicht);
        liste += (liste.empty() ? "" : "; ") + std::string("Kopf ") + std::to_string(k) + " (" + mm(kw.durchmesser) + " mm): " +
                 mm(kw.min_schicht, 3) + "–" + mm(kw.max_schicht, 3);
    }
    // auf 0,01 mm nach innen gerundet
    const double lo_r = std::ceil(lo * 100. - 1e-6) / 100., hi_r = std::floor(hi * 100. + 1e-6) / 100.;
    if (lo_r > hi_r + 1e-9)
        plan_passt_nicht("es gibt keine Schichthöhe, die alle benutzten Düsen drucken können (" + liste +
                         " mm). Düsen wählen, deren Fenster sich überlappen (0,2 bis 0,7 x Durchmesser)");
    erg.fenster_min = lo_r;
    erg.fenster_max = hi_r;
    auto im_fenster = [&](double h) { return h >= lo_r - 1e-6 && h <= hi_r + 1e-6; };
    auto naechste   = [&](double h) { return std::min(hi_r, std::max(lo_r, std::round(h * 100.) / 100.)); };
    const std::string fenster = mm(lo_r) + "–" + mm(hi_r) + " mm (" + liste + ")";

    double h = cfg.opt_float("layer_height");
    if (plan.schicht == DuesenPlan::Schicht::Zahl) h = plan.schichthoehe;
    if (!im_fenster(h)) {
        if (plan.schicht != DuesenPlan::Schicht::Auto)
            plan_passt_nicht("Schichthöhe " + mm(h, 3) + " mm liegt nicht im gemeinsamen Fenster " + fenster + ". Vorschlag: \"schichthoehe\": " +
                             mm(naechste(h)) + " oder \"auto\"");
        erg.hinweise.push_back("Schichthöhe " + mm(h, 3) + " mm liegt nicht im Fenster " + fenster + "; auto wählt " + mm(naechste(h)) + " mm");
        h = naechste(h);
    }
    double h1 = cfg.opt_float("initial_layer_print_height");
    if (!im_fenster(h1)) {
        if (plan.schicht != DuesenPlan::Schicht::Auto)
            plan_passt_nicht("erste Schicht (initial_layer_print_height) " + mm(h1, 3) + " mm liegt nicht im gemeinsamen Fenster " + fenster +
                             ". Vorschlag: " + mm(naechste(h1)) + " in der --process-Datei oder \"schichthoehe\": \"auto\"");
        erg.hinweise.push_back("erste Schicht " + mm(h1, 3) + " mm liegt nicht im Fenster " + fenster + "; auto wählt " + mm(naechste(h1)) + " mm");
        h1 = naechste(h1);
    }
    cfg.set_key_value("layer_height", new ConfigOptionFloat(h));
    cfg.set_key_value("initial_layer_print_height", new ConfigOptionFloat(h1));
    erg.schichthoehe  = h;
    erg.erste_schicht = h1;
}

// Linienbreite des Reinigungsturms bei verschieden großen benutzten Düsen: mindestens die größte Düse (eine Düse
// kann nicht schmaler drucken als sie ist), höchstens das Doppelte der kleinsten; in diesem Bereich möglichst
// Orcas 1,25 x größte Düse. Gibt es den Bereich nicht (z. B. 0,2 mit 0,6): Abbruch.
double turm_linienbreite(const PlanErgebnis &erg)
{
    double dmin = 1e9, dmax = 0.;
    for (const KopfWerte &kw : erg.koepfe)
        if (kw.benutzt) {
            dmin = std::min(dmin, kw.durchmesser);
            dmax = std::max(dmax, kw.durchmesser);
        }
    if (dmax <= 0. || etwa(dmin, dmax)) return 0.;
    if (dmax > 2. * dmin + 1e-6)
        plan_passt_nicht("Reinigungsturm: keine Linienbreite, die die " + mm(dmin) + "- und die " + mm(dmax) +
                         "-mm-Düse beide drucken können (nötig: mindestens die größte Düse, höchstens das Doppelte der kleinsten). "
                         "Turm abschalten (enable_prime_tower 0 in der --process-Datei) oder andere Düsen wählen");
    return std::min(2. * dmin, std::max(dmax, 1.25 * dmax));
}

// Nach dem Slicen: druckt jeder Kopf, was der Plan sagt?
//  - benutzte Filamentplätze gehören zu geplanten Köpfen mit Filament,
//  - Schichthöhe je Kopf im Fenster des Kopfs (zusammengefasste Füllung: bis max_layer_height),
//  - häufigste Breite je Kopf und Rolle = Einstellwert für die Düse dieses Kopfs (± 12 %),
//  - unbenutzte Köpfe: kein Heizbefehl über 0 °C, nach dem Startcode nicht angesprochen (G-Code-Text).
// Abweichung = Exit 6, die Zieldatei wird vorher gelöscht.
void pruefe_plan_ergebnis(const GCodeProcessorResult &result, const DynamicPrintConfig &cfg, const PlanErgebnis &erg,
                          const std::string &gcode_pfad, std::vector<std::string> &bericht)
{
    std::vector<std::string> fehler;
    const size_t             n = erg.koepfe.size();
    struct Summe {
        std::map<int, double> breite; // Breite in 0,01 mm -> Länge E
        double                gesamt = 0.;
    };
    std::map<std::pair<int, int>, Summe> breiten; // (Kopf, Rolle)
    std::vector<double> h_min(n, 1e9), h_max(n, 0.);
    std::vector<double> menge(n, 0.);
    std::set<int>       fremde;
    for (const auto &m : result.moves) {
        if (m.type != EMoveType::Extrude || m.delta_extruder <= 0.f) continue;
        const int k = int(m.extruder_id);
        if (k < 0 || size_t(k) >= n || !erg.koepfe[size_t(k)].geplant || erg.koepfe[size_t(k)].filament.empty()) {
            fremde.insert(k);
            continue;
        }
        menge[size_t(k)] += m.delta_extruder;
        const ExtrusionRole r = m.extrusion_role;
        if (r == erBridgeInfill || r == erInternalBridgeInfill || r == erOverhangPerimeter || r == erIroning || r == erCustom || r == erNone || r == erMixed) continue;
        if (m.height > 0.f) {
            const bool stuetze = r == erSupportMaterial || r == erSupportMaterialInterface || r == erSupportTransition;
            if (!stuetze) h_min[size_t(k)] = std::min<double>(h_min[size_t(k)], m.height);
            h_max[size_t(k)] = std::max<double>(h_max[size_t(k)], m.height);
        }
        if (m.layer_id > 0 && m.width > 0.f &&
            (r == erPerimeter || r == erExternalPerimeter || r == erInternalInfill || r == erSolidInfill || r == erTopSolidInfill ||
             r == erSupportMaterial || r == erWipeTower)) {
            Summe &s = breiten[{k, int(r)}];
            s.breite[int(std::lround(m.width * 100.f))] += m.delta_extruder;
            s.gesamt += m.delta_extruder;
        }
    }
    for (int k : fremde) fehler.push_back("Kopf " + std::to_string(k) + " druckt, steht aber nicht mit Filament im Plan");
    auto soll_breite = [&](ExtrusionRole r, double d) -> double {
        if (r == erWipeTower) return erg.turm_breite > 0. ? erg.turm_breite : 0.;
        const char *key = r == erPerimeter ? "inner_wall_line_width" : r == erExternalPerimeter ? "outer_wall_line_width" :
                          r == erInternalInfill ? "sparse_infill_line_width" : r == erSolidInfill ? "internal_solid_infill_line_width" :
                          r == erTopSolidInfill ? "top_surface_line_width" : "support_line_width";
        double w = cfg.get_abs_value(key, d);
        if (w <= 0.) w = cfg.get_abs_value("line_width", d);
        return w;
    };
    for (size_t k = 0; k < n; ++k) {
        const KopfWerte &kw = erg.koepfe[k];
        if (menge[k] <= 0.) continue;
        std::string zeile = "Kopf " + std::to_string(k) + " (" + mm(kw.durchmesser) + " mm): Höhe " + mm(h_min[k] < 1e8 ? h_min[k] : h_max[k], 3) +
                            "–" + mm(h_max[k], 3) + " mm";
        if (h_max[k] > kw.max_profil + 0.005)
            fehler.push_back("Kopf " + std::to_string(k) + " (" + mm(kw.durchmesser) + " mm) druckt " + mm(h_max[k], 3) +
                             " mm hohe Schichten, erlaubt sind höchstens " + mm(kw.max_profil, 3));
        if (h_min[k] < 1e8 && h_min[k] < kw.min_schicht - 0.005)
            fehler.push_back("Kopf " + std::to_string(k) + " (" + mm(kw.durchmesser) + " mm) druckt " + mm(h_min[k], 3) +
                             " mm hohe Schichten, nötig sind mindestens " + mm(kw.min_schicht, 3));
        for (const auto &[kr, s] : breiten) {
            if (kr.first != int(k) || s.gesamt < 0.05 * menge[k]) continue;
            const ExtrusionRole r = ExtrusionRole(kr.second);
            int    haeufig = 0;
            double laenge  = 0.;
            for (const auto &[b, l] : s.breite)
                if (l > laenge) haeufig = b, laenge = l;
            const double ist = haeufig / 100., soll = soll_breite(r, kw.durchmesser);
            zeile += ", " + ExtrusionEntity::role_to_string(r) + " " + mm(ist) + (soll > 0. ? " (Soll " + mm(soll, 3) + ")" : "");
            if (soll > 0. && std::abs(ist - soll) > std::max(0.12 * soll, 0.03))
                fehler.push_back("Kopf " + std::to_string(k) + " (" + mm(kw.durchmesser) + " mm) druckt " + ExtrusionEntity::role_to_string(r) +
                                 " überwiegend " + mm(ist) + " mm breit, eingestellt sind " + mm(soll, 3) + " mm");
        }
        bericht.push_back(zeile);
    }

    // G-Code-Text: unbenutzte Köpfe
    std::set<int> unbenutzt;
    for (size_t k = 0; k < n; ++k)
        if (menge[k] <= 0.) unbenutzt.insert(int(k));
    if (!unbenutzt.empty()) {
        boost::nowide::ifstream ifs(gcode_pfad);
        std::string             zeile;
        bool                    nach_start = false;
        size_t                  nr = 0;
        auto zahl_nach = [](const std::string &z, const std::string &marke, double &wert) -> bool {
            size_t p = 0;
            while ((p = z.find(marke, p)) != std::string::npos) {
                const bool wortanfang = p == 0 || z[p - 1] == ' ' || z[p - 1] == '\t';
                p += marke.size();
                if (!wortanfang || p >= z.size() || !(std::isdigit(static_cast<unsigned char>(z[p])) || z[p] == '-' || z[p] == '.')) continue;
                try {
                    wert = std::stod(z.substr(p));
                    return true;
                } catch (...) {}
            }
            return false;
        };
        std::map<std::string, size_t> gemeldet;
        while (std::getline(ifs, zeile)) {
            ++nr;
            // Ende des Startcodes: OrcaSlicer schreibt die Marke MACHINE_START_GCODE_END nur für wenige Bambu-Drucker
            // (GCode.cpp, enable_pre_heating). Sonst gilt der erste Schichtwechsel.
            if (!nach_start && (zeile.find("MACHINE_START_GCODE_END") != std::string::npos || zeile.compare(0, 13, ";LAYER_CHANGE") == 0 ||
                                zeile.compare(0, 14, "; CHANGE_LAYER") == 0))
                nach_start = true;
            const size_t semi = zeile.find(';');
            std::string  z    = semi == std::string::npos ? zeile : zeile.substr(0, semi);
            boost::algorithm::trim(z);
            if (z.empty()) continue;
            double t = -1., s = 0.;
            const bool heizbefehl = boost::algorithm::starts_with(z, "M104") || boost::algorithm::starts_with(z, "M109");
            int        kopf       = -1;
            if (z[0] == 'T' && z.size() > 1 && std::isdigit(static_cast<unsigned char>(z[1]))) {
                try { kopf = std::stoi(z.substr(1)); } catch (...) {}
            } else if (zahl_nach(z, "T", t))
                kopf = int(t);
            else if (zahl_nach(z, "EXTRUDER=", t) || zahl_nach(z, "INDEX=", t))
                kopf = int(t);
            if (kopf < 0 || !unbenutzt.count(kopf)) continue;
            std::string grund;
            const bool hat_s = heizbefehl && zahl_nach(z, "S", s);
            if (hat_s && s > 0.)
                grund = "wird geheizt";
            else if (hat_s)
                continue; // ausschalten ist kein Ansprechen
            else if (nach_start)
                grund = "wird nach dem Startcode angesprochen";
            if (grund.empty()) continue;
            const std::string text = "unbenutzter Kopf " + std::to_string(kopf) + " " + grund;
            if (gemeldet[text]++ == 0) fehler.push_back(text + " (Zeile " + std::to_string(nr) + ": " + z + ")");
        }
        std::string t;
        for (int k : unbenutzt) t += (t.empty() ? "" : ", ") + std::to_string(k);
        bericht.push_back("unbenutzte Köpfe: " + t + (fehler.empty() ? " – kein Heizbefehl über 0, nach dem Startcode nicht angesprochen" : ""));
    }
    if (!fehler.empty()) {
        std::string t;
        for (const std::string &f : fehler) t += (t.empty() ? "" : "; ") + f;
        throw Fehler(E_PRUEFUNG, "Ergebnis passt nicht zum Düsenplan: " + t);
    }
}

// Eine Zeile für printpi auf stdout: was gilt.
std::string plan_als_json(const PlanErgebnis &erg, const DynamicPrintConfig &cfg)
{
    nlohmann::json j;
    j["gemischt"]      = erg.gemischt;
    j["schichthoehe"]  = erg.schichthoehe;
    j["erste_schicht"] = erg.erste_schicht;
    j["fenster"]       = {erg.fenster_min, erg.fenster_max};
    j["koepfe"]        = nlohmann::json::array();
    for (size_t k = 0; k < erg.koepfe.size(); ++k) {
        const KopfWerte &kw = erg.koepfe[k];
        if (!kw.geplant) continue;
        j["koepfe"].push_back({{"platz", k}, {"durchmesser", kw.durchmesser}, {"typ", kw.typ}, {"benutzt", kw.benutzt},
                               {"maschine", kw.maschine}, {"filament", kw.filament}, {"min", kw.min_schicht}, {"max", kw.max_schicht}});
    }
    j["rollen"] = erg.rollen;
    if (erg.turm_breite > 0.) {
        const double v = cfg.opt_float("prime_volume");
        j["turm"] = {{"linienbreite", erg.turm_breite}, {"anfahrmenge_mm3", v},
                     {"anfahrlaenge_mm", std::round(v / (erg.turm_breite * erg.schichthoehe) * 10.) / 10.}};
    }
    j["hinweise"] = erg.hinweise;
    return j.dump();
}

int lauf(int argc, char **argv)
{
    std::string              profil_dir, resources, maschine, prozess, ziel, eingabe, koepfe_text, duesen_pfad;
    std::vector<std::string> filamente;
    int                      log_stufe = 1, threads = 0, arenen = 0;
    bool                     zeige_speicher = false, mit_freigabe = true;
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
        else if (a == "--threads") threads = std::stoi(wert("--threads"));
        else if (a == "--arenen") arenen = std::stoi(wert("--arenen"));
        else if (a == "--speicher") zeige_speicher = true;
        else if (a == "--ohne-freigabe") mit_freigabe = false;
        else if (a == "--projekt-aus-3mf") projekt_aus_3mf = true;
        else if (a == "--koepfe") koepfe_text = wert("--koepfe");
        else if (a == "--duesen") duesen_pfad = wert("--duesen");
        else if (!a.empty() && a[0] == '-') throw Fehler(E_PARAM, "Unbekannte Option: " + a);
        else if (eingabe.empty()) eingabe = a;
        else throw Fehler(E_PARAM, "Version 1 nimmt nur eine Modelldatei: " + a);
    }
    if (!duesen_pfad.empty() && !koepfe_text.empty())
        throw Fehler(E_PARAM, "--duesen und --koepfe zusammen geht nicht (der Plan nennt den Platz je Filament in \"filamente\")");
    std::optional<DuesenPlan> plan;
    if (!duesen_pfad.empty()) plan = lese_duesenplan(duesen_pfad);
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

#if defined(__GLIBC__)
    // Zahl der Speicherbereiche (Arenen) der C-Bibliothek. Ohne Grenze legt glibc je Rechenfaden bis zu 8 x Kerne
    // Arenen an; freigegebener Speicher bleibt dann in fremden Arenen liegen. Ändert nichts am Ergebnis.
    // Vorgabe: wie das System (gemessen: eine Grenze von 1 oder 2 senkt die Spitze beim großen Modell nur um 0–4 %).
    if (arenen > 0) mallopt(M_ARENA_MAX, arenen);
#endif
    // Zahl der Rechenfäden (0 = alle Kerne, wie OrcaSlicer). Über die Kern-Zuordnung des Prozesses: TBB richtet sich
    // danach (libslic3r/Thread.cpp). Eine Grenze über tbb::global_control hängt, weil libslic3r beim Start auf so
    // viele Fäden wartet, wie die Arena meldet (lokal geprüft: --threads 1 bis 3 liefen nie los).
#if defined(__linux__)
    if (threads > 0) {
        cpu_set_t alle, wenige;
        CPU_ZERO(&wenige);
        if (sched_getaffinity(0, sizeof(alle), &alle) == 0) {
            int n = 0;
            for (int c = 0; c < CPU_SETSIZE && n < threads; ++c)
                if (CPU_ISSET(c, &alle)) {
                    CPU_SET(c, &wenige);
                    ++n;
                }
            if (n > 0 && sched_setaffinity(0, sizeof(wenige), &wenige) != 0)
                boost::nowide::cerr << "Hinweis: --threads nicht anwendbar (Kern-Zuordnung abgelehnt)" << std::endl;
        }
    }
#else
    if (threads > 0) boost::nowide::cerr << "Hinweis: --threads wirkt nur unter Linux" << std::endl;
#endif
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
    // Düsenplan: Köpfe und Düsen aus dem Plan, Maschinenprofil je Kopf zusammensetzen, Filamentprofil je Kopf.
    PlanErgebnis     erg;
    std::vector<int> platz_je_filament; // 0-basiert, nur mit Plan
    if (plan) {
        if (extruder == 1) plan_passt_nicht("der Drucker \"" + drucker.name + "\" hat nur einen Druckkopf");
        const std::vector<double> nd = duesen_des_profils(drucker.config);
        if (!std::all_of(nd.begin(), nd.end(), [&nd](double w) { return etwa(w, nd.front()); }))
            throw Fehler(E_PARAM, "--duesen braucht als --machine ein Profil mit gleicher Düse an allen Köpfen (z. B. die 0,4-Variante); "
                                  "die Düse je Kopf nennt der Plan");
        erg.bezug = nd.front();
        for (const PlanDuese &d : plan->duesen)
            if (size_t(d.platz) >= extruder)
                plan_passt_nicht("Platz " + std::to_string(d.platz) + " gibt es nicht (der Drucker hat die Plätze 0 … " + std::to_string(extruder - 1) + ")");
        if (plan->filament_platz.empty()) {
            if (filament_p.size() > plan->duesen.size())
                plan_passt_nicht(std::to_string(filament_p.size()) + " Filamente, aber nur " + std::to_string(plan->duesen.size()) + " Düsen im Plan");
            for (size_t i = 0; i < filament_p.size(); ++i) platz_je_filament.push_back(plan->duesen[i].platz);
        } else {
            if (plan->filament_platz.size() != filament_p.size())
                plan_passt_nicht("\"filamente\" hat " + std::to_string(plan->filament_platz.size()) + " Einträge für " +
                                 std::to_string(filament_p.size()) + " --filament");
            platz_je_filament = plan->filament_platz;
        }
        {
            std::set<int> belegt;
            for (int p : platz_je_filament)
                if (!belegt.insert(p).second)
                    plan_passt_nicht("zwei Filamente auf Platz " + std::to_string(p) + " – hier druckt jeder Kopf genau ein Filament");
        }
        for (int p : platz_je_filament) koepfe.push_back(p + 1);
        erg.koepfe.resize(extruder);
        for (size_t k = 0; k < extruder; ++k) {
            erg.koepfe[k].durchmesser = nd[k];
            erg.koepfe[k].maschine    = drucker.name;
        }
        std::map<int, Preset>         je_kopf;
        std::map<std::string, Preset> einzel;
        bool                          typ_gesetzt = false;
        for (const PlanDuese &d : plan->duesen) {
            KopfWerte &kw  = erg.koepfe[size_t(d.platz)];
            kw.geplant     = true;
            kw.durchmesser = d.durchmesser;
            kw.typ         = d.typ;
            typ_gesetzt    = typ_gesetzt || d.typ != "Standard";
            if (!etwa(d.durchmesser, erg.bezug)) {
                erg.gemischt = true;
                auto f = einzel.find(mm(d.durchmesser));
                if (f == einzel.end()) f = einzel.emplace(mm(d.durchmesser), finde_einzelprofil(lader, drucker, d.durchmesser)).first;
                je_kopf.emplace(d.platz, f->second);
                kw.maschine = f->second.name;
            }
        }
        const std::string basis_name = drucker.name;
        setze_maschine_zusammen(drucker, je_kopf, erg);
        // Düsentyp je Kopf (Standard / High Flow): muss in extruder_variant_list des Kopfs stehen. Nur wenn der Plan
        // etwas anderes als Standard nennt, wird der Projektwert gesetzt – Standard-Pläne bleiben unverändert.
        if (typ_gesetzt) {
            const auto *liste = drucker.config.option<ConfigOptionStrings>("extruder_variant_list");
            auto &nvt = bundle.project_config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values;
            nvt.assign(extruder, int(nvtStandard));
            for (const PlanDuese &d : plan->duesen) {
                const std::string kennt = liste ? liste->get_at(size_t(d.platz)) : std::string();
                if (kennt.find(d.typ) == std::string::npos)
                    plan_passt_nicht("Platz " + std::to_string(d.platz) + ": Düsentyp \"" + d.typ + "\" kennt das Druckerprofil nicht (" +
                                     (kennt.empty() ? std::string("keine Varianten") : kennt) + ")");
                if (d.typ == "High Flow") nvt[size_t(d.platz)] = int(nvtHighFlow);
            }
        }
        // Prozessprofil muss zum --machine-Profil gehören; bei verschiedenen Düsen die Breiten in Prozent.
        if (const auto *cp = prozess_p.config.option<ConfigOptionStrings>("compatible_printers");
            cp && !cp->values.empty() && std::find(cp->values.begin(), cp->values.end(), basis_name) == cp->values.end())
            plan_passt_nicht("das Prozessprofil \"" + prozess_p.name + "\" ist nicht für \"" + basis_name + "\" freigegeben");
        if (erg.gemischt) breiten_in_prozent(prozess_p.config, erg.bezug, erg);
        for (size_t i = 0; i < filament_p.size(); ++i) {
            KopfWerte &kw = erg.koepfe[size_t(platz_je_filament[i])];
            filament_p[i] = filament_fuer_kopf(lader, filament_p[i], kw.maschine, kw.durchmesser, int(i) + 1, erg);
            kw.filament   = filament_p[i].name;
        }
    }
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
    if (plan) {
        fenster_je_kopf(cfg, erg);
        setze_rollen(cfg, *plan, platz_je_filament, erg);
        if (plan->je_duese != DuesenPlan::JeDuese::Aus && erg.grob_platz1 == 0) {
            if (plan->je_duese == DuesenPlan::JeDuese::An)
                plan_passt_nicht("\"schichthoehe_je_duese\" braucht Filamente an verschieden großen Düsen");
            erg.hinweise.push_back("\"schichthoehe_je_duese\": alle Filamente an gleich großen Düsen, einfache Fassung");
            plan->je_duese = DuesenPlan::JeDuese::Aus;
        }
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
    if (plan) {
        // Welche Köpfe drucken wirklich? libslic3r fragen (Teile, gemalte Flächen, Stützen, Rollen).
        {
            Print probe;
            probe.apply(model, cfg);
            for (unsigned int e : probe.extruders()) {
                if (e >= erg.koepfe.size() || !erg.koepfe[e].geplant || erg.koepfe[e].filament.empty())
                    plan_passt_nicht("das Modell braucht Filamentplatz " + std::to_string(e) + ", dort steht kein Filament im Plan");
                erg.koepfe[e].benutzt = true;
            }
            // Mit Bändern druckt die grobe Düse die Füllung: ihr Fenster zählt mit.
            if (plan->je_duese != DuesenPlan::JeDuese::Aus) erg.koepfe[size_t(erg.grob_platz1 - 1)].benutzt = true;
        }
        waehle_schichthoehe(cfg, *plan, erg);
        for (const ModelObject *o : model.objects)
            if (const ConfigOption *lh = o->config.option("layer_height");
                lh && (lh->getFloat() < erg.fenster_min - 1e-6 || lh->getFloat() > erg.fenster_max + 1e-6))
                plan_passt_nicht("Objekt \"" + o->name + "\" hat eine eigene Schichthöhe " + mm(lh->getFloat(), 3) + " mm außerhalb des Fensters " +
                                 mm(erg.fenster_min) + "–" + mm(erg.fenster_max) + " mm");
        size_t benutzt = 0;
        for (const KopfWerte &kw : erg.koepfe) benutzt += kw.benutzt ? 1 : 0;
        if (benutzt > 1 && cfg.opt_bool("enable_prime_tower")) erg.turm_breite = turm_linienbreite(erg);
        // Schalter aus orca/patches/0001: nur mit Plan.
        printpi_fuellung_je_kopf  = true;
        printpi_turm_linienbreite = float(erg.turm_breite);
        for (const std::string &h : erg.hinweise) boost::nowide::cerr << "Hinweis (Düsenplan): " << h << std::endl;
    }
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

    // Slicen. Ein Durchgang = prüfen, slicen, G-Code schreiben. Ohne „schichthoehe_je_duese“ genau einer.
    auto melde_speicher = [zeige_speicher](const char *wo) {
        if (!zeige_speicher) return;
        double jetzt, spitze;
        speicher_mb(jetzt, spitze);
        boost::nowide::cerr << "Speicher " << wo << ": " << int(jetzt) << " MB, Spitze " << int(spitze) << " MB" << std::endl;
    };
    std::string gcode_pfad = als_3mf ? (fs::temp_directory_path() / fs::unique_path("printpi-%%%%%%%%.gcode")).string() : ziel;
    std::unique_ptr<Print>                print_p;
    std::unique_ptr<GCodeProcessorResult> result_p;
    auto durchgang = [&](DynamicPrintConfig &c, bool baender) {
        result_p.reset();
        print_p.reset();
        gib_speicher_zurueck();
        printpi_fuellreste_fein = baender;
        print_p  = std::make_unique<Print>();
        result_p = std::make_unique<GCodeProcessorResult>();
        Print &print = *print_p;
        print.set_plate_origin(Vec3d(0, 0, 0));
        print.apply(model, c);
        // Wie im Orca-CLI vor der Prüfung setzen: die Prüfung hängt davon ab.
        std::string modell_name = c.opt_string("printer_model");
        print.is_BBL_printer() = modell_name.compare(0, 9, "Bambu Lab") == 0;
        std::vector<StringObjectException> warnungen;
        StringObjectException              fehler = print.validate(&warnungen);
        for (const auto &w : warnungen)
            if (!w.string.empty()) boost::nowide::cerr << "Warnung: " << w.string << std::endl;
        if (!fehler.string.empty()) throw Fehler(E_PRUEFUNG, "Prüfung fehlgeschlagen: " + fehler.string);
        if (print.empty()) throw Fehler(E_BETT, "Nichts zu slicen (kein Objekt im Druckraum)");

        Model::setExtruderParams(c, int(filament_p.size()));
        Model::setPrintSpeedTable(c, print.config());
        print.set_status_callback([zeige_speicher](const PrintBase::SlicingStatus &s) {
            if (s.percent < 0 || s.text.empty()) return;
            boost::nowide::cerr << s.percent << "% " << s.text;
            if (zeige_speicher) {
                double jetzt, spitze;
                speicher_mb(jetzt, spitze);
                boost::nowide::cerr << " [Speicher " << int(jetzt) << " MB, Spitze " << int(spitze) << " MB]";
            }
            boost::nowide::cerr << std::endl;
        });
        melde_speicher("vor dem Slicen");
        try {
            print.process();
            melde_speicher("nach dem Slicen");
            if (mit_freigabe) gib_speicher_zurueck();
            melde_speicher("nach Freigabe");
            pruefe_turm(print, model, c, turm_gesetzt);
            // Zuordnung Filament -> Extruder, wie libslic3r sie beim Slicen festgelegt hat, in cfg übernehmen (wie das
            // Original-CLI in die Platte), damit filament_maps in slice_info.config dazu passt.
            if (!print.get_filament_maps().empty()) c.option<ConfigOptionInts>("filament_map", true)->values = print.get_filament_maps();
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
                            baue_szene(model, c, gszene);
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
            gcode_pfad = print.export_gcode(gcode_pfad, result_p.get(), bilder);
            melde_speicher("nach dem G-Code");
            if (plan) {
                std::vector<std::string> bericht;
                try {
                    pruefe_plan_ergebnis(*result_p, c, erg, gcode_pfad, bericht);
                } catch (const Fehler &) {
                    for (const std::string &z : bericht) boost::nowide::cerr << "Düsenplan-Prüfung: " << z << std::endl;
                    boost::system::error_code ec;
                    fs::remove(gcode_pfad, ec);
                    throw;
                }
                for (const std::string &z : bericht) boost::nowide::cerr << "Düsenplan-Prüfung: " << z << std::endl;
            }
        } catch (const Fehler &) {
            throw;
        } catch (const std::exception &e) {
            boost::system::error_code ec;
            fs::remove(gcode_pfad, ec);
            throw Fehler(E_SLICEN, std::string("Slicen fehlgeschlagen: ") + e.what());
        }
    };
    auto druckzeit = [&]() { return double(result_p->print_statistics.modes[static_cast<size_t>(PrintEstimatedStatistics::ETimeMode::Normal)].time); };

    std::string je_duese_json;
    if (plan && plan->je_duese != DuesenPlan::JeDuese::Aus) {
        // pp3: eigene Schichthöhe der groben Düse für die Füllung (Bänder über mehrere Schichten, Patch 0001/0002).
        // Bänder-Fassung: dünne Füllung an das Filament der gröbsten Düse, infill_combination an.
        DynamicPrintConfig cfg_b = cfg;
        cfg_b.set_key_value("infill_combination", new ConfigOptionBool(true));
        if (!erg.rollen.count("sparse_infill_filament_id")) cfg_b.set_key_value("sparse_infill_filament_id", new ConfigOptionInt(erg.grob_platz1));
        const KopfWerte &grob   = erg.koepfe[size_t(erg.grob_platz1 - 1)];
        const int        n_band = std::max(1, int(std::floor(std::min(grob.max_profil, grob.durchmesser) / erg.schichthoehe + 1e-6)));
        nlohmann::json j = {{"modus", plan->je_duese == DuesenPlan::JeDuese::Auto ? "auto" : "an"},
                            {"schichten_je_band", n_band},
                            {"bandhoehe", n_band * erg.schichthoehe},
                            {"grobe_duese", grob.durchmesser}};
        std::string grund;
        bool        nimm_baender = true;
        if (n_band < 2) {
            nimm_baender = false;
            grund = "bei Schichthöhe " + mm(erg.schichthoehe, 3) + " mm passt kein Band aus zwei Schichten unter die Grenze der " +
                    mm(grob.durchmesser) + "-mm-Düse (" + mm(grob.max_profil, 3) + " mm)";
            if (plan->je_duese == DuesenPlan::JeDuese::An) plan_passt_nicht("\"schichthoehe_je_duese\": " + grund);
        } else if (plan->je_duese == DuesenPlan::JeDuese::Auto) {
            DynamicPrintConfig cfg_e = cfg;
            durchgang(cfg_e, false);
            const double zeit_e = druckzeit();
            const int    wechsel_e = print_p->print_statistics().total_toolchanges;
            j["zeit_einfach"]    = int(zeit_e);
            j["wechsel_einfach"] = wechsel_e;
            double zeit_b = -1.;
            try {
                durchgang(cfg_b, true);
                zeit_b               = druckzeit();
                j["zeit_baender"]    = int(zeit_b);
                j["wechsel_baender"] = print_p->print_statistics().total_toolchanges;
            } catch (const Fehler &f) {
                grund = std::string("die Fassung mit Bändern ließ sich nicht slicen (") + f.what() + ")";
            }
            if (zeit_b < 0. || zeit_b >= zeit_e) {
                nimm_baender = false;
                if (grund.empty())
                    grund = "lohnt sich zeitlich nicht: mit Bändern " + std::to_string(int(zeit_b)) + " s, einfach " + std::to_string(int(zeit_e)) + " s";
            } else
                grund = "mit Bändern " + std::to_string(int(zeit_b)) + " s statt " + std::to_string(int(zeit_e)) + " s";
        }
        if (nimm_baender) {
            if (plan->je_duese == DuesenPlan::JeDuese::An) {
                durchgang(cfg_b, true);
                j["zeit_baender"]    = int(druckzeit());
                j["wechsel_baender"] = print_p->print_statistics().total_toolchanges;
            }
            cfg = cfg_b;
        } else {
            durchgang(cfg, false);
            j["zeit_einfach"]    = int(druckzeit());
            j["wechsel_einfach"] = print_p->print_statistics().total_toolchanges;
        }
        j["gewaehlt"] = nimm_baender ? "baender" : "einfach";
        j["grund"]    = grund;
        je_duese_json = j.dump();
        boost::nowide::cerr << "Schichthöhe je Düse: " << (nimm_baender ? "Füllung in Bändern an der groben Düse" : "einfache Fassung (gleiche Schichthöhe)")
                            << (grund.empty() ? "" : " – " + grund) << std::endl;
    } else
        durchgang(cfg, false);
    Print                &print  = *print_p;
    GCodeProcessorResult &result = *result_p;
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
    if (plan) std::printf("Duesenplan: %s\n", plan_als_json(erg, cfg).c_str());
    if (!je_duese_json.empty()) std::printf("Schichthoehe je Duese: %s\n", je_duese_json.c_str());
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
