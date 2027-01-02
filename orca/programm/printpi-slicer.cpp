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
//   - --ereignisse DATEI (pp4): Pausen, Filamentwechsel ab einer Schicht und eigener G-Code je Schicht, Dateiaufbau
//     und Exitcodes wie bei der Bambu-Fassung (docs/PP7.md, PP8.md). Anders als dort gelten ohne --ereignisse die
//     Ereignisse, die eine 3MF für Platte 1 mitbringt (OrcaSlicer wendet sie an; hier werden sie zusätzlich auf den
//     Kopf umgestellt und nach dem Slicen belegt). Siehe Abschnitt „Ereignisse“ unten und docs/ORCA_PP4.md.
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
#include "libslic3r/Layer.hpp"
#include "libslic3r/CustomGCode.hpp"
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
#include "libslic3r/printpi.hpp" // aus orca/patches (Schalter für Füllung und Turm je Kopf, Zwischenpunkte)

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
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <sys/resource.h>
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

// Arbeitsspeicher des Prozesses aus /proc/self/status (MB): jetzt (VmRSS) und bisherige Spitze (VmHWM). macOS: Mach und getrusage.
void speicher_mb(double &jetzt, double &spitze)
{
    jetzt = spitze = 0.;
#if defined(__APPLE__)
    mach_task_basic_info   info;
    mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &n) == KERN_SUCCESS)
        jetzt = double(info.resident_size) / 1048576.;
    rusage r;
    if (getrusage(RUSAGE_SELF, &r) == 0) spitze = double(r.ru_maxrss) / 1048576.; // macOS: Byte
    return;
#endif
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

// Obere Schätzung, wie viele Bewegungen der G-Code-Prozessor beim Schreiben festhält (ein Eintrag je G1-Zeile:
// Druck, Leerfahrt, Rückzug, Wischen): aus den Punkten und der Zahl der fertigen Druckbahnen, je Kopie des Objekts.
// Dient nur dazu, die Bewegungsliste vorab zu belegen (Patch 0003, printpi_bewegungen_vorab). Zu groß geschätzt
// kostet nur Adressraum, zu klein geschätzt lässt die Liste wachsen wie ohne Schätzung.
void zaehle_bahnen(const ExtrusionEntity *e, size_t &punkte, size_t &bahnen)
{
    if (e == nullptr) return;
    if (const auto *sammlung = dynamic_cast<const ExtrusionEntityCollection *>(e)) {
        for (const ExtrusionEntity *kind : sammlung->entities) zaehle_bahnen(kind, punkte, bahnen);
        return;
    }
    punkte += e->as_polyline().points.size();
    ++bahnen;
}

size_t schaetze_bewegungen(const Print &print)
{
    size_t punkte = 0, bahnen = 0;
    for (const PrintObject *o : print.objects()) {
        size_t p = 0, b = 0;
        for (const Layer *l : o->layers())
            for (const LayerRegion *r : l->regions()) {
                zaehle_bahnen(&r->perimeters, p, b);
                zaehle_bahnen(&r->fills, p, b);
            }
        for (const SupportLayer *l : o->support_layers()) zaehle_bahnen(&l->support_fills, p, b);
        const size_t kopien = std::max<size_t>(1, o->instances().size());
        punkte += p * kopien;
        bahnen += b * kopien;
    }
    zaehle_bahnen(&print.skirt(), punkte, bahnen);
    // Reinigungsturm: Text der Wechsel ist fertig; grob eine Bewegung je 20 Zeichen.
    size_t turm = 0;
    for (const auto &schicht : print.wipe_tower_data().tool_changes)
        for (const auto &w : schicht) turm += w.gcode.size() / 20;
    return 2 * punkte + 16 * bahnen + turm + 200000;
}

// Exitcodes
enum Exit { OK = 0, E_PARAM = 2, E_PROFIL = 3, E_MODELL = 4, E_BETT = 5, E_PRUEFUNG = 6, E_SLICEN = 7, E_EXPORT = 8, E_DUESENPLAN_FEHLT = 9 };

struct Fehler : std::runtime_error {
    int code;
    Fehler(int c, const std::string &m) : std::runtime_error(m), code(c) {}
};

// ---------------------------------------------------------------------------------------------
// Bericht (--bericht DATEI, pp5): was aus Profilen, Projektwerten und Modell übernommen („angewandt“), umgerechnet
// oder verworfen wurde. Aufbau wie in der Bambu-Fassung (docs/PP7.md, docs/PP8.md auf claude/pp7, claude/pp8),
// soweit er passt; Abweichungen in docs/ORCA_PP5.md. Geschrieben über eine Zwischendatei, auch bei Abbruch.
// ---------------------------------------------------------------------------------------------
const char *const ANGEWANDT       = "angewandt";
const char *const UMGERECHNET     = "umgerechnet";
const char *const VERWORFEN       = "verworfen";
const char *const NICHT_VORHANDEN = "nicht_vorhanden";
std::string       g_bericht_datei;
nlohmann::json    g_bericht = nlohmann::json::object();

void bericht_warnung(const std::string &roh)
{
    std::string t = roh; // Meldungen von libslic3r enden teils mit Zeilenumbruch
    while (!t.empty() && (t.back() == '\n' || t.back() == ' ')) t.pop_back();
    for (const auto &w : g_bericht["warnungen"])
        if (w.is_string() && w.get<std::string>() == t) return;
    g_bericht["warnungen"].push_back(t);
}

// Fester Grund am Ende einer Meldung („… (grund)“, nur Kleinbuchstaben und _), sonst leer.
std::string grund_aus(const std::string &m)
{
    if (m.size() < 3 || m.back() != ')') return {};
    const size_t a = m.rfind('(');
    if (a == std::string::npos) return {};
    const std::string g = m.substr(a + 1, m.size() - a - 2);
    if (g.empty() || !std::all_of(g.begin(), g.end(), [](char c) { return (c >= 'a' && c <= 'z') || c == '_'; })) return {};
    return g;
}

bool schreibe_bericht(int exit_code, const std::string &fehler) noexcept
{
    if (g_bericht_datei.empty()) return true;
    try {
        nlohmann::json j = g_bericht;
        j["exit"]        = exit_code;
        if (exit_code != 0) {
            j["fehler"] = fehler;
            if (const std::string g = grund_aus(fehler); !g.empty()) j["fehler_grund"] = g;
        }
        const std::string teil = g_bericht_datei + ".teil";
        {
            boost::nowide::ofstream o(teil);
            // Ungültiges UTF-8 (z. B. aus Objektnamen) ersetzen statt abbrechen, wie in der Bambu-Fassung.
            o << j.dump(1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
            o.close();
            if (!o) return false;
        }
        boost::system::error_code ec;
        fs::rename(teil, g_bericht_datei, ec);
        return !ec;
    } catch (...) {
        return false;
    }
}

// Merktexte der Fähigkeiten, fest im Programm (printpi sucht sie im Programmtext oder in --version/--help).
// pp5: printpi-orca-bericht-v1 = --bericht (JSON: angewandt/umgerechnet/verworfen) und --projekt-aus-3mf rechnet Farben
// und Spülmengen der 3MF auf Filamente und Köpfe um; printpi-orca-hersteller-v1 = --version nennt in der Zeile
// „Hersteller:“ die Herstellerordner, deren Profile neben dem Programm liegen (resources/profiles).
const char *const FAEHIGKEITEN[] = {"printpi-orca-v1", "printpi-projektwerte-v1", "printpi-koepfe-v1", "printpi-gcode-vorschau-v1",
                                    "printpi-orca-duesen-v1", "printpi-orca-je-duese-v1",
                                    "printpi-orca-ereignisse-v1", "printpi-orca-bemalung-v1",
                                    "printpi-orca-bericht-v1", "printpi-orca-hersteller-v1"};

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

// Herstellerordner mit Druckerprofilen in resources/profiles neben dem Programm (Aufbau des Pakets); leer, wenn keine.
std::string hersteller_text()
{
    std::vector<std::string> namen;
    try {
        boost::system::error_code ec;
#if defined(__APPLE__)
        uint32_t groesse = 0;
        _NSGetExecutablePath(nullptr, &groesse);
        std::string pfad(groesse, '\0');
        fs::path    exe;
        if (_NSGetExecutablePath(&pfad[0], &groesse) == 0) exe = fs::canonical(pfad.c_str(), ec);
#else
        const fs::path            exe = fs::read_symlink("/proc/self/exe", ec);
#endif
        const fs::path            dir = (ec ? fs::path() : exe.parent_path()) / "resources" / "profiles";
        if (fs::is_directory(dir))
            for (fs::directory_iterator it(dir), end; it != end; ++it)
                if (fs::is_directory(it->path() / "machine")) namen.push_back(it->path().filename().string());
    } catch (...) {}
    std::sort(namen.begin(), namen.end());
    std::string t;
    for (const std::string &n : namen) t += (t.empty() ? "" : " ") + n;
    return t;
}

void version()
{
    std::cout << "printpi-slicer " << PRINTPI_VERSION << " (Variante orca, libslic3r aus OrcaSlicer " << SoftFever_VERSION << ")\n"
              << "Faehigkeiten: " << faehigkeiten_text() << "\n"
              << "Hersteller: " << hersteller_text() << "\n";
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
        "  --ereignisse DATEI  Ereignisse je Schicht als JSON wie bei der Bambu-Fassung:\n"
        "                      {\"mode\": \"MultiAsSingle\", \"gcodes\": [{\"type\": \"PausePrint\", \"print_z\": 5.0}, …]};\n"
        "                      type: PausePrint, ToolChange (\"extruder\" = Nummer des --filament ab 1), Custom (\"extra\" =\n"
        "                      G-Code-Text), Template, ColorChange. Ersetzt die Ereignisse aus der 3MF, leere Liste = keine.\n"
        "                      Ohne --ereignisse gelten die Ereignisse der 3MF (Platte 1). Mit --koepfe/--duesen landet ein\n"
        "                      Filamentwechsel auf dem Kopf des Filaments. Nach dem Slicen wird jedes Ereignis belegt\n"
        "                      (richtige Schicht, genau einmal, richtiger Kopf), sonst Exit 6 mit festem Grund und keine\n"
        "                      Zieldatei. Ausgabe zusätzlich \"Ereignisse: {…}\"\n"
        "  --bericht DATEI     JSON-Bericht schreiben, auch bei Abbruch: was aus Profilen, Projektwerten und Modell\n"
        "                      übernommen (angewandt), umgerechnet oder verworfen wurde, mit Grund; Aufbau wie in der\n"
        "                      Bambu-Fassung (docs/ORCA_PP5.md). Ein alter Bericht wird zu Beginn gelöscht\n"
        "  --ohne-vorschau     keine Vorschaubilder (weder im G-Code noch in der .gcode.3mf)\n"
        "  --projekt-aus-3mf   Projektwerte aus Metadata/project_settings.config der 3MF übernehmen (Spülmengen-Faktor\n"
        "                      flush_multiplier[_fast], prime_volume_mode, Turm-Position wipe_tower_x/y, Drehung,\n"
        "                      Spülmengen flush_volumes_matrix, filament_colour); Werte aus der --process-Datei gehen vor.\n"
        "                      Farben und Spülmengen der 3MF gelten in der Reihenfolge ihrer Filamente: genommen werden\n"
        "                      die ersten n und auf die Köpfe umgestellt; Turm-Position der Platte 1\n"
        "  --threads N         Zahl der Rechenfäden (Vorgabe 0 = alle Kerne); weniger Fäden = weniger Speicher, mehr Zeit\n"
        "  --speicher          Arbeitsspeicher je Arbeitsschritt auf stderr melden (Messung)\n"
        "  --arenen N          Speicherbereiche der C-Bibliothek begrenzen (Vorgabe: wie das System), nur zur Messung\n"
        "  --ohne-freigabe     nach dem Slicen keinen freien Speicher ans System zurückgeben, nur zur Messung\n"
        "  --bewegungen-voll   Bewegungsliste des G-Code-Prozessors führen wie OrcaSlicer (mit Zwischenpunkten für die\n"
        "                      Geschwindigkeitsanzeige, ohne Vorab-Belegung): braucht beim G-Code-Schreiben deutlich mehr\n"
        "                      Speicher; G-Code und Zeiten sind gleich. Nur zur Messung\n"
        "  --log N             Protokollstufe 0..5 (Standard 1 = nur Fehler)\n"
        "  --version           Version und Fähigkeiten (Merktexte)\n"
        "  --help              diese Hilfe\n"
        "\n"
        "Ausgabe (stdout): Fertig, Geschaetzte Druckzeit, Filament, Rechenzeit; mit Turm zusätzlich\n"
        "  \"Turm: x0 x1 y0 y1\" (Grundfläche mit Rand, mm). Gesetzte Turm-Position auf einem Teil oder neben dem\n"
        "  Bett = Exit 6\n"
        "\n"
        "Exitcodes: 0 ok, 2 Parameter ungültig (auch --ereignisse nicht lesbar), 3 Profil, 4 Modell, 5 Bett/Platz,\n"
        "6 Prüfung (auch: Ereignis passt nicht oder steht nicht richtig im Ergebnis), 7 Slicen, 8 Export\n"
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
        if (!falsch.empty()) {
            boost::nowide::cerr << "Hinweis: ungültige Schlüssel entfernt (" << p.name << "): " << falsch << std::endl;
            std::vector<std::string> teile;
            boost::algorithm::split(teile, falsch, boost::algorithm::is_any_of(", "), boost::algorithm::token_compress_on);
            for (const std::string &k : teile)
                if (!k.empty()) m_entfernt[t].insert(k);
        }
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

    // Beim Laden entfernte unbekannte Schlüssel je Profilart (für den Bericht).
    const std::map<Preset::Type, std::set<std::string>> &entfernt() const { return m_entfernt; }
    // Bekannte Schlüssel mit ungültigem Wert in einer Datei der Vererbungskette (für den Bericht).
    const nlohmann::json &ungueltig() const { return m_ungueltig; }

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

        // Schlüssel der angegebenen Datei selbst (nicht der Eltern), die weder als Einstellung noch als Kennung
        // (name, inherits, from …) gelesen wurden: libslic3r lässt unbekannte oder veraltete Schlüssel still fallen.
        // Für den Bericht (profil_schluessel_entfernt).
        // Dazu bei jeder Datei der Kette: bekannte Schlüssel mit ungültigem Wert (z. B. "35%" in einem reinen
        // Zahlenfeld). libslic3r übernimmt sie nicht; es bleibt der Wert des Elternprofils – wie beim Laden der
        // Systemprofile in OrcaSlicer selbst (PresetBundle::load_vendor_configs_from_json, parse_subfile).
        {
            const nlohmann::json j = roh(datei);
            for (auto it = j.begin(); it != j.end(); ++it) {
                if (src.has(it.key()) || kv.count(it.key()) || it.key() == BBL_JSON_KEY_INCLUDES) continue;
                // Alter Name, den libslic3r auf einen neuen umschreibt (handle_legacy): übernommen, nicht entfernt.
                t_config_option_key neu = it.key();
                std::string         w   = it->is_string() ? it->get<std::string>() : it->dump();
                PrintConfigDef::handle_legacy(neu, w);
                if (!neu.empty() && neu != it.key() && src.has(neu)) continue;
                if (print_config_def.has(it.key()))
                    m_ungueltig.push_back({{"profil", kv.count(BBL_JSON_KEY_NAME) ? kv[BBL_JSON_KEY_NAME] : datei.stem().string()},
                                           {"art", unterordner(t)},
                                           {"schluessel", it.key()},
                                           {"wert", w},
                                           {"stand", VERWORFEN},
                                           {"grund", "ungueltiger_wert"}});
                else if (tiefe == 0)
                    m_entfernt[t].insert(it.key());
            }
        }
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
    std::map<Preset::Type, std::set<std::string>>          m_entfernt;
    nlohmann::json                                         m_ungueltig = nlohmann::json::array();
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
    // Eine gesetzte Turm-Position wird geprüft, wenn ein Turm entstehen kann (mehrere Filamente). Nur
    // wipe_tower_x/y selbst: Herstellerprofile nennen oft wipe_tower_rotation_angle (Prusa, Creality, Anycubic …);
    // bis pp4 löste das schon bei einfarbigen Drucken die Prüfung der Vorgabe-Position 15/220 aus (Exit 2 auf kleinen
    // Betten, Probe pp5).
    if (cfg.opt_bool("enable_prime_tower") && plaetze > 1 && (werte.has("wipe_tower_x") || werte.has("wipe_tower_y"))) {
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

// Projektwert aus der 3MF auf diesen Lauf umrechnen (pp5). n = Zahl der --filament, platz1 = Filamentplatz (Kopf, ab 1)
// je --filament, plaetze = Zahl der Filamentplätze (mit --koepfe bis zum höchsten Kopf), extruder = Zahl der Köpfe.
// Die 3MF zählt Farben und Spülmengen in der Reihenfolge ihrer Filamente; hier gelten die ersten n, umgestellt auf die
// Plätze (unbelegte Plätze wie das erste Filament, das dort als Platzhalter liegt). Der Wert für den Lauf kommt nach
// ziel; der Eintrag für den Bericht ist der Rückgabewert. Bisher (pp4) endete eine abweichende Anzahl mit Exit 2.
nlohmann::json rechne_projektwert_um(const std::string &k, const DynamicPrintConfig &datei, DynamicPrintConfig &ziel, size_t n,
                                     const std::vector<int> &platz1, size_t plaetze, size_t extruder)
{
    nlohmann::json e = {{"schluessel", k}, {"quelle", "3mf"}, {"wert", datei.opt_serialize(k)}, {"stand", ANGEWANDT}};
    bool umgestellt = plaetze != n;
    for (size_t f = 0; f < platz1.size(); ++f) umgestellt = umgestellt || platz1[f] != int(f) + 1;
    auto filament_von_platz = [&platz1](size_t s) -> size_t {
        for (size_t f = 0; f < platz1.size(); ++f)
            if (size_t(platz1[f]) == s + 1) return f;
        return 0; // Platzhalter: erstes Filament
    };
    auto verwerfen = [&e](const char *grund) {
        e["stand"] = VERWORFEN;
        e["grund"] = grund;
        return e;
    };
    const auto *zahlen = dynamic_cast<const ConfigOptionFloats *>(datei.option(k));
    if (k == "filament_colour") {
        const auto *t = dynamic_cast<const ConfigOptionStrings *>(datei.option(k));
        if (!t) return verwerfen("passt_nicht");
        const auto &v = t->values;
        if (v.size() < n) return verwerfen("zu_wenige_werte");
        std::vector<std::string> neu(plaetze);
        for (size_t s = 0; s < plaetze; ++s) neu[s] = v[filament_von_platz(s)];
        ziel.set_key_value(k, new ConfigOptionStrings(neu));
        if (v.size() != n || umgestellt) {
            e["stand"] = UMGERECHNET;
            e["grund"] = umgestellt ? "filament_auf_kopf" : "auf_filamente_gekuerzt";
        }
    } else if (k == "flush_volumes_matrix") {
        if (!zahlen) return verwerfen("passt_nicht");
        const auto  &v  = zahlen->values;
        const auto  *nd = datei.option<ConfigOptionFloats>("nozzle_diameter");
        const size_t e3 = nd && !nd->values.empty() ? nd->values.size() : 1;
        if (e3 != extruder) return verwerfen("andere_duesenzahl");
        if (v.empty() || v.size() % e3 != 0) return verwerfen("passt_nicht");
        const size_t mm = v.size() / e3, m = size_t(std::lround(std::sqrt(double(mm))));
        if (m * m != mm) return verwerfen("passt_nicht");
        if (m < n) return verwerfen("zu_wenige_werte");
        std::vector<double> neu(plaetze * plaetze * extruder, 0.);
        for (size_t d = 0; d < extruder; ++d)
            for (size_t i = 0; i < plaetze; ++i)
                for (size_t j = 0; j < plaetze; ++j)
                    if (i != j) neu[d * plaetze * plaetze + i * plaetze + j] = v[d * m * m + filament_von_platz(i) * m + filament_von_platz(j)];
        ziel.set_key_value(k, new ConfigOptionFloats(neu));
        if (m != plaetze || umgestellt) {
            e["stand"] = UMGERECHNET;
            e["grund"] = umgestellt ? "filament_auf_kopf" : "auf_filamente_gekuerzt";
        }
    } else if (k == "flush_multiplier" || k == "flush_multiplier_fast") {
        if (!zahlen || zahlen->values.empty()) return verwerfen("passt_nicht");
        std::vector<double> v = zahlen->values;
        if (v.size() != extruder) {
            v.resize(extruder, v.back());
            e["stand"] = UMGERECHNET;
            e["grund"] = "auf_duesenzahl";
        }
        ziel.set_key_value(k, new ConfigOptionFloats(v));
    } else if (k == "wipe_tower_x" || k == "wipe_tower_y") {
        if (!zahlen || zahlen->values.empty()) return verwerfen("passt_nicht");
        const auto &v = zahlen->values;
        ziel.set_key_value(k, new ConfigOptionFloats({v.front()}));
        if (v.size() > 1) {
            e["stand"] = UMGERECHNET;
            e["grund"] = "nur_platte_1";
        }
    } else {
        ziel.set_key_value(k, datei.option(k)->clone());
    }
    return e;
}

// ---------------------------------------------------------------------------------------------
// Modell laden und aufs Bett stellen
// ---------------------------------------------------------------------------------------------
// Was eine 3MF außer dem Modell mitbringt (für den Bericht): alle Projekt-Einstellungen, Einstellungen von Platte 1,
// Zahl der Platten und der eingebetteten Profile, beim Lesen ersetzte oder unbekannte Werte.
struct DateiInfo {
    bool                     ist_3mf = false;
    size_t                   platten = 0, eingebettete_profile = 0;
    DynamicPrintConfig       projekt;
    DynamicPrintConfig       platte1;
    nlohmann::json           ersetzt   = nlohmann::json::array();
    std::vector<std::string> unbekannt;
};

Model lade_modell(const std::string &pfad, bool &hat_platten, DynamicPrintConfig *projekt_3mf = nullptr, DateiInfo *info = nullptr)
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
            if (info) {
                info->ist_3mf              = true;
                info->platten              = platten.size();
                info->eingebettete_profile = projekt_presets.size();
                info->projekt              = datei_cfg;
                if (!platten.empty() && platten.front()) info->platte1 = platten.front()->config;
                for (const ConfigSubstitution &e : ctx.substitutions)
                    if (e.opt_def)
                        info->ersetzt.push_back({{"schluessel", e.opt_def->opt_key},
                                                 {"wert", e.old_value},
                                                 {"wert_ziel", e.new_value ? nlohmann::json(e.new_value->serialize()) : nlohmann::json()},
                                                 {"stand", UMGERECHNET},
                                                 {"grund", "beim_lesen_ersetzt"}});
                info->unbekannt = ctx.unrecogized_keys;
            }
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
    // Wie das Orca-CLI (OrcaSlicer.cpp 6005–6008): an Druckern mit bewegtem Bett (printer_structure i3) dreht das
    // Anordnen jedes Teil längs zur Y-Achse (update_selected_items_axis_align), auch ein einzelnes. Bis pp4 wurde ein
    // einzelnes Teil nur mittig gestellt; ein längliches Teil lag dann quer (Probe pp5: Stützen-Fall an Ender, Neptune …).
    bool laengs_y = false;
    if (const auto *ps = cfg.option<ConfigOptionEnum<PrinterStructure>>("printer_structure")) laengs_y = ps->value == PrinterStructure::psI3;
    if (!laengs_y && model.objects.size() == 1 && model.objects.front()->instances.size() == 1) {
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
        params.align_to_y_axis  = laengs_y;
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
// Aufbau wie in schlank/duesen.cpp (ergaenze_projekt_je_filament); die Vorgabefarbe folgt seit pp5 dem Orca-CLI.
void ergaenze_projekt_je_filament(DynamicPrintConfig &cfg, size_t n)
{
    if (n == 0) return;
    // Fehlende Farben wie das Orca-CLI mit Weiß auffüllen (OrcaSlicer.cpp 3880: „padding it“ mit "#FFFFFF"). Bis pp4
    // stand hier eine eigene Palette (#000000, #C12E1F, …); die Spülmengen wichen dann vom amtlichen Programm ab
    // (Probe pp5: zweifarbig erst mit den Farben der Referenz identisch).
    auto &farbe = cfg.option<ConfigOptionStrings>("filament_colour", true)->values;
    auto &art   = cfg.option<ConfigOptionStrings>("filament_colour_type", true)->values;
    for (size_t i = farbe.size(); i < n; ++i) farbe.push_back("#FFFFFF");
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

// Einstellungen, die eine Filamentnummer tragen (0 = „wie Objekt/Teil“). OrcaSlicer gibt einer ausdrücklich gesetzten
// Nummer Vorrang vor dem Filament des Teils (PrintObject.cpp, apply_to_print_region_config). Mit --koepfe/--duesen
// müssen sie darum wie "extruder" vom Filament (Reihenfolge der --filament) auf den Filamentplatz = Kopf umgestellt
// werden, gleich ob sie am Objekt, am Teil, an einem Höhenbereich oder im Prozessprofil stehen.
const char *const FILAMENT_SCHLUESSEL[] = {"outer_wall_filament_id",     "inner_wall_filament_id",  "sparse_infill_filament_id",
                                           "internal_solid_filament_id", "top_surface_filament_id", "bottom_surface_filament_id",
                                           "support_filament",           "support_interface_filament", "wipe_tower_filament"};

// Eine Einstellungsgruppe umstellen. Rückgabe: Text der geänderten Schlüssel (leer: nichts geändert).
template <class Gruppe> std::string stelle_schluessel_um(Gruppe &gruppe, const std::vector<int> &koepfe, const std::string &wo)
{
    std::string t;
    for (const char *key : FILAMENT_SCHLUESSEL) {
        const ConfigOption *o = gruppe.option(key);
        if (!o || o->getInt() <= 0) continue;
        const int alt = o->getInt();
        if (size_t(alt) > koepfe.size())
            throw Fehler(E_PRUEFUNG, wo + ": " + key + " nutzt Filament " + std::to_string(alt) + ", angegeben sind nur " + std::to_string(koepfe.size()));
        const int ziel = koepfe[size_t(alt) - 1];
        if (ziel == alt) continue;
        gruppe.set_key_value(key, new ConfigOptionInt(ziel));
        t += (t.empty() ? "" : ", ") + std::string(key) + " " + std::to_string(alt) + "->" + std::to_string(ziel);
    }
    return t;
}

// --koepfe/--duesen: Teile des Modells vom Filament (Reihenfolge wie --filament) auf den Filamentplatz = Kopf
// umstellen. koepfe[i] = Kopf für Filament i+1. Umgestellt werden: "extruder" am Objekt (fehlt er: Filament 1), am
// Teil und an Höhenbereichen, die Filament-Schlüssel je Rolle (FILAMENT_SCHLUESSEL) und gemalte Mehrfarb-Flächen.
// Ein Teil oder Modifier ohne eigenes Filament bleibt ohne: er erbt weiter vom Objekt bzw. vom Teil, das er
// überdeckt (pp2 schrieb ihm das Filament des Objekts fest ein – falsch, wenn das überdeckte Teil ein anderes hat).
// Gemalte Stützen und Nähte tragen keine Filamentnummer und bleiben, wie sie sind.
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
    std::string hinweis;
    for (ModelObject *o : model.objects) {
        const std::string wo = "Objekt \"" + o->name + "\"";
        for (ModelVolume *v : o->volumes) {
            if (!v->mmu_segmentation_facets.empty()) {
                for (size_t z = koepfe.size() + 1; z < zustand.size(); ++z)
                    if (v->mmu_segmentation_facets.has_facets(*v, EnforcerBlockerType(z)))
                        throw Fehler(E_PRUEFUNG, "Objekt \"" + o->name + "\" hat Flächen, die mit Filament " + std::to_string(z) +
                                                     " gemalt sind, angegeben sind nur " + std::to_string(koepfe.size()));
                if (!gleich) v->mmu_segmentation_facets.remap_states(*v, zustand);
            }
            if (const ConfigOption *ve = v->config.option("extruder"); ve && ve->getInt() > 0)
                v->config.set_key_value("extruder", new ConfigOptionInt(neu(ve->getInt(), wo)));
            const std::string t = stelle_schluessel_um(v->config, koepfe, wo + ", Teil \"" + v->name + "\"");
            if (!t.empty()) hinweis += (hinweis.empty() ? "" : "; ") + wo + ", Teil \"" + v->name + "\": " + t;
        }
        const ConfigOption *oe = o->config.option("extruder");
        o->config.set_key_value("extruder", new ConfigOptionInt(neu(oe ? oe->getInt() : 1, wo)));
        const std::string t = stelle_schluessel_um(o->config, koepfe, wo);
        if (!t.empty()) hinweis += (hinweis.empty() ? "" : "; ") + wo + ": " + t;
        for (auto &bereich : o->layer_config_ranges) {
            if (const ConfigOption *e = bereich.second.option("extruder"); e && e->getInt() > 0)
                bereich.second.set_key_value("extruder", new ConfigOptionInt(neu(e->getInt(), "Höhenbereich in \"" + o->name + "\"")));
            const std::string tb = stelle_schluessel_um(bereich.second, koepfe, "Höhenbereich in \"" + o->name + "\"");
            if (!tb.empty()) hinweis += std::string(hinweis.empty() ? "" : "; ") + "Höhenbereich in \"" + o->name + "\": " + tb;
        }
    }
    if (!hinweis.empty()) boost::nowide::cerr << "Köpfe (Filament->Kopf) je Rolle am Modell: " << hinweis << std::endl;
}

// Was am Modell gemalt ist (nach der Umstellung auf Köpfe): Mehrfarb-Flächen je Filamentplatz, Stützen (erzwingen /
// sperren), Naht (erzwingen / sperren), Fuzzy Skin. Nur für Ausgabe und Prüfung; ändert nichts.
struct Bemalung {
    std::set<int> farbe_plaetze; // 1-basiert
    size_t        farbe_teile = 0, stuetzen_an = 0, stuetzen_aus = 0, naht_an = 0, naht_aus = 0, fuzzy = 0;
    bool          leer() const { return farbe_teile + stuetzen_an + stuetzen_aus + naht_an + naht_aus + fuzzy == 0; }
};

Bemalung lese_bemalung(const Model &model, size_t plaetze, bool mehrere_koepfe)
{
    Bemalung b;
    EnforcerBlockerStateMap zustand;
    for (const ModelObject *o : model.objects)
        for (const ModelVolume *v : o->volumes) {
            if (!v->mmu_segmentation_facets.empty()) {
                bool etwas = false;
                for (size_t z = 1; z < zustand.size(); ++z)
                    if (v->mmu_segmentation_facets.has_facets(*v, EnforcerBlockerType(z))) {
                        etwas = true;
                        // Ohne dieses Filament druckte libslic3r die Fläche still mit einem anderen.
                        if (z > plaetze && mehrere_koepfe)
                            throw Fehler(E_PRUEFUNG, "Objekt \"" + o->name + "\" hat Flächen, die mit Filament " + std::to_string(z) +
                                                         " gemalt sind, angegeben sind nur " + std::to_string(plaetze));
                        if (z > plaetze)
                            boost::nowide::cerr << "Hinweis: Objekt \"" << o->name << "\" hat Flächen, die mit Filament " << z
                                                << " gemalt sind; angegeben ist/sind " << plaetze << ", die Farbe entfällt" << std::endl;
                        else
                            b.farbe_plaetze.insert(int(z));
                    }
                if (etwas) ++b.farbe_teile;
            }
            if (v->supported_facets.has_facets(*v, EnforcerBlockerType::ENFORCER)) ++b.stuetzen_an;
            if (v->supported_facets.has_facets(*v, EnforcerBlockerType::BLOCKER)) ++b.stuetzen_aus;
            if (v->seam_facets.has_facets(*v, EnforcerBlockerType::ENFORCER)) ++b.naht_an;
            if (v->seam_facets.has_facets(*v, EnforcerBlockerType::BLOCKER)) ++b.naht_aus;
            if (!v->fuzzy_skin_facets.empty()) ++b.fuzzy;
        }
    return b;
}

// ---------------------------------------------------------------------------------------------
// Bericht: Modelldaten (Einstellungen an Objekt, Teil, Höhenbereich; Schichthöhen-Profil; Bemalung)
// ---------------------------------------------------------------------------------------------
nlohmann::json einstellungen_json(const ModelConfig &c)
{
    nlohmann::json j = nlohmann::json::object();
    for (const std::string &k : c.keys()) j[k] = c.opt_serialize(k);
    return j;
}

// Einstellungen am Modell, wie sie gerade sind. Vor dem Umstellen auf Köpfe aufgerufen = Stand der Datei.
// "_id" (Kennung des Objekts) ist nur intern und kommt nicht in den Bericht.
nlohmann::json modell_stand(const Model &model)
{
    nlohmann::json liste = nlohmann::json::array();
    for (size_t n = 0; n < model.objects.size(); ++n) {
        const ModelObject *o     = model.objects[n];
        nlohmann::json     teile = nlohmann::json::array();
        for (const ModelVolume *v : o->volumes)
            teile.push_back({{"name", v->name},
                             {"art", v->is_model_part() ? "teil" : v->is_modifier() ? "modifier" : "anderes"},
                             {"einstellungen", einstellungen_json(v->config)}});
        nlohmann::json bereiche = nlohmann::json::array();
        for (const auto &b : o->layer_config_ranges)
            bereiche.push_back({{"z_von", b.first.first}, {"z_bis", b.first.second}, {"werte", einstellungen_json(b.second)}});
        liste.push_back({{"_id", size_t(o->id().id)}, {"name", o->name}, {"nr", n + 1}, {"einstellungen", einstellungen_json(o->config)},
                         {"teile", teile}, {"bereiche", bereiche}});
    }
    return liste;
}

// Einstellungen vorher (Datei) / nachher (womit geslict wurde): angewandt, wenn gleich; umgerechnet, wenn das
// Programm sie geändert hat (nur mit --koepfe/--duesen: Filamentnummer -> Kopf).
nlohmann::json vergleiche_einstellungen(const nlohmann::json &vorher, const nlohmann::json &nachher)
{
    nlohmann::json        aus = nlohmann::json::array();
    std::set<std::string> alle;
    for (auto it = vorher.begin(); it != vorher.end(); ++it) alle.insert(it.key());
    for (auto it = nachher.begin(); it != nachher.end(); ++it) alle.insert(it.key());
    for (const std::string &k : alle) {
        const bool     v = vorher.contains(k), n = nachher.contains(k);
        nlohmann::json e = {{"schluessel", k}, {"wert", v ? vorher[k] : nlohmann::json()}};
        if (v && n && vorher[k] == nachher[k])
            e["stand"] = ANGEWANDT;
        else if (n) {
            e["wert_ziel"] = nachher[k];
            e["stand"]     = UMGERECHNET;
            e["grund"]     = "filament_auf_kopf";
        } else {
            e["stand"] = VERWORFEN;
            e["grund"] = "entfernt";
        }
        aus.push_back(e);
    }
    return aus;
}

// Häufigste Schichthöhe der Objektschichten mit z_von < z (ohne Raft) <= z_bis; 0, wenn keine.
double haeufigste_hoehe(const PrintObject &po, double z_von, double z_bis)
{
    std::map<long, int> zahl;
    const double        basis = po.slicing_parameters().object_print_z_min;
    for (const Layer *l : po.layers()) {
        const double z = l->print_z - basis;
        if (z > z_von + 1e-6 && z <= z_bis + 1e-6) ++zahl[std::lround(l->height * 1e4)];
    }
    long best = 0;
    int  n    = 0;
    for (const auto &[h, k] : zahl)
        if (k > n) best = h, n = k;
    return n ? double(best) / 1e4 : 0.;
}

// Objekte für den Bericht: Stand der Datei (vorher) gegen das geslicte Modell und die Schichten von libslic3r.
// OrcaSlicer übernimmt Profil und Bereiche ohne Rückfrage oder ersetzt ein unpassendes Profil still durch gleichmäßige
// Schichten (PrintObject::update_layer_height_profile). Hier wird nur berichtet, nichts abgebrochen.
nlohmann::json objekte_bericht(const nlohmann::json &vorher, const Model &model, const Print &print)
{
    const nlohmann::json nachher = modell_stand(model);
    nlohmann::json       aus     = nlohmann::json::array();
    for (const nlohmann::json &ov : vorher) {
        nlohmann::json     o  = {{"name", ov["name"]}, {"nr", ov["nr"]}};
        const ModelObject *mo = nullptr;
        nlohmann::json     on;
        for (size_t i = 0; i < model.objects.size(); ++i)
            if (size_t(model.objects[i]->id().id) == ov["_id"].get<size_t>()) {
                mo = model.objects[i];
                on = nachher[i];
            }
        const PrintObject *po = nullptr;
        if (mo)
            for (const PrintObject *p : print.objects())
                if (p->model_object()->id() == mo->id()) po = p;
        o["geslict"] = po != nullptr;
        if (!mo || !po) {
            o["grund"] = "nicht_auf_platte_1";
            aus.push_back(o);
            continue;
        }
        o["hoehe_mm"]        = std::round(mo->instance_bounding_box(0).size().z() * 1e4) / 1e4;
        o["einstellungen"]   = vergleiche_einstellungen(ov["einstellungen"], on["einstellungen"]);
        nlohmann::json teile = nlohmann::json::array();
        for (size_t t = 0; t < ov["teile"].size() && t < on["teile"].size(); ++t)
            teile.push_back({{"name", ov["teile"][t]["name"]},
                             {"art", ov["teile"][t]["art"]},
                             {"einstellungen", vergleiche_einstellungen(ov["teile"][t]["einstellungen"], on["teile"][t]["einstellungen"])}});
        o["teile"] = teile;
        // Schichthöhen-Profil: dieselben Bedingungen wie PrintObject::update_layer_height_profile.
        const SlicingParameters    &sp    = po->slicing_parameters();
        const std::vector<coordf_t> prof  = mo->layer_height_profile.get();
        nlohmann::json              sprof = {{"in_datei", !prof.empty()},
                                             {"schichten", po->layers().size()},
                                             {"grenzen_mm", {sp.min_layer_height, sp.max_layer_height}}};
        if (prof.empty()) {
            sprof["stand"] = NICHT_VORHANDEN;
        } else {
            std::string grund;
            if (prof.size() % 2 != 0)
                grund = "ungerade_laenge";
            else if (std::abs(prof[prof.size() - 2] - sp.object_print_z_uncompensated_max + sp.object_print_z_min) > 1e-3)
                grund = "hoehe_passt_nicht";
            else if (prof[1] != sp.first_object_layer_height)
                grund = "erste_schicht";
            double lo = 1e9, hi = 0.;
            for (size_t i = 1; i < prof.size(); i += 2) {
                lo = std::min(lo, double(prof[i]));
                hi = std::max(hi, double(prof[i]));
            }
            sprof["min_max_mm"] = {lo, hi};
            sprof["stand"]      = grund.empty() ? ANGEWANDT : VERWORFEN;
            if (!grund.empty()) {
                sprof["grund"] = grund;
                bericht_warnung("Objekt \"" + mo->name + "\": Schichthöhen-Profil verworfen, gleichmäßige Schichten (" + grund + ")");
            } else if (lo < sp.min_layer_height - 1e-6 || hi > sp.max_layer_height + 1e-6)
                bericht_warnung("Objekt \"" + mo->name + "\": Schichthöhen-Profil " + float_to_string_decimal_point(lo, 3) + "–" +
                                float_to_string_decimal_point(hi, 3) + " mm liegt außerhalb der Düsengrenzen " +
                                float_to_string_decimal_point(sp.min_layer_height, 3) + "–" +
                                float_to_string_decimal_point(sp.max_layer_height, 3) + " mm; OrcaSlicer übernimmt es trotzdem (ausserhalb_duese)");
        }
        o["schichtprofil"] = sprof;
        // Höhenbereiche: angewandt, wenn die Objektschichten im Bereich die verlangte Höhe haben.
        nlohmann::json bereiche = nlohmann::json::array();
        for (size_t b = 0; b < ov["bereiche"].size(); ++b) {
            const nlohmann::json &bv = ov["bereiche"][b];
            nlohmann::json        e  = {{"z_von", bv["z_von"]}, {"z_bis", bv["z_bis"]}, {"werte", bv["werte"]}};
            if (b < on["bereiche"].size() && on["bereiche"][b]["werte"] != bv["werte"]) e["werte_ziel"] = on["bereiche"][b]["werte"];
            e["stand"] = e.contains("werte_ziel") ? UMGERECHNET : ANGEWANDT;
            if (bv["werte"].contains("layer_height")) {
                const double soll     = std::atof(bv["werte"]["layer_height"].get<std::string>().c_str());
                const double ist      = haeufigste_hoehe(*po, bv["z_von"].get<double>(), bv["z_bis"].get<double>());
                e["schichthoehe_ist"] = ist;
                if (ist == 0.) {
                    e["stand"] = VERWORFEN;
                    e["grund"] = "ueber_objekt";
                } else if (std::abs(ist - soll) > 1e-3) {
                    e["stand"] = VERWORFEN;
                    e["grund"] = "vom_kern_verworfen";
                }
            }
            bereiche.push_back(e);
        }
        o["bereiche"] = bereiche;
        bool farbe = false, stuetzen = false, naht = false, fuzzy = false;
        for (const ModelVolume *v : mo->volumes) {
            farbe    = farbe || !v->mmu_segmentation_facets.empty();
            stuetzen = stuetzen || !v->supported_facets.empty();
            naht     = naht || !v->seam_facets.empty();
            fuzzy    = fuzzy || !v->fuzzy_skin_facets.empty();
        }
        o["bemalung"]   = {{"farbe", farbe}, {"stuetzen", stuetzen}, {"naht", naht}, {"fuzzy", fuzzy}};
        o["haftpunkte"] = mo->brim_points.size();
        aus.push_back(o);
    }
    return aus;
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
bool schiebe_turm_ins_bett(DynamicPrintConfig &cfg, const Model &model, size_t plaetze)
{
    if (plaetze < 2 || !cfg.opt_bool("enable_prime_tower")) return false;
    const auto *flaeche = cfg.option<ConfigOptionPoints>("printable_area");
    auto       *x = cfg.option<ConfigOptionFloats>("wipe_tower_x", true);
    auto       *y = cfg.option<ConfigOptionFloats>("wipe_tower_y", true);
    if (!flaeche || flaeche->values.size() < 3 || x->values.empty() || y->values.empty()) return false;
    double hoehe = 0.;
    for (const ModelObject *o : model.objects)
        for (size_t i = 0; i < o->instances.size(); ++i) hoehe = std::max(hoehe, o->instance_bounding_box(i).max.z());
    std::vector<unsigned int> ids;
    for (size_t i = 0; i < plaetze; ++i) ids.push_back(unsigned(i));
    const WipeTowerFootprint f = estimate_wipe_tower_footprint(cfg, resolve_wipe_tower_type(cfg), ids, cfg.opt_float("layer_height"), hoehe);
    if (f.depth < EPSILON || f.width < EPSILON) return false;
    const double   rand = WIPE_TOWER_MARGIN + f.brim_width;
    Slic3r::Polygon kasten({Point::new_scale(0., 0.), Point::new_scale(f.width, 0.), Point::new_scale(f.width, f.depth), Point::new_scale(0., f.depth)});
    kasten.rotate(Geometry::deg2rad(cfg.opt_float("wipe_tower_rotation_angle")));
    kasten.translate(Point::new_scale(x->get_at(0), y->get_at(0)));
    const Polygons bett{Slic3r::Polygon::new_scale(flaeche->values)};
    const Vec2f    weg = WipeTower::move_box_inside_polygon(get_extents(kasten), bett, scaled<coord_t>(rand));
    const double   dx = weg.x(), dy = weg.y(); // schon in mm
    if (std::abs(dx) < 0.01 && std::abs(dy) < 0.01) return false;
    x->values.assign(1, x->get_at(0) + dx);
    y->values.assign(1, y->get_at(0) + dy);
    boost::nowide::cerr << "Hinweis: Turm-Vorgabe lag neben dem Bett, verschoben nach x " << float_to_string_decimal_point(x->get_at(0), 1)
                        << ", y " << float_to_string_decimal_point(y->get_at(0), 1) << " (Grundfläche geschätzt "
                        << float_to_string_decimal_point(f.width, 1) << " x " << float_to_string_decimal_point(f.depth, 1) << " mm)" << std::endl;
    return true;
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

// ---------------------------------------------------------------------------------------------
// Ereignisse je Schicht (--ereignisse DATEI oder aus der 3MF): Pause, Filamentwechsel ab einer Schicht, eigener
// G-Code. Dateiaufbau wie bei der Bambu-Fassung (CustomGCode::Info::from_json):
//   {"mode": "MultiAsSingle", "gcodes": [{"type": "PausePrint", "print_z": 5.0},
//                                        {"type": "Custom", "print_z": 8.0, "extra": "M117 Hinweis"},
//                                        {"type": "ToolChange", "print_z": 10.0, "extruder": 2}]}
// "extruder" ist die Nummer des --filament (ab 1). Mit --koepfe/--duesen stellt das Programm sie auf den
// Filamentplatz = Kopf um, wie die Teile des Modells.
// Was OrcaSlicer v2.5.4 daraus macht (nur gelesen): ToolOrdering (Konstruktor) wechselt das Filament ab der ersten
// Schicht mit Höhe >= print_z, aber nur, wenn alle Objekte genau ein Filament nutzen und der Modus MultiAsSingle
// ist; ToolOrdering::assign_custom_gcodes legt Pause und eigenen Text auf die nächstliegende Schicht und behält je
// Schicht nur eines; GCode.cpp gibt bei „nacheinander drucken“ gar keine aus und schreibt für einen Farbwechsel
// (ColorChange) keinen Wechselbefehl, nur die Marke. All das geschieht dort ohne Meldung. Hier endet der Lauf
// stattdessen mit Exit 6 und einem festen Grund (in Klammern am Ende der Meldung); geraten wird nicht.
// ---------------------------------------------------------------------------------------------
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

std::string z_text(double v) { return float_to_string_decimal_point(v, 3); }

struct Ereignisse {
    CustomGCode::Info info;    // wie übergeben: "extruder" = Nummer des --filament
    std::string       quelle;  // "datei" (--ereignisse) oder "3mf"
    size_t            in_3mf = 0, andere_platten = 0;
    std::string       json;    // Ergebnis nach dem Slicen (eine Zeile für stdout)
    bool              leer() const { return info.gcodes.empty(); }
    bool              hat_wechsel() const
    {
        return std::any_of(info.gcodes.begin(), info.gcodes.end(), [](const CustomGCode::Item &it) { return it.type == CustomGCode::ToolChange; });
    }
};

// Inhalt prüfen (Datei: Exit 2 wie bei der Bambu-Fassung; aus der 3MF: Exit 6, Grund ereignis_ungueltig).
void pruefe_ereignis_inhalt(CustomGCode::Info &info, bool aus_datei)
{
    auto fehler = [aus_datei](const std::string &t) {
        if (aus_datei) throw Fehler(E_PARAM, "--ereignisse: " + t);
        throw Fehler(E_PRUEFUNG, "Ereignisse der 3MF: " + t + " (ereignis_ungueltig)");
    };
    for (const CustomGCode::Item &it : info.gcodes) {
        if (it.type < CustomGCode::ColorChange || it.type >= CustomGCode::Unknown)
            fehler("unbekannter \"type\" (erlaubt: PausePrint, ToolChange, Custom, Template, ColorChange)");
        if (!std::isfinite(it.print_z) || it.print_z <= 0.) fehler("\"print_z\" muss größer 0 sein");
        if ((it.type == CustomGCode::ToolChange || it.type == CustomGCode::ColorChange) && it.extruder < 1)
            fehler("\"extruder\" (Filamentnummer ab 1) fehlt bei " + std::string(ereignis_typ(it.type)));
    }
    std::stable_sort(info.gcodes.begin(), info.gcodes.end());
    if (info.mode == CustomGCode::Undef) CustomGCode::check_mode_for_custom_gcode_per_print_z(info);
}

// --ereignisse: "color" und "extruder" dürfen fehlen. Fehler in der Datei = Exit 2.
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
        if (j.contains("mode") && j["mode"].is_string()) {
            const std::string m = j["mode"].get<std::string>();
            if (m != CustomGCode::SingleExtruderMode && m != CustomGCode::MultiAsSingleMode && m != CustomGCode::MultiExtruderMode)
                throw std::runtime_error("\"mode\": \"" + m + "\" unbekannt (SingleExtruder, MultiAsSingle, MultiExtruder)");
        }
        info.from_json(j);
    } catch (const std::exception &e) {
        throw Fehler(E_PARAM, "--ereignisse nicht lesbar: " + datei + " (" + e.what() + ")");
    }
    pruefe_ereignis_inhalt(info, true);
    return info;
}

// Schichten und Marken aus dem fertigen G-Code (Text): Höhe je Schicht (Zeile nach der Schichtmarke) und jede
// Marke für Pause / eigenen G-Code mit Schicht, Zeilennummer und der Zeile danach.
struct GcodeMarke {
    bool        pause = false;
    int         schicht = 0; // ab 1; 0 = vor der ersten Schicht
    size_t      zeile = 0;
    std::string danach;
    bool        benutzt = false;
};

struct GcodeSpur {
    std::vector<double>     schicht_z;
    std::vector<GcodeMarke> marken;
};

GcodeSpur lese_gcode_spur(const std::string &pfad)
{
    GcodeSpur         spur;
    const std::string m_schicht = ";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Layer_Change);
    const std::string m_pause   = ";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Pause_Print);
    const std::string m_eigen   = ";" + GCodeProcessor::reserved_tag(GCodeProcessor::ETags::Custom_Code);
    boost::nowide::ifstream ifs(pfad);
    std::string             zeile;
    size_t                  nr = 0;
    bool                    erwarte_z = false, erwarte_danach = false;
    while (std::getline(ifs, zeile)) {
        ++nr;
        if (!zeile.empty() && zeile.back() == '\r') zeile.pop_back();
        if (erwarte_danach) {
            spur.marken.back().danach = zeile;
            erwarte_danach            = false;
        }
        if (erwarte_z) {
            // „;Z:0.2“ (Nicht-Bambu) oder „; Z_HEIGHT: 0.2“ (Bambu), GCode.cpp
            const size_t p = zeile.find(zeile.compare(0, 3, ";Z:") == 0 ? ":" : "Z_HEIGHT:");
            double       z = -1.;
            if (zeile.compare(0, 1, ";") == 0 && p != std::string::npos) {
                try {
                    z = string_to_double_decimal_point(boost::algorithm::trim_copy(zeile.substr(zeile.find(':', p) + 1)));
                } catch (...) {}
            }
            spur.schicht_z.back() = z;
            erwarte_z             = false;
            continue;
        }
        if (zeile.empty() || zeile[0] != ';') continue;
        if (zeile == m_schicht) {
            spur.schicht_z.push_back(-1.);
            erwarte_z = true;
        } else if (zeile == m_pause || zeile == m_eigen) {
            GcodeMarke m;
            m.pause   = zeile == m_pause;
            m.schicht = int(spur.schicht_z.size());
            m.zeile   = nr;
            spur.marken.push_back(m);
            erwarte_danach = true;
        }
    }
    return spur;
}

// Vor dem Slicen (nach print.apply): Fälle, in denen OrcaSlicer ein Ereignis still wegließe oder nichts Wirksames
// ausgäbe. platz1[f-1] = Filamentplatz (ab 1) des Filaments f. Der erste Verstoß beendet den Lauf, alle werden gemeldet.
void pruefe_ereignisse_vorher(const Print &print, const Model &model, const DynamicPrintConfig &cfg, const Ereignisse &er,
                              const std::vector<int> &platz1)
{
    if (er.leer()) return;
    std::string erster;
    auto merke = [&erster](const CustomGCode::Item &it, const std::string &grund, const std::string &text) {
        const std::string t = std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + z_text(it.print_z) + " mm geht nicht: " + text + " (" + grund + ")";
        boost::nowide::cerr << t << std::endl;
        if (erster.empty()) erster = t;
    };
    double oben = 0.;
    bool   raft = false;
    for (const ModelObject *o : model.objects) {
        for (size_t i = 0; i < o->instances.size(); ++i)
            if (o->instances[i]->is_printable()) oben = std::max(oben, o->instance_bounding_box(i).max.z());
    }
    for (const PrintObject *po : print.objects()) raft = raft || po->config().raft_layers.value > 0;
    const bool nach_objekt = print.config().print_sequence == PrintSequence::ByObject;
    const std::vector<unsigned int> objekt_plaetze = print.object_extruders();
    int        platz_davor = objekt_plaetze.size() == 1 ? int(objekt_plaetze.front()) + 1 : 0;
    auto leer = [](const std::string &t) { return boost::algorithm::trim_copy(t).empty(); };
    auto text = [&cfg](const char *key) {
        const auto *o = cfg.option<ConfigOptionString>(key);
        return o ? o->value : std::string();
    };
    const auto *nd = cfg.option<ConfigOptionFloats>("nozzle_diameter");
    auto duese = [nd](int platz) { return nd && platz >= 1 && size_t(platz) <= nd->values.size() ? nd->values[size_t(platz) - 1] : 0.; };
    for (const CustomGCode::Item &it : er.info.gcodes) {
        if (nach_objekt)
            merke(it, "nach_objekt", "bei „nacheinander drucken“ (print_sequence by object) gibt OrcaSlicer keine Ereignisse je Schicht aus");
        else if (!raft && it.print_z > oben + EPSILON)
            merke(it, "ueber_objekt", "Höhe " + z_text(it.print_z) + " mm liegt über dem höchsten Objekt (" + z_text(oben) + " mm)");
        else if (it.type == CustomGCode::ToolChange) {
            const int platz = platz1[size_t(it.extruder) - 1];
            if (objekt_plaetze.size() != 1)
                merke(it, "mehrfarbiges_objekt", "Filamentwechsel je Schicht geht nur, wenn alle Objekte genau ein Filament nutzen (auch keine gemalten "
                                                 "Farben und keine eigene Rolle je Filament)");
            else if (er.info.mode != CustomGCode::MultiAsSingle)
                merke(it, "modus_passt_nicht", "Filamentwechsel je Schicht braucht \"mode\": \"MultiAsSingle\"");
            else if (duese(platz) > 0. && duese(platz_davor) > 0. && !etwa(duese(platz), duese(platz_davor)))
                // ToolOrdering tauscht nur das Werkzeug; Linienbreiten und Abstände bleiben die der Düse des Objekts
                // (PrintRegion/Flow rechnen mit dem Filament der Region). Belegt: die 0,6-Düse druckte 0,42 mm breit.
                merke(it, "gemischte_duesen", "Filamentwechsel je Schicht zwischen verschieden großen Düsen (Kopf T" + std::to_string(platz_davor - 1) + " " +
                                              mm(duese(platz_davor)) + " mm, Kopf T" + std::to_string(platz - 1) + " " + mm(duese(platz)) +
                                              " mm): OrcaSlicer rechnet die Linienbreiten weiter mit der Düse des Objekts");
            else if (platz == platz_davor)
                merke(it, "gleiches_filament", "Filament " + std::to_string(it.extruder) + " druckt an dieser Stelle schon");
            else
                platz_davor = platz;
        } else if (it.type == CustomGCode::PausePrint) {
            if (leer(text("machine_pause_gcode")))
                merke(it, "pause_ohne_befehl", "das Druckerprofil hat keinen Pausen-G-Code (machine_pause_gcode); es stünde nur eine Marke im G-Code");
        } else if (it.type == CustomGCode::Template) {
            if (leer(text("template_custom_gcode")))
                merke(it, "vorlage_leer", "das Profil hat keine G-Code-Vorlage (template_custom_gcode)");
        } else if (it.type == CustomGCode::Custom) {
            if (leer(it.extra)) merke(it, "text_leer", "\"extra\" (der G-Code-Text) ist leer");
        } else if (it.type == CustomGCode::ColorChange) {
            // GCode.cpp (emit_custom_gcode_per_print_z): der Zweig für color_change_gcode / M600 ist abgeschaltet.
            if (leer(it.extra))
                merke(it, "farbwechsel_ohne_befehl", "OrcaSlicer gibt für ColorChange keinen Wechselbefehl aus, nur \"extra\"; stattdessen PausePrint "
                                                     "oder Custom mit dem Befehl des Druckers übergeben");
        }
    }
    if (!erster.empty()) throw Fehler(E_PRUEFUNG, erster);
}

// Nach dem Slicen: jedes Ereignis im Ergebnis belegen – richtige Schicht, genau einmal, richtiger Kopf.
//  - Pause / eigener Text / Vorlage / Farbwechsel: Marke im G-Code-Text in der Schicht, die der Höhe am nächsten liegt
//    (bei gleichem Abstand die untere, wie ToolOrdering::assign_custom_gcodes); genau eine Marke je Ereignis, keine
//    Marke ohne Ereignis; bei eigenem Text folgt der Marke die erste Zeile des Textes.
//  - Filamentwechsel: gilt ab der ersten Schicht mit Höhe >= print_z. Geprüft wird an den Bewegungen des
//    G-Code-Prozessors: jede Schicht druckt von den beteiligten Köpfen (Kopf des Objekts und Köpfe der Wechsel) genau
//    den erwarteten und keinen anderen – damit sitzt jeder Wechsel in der richtigen Schicht, es gibt keinen
//    weiteren, und der Kopf ist der des Filaments.
// Rückgabe: leer = alles belegt, sonst Text des ersten Fehlers (Grund in Klammern). er.json wird gefüllt.
std::string belege_ereignisse(const std::string &gcode_pfad, const Print &print, const GCodeProcessorResult &result, const DynamicPrintConfig &cfg,
                              Ereignisse &er, const std::vector<int> &platz1)
{
    if (er.leer()) return {};
    GcodeSpur         spur = lese_gcode_spur(gcode_pfad);
    const auto       &zs   = spur.schicht_z;
    const size_t      n    = er.info.gcodes.size();
    std::string       erster;
    nlohmann::json    liste = nlohmann::json::array();
    auto merke = [&erster](const std::string &text) {
        boost::nowide::cerr << text << std::endl;
        if (erster.empty()) erster = text;
    };
    const auto *nd = cfg.option<ConfigOptionFloats>("nozzle_diameter");
    // Kopf je Schicht aus den Bewegungen: Schicht (ab 1) -> druckende Köpfe (ab 0). MoveVertex::layer_id zählt ab 0
    // (GCodeProcessor::store_move_vertex: max(1, Schichtzähler) - 1); was vor der ersten Schichtmarke druckt
    // (Anfahrlinie im Startcode, Rolle Custom), trägt ebenfalls 0 und zählt hier nicht.
    std::vector<std::set<int>> koepfe_je_schicht(zs.size() + 1);
    for (const auto &m : result.moves)
        if (m.type == EMoveType::Extrude && m.delta_extruder > 0.f && m.extrusion_role != erCustom && size_t(m.layer_id) < zs.size())
            koepfe_je_schicht[size_t(m.layer_id) + 1].insert(int(m.extruder_id));

    std::vector<size_t> wechsel;
    for (size_t i = 0; i < n; ++i)
        if (er.info.gcodes[i].type == CustomGCode::ToolChange) wechsel.push_back(i);
    auto erste_schicht_ab = [&zs](double z) -> int { // ab 1; 0 = keine
        for (size_t l = 0; l < zs.size(); ++l)
            if (z < zs[l] + EPSILON) return int(l) + 1;
        return 0;
    };
    auto naechste_schicht = [&zs](double z) -> int {
        for (size_t l = 0; l < zs.size(); ++l) {
            const double unten = l == 0 ? 0. : zs[l - 1];
            if (z > 0.5 * (unten + zs[l]) && (l + 1 == zs.size() || !(z > 0.5 * (zs[l] + zs[l + 1])))) return int(l) + 1;
        }
        return 0;
    };
    std::map<int, size_t> schicht_belegt, wechsel_schicht;
    std::vector<int>      soll(n, 0);
    std::vector<std::string> grund(n);
    for (size_t i = 0; i < n; ++i) {
        const CustomGCode::Item &it = er.info.gcodes[i];
        const bool ist_wechsel = it.type == CustomGCode::ToolChange;
        soll[i] = ist_wechsel ? erste_schicht_ab(it.print_z) : naechste_schicht(it.print_z);
        if (soll[i] == 0) {
            grund[i] = "nicht_im_gcode";
            continue;
        }
        auto [vorher, neu] = (ist_wechsel ? wechsel_schicht : schicht_belegt).emplace(soll[i], i);
        if (!neu) grund[i] = grund[vorher->second] = "gleiche_schicht";
    }
    for (size_t i = 0; i < n; ++i) {
        const CustomGCode::Item &it = er.info.gcodes[i];
        nlohmann::json e = {{"typ", ereignis_typ(it.type)}, {"z_soll", it.print_z}};
        int kopf = -1;
        if (it.type == CustomGCode::ToolChange || it.type == CustomGCode::ColorChange) {
            kopf          = platz1[size_t(it.extruder) - 1] - 1;
            e["filament"] = it.extruder;
            e["platz"]    = kopf;
            if (nd && size_t(kopf) < nd->values.size()) e["duese_mm"] = nd->values[size_t(kopf)];
        }
        if (grund[i].empty()) {
            if (it.type == CustomGCode::ToolChange) {
                if (!koepfe_je_schicht[size_t(soll[i])].count(kopf)) grund[i] = "nicht_im_gcode";
            } else {
                const bool pause = it.type == CustomGCode::PausePrint;
                std::vector<GcodeMarke *> treffer;
                for (GcodeMarke &m : spur.marken)
                    if (m.pause == pause && m.schicht == soll[i]) treffer.push_back(&m);
                if (treffer.empty())
                    grund[i] = "nicht_im_gcode";
                else if (treffer.size() > 1)
                    grund[i] = "mehrfach";
                else {
                    treffer.front()->benutzt = true;
                    e["zeile"]               = treffer.front()->zeile;
                    if (it.type == CustomGCode::Custom || it.type == CustomGCode::ColorChange) {
                        std::string erste = it.extra.substr(0, it.extra.find('\n'));
                        if (!erste.empty() && erste.back() == '\r') erste.pop_back();
                        if (treffer.front()->danach != erste) grund[i] = "text_fehlt";
                    }
                }
            }
        }
        if (grund[i].empty()) {
            e["stand"]   = "angewandt";
            e["schicht"] = soll[i];
            e["z_ist"]   = std::round(zs[size_t(soll[i]) - 1] * 1e6) / 1e6;
            boost::nowide::cerr << "Ereignis " << ereignis_typ(it.type) << ": Soll " << z_text(it.print_z) << " mm, Ist " << z_text(zs[size_t(soll[i]) - 1])
                                << " mm (Schicht " << soll[i] << ")" << (kopf >= 0 ? ", Kopf T" + std::to_string(kopf) : std::string()) << std::endl;
        } else {
            e["stand"] = "verworfen";
            e["grund"] = grund[i];
            std::string text = std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + z_text(it.print_z) + " mm ";
            if (grund[i] == "gleiche_schicht")
                text += "fällt in dieselbe Schicht wie ein weiteres Ereignis derselben Art: OrcaSlicer behielte nur eines";
            else if (grund[i] == "mehrfach")
                text += "steht mehr als einmal in Schicht " + std::to_string(soll[i]);
            else if (grund[i] == "text_fehlt")
                text += "steht in Schicht " + std::to_string(soll[i]) + ", aber der Marke folgt nicht der übergebene Text";
            else if (it.type == CustomGCode::ToolChange && soll[i] > 0)
                text += "steht nicht im Ergebnis: Kopf T" + std::to_string(kopf) + " druckt in Schicht " + std::to_string(soll[i]) + " (" +
                        z_text(zs[size_t(soll[i]) - 1]) + " mm) nicht";
            else
                text += "steht nicht im Ergebnis";
            merke(text + " (" + grund[i] + ")");
        }
        liste.push_back(e);
    }
    for (const GcodeMarke &m : spur.marken)
        if (!m.benutzt && erster.empty())
            merke(std::string("Marke für ") + (m.pause ? "Pause" : "eigenen G-Code") + " in Zeile " + std::to_string(m.zeile) + " (Schicht " +
                  std::to_string(m.schicht) + ") gehört zu keinem Ereignis (mehrfach)");

    nlohmann::json j = {{"quelle", er.quelle}, {"liste", liste}, {"schichten", zs.size()}};
    // Filamentwechsel: jede Schicht druckt von den beteiligten Köpfen genau den erwarteten.
    const std::vector<unsigned int> objekt_plaetze = print.object_extruders();
    if (!wechsel.empty() && objekt_plaetze.size() == 1) {
        const int     start = int(objekt_plaetze.front());
        std::set<int> beteiligt{start};
        std::map<int, int> filament_von_kopf;
        for (size_t f = 0; f < platz1.size(); ++f) filament_von_kopf.emplace(platz1[f] - 1, int(f) + 1);
        for (size_t i : wechsel) beteiligt.insert(platz1[size_t(er.info.gcodes[i].extruder) - 1] - 1);
        nlohmann::json folge   = nlohmann::json::array();
        int            zuletzt = -1;
        for (size_t l = 0; l < zs.size(); ++l) {
            int erwartet = start;
            for (size_t i : wechsel)
                if (er.info.gcodes[i].print_z < zs[l] + EPSILON) erwartet = platz1[size_t(er.info.gcodes[i].extruder) - 1] - 1;
            for (int k : koepfe_je_schicht[l + 1])
                if (k != erwartet && beteiligt.count(k) && erster.empty())
                    merke("Schicht " + std::to_string(l + 1) + " (" + z_text(zs[l]) + " mm) druckt mit Kopf T" + std::to_string(k) +
                          ", erwartet ist Kopf T" + std::to_string(erwartet) + " (falsche_schicht)");
            if (erwartet != zuletzt) {
                nlohmann::json f = {{"ab_schicht", l + 1}, {"z", std::round(zs[l] * 1e6) / 1e6}, {"platz", erwartet}};
                if (auto fk = filament_von_kopf.find(erwartet); fk != filament_von_kopf.end()) f["filament"] = fk->second;
                folge.push_back(f);
                zuletzt = erwartet;
            }
        }
        j["filament_folge"] = folge;
    }
    er.json = j.dump();
    return erster;
}

int lauf(int argc, char **argv)
{
    std::string              profil_dir, resources, maschine, prozess, ziel, eingabe, koepfe_text, duesen_pfad, ereignisse_pfad;
    bool                     ereignisse_gegeben = false;
    std::vector<std::string> filamente;
    int                      log_stufe = 1, threads = 0, arenen = 0;
    bool                     zeige_speicher = false, mit_freigabe = true, bewegungen_voll = false;
    bool                     mit_vorschau = true;
    bool                     projekt_aus_3mf = false;
    g_bericht = {{"version", 1}, {"slicer", PRINTPI_VERSION}, {"variante", "orca"}, {"warnungen", nlohmann::json::array()}};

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
        else if (a == "--bewegungen-voll") bewegungen_voll = true;
        else if (a == "--projekt-aus-3mf") projekt_aus_3mf = true;
        else if (a == "--koepfe") koepfe_text = wert("--koepfe");
        else if (a == "--duesen") duesen_pfad = wert("--duesen");
        else if (a == "--ereignisse") { ereignisse_pfad = wert("--ereignisse"); ereignisse_gegeben = true; }
        else if (a == "--bericht") {
            // Ein alter Bericht wird gleich gelöscht: bricht der Lauf ab, steht danach nur der neue da.
            g_bericht_datei = wert("--bericht");
            boost::system::error_code ec;
            fs::remove(g_bericht_datei, ec);
            fs::remove(g_bericht_datei + ".teil", ec);
        }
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
    if (ereignisse_gegeben && !fs::is_regular_file(ereignisse_pfad)) throw Fehler(E_PARAM, "Ereignis-Datei fehlt: " + ereignisse_pfad);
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
    // Schalter aus orca/patches/0003: keine Zwischenpunkte für die Geschwindigkeitsanzeige der Oberfläche, und die
    // Bewegungsliste wird vorab belegt (in durchgang). Immer, mit und ohne Plan; G-Code und Zeitangaben bleiben Byte
    // für Byte gleich (docs/ORCA_PP4.md, Abschnitt Speicher).
    printpi_ohne_zwischenpunkte = !bewegungen_voll;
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
    const size_t n_filamente = filament_p.size(); // wie angegeben; filament_p wird unten auf Plätze (Köpfe) umgelegt
    std::vector<std::string> filament_namen;
    for (const Preset &f : filament_p) filament_namen.push_back(f.name);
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
    // Filament je Rolle aus dem Prozessprofil (z. B. support_filament 2) meint das zweite --filament: auf dessen Kopf
    // umstellen, sonst druckte die Rolle an einem Platz, auf dem nur ein Platzhalter liegt.
    if (!koepfe.empty()) {
        const std::string t = stelle_schluessel_um(cfg, koepfe, "Prozessprofil");
        if (!t.empty()) boost::nowide::cerr << "Köpfe (Filament->Kopf) je Rolle im Prozessprofil: " << t << std::endl;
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
    {
        g_bericht["drucker"] = drucker.name;
        g_bericht["prozess"] = prozess_p.name;
        nlohmann::json fn    = nlohmann::json::array();
        for (const std::string &f : filament_namen) fn.push_back(f);
        g_bericht["filamente"] = fn;
        if (const auto *nd = cfg.option<ConfigOptionFloats>("nozzle_diameter")) g_bericht["duese_mm"] = nd->values;
        const auto *lo = cfg.option<ConfigOptionFloats>("min_layer_height");
        const auto *hi = cfg.option<ConfigOptionFloats>("max_layer_height");
        if (lo && hi && !lo->values.empty() && !hi->values.empty())
            g_bericht["schicht_min_max_mm"] = {*std::min_element(lo->values.begin(), lo->values.end()),
                                               *std::max_element(hi->values.begin(), hi->values.end())};
        nlohmann::json entfernt = {{"drucker", nlohmann::json::array()}, {"prozess", nlohmann::json::array()}, {"filament", nlohmann::json::array()}};
        for (const auto &[typ, keys] : lader.entfernt())
            for (const std::string &k : keys)
                entfernt[typ == Preset::TYPE_PRINTER ? "drucker" : typ == Preset::TYPE_PRINT ? "prozess" : "filament"].push_back(k);
        g_bericht["profil_schluessel_entfernt"] = entfernt;
        g_bericht["profil_werte_verworfen"]     = lader.ungueltig();
        for (const nlohmann::json &e : lader.ungueltig())
            boost::nowide::cerr << "Hinweis: ungültiger Wert verworfen (" << e["profil"].get<std::string>() << "): " << e["schluessel"].get<std::string>()
                                << " = " << e["wert"].get<std::string>() << std::endl;
    }

    // Modell
    bool               hat_platten = false;
    Model              model;
    DynamicPrintConfig projekt_3mf;
    DateiInfo          datei_info;
    model = lade_modell(eingabe, hat_platten, projekt_aus_3mf ? &projekt_3mf : nullptr, &datei_info);
    const nlohmann::json modell_vorher = modell_stand(model); // Stand der Datei, für den Bericht
    {
        // Platten: die Orca-Fassung slict Platte 1 nach Lage und übernimmt keine Einstellungen der Platte.
        nlohmann::json pe = nlohmann::json::array();
        for (const std::string &k : datei_info.platte1.keys())
            pe.push_back({{"schluessel", k}, {"wert", datei_info.platte1.opt_serialize(k)}, {"stand", VERWORFEN}, {"grund", "nicht_unterstuetzt"}});
        g_bericht["platte"] = {{"geslict", 1}, {"in_datei", datei_info.platten}, {"einstellungen", pe}};
        g_bericht["beim_lesen"] = {{"ersetzt", datei_info.ersetzt}, {"unbekannt", datei_info.unbekannt}};
    }
    if (!koepfe.empty()) stelle_modell_auf_koepfe_um(model, koepfe);
    const Bemalung bemalung = lese_bemalung(model, filament_p.size(), extruder > 1);
    // Filamentplatz (ab 1) je --filament: mit --koepfe/--duesen der Kopf, sonst die Nummer selbst.
    std::vector<int> platz1;
    for (size_t f = 0; f < n_filamente; ++f) platz1.push_back(koepfe.empty() ? int(f) + 1 : koepfe[f]);
    // Ereignisse je Schicht: aus --ereignisse, sonst die der 3MF für Platte 1 (OrcaSlicer wendet sie an). Ereignisse
    // anderer Platten werden nicht benutzt. Ins Modell kommt die Fassung mit Filamentplätzen (= Köpfen).
    Ereignisse ereignisse;
    {
        for (const auto &pg : model.plates_custom_gcodes) (pg.first == 0 ? ereignisse.in_3mf : ereignisse.andere_platten) += pg.second.gcodes.size();
        if (ereignisse_gegeben) {
            ereignisse.info   = lese_ereignisse(ereignisse_pfad);
            ereignisse.quelle = "datei";
            if (ereignisse.in_3mf > 0)
                boost::nowide::cerr << "Hinweis: --ereignisse ersetzt " << ereignisse.in_3mf << " Ereignis(se) je Schicht aus der 3MF" << std::endl;
        } else if (ereignisse.in_3mf > 0) {
            ereignisse.info   = model.plates_custom_gcodes.at(0);
            ereignisse.quelle = "3mf";
            pruefe_ereignis_inhalt(ereignisse.info, false);
            boost::nowide::cerr << "Ereignisse je Schicht aus der 3MF (Platte 1): " << ereignisse.in_3mf << std::endl;
        }
        if (ereignisse.andere_platten > 0)
            boost::nowide::cerr << "Hinweis: " << ereignisse.andere_platten << " Ereignis(se) je Schicht der 3MF gehören zu anderen Platten – nicht benutzt"
                                << std::endl;
        CustomGCode::Info fuer_modell = ereignisse.info;
        for (CustomGCode::Item &it : fuer_modell.gcodes) {
            if (it.type != CustomGCode::ToolChange && it.type != CustomGCode::ColorChange) continue;
            std::string grund;
            if (it.type == CustomGCode::ToolChange && n_filamente < 2) grund = "nur_ein_filament";
            else if (size_t(it.extruder) > n_filamente) grund = "filament_fehlt";
            if (!grund.empty())
                throw Fehler(E_PRUEFUNG, std::string("Ereignis ") + ereignis_typ(it.type) + " bei " + z_text(it.print_z) + " mm: Filament " +
                                             std::to_string(it.extruder) + ", es gibt " + std::to_string(n_filamente) + " Filament(e) (" + grund + ")");
            it.extruder = platz1[size_t(it.extruder) - 1];
        }
        if (ereignisse_gegeben || !ereignisse.leer()) {
            model.plates_custom_gcodes.clear();
            model.curr_plate_index = 0;
            if (!fuer_modell.gcodes.empty()) model.plates_custom_gcodes[0] = fuer_modell;
        }
    }
    if (hat_platten)
        nur_platte_1(model, cfg);
    else
        platziere(model, cfg);
    if (plan) {
        // Welche Köpfe drucken wirklich? libslic3r fragen (Teile, gemalte Flächen, Stützen, Rollen).
        {
            Print probe;
            probe.apply(model, cfg);
            // Mit einem Filamentwechsel je Schicht zählt auch der Kopf, auf den gewechselt wird (Fenster, Turm).
            for (unsigned int e : probe.extruders(true)) {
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
    // Projektwerte: erst aus der 3MF (nur mit --projekt-aus-3mf, umgerechnet auf Filamente und Köpfe dieses Laufs),
    // dann aus der Prozessdatei (geht vor). Jeder Wert steht mit seinem Stand im Bericht ("projektwerte").
    if (projekt_aus_3mf && projekt_3mf.empty()) {
        boost::nowide::cerr << "Hinweis: --projekt-aus-3mf, aber keine Projektwerte in der Datei" << std::endl;
        bericht_warnung("--projekt-aus-3mf, aber keine Projektwerte in der Datei");
    }
    DynamicPrintConfig werte; // aus der 3MF, umgerechnet
    {
        nlohmann::json pw = nlohmann::json::array();
        for (const char *kp : PROJEKT_SCHLUESSEL) {
            const std::string k = kp;
            if (!datei_info.projekt.has(k)) continue;
            if (!projekt_aus_3mf)
                pw.push_back({{"schluessel", k}, {"quelle", "3mf"}, {"wert", datei_info.projekt.opt_serialize(k)}, {"stand", VERWORFEN}, {"grund", "ohne_schalter"}});
            else if (lader.projektwerte().has(k))
                pw.push_back({{"schluessel", k}, {"quelle", "3mf"}, {"wert", datei_info.projekt.opt_serialize(k)}, {"stand", VERWORFEN},
                              {"grund", "prozessdatei_geht_vor"}});
            else
                pw.push_back(rechne_projektwert_um(k, datei_info.projekt, werte, n_filamente, platz1, filament_p.size(), extruder));
        }
        wende_projektwerte_an(cfg, werte, "3MF", filament_p.size());
        wende_projektwerte_an(cfg, lader.projektwerte(), "Prozessdatei", filament_p.size());
        for (const std::string &k : lader.projektwerte().keys()) {
            nlohmann::json e = {{"schluessel", k}, {"quelle", "prozessdatei"}, {"wert", lader.projektwerte().opt_serialize(k)}, {"stand", ANGEWANDT}};
            if (lader.projektwerte().opt_serialize(k) != cfg.opt_serialize(k)) {
                e["stand"] = UMGERECHNET;
                e["grund"] = "auf_duesenzahl";
            }
            pw.push_back(e);
        }
        // Spülmengen: eine mitgegebene Matrix gilt, sonst aus den Farben rechnen (filament_colour vom Aufrufer oder Vorgabe).
        if (!werte.has("flush_volumes_matrix") && !lader.projektwerte().has("flush_volumes_matrix")) {
            try {
                berechne_spuelmengen(cfg, filament_p.size());
            } catch (const std::exception &e) {
                throw Fehler(E_PROFIL, std::string("Spülmengen nicht berechenbar: ") + e.what());
            }
            if (filament_p.size() > 1)
                pw.push_back({{"schluessel", "flush_volumes_matrix"}, {"quelle", "berechnet"}, {"stand", UMGERECHNET}, {"grund", "aus_farben"}});
        }
        g_bericht["projektwerte"] = pw;
    }
    if (!(werte.has("wipe_tower_x") || werte.has("wipe_tower_y") || lader.projektwerte().has("wipe_tower_x") ||
          lader.projektwerte().has("wipe_tower_y")))
        if (schiebe_turm_ins_bett(cfg, model, filament_p.size())) {
            g_bericht["projektwerte"].push_back({{"schluessel", "wipe_tower_x"}, {"quelle", "vorgabe"}, {"stand", UMGERECHNET}, {"grund", "ins_bett_geschoben"}});
            g_bericht["projektwerte"].push_back({{"schluessel", "wipe_tower_y"}, {"quelle", "vorgabe"}, {"stand", UMGERECHNET}, {"grund", "ins_bett_geschoben"}});
            bericht_warnung("Turm-Vorgabe lag neben dem Bett, ins Bett geschoben");
        }
    const bool turm_gesetzt = werte.has("wipe_tower_x") || werte.has("wipe_tower_y") ||
                              lader.projektwerte().has("wipe_tower_x") || lader.projektwerte().has("wipe_tower_y");
    for (nlohmann::json &e : g_bericht["projektwerte"])
        if (cfg.has(e["schluessel"].get<std::string>())) e["wert_ziel"] = cfg.opt_serialize(e["schluessel"].get<std::string>());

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
    // Absoluter Pfad: libslic3r legt den Ordner der Zieldatei an und scheitert an einem leeren Ordnernamen
    // (--out datei.gcode ohne Ordner endete bisher mit Exit 7).
    std::string gcode_pfad = als_3mf ? (fs::temp_directory_path() / fs::unique_path("printpi-%%%%%%%%.gcode")).string() : fs::absolute(ziel).string();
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
            if (!w.string.empty()) {
                boost::nowide::cerr << "Warnung: " << w.string << std::endl;
                bericht_warnung("Prüfung: " + w.string);
            }
        if (!fehler.string.empty()) throw Fehler(E_PRUEFUNG, "Prüfung fehlgeschlagen: " + fehler.string);
        if (print.empty()) throw Fehler(E_BETT, "Nichts zu slicen (kein Objekt im Druckraum)");
        pruefe_ereignisse_vorher(print, model, c, ereignisse, platz1);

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
            // Bewegungsliste des G-Code-Prozessors vorab belegen (Patch 0003): kein Umkopieren beim Wachsen.
            printpi_bewegungen_vorab = 0;
            if (!bewegungen_voll) {
                printpi_bewegungen_vorab = schaetze_bewegungen(print);
                if (zeige_speicher) boost::nowide::cerr << "Bewegungen geschätzt (vorab belegt): " << printpi_bewegungen_vorab << std::endl;
            }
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
            if (zeige_speicher) {
                const size_t n = result_p->moves.size(), b = sizeof(GCodeProcessorResult::MoveVertex);
                boost::nowide::cerr << "Bewegungen: " << n << " Einträge zu " << b << " Byte = " << n * b / (1024 * 1024) << " MB (belegt "
                                    << result_p->moves.capacity() * b / (1024 * 1024) << " MB)" << std::endl;
            }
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
            // Ereignisse belegen; fehlt eines oder sitzt es falsch, gibt es keine Zieldatei.
            if (const std::string fehlt = belege_ereignisse(gcode_pfad, print, *result_p, c, ereignisse, platz1); !fehlt.empty()) {
                boost::system::error_code ec;
                fs::remove(gcode_pfad, ec);
                throw Fehler(E_PRUEFUNG, fehlt);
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
    if (!g_bericht_datei.empty()) {
        g_bericht["objekte"] = objekte_bericht(modell_vorher, model, print);
        // Ereignisse wie in der Zeile „Ereignisse:“; Ereignisse der 3MF, die --ereignisse ersetzt, und solche anderer
        // Platten sind nicht benutzt.
        g_bericht["ereignisse"] = nlohmann::json::array();
        if (!ereignisse.json.empty()) {
            const nlohmann::json ej = nlohmann::json::parse(ereignisse.json);
            if (ej.contains("liste")) g_bericht["ereignisse"] = ej["liste"];
            if (ej.contains("filament_folge")) g_bericht["filament_folge"] = ej["filament_folge"];
            if (ej.contains("quelle")) g_bericht["ereignisse_quelle"] = ej["quelle"];
        }
        // Düse je Filament (Drucker mit mehreren Köpfen): Platz = Kopf ab 0 (= T<platz>).
        if (extruder > 1) {
            const auto    *nd = cfg.option<ConfigOptionFloats>("nozzle_diameter");
            nlohmann::json dj = nlohmann::json::array();
            for (size_t f = 0; f < n_filamente; ++f) {
                const size_t p = size_t(platz1[f] - 1);
                dj.push_back({{"filament", f + 1}, {"platz", p}, {"durchmesser_mm", nd && p < nd->values.size() ? nd->values[p] : 0.}});
            }
            g_bericht["duesen_je_filament"] = dj;
        }
        if (plan) g_bericht["duesenplan"] = nlohmann::json::parse(plan_als_json(erg, cfg));
        // Projekt-Einstellungen der 3MF außer den Projektwerten: nicht benutzt. Genannt werden die, deren Wert sich
        // von dem unterscheidet, womit geslict wurde (die Profile gehen vor).
        size_t                   projekt_rest = 0;
        nlohmann::json           abweichend   = nlohmann::json::array();
        for (const std::string &k : datei_info.projekt.keys()) {
            if (ist_projekt_schluessel(k)) continue;
            ++projekt_rest;
            if (cfg.has(k) && cfg.opt_serialize(k) != datei_info.projekt.opt_serialize(k)) abweichend.push_back(k);
        }
        g_bericht["nicht_benutzt"] = {{"project_settings", projekt_rest > 0},
                                      {"project_settings_schluessel", projekt_rest},
                                      {"project_settings_abweichend", abweichend},
                                      {"eingebettete_profile", datei_info.eingebettete_profile},
                                      {"ereignisse_in_datei", ereignisse_gegeben ? ereignisse.in_3mf : 0},
                                      {"andere_platten_ereignisse", ereignisse.andere_platten}};
        if (!schreibe_bericht(0, std::string()))
            throw Fehler(E_EXPORT, "Bericht nicht schreibbar: " + g_bericht_datei);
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
    if (!ereignisse.json.empty()) std::printf("Ereignisse: %s\n", ereignisse.json.c_str());
    if (!bemalung.leer()) {
        // Gemalte Farben: Kopf je Farbe und ob er im Ergebnis druckt (aus den Bewegungen des G-Code-Prozessors).
        std::set<int> druckt;
        for (const auto &m : result.moves)
            if (m.type == EMoveType::Extrude && m.delta_extruder > 0.f && m.extrusion_role != erCustom) druckt.insert(int(m.extruder_id));
        std::map<int, int> filament_von_platz;
        for (size_t f = 0; f < platz1.size(); ++f) filament_von_platz.emplace(platz1[f], int(f) + 1);
        const auto    *nd = cfg.option<ConfigOptionFloats>("nozzle_diameter");
        nlohmann::json farben = nlohmann::json::array();
        for (int p : bemalung.farbe_plaetze) {
            nlohmann::json e = {{"platz", p - 1}, {"druckt", druckt.count(p - 1) > 0}};
            if (auto f = filament_von_platz.find(p); f != filament_von_platz.end()) e["filament"] = f->second;
            if (nd && size_t(p - 1) < nd->values.size()) e["duese_mm"] = nd->values[size_t(p - 1)];
            if (!druckt.count(p - 1))
                boost::nowide::cerr << "Hinweis: mit Filamentplatz " << p - 1 << " gemalte Flächen ergeben keinen Druck (zu klein oder verdeckt)" << std::endl;
            farben.push_back(e);
        }
        nlohmann::json j = {{"farben", farben},
                            {"stuetzen", {{"erzwingen", bemalung.stuetzen_an}, {"sperren", bemalung.stuetzen_aus}}},
                            {"naht", {{"erzwingen", bemalung.naht_an}, {"sperren", bemalung.naht_aus}}},
                            {"fuzzy", bemalung.fuzzy}};
        std::printf("Bemalung: %s\n", j.dump().c_str());
    }
    return OK;
}

} // namespace

int main(int argc, char **argv)
{
    try {
        return lauf(argc, argv);
    } catch (const Fehler &f) {
        boost::nowide::cerr << "FEHLER: " << f.what() << std::endl;
        if (!schreibe_bericht(f.code, f.what())) boost::nowide::cerr << "FEHLER: Bericht nicht schreibbar: " << g_bericht_datei << std::endl;
        return f.code;
    } catch (const std::exception &e) {
        boost::nowide::cerr << "FEHLER: " << e.what() << std::endl;
        schreibe_bericht(E_SLICEN, e.what());
        return E_SLICEN;
    } catch (...) {
        boost::nowide::cerr << "FEHLER: unbekannter Fehler" << std::endl;
        schreibe_bericht(E_SLICEN, "unbekannter Fehler");
        return E_SLICEN;
    }
}
