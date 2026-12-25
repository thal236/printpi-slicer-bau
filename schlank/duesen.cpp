// printpi-slicer – Düsenplan (T86): Düsen am H2C (links + Lager rechts) je Platz belegen.
// Lizenz: AGPL-3.0 (wie Bambu Studio). Schnittstelle: docs/T86_MEHR_GROESSEN.md (Abschnitt „Gleiche Größe“)
//
// Gleiche Größe (Modus je_filament / auto_spuelen, Hauptfall): Düsenliste je Platz füllen und
// filament_map_mode = "Nozzle Manual" mit filament_nozzle_map = Düsenindex (= Platz) bzw. "Auto For Flush".
// Das geht in Bambu 02.09.02.65 ohne Mehrdurchmesser-Modus (Print.cpp resolve_manual_nozzle_map,
// ToolOrdering.cpp get_recommended_filament_maps Zweig fmmNozzleManual), also ohne Regelsatz/Patch 0001.
//
// Mehrere Größen (Modus mehrdurchmesser): Bambu Studio 02.09.02.65 kennt eine Düsenliste je Platz (extruder_nozzle_count/_volume_type/_diameter/_slot)
// und den Mehrdurchmesser-Modus (multi_nozzle_diameter_mode, filament_diameter_map). Die Bambu-CLI füllt beim H2C
// nur Anzahl und Typ je Platz, nicht den Durchmesser; dann gilt ein Durchmesser je Extruder. Hier wird die Liste
// vollständig gefüllt, damit jede Düse ihren eigenen Durchmesser hat (has_authoritative_per_slot_nozzle_diameters).
// Für den H2C braucht der Modus zusätzlich den Regelsatz aus patches/0001 (pp4: im normalen Bau).
// Der Modus gilt nur, wenn der Plan ausdrücklich "modus": "mehrdurchmesser" sagt; ohne "modus" gilt je_filament.
//
// Düsentyp (pp4): Standard und High Flow je Düse. Bambu wählt die Profilvarianten (Drucker/Prozess/Filament) schon in
// construct_full_config nach nozzle_volume_type, extruder_nozzle_stats und Typ je Filament; setze_typen_vorab liefert
// diese Werte vorher (nur bei Typen außer Standard, damit Standard-Pläne unverändert bleiben).
//
// Filamentweiche (Track Switch, pp4): "filamentweiche": true setzt wie Bambu Studio bei verbundener, bereiter Weiche
// has_filament_switcher und enable_filament_dynamic_map (Plater.cpp: beide = is_fila_switch_ready()).

#include "duesen.hpp"

#include "libslic3r/LocalesUtils.hpp"
#include "libslic3r/Utils.hpp"

#include "nlohmann/json.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

using namespace Slic3r;
namespace fs = boost::filesystem;

namespace printpi {
namespace {

[[noreturn]] void fehler(const std::string &text) { throw std::invalid_argument("Düsenplan: " + text); }

bool gleich(double a, double b) { return std::abs(a - b) < 1e-3; }

Modus modus_aus_text(const std::string &text)
{
    if (text == "je_filament") return Modus::JeFilament;
    if (text == "auto_spuelen" || text == "auto") return Modus::AutoSpuelen; // "auto": so sendet es printpi
    if (text == "mehrdurchmesser") return Modus::Mehrdurchmesser;
    fehler("unbekannter \"modus\": \"" + text + "\" (erlaubt: je_filament, auto_spuelen bzw. auto, mehrdurchmesser)");
}

// Nur bekannte Schlüssel: ein Tippfehler (z. B. "filament_weiche") würde sonst still übergangen.
void nur_bekannte(const nlohmann::json &e, std::initializer_list<const char *> namen, const std::string &wo)
{
    for (auto it = e.begin(); it != e.end(); ++it) {
        bool ok = false;
        for (const char *n : namen) ok = ok || it.key() == n;
        if (!ok) {
            std::string liste;
            for (const char *n : namen) liste += std::string(liste.empty() ? "" : ", ") + n;
            fehler("unbekannter Schlüssel \"" + it.key() + "\" " + wo + " (erlaubt: " + liste + ")");
        }
    }
}

// Ganze Zahl aus einem JSON-Objekt, vorab auf Typ und Bereich geprüft (nlohmann würde 1.5 still zu 1 machen).
int ganzzahl(const nlohmann::json &e, const char *name, int standard, int min, int max)
{
    if (!e.contains(name) || e[name].is_null()) return standard;
    if (!e[name].is_number_integer()) fehler(std::string("\"") + name + "\" muss eine ganze Zahl sein");
    const long long w = e[name].get<long long>();
    if (w < min || w > max)
        fehler(std::string("\"") + name + "\" = " + std::to_string(w) + " außerhalb " + std::to_string(min) + "–" + std::to_string(max));
    return int(w);
}

std::string seite_text(int seite) { return seite == 0 ? "links" : seite == 1 ? "rechts" : "ohne Seite"; }

bool alle_gleich_gross(const std::vector<Duese> &duesen)
{
    return std::all_of(duesen.begin(), duesen.end(), [&](const Duese &d) { return gleich(d.durchmesser, duesen.front().durchmesser); });
}

const std::vector<double> &erlaubte_durchmesser()
{
    // Werte, für die multi_nozzle_rules.json Regeln hat (H2D/H2C).
    static const std::vector<double> werte{0.2, 0.4, 0.6, 0.8};
    return werte;
}

NozzleVolumeType typ_aus_text(const std::string &text)
{
    const auto &namen = ConfigOptionEnum<NozzleVolumeType>::get_enum_values();
    auto it = namen.find(text);
    if (it == namen.end() || NozzleVolumeType(it->second) == nvtHybrid) {
        std::string liste;
        for (const auto &[n, v] : namen)
            if (NozzleVolumeType(v) != nvtHybrid) liste += (liste.empty() ? "" : ", ") + n;
        fehler("unbekannter Düsentyp \"" + text + "\" (erlaubt: " + liste + ")");
    }
    return NozzleVolumeType(it->second);
}

std::string typ_text(NozzleVolumeType t)
{
    for (const auto &[n, v] : ConfigOptionEnum<NozzleVolumeType>::get_enum_values())
        if (NozzleVolumeType(v) == t) return n;
    return "?";
}

int seite_aus_json(const nlohmann::json &j)
{
    if (j.is_number_integer()) {
        int s = j.get<int>();
        if (s == 1 || s == 2) return s - 1;
    } else if (j.is_string()) {
        std::string s = j.get<std::string>();
        if (s == "links" || s == "left" || s == "L") return 0;
        if (s == "rechts" || s == "right" || s == "R") return 1;
    }
    fehler("\"seite\" muss \"links\"/\"rechts\" oder 1/2 sein");
}

const Duese *duese_auf_platz(const std::vector<Duese> &duesen, int platz)
{
    for (const Duese &d : duesen)
        if (d.platz == platz) return &d;
    return nullptr;
}

// Filament (1-basiert) eines Volumens: eigenes "extruder", sonst das des Objekts, sonst 1.
int filament_des_teils(const ModelObject &o, const ModelVolume &v)
{
    if (v.config.has("extruder") && v.config.opt_int("extruder") > 0) return v.config.opt_int("extruder");
    if (o.config.has("extruder") && o.config.opt_int("extruder") > 0) return o.config.opt_int("extruder");
    return 1;
}

} // namespace

// Projektwerte je Filament. Ohne Projektdatei kommen sie aus PresetBundle::project_config mit Platz für 1 Filament
// (filament_colour) bzw. 4 Filamente an 1 Extruder (flush_volumes_matrix). Bambu zählt die Filamente aber über
// filament_colour (ToolOrdering::get_recommended_filament_maps: filament_nums = filament_colour.size()); sonst bricht
// das Slicen mit „grouping result does not cover filament 1“ ab. Auffüllen wie
// PresetBundle::update_multi_material_filament_presets: Spülmenge je Paar = flush_volumes_vector (Standard 140 + 140).
void ergaenze_projekt_je_filament(DynamicPrintConfig &cfg, size_t n) // auch ohne Düsenplan (printpi-slicer.cpp)
{
    if (n == 0) return;
    static const char *const farben[] = {"#FFFFFF", "#000000", "#C12E1F", "#0A2989", "#F4EE2A", "#00AE42", "#FF6A13", "#8E9089"};
    auto &farbe = cfg.option<ConfigOptionStrings>("filament_colour", true)->values;
    auto &mehr  = cfg.option<ConfigOptionStrings>("filament_multi_colour", true)->values;
    auto &art   = cfg.option<ConfigOptionStrings>("filament_colour_type", true)->values;
    for (size_t i = farbe.size(); i < n; ++i) farbe.push_back(farben[i % 8]);
    farbe.resize(n);
    for (size_t i = mehr.size(); i < n; ++i) mehr.push_back(farbe[i]);
    mehr.resize(n);
    art.resize(n, "1");

    const auto  *nd     = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter");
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

const char *modus_text(Modus m)
{
    switch (m) {
    case Modus::JeFilament: return "je_filament";
    case Modus::AutoSpuelen: return "auto_spuelen";
    case Modus::Mehrdurchmesser: return "mehrdurchmesser";
    }
    return "?";
}

DuesenPlan lese_duesenplan(const std::string &pfad)
{
    nlohmann::json j;
    try {
        boost::nowide::ifstream ifs(pfad);
        if (!ifs) fehler("Datei nicht lesbar: " + pfad);
        ifs >> j;
    } catch (const nlohmann::json::exception &e) {
        fehler(std::string("kein gültiges JSON (") + e.what() + ")");
    }
    if (!j.is_object()) fehler("Wurzel muss ein JSON-Objekt sein");
    nur_bekannte(j, {"duesen", "modus", "filamente", "teile", "teile_einzeln", "zuordnung", "schichthoehe", "feinbereich",
                     "filamentweiche"}, "im Plan");

    DuesenPlan plan;
    try {
        // ---- Düsen ----
        if (!j.contains("duesen") || !j["duesen"].is_array() || j["duesen"].empty())
            fehler("\"duesen\" fehlt oder ist leer");
        int naechster_rechts = 1, naechstes_werkzeug = 0;
        std::set<int> belegt;
        for (const auto &e : j["duesen"]) {
            if (!e.is_object()) fehler("jeder Eintrag in \"duesen\" muss ein Objekt sein");
            nur_bekannte(e, {"seite", "platz", "durchmesser", "typ"}, "in \"duesen\"");
            Duese d;
            // "seite" fehlt: Werkzeugwechsler (H3C/P3C, ein Extruder); geprüft in pruefe_gegen_drucker.
            d.seite = e.contains("seite") && !e["seite"].is_null() ? seite_aus_json(e["seite"]) : -1;
            if (!e.contains("durchmesser") || !e["durchmesser"].is_number()) fehler("\"durchmesser\" fehlt");
            d.durchmesser = e["durchmesser"].get<double>();
            if (std::none_of(erlaubte_durchmesser().begin(), erlaubte_durchmesser().end(),
                             [&](double w) { return gleich(w, d.durchmesser); }))
                fehler("Durchmesser " + format_diameter_to_str(d.durchmesser) + " mm nicht erlaubt (0.2, 0.4, 0.6, 0.8)");
            d.typ = typ_aus_text(e.value("typ", std::string("Standard")));
            if (e.contains("platz") && !e["platz"].is_null()) {
                d.platz = ganzzahl(e, "platz", 0, 0, 99);
            } else {
                if (d.seite == 0) d.platz = 0;
                else if (d.seite < 0) {
                    // Werkzeugwechsler: nächster freier Platz ab 0
                    while (belegt.count(naechstes_werkzeug)) ++naechstes_werkzeug;
                    d.platz = naechstes_werkzeug;
                } else {
                    while (belegt.count(naechster_rechts)) ++naechster_rechts;
                    d.platz = naechster_rechts;
                }
            }
            // "links nur Platz 0" / "rechts ab 1" gilt nur beim H2C (zwei Extruder): pruefe_gegen_drucker.
            if (!belegt.insert(d.platz).second) fehler("Platz " + std::to_string(d.platz) + " doppelt");
            plan.duesen.push_back(d);
        }
        std::sort(plan.duesen.begin(), plan.duesen.end(),
                  [](const Duese &a, const Duese &b) { return a.seite != b.seite ? a.seite < b.seite : a.platz < b.platz; });

        // ---- Modus ----
        // Ohne Angabe: je_filament. Mehrdurchmesser nur ausdrücklich (pp4), damit bisherige Pläne unverändert bleiben.
        if (j.contains("modus") && !j["modus"].is_null()) {
            if (!j["modus"].is_string()) fehler("\"modus\" muss ein Text sein");
            plan.modus = modus_aus_text(j["modus"].get<std::string>());
        } else
            plan.modus = Modus::JeFilament;
        if (plan.modus != Modus::Mehrdurchmesser && !alle_gleich_gross(plan.duesen)) {
            std::set<std::string> groessen;
            for (const Duese &d : plan.duesen) groessen.insert(format_diameter_to_str(d.durchmesser));
            std::string liste;
            for (const std::string &g : groessen) liste += (liste.empty() ? "" : ", ") + g;
            fehler(std::string("Modus ") + modus_text(plan.modus) + " geht nur mit Düsen gleicher Größe, der Plan hat " + liste +
                   " mm. Für verschiedene Größen \"modus\": \"mehrdurchmesser\" senden");
        }
        // auto_spuelen am H2C: linke Düse muss im Plan stehen (geprüft in pruefe_gegen_drucker, dort ist der Drucker bekannt).

        // ---- Filament -> Platz ----
        // "filamente": null (so sendet es printpi bei auto) gilt wie weggelassen.
        const bool hat_filamente = j.contains("filamente") && !j["filamente"].is_null();
        if (plan.modus == Modus::AutoSpuelen && hat_filamente)
            fehler("im Modus auto_spuelen kein \"filamente\" angeben – Bambu wählt die Düsen selbst (wenig Spülen)");
        if (plan.modus == Modus::Mehrdurchmesser && (!hat_filamente || !j["filamente"].is_array() || j["filamente"].empty()))
            fehler("\"filamente\" fehlt (je Filament der Platz der Düse, z. B. [0, 1, 2])");
        if (hat_filamente && (!j["filamente"].is_array() || j["filamente"].empty()))
            fehler("\"filamente\" muss eine nicht leere Liste sein (oder weglassen: je Filament der Reihe nach eine eigene Düse)");
        for (const auto &e : hat_filamente ? j["filamente"] : nlohmann::json::array()) {
            int platz = -1;
            if (e.is_number_integer()) {
                const long long w = e.get<long long>();
                platz = w < 0 || w > 99 ? -1 : int(w);
            } else if (e.is_object() && e.contains("platz")) {
                nur_bekannte(e, {"platz"}, "in \"filamente\"");
                platz = ganzzahl(e, "platz", -1, 0, 99);
            }
            else fehler("Einträge in \"filamente\" sind Platznummern oder {\"platz\": n}");
            if (!duese_auf_platz(plan.duesen, platz))
                fehler("Filament " + std::to_string(plan.filament_platz.size() + 1) + ": keine Düse auf Platz " + std::to_string(platz));
            plan.filament_platz.push_back(platz);
        }

        // ---- Teile ----
        if (j.contains("teile")) {
            if (!j["teile"].is_array()) fehler("\"teile\" muss eine Liste sein");
            fs::path basis = fs::path(pfad).parent_path();
            for (const auto &e : j["teile"]) {
                Teil t;
                if (!e.is_object() || !e.contains("datei") || !e["datei"].is_string()) fehler("Teil ohne \"datei\"");
                nur_bekannte(e, {"datei", "filament"}, "in \"teile\"");
                fs::path p(e["datei"].get<std::string>());
                if (p.is_relative() && !fs::exists(p)) p = basis / p;
                t.datei    = p.string();
                t.filament = ganzzahl(e, "filament", 1, 1, 64);
                plan.teile.push_back(t);
            }
            if (j.contains("teile_einzeln") && !j["teile_einzeln"].is_null() && !j["teile_einzeln"].is_boolean())
                fehler("\"teile_einzeln\" muss true oder false sein");
            plan.teile_einzeln = j.contains("teile_einzeln") && j["teile_einzeln"].is_boolean() && j["teile_einzeln"].get<bool>();
        }
        if (j.contains("zuordnung")) {
            if (!j["zuordnung"].is_array()) fehler("\"zuordnung\" muss eine Liste sein");
            for (const auto &e : j["zuordnung"]) {
                if (!e.is_object()) fehler("jeder Eintrag in \"zuordnung\" muss ein Objekt sein");
                nur_bekannte(e, {"objekt", "teil", "filament"}, "in \"zuordnung\"");
                Zuordnung z;
                z.objekt   = ganzzahl(e, "objekt", 1, 1, 100000);
                z.teil     = ganzzahl(e, "teil", 1, 1, 100000);
                z.filament = ganzzahl(e, "filament", 1, 1, 64);
                plan.zuordnung.push_back(z);
            }
        }

        // ---- Schichten ----
        // null gilt wie weggelassen (wie bei "modus", "filamente", "filamentweiche").
        auto zahl_oder_null = [&j](const char *name) {
            if (!j.contains(name) || j[name].is_null()) return 0.0;
            if (!j[name].is_number()) fehler(std::string("\"") + name + "\" muss eine Zahl (mm) sein");
            return j[name].get<double>();
        };
        plan.schichthoehe = zahl_oder_null("schichthoehe");
        if (j.contains("feinbereich") && j["feinbereich"].is_string()) {
            if (j["feinbereich"].get<std::string>() != "auto") fehler("\"feinbereich\" ist eine Zahl (mm) oder \"auto\"");
            plan.feinbereich_auto = true;
        } else
            plan.feinbereich = zahl_oder_null("feinbereich");
        if (plan.schichthoehe < 0. || plan.schichthoehe > 1. || plan.feinbereich < 0. || plan.feinbereich > 1.)
            fehler("\"schichthoehe\"/\"feinbereich\" in mm (0 < h <= 1)");
        if ((plan.feinbereich > 0. || plan.feinbereich_auto) && plan.modus != Modus::Mehrdurchmesser)
            fehler("\"feinbereich\" nur bei mehreren Größen (modus mehrdurchmesser); bei gleicher Größe \"schichthoehe\" nutzen");

        // ---- Filamentweiche ----
        if (j.contains("filamentweiche") && !j["filamentweiche"].is_null()) {
            if (!j["filamentweiche"].is_boolean()) fehler("\"filamentweiche\" muss true oder false sein");
            plan.filamentweiche = j["filamentweiche"].get<bool>();
        }
    } catch (const nlohmann::json::exception &e) {
        fehler(std::string("falscher Wertetyp (") + e.what() + ")");
    }
    return plan;
}

// Werkzeugwechsler (H3C/P3C): ein Extruder, Düsenlager mit mehreren Werkzeugen (handle_hotend_as_extruder).
// Bambu Studio 02.09.02.65 behandelt sie mit derselben Düsenliste je Platz wie den H2C, nur liegen alle Plätze am
// Extruder 1 (MultiNozzleUtils.cpp build_nozzle_list_from_extruder_nozzles: extruder_id = 0 bei
// is_single_ext_multi_nozzle); Zuordnung Filament -> Werkzeug über filament_nozzle_map (Nozzle Manual,
// ToolOrdering.cpp get_recommended_filament_maps) oder Bambus Gruppierung (Auto For Flush).
// Platz ams_nozzle_idx (H3C/P3C: 0) ist das Werkzeug am AMS (mehrere Filamente, gespült); jedes andere Werkzeug
// hält genau 1 Filament (ToolOrdering.cpp: per_nozzle_capacity = 1 für „fixed nozzle“).
void pruefe_werkzeugwechsler(DuesenPlan &plan, const DynamicPrintConfig &cfg, size_t filamente)
{
    plan.werkzeugwechsler = true;
    const auto *max_anzahl = cfg.option<ConfigOptionIntsNullable>("extruder_max_nozzle_count");
    const int   max_w      = max_anzahl && !max_anzahl->values.empty() && !max_anzahl->is_nil(0) ? max_anzahl->values[0] : 1;
    const std::string modell = cfg.opt_string("printer_model");
    for (Duese &d : plan.duesen) {
        if (d.seite == 1) fehler(modell + " hat nur einen Extruder: \"seite\" weglassen (oder \"links\"), Werkzeuge über \"platz\" 0–" + std::to_string(max_w - 1));
        d.seite = 0;
        if (d.platz < 0 || d.platz >= max_w)
            fehler(modell + ": Werkzeug-Platz " + std::to_string(d.platz) + " gibt es nicht (Plätze 0–" + std::to_string(max_w - 1) + ")");
    }
    std::sort(plan.duesen.begin(), plan.duesen.end(), [](const Duese &a, const Duese &b) { return a.platz < b.platz; });
    const bool mehr = plan.modus == Modus::Mehrdurchmesser;
    if (plan.filamentweiche) fehler("\"filamentweiche\" gibt es nur am H2C");
    if (!mehr && (plan.feinbereich > 0. || plan.feinbereich_auto)) fehler("\"feinbereich\" nur im Modus mehrdurchmesser");
    if (mehr) {
        // pp8: Bambu Studio 02.09.02.65 hat H3C und P3C selbst im Regelsatz (multi_nozzle_rules.json). Die Düse je
        // Filament wählt der Kern dort nach gewähltem Durchmesser (filament_diameter_map) und Fluss
        // (filament_volume_map), nicht nach filament_nozzle_map (ToolOrdering.cpp get_recommended_filament_maps, Zweig
        // fmmNozzleManual + single_ext_multi_nozzle + multi_diameter_mode). Fehlt Kapazität einer Sorte, hängt der Kern
        // „virtuelle“ Düsen an (build_filament_group_context) – die gibt es am Gerät nicht. Darum hier: je Werkzeug
        // genau ein Filament; mehr Filamente als Werkzeuge einer Sorte = Exit 6.
        if (!supports_multi_nozzle_diameter_mode(cfg))
            fehler("Druckermodell \"" + modell + "\" hat keinen Mehrdurchmesser-Regelsatz (resources/info/multi_nozzle_rules.json)");
        if (plan.filament_platz.size() != filamente)
            fehler("\"filamente\" hat " + std::to_string(plan.filament_platz.size()) + " Einträge, es gibt aber " +
                   std::to_string(filamente) + " --filament");
        std::map<int, int> je_platz;
        for (int p : plan.filament_platz) ++je_platz[p];
        for (const auto &[p, n] : je_platz)
            if (n > 1)
                fehler("Modus mehrdurchmesser am Werkzeugwechsler: Werkzeug auf Platz " + std::to_string(p) + " hat " + std::to_string(n) +
                       " Filamente; hier geht nur ein Filament je Werkzeug (Bambu legt sonst Düsen an, die es am Gerät nicht gibt)");
    }
    if (const auto *varianten = cfg.option<ConfigOptionStrings>("extruder_variant_list"); varianten && !varianten->values.empty())
        for (const Duese &d : plan.duesen) {
            bool gefunden = false;
            std::stringstream ss(varianten->values[0]);
            for (std::string v; std::getline(ss, v, ',');)
                if (v == "Direct Drive " + typ_text(d.typ) || v == "Bowden " + typ_text(d.typ)) gefunden = true;
            if (!gefunden)
                fehler("Düsentyp \"" + typ_text(d.typ) + "\" kennt das Profil nicht (Platz " + std::to_string(d.platz) + "; Profil: " +
                       varianten->values[0] + ")");
        }
    if (plan.modus == Modus::AutoSpuelen)
        for (const Duese &d : plan.duesen)
            if (d.typ != plan.duesen.front().typ)
                fehler("Modus auto_spuelen geht nur mit einem Düsentyp für alle Werkzeuge");
    const double profil = primary_nozzle_diameter(cfg);
    if (!mehr && profil > 0. && !gleich(plan.duesen.front().durchmesser, profil))
        fehler("Werkzeuge " + format_diameter_to_str(plan.duesen.front().durchmesser) + " mm, das Druckerprofil ist für " +
               format_diameter_to_str(profil) + " mm. Passendes Profil wählen (z. B. --machine \"" + modell + " " +
               format_diameter_to_str(plan.duesen.front().durchmesser) + " nozzle\")");
    if (plan.modus == Modus::JeFilament) {
        if (plan.filament_platz.empty()) {
            if (filamente > plan.duesen.size())
                fehler("zu viele Filamente für eigene Werkzeuge: " + std::to_string(filamente) + " --filament, aber nur " +
                       std::to_string(plan.duesen.size()) + " Werkzeug(e). Mehr Werkzeuge eintragen, \"filamente\" angeben "
                       "(mehrere Filamente nur auf dem AMS-Werkzeug) oder \"modus\": \"auto_spuelen\"");
            for (size_t i = 0; i < filamente; ++i) plan.filament_platz.push_back(plan.duesen[i].platz);
        } else if (plan.filament_platz.size() != filamente)
            fehler("\"filamente\" hat " + std::to_string(plan.filament_platz.size()) + " Einträge, es gibt aber " +
                   std::to_string(filamente) + " --filament");
        // Mehrere Filamente auf einem Werkzeug nur am AMS-Werkzeug (Bambus Kapazität: sonst 1 Filament je Werkzeug).
        const auto *ams = cfg.option<ConfigOptionInts>("ams_nozzle_idx");
        const int   ams_platz = ams && !ams->values.empty() ? ams->values[0] : -1;
        std::map<int, int> je_platz;
        for (int p : plan.filament_platz) ++je_platz[p];
        for (const auto &[p, n] : je_platz)
            if (n > 1 && p != ams_platz)
                fehler("Werkzeug auf Platz " + std::to_string(p) + " hält nur 1 Filament (hier " + std::to_string(n) + "); mehrere Filamente nur auf dem "
                       "AMS-Werkzeug" + (ams_platz >= 0 ? " (Platz " + std::to_string(ams_platz) + ")" : std::string(" (Profil hat keins)")));
    }
    for (const Teil &t : plan.teile)
        if (size_t(t.filament) > filamente)
            fehler("Teil " + t.datei + ": Filament " + std::to_string(t.filament) + " gibt es nicht (" + std::to_string(filamente) + " --filament)");
    for (const Zuordnung &z : plan.zuordnung)
        if (size_t(z.filament) > filamente)
            fehler("Zuordnung: Filament " + std::to_string(z.filament) + " gibt es nicht (" + std::to_string(filamente) + " --filament)");
}

DuesenPlan werkzeugplan_wie_bambu_cli(const DynamicPrintConfig &cfg)
{
    // Wie das Bambu-Studio-CLI ohne Angaben zur Düsenbelegung (BambuStudio.cpp, „Multi-sub-nozzle machine“):
    // extruder_nozzle_count = extruder_max_nozzle_count, alle Plätze Standard, filament_map_mode = Auto For Flush.
    DuesenPlan plan;
    plan.modus = Modus::AutoSpuelen;
    const auto *max_anzahl = cfg.option<ConfigOptionIntsNullable>("extruder_max_nozzle_count");
    const int   max_w      = max_anzahl && !max_anzahl->values.empty() && !max_anzahl->is_nil(0) ? max_anzahl->values[0] : 1;
    const double d         = primary_nozzle_diameter(cfg);
    for (int i = 0; i < max_w; ++i) {
        Duese w;
        w.seite = -1;
        w.platz = i;
        w.durchmesser = d > 0. ? d : 0.4;
        plan.duesen.push_back(w);
    }
    return plan;
}

void pruefe_gegen_drucker(DuesenPlan &plan, const DynamicPrintConfig &cfg, size_t filamente)
{
    if (is_single_ext_multi_nozzle(cfg)) {
        pruefe_werkzeugwechsler(plan, cfg, filamente);
        return;
    }
    const auto *nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter");
    if (nd == nullptr || nd->values.size() != 2)
        fehler("nur für Drucker mit zwei Extrudern (H2C) oder Werkzeugwechsler (H3C/P3C); Profil hat " +
               std::to_string(nd ? nd->values.size() : 0) + " Extruder ohne Düsenlager");
    for (const Duese &d : plan.duesen) {
        if (d.seite < 0) fehler("\"seite\" fehlt (\"links\"/\"rechts\"), Platz " + std::to_string(d.platz));
        if (d.seite == 0 && d.platz != 0) fehler("links gibt es nur Platz 0");
        if (d.seite == 1 && d.platz < 1) fehler("rechts beginnen die Plätze bei 1");
    }
    if (plan.modus == Modus::AutoSpuelen &&
        std::none_of(plan.duesen.begin(), plan.duesen.end(), [](const Duese &d) { return d.seite == 0; }))
        fehler("im Modus auto_spuelen die linke Düse (seite links, platz 0) mit angeben – Bambu verteilt auch auf sie");
    const auto *max_anzahl = cfg.option<ConfigOptionIntsNullable>("extruder_max_nozzle_count");
    // Ohne Düsenlager (z. B. H2D: je Seite 1 Düse) würde Bambu die Düsenliste je Platz still übergehen.
    bool hat_lager = false;
    if (max_anzahl)
        for (size_t s = 0; s < max_anzahl->values.size(); ++s)
            if (!max_anzahl->is_nil(s) && max_anzahl->values[s] > 1) hat_lager = true;
    if (!hat_lager) {
        // pp8: zwei Extruder mit je einer Düse (H2D, H2D Pro, X2D). Feste Seite je Filament (Bambu „Manual“,
        // filament_map) oder Mehrdurchmesser, wenn Bambu das Modell im Regelsatz hat (H2D, H2D Pro; X2D nicht).
        plan.ohne_lager = true;
        const std::string modell = cfg.opt_string("printer_model");
        if (plan.modus == Modus::AutoSpuelen)
            fehler(modell + " hat kein Düsenlager: \"auto_spuelen\" gibt es dort nicht im Plan – ohne --duesen slicen (Bambu verteilt selbst) "
                   "oder \"je_filament\" mit fester Seite je Filament");
        if (plan.filamentweiche) fehler("\"filamentweiche\" gibt es nur am H2C");
        for (const Duese &d : plan.duesen)
            if (d.seite == 1 && d.platz != 1) fehler(modell + ": rechts gibt es nur Platz 1");
    }
    for (int s = 0; s < 2; ++s) {
        int max_s = 1;
        if (max_anzahl && size_t(s) < max_anzahl->values.size() && !max_anzahl->is_nil(s)) max_s = std::max(1, max_anzahl->values[s]);
        int anzahl = 0;
        for (const Duese &d : plan.duesen)
            if (d.seite == s) {
                ++anzahl;
                if (s == 1 && d.platz > max_s)
                    fehler("rechts hat das Profil nur " + std::to_string(max_s) + " Plätze (Platz " + std::to_string(d.platz) + ")");
            }
        if (anzahl > max_s)
            fehler(seite_text(s) + " sind höchstens " + std::to_string(max_s) + " Düse(n) möglich");
    }
    // Düsentyp je Seite: nur, was das Druckerprofil als Variante kennt (H2C: links Standard/High Flow/E3D High Flow,
    // rechts Standard/High Flow; extruder_variant_list). Sonst würde Bambu still die erste Variante nehmen.
    if (const auto *varianten = cfg.option<ConfigOptionStrings>("extruder_variant_list"))
        for (const Duese &d : plan.duesen) {
            if (size_t(d.seite) >= varianten->values.size()) continue;
            const std::string liste = varianten->values[d.seite];
            bool gefunden = false;
            std::stringstream ss(liste);
            for (std::string v; std::getline(ss, v, ',');)
                if (v == "Direct Drive " + typ_text(d.typ) || v == "Bowden " + typ_text(d.typ)) gefunden = true;
            if (!gefunden)
                fehler("Düsentyp \"" + typ_text(d.typ) + "\" gibt es " + seite_text(d.seite) + " nicht (Platz " + std::to_string(d.platz) +
                       "; Profil kennt dort: " + liste + ")");
        }
    if (plan.modus == Modus::Mehrdurchmesser) {
        if (plan.filament_platz.size() != filamente)
            fehler("\"filamente\" hat " + std::to_string(plan.filament_platz.size()) + " Einträge, es gibt aber " +
                   std::to_string(filamente) + " --filament");
        if (!supports_multi_nozzle_diameter_mode(cfg))
            fehler("Druckermodell \"" + cfg.opt_string("printer_model") +
                   "\" hat keinen Mehrdurchmesser-Regelsatz (resources/info/multi_nozzle_rules.json; Bambu "
                   "führt dort H2D, H2D Pro, H3C, P3C, für den H2C kommt er aus patches/0001). Bei gleich großen Düsen "
                   "\"modus\": \"je_filament\" nutzen.");
    } else {
        // auto_spuelen: Bambu wählt die Seite je Filament erst beim Slicen; die Profilvariante je Filament steht aber
        // schon vorher fest (setze_typen_vorab). Darum dort nur ein Typ für alle Düsen.
        if (plan.modus == Modus::AutoSpuelen)
            for (const Duese &d : plan.duesen)
                if (d.typ != plan.duesen.front().typ)
                    fehler("Modus auto_spuelen geht nur mit einem Düsentyp für alle Düsen (Plan: \"" + typ_text(plan.duesen.front().typ) +
                           "\" und \"" + typ_text(d.typ) + "\"). Gemischte Typen mit \"modus\": \"je_filament\" oder \"mehrdurchmesser\"");
        // Ohne Mehrdurchmesser-Modus nutzt Bambu nur Düsen mit dem Druckdurchmesser des Profils
        // (ToolOrdering.cpp 1986–1993: andere Düsen werden installed = false).
        const double profil = primary_nozzle_diameter(cfg);
        if (profil > 0. && !gleich(plan.duesen.front().durchmesser, profil))
            fehler("Düsen " + format_diameter_to_str(plan.duesen.front().durchmesser) + " mm, das Druckerprofil ist für " +
                   format_diameter_to_str(profil) + " mm. Passendes Profil wählen (z. B. --machine \"Bambu Lab H2C " +
                   format_diameter_to_str(plan.duesen.front().durchmesser) + " nozzle\")");
        if (plan.modus == Modus::JeFilament) {
            if (plan.filament_platz.empty()) {
                // Der Reihe nach: Filament 1 -> erste Düse der Liste (links zuerst), Filament 2 -> zweite …
                if (filamente > plan.duesen.size()) {
                    int l = 0, r = 0;
                    for (const Duese &d : plan.duesen) (d.seite == 0 ? l : r)++;
                    fehler("zu viele Filamente für eigene Düsen: " + std::to_string(filamente) + " --filament, aber nur " +
                           std::to_string(plan.duesen.size()) + " Düse(n) (links " + std::to_string(l) + ", rechts " +
                           std::to_string(r) + "). Mehr Düsen eintragen, \"filamente\" angeben (Düsen teilen, dann wird "
                           "gespült) oder \"modus\": \"auto_spuelen\"");
                }
                for (size_t i = 0; i < filamente; ++i) plan.filament_platz.push_back(plan.duesen[i].platz);
            } else if (plan.filament_platz.size() != filamente)
                fehler("\"filamente\" hat " + std::to_string(plan.filament_platz.size()) + " Einträge, es gibt aber " +
                       std::to_string(filamente) + " --filament");
        }
    }
    for (const Teil &t : plan.teile)
        if (size_t(t.filament) > filamente)
            fehler("Teil " + t.datei + ": Filament " + std::to_string(t.filament) + " gibt es nicht (" + std::to_string(filamente) +
                   " --filament)");
    for (const Zuordnung &z : plan.zuordnung)
        if (size_t(z.filament) > filamente)
            fehler("Zuordnung: Filament " + std::to_string(z.filament) + " gibt es nicht (" + std::to_string(filamente) + " --filament)");
}

bool setze_typen_vorab(const DuesenPlan &plan, DynamicPrintConfig &projekt, std::vector<int> &seiten, std::vector<int> &typen,
                       size_t filamente)
{
    if (std::all_of(plan.duesen.begin(), plan.duesen.end(), [](const Duese &d) { return d.typ == nvtStandard; })) return false;
    // Typen je Seite wie in wende_duesenplan_an (fehlt links im Plan, ist dort ein Standard-Hotend eingebaut).
    // Werkzeugwechsler: nur ein Extruder.
    const int                                    n_ext = plan.werkzeugwechsler ? 1 : 2;
    std::vector<std::map<NozzleVolumeType, int>> statistik(n_ext);
    std::vector<std::set<int>>                   seitentypen(n_ext);
    for (const Duese &d : plan.duesen) {
        ++statistik[d.seite][d.typ];
        seitentypen[d.seite].insert(int(d.typ));
    }
    if (seitentypen[0].empty()) {
        ++statistik[0][nvtStandard];
        seitentypen[0].insert(int(nvtStandard));
    }
    std::vector<int> nvt(n_ext, int(nvtStandard));
    for (int s = 0; s < n_ext; ++s)
        if (!seitentypen[s].empty()) nvt[s] = seitentypen[s].size() == 1 ? *seitentypen[s].begin() : int(nvtHybrid);
    projekt.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = nvt;
    if (print_config_def.has("extruder_nozzle_stats"))
        projekt.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = save_extruder_nozzle_stats_to_string(statistik);
    // Seite und Typ je Filament: daraus wählt construct_full_config die Filament-Variante.
    seiten.assign(filamente, 1);
    typen.assign(filamente, int(plan.duesen.front().typ)); // auto_spuelen: ein Typ für alle Düsen (pruefe_gegen_drucker)
    if (plan.modus != Modus::AutoSpuelen)
        for (size_t i = 0; i < filamente && i < plan.filament_platz.size(); ++i)
            if (const Duese *d = duese_auf_platz(plan.duesen, plan.filament_platz[i])) {
                seiten[i] = d->seite + 1;
                typen[i]  = int(d->typ);
            }
    return true;
}

void wende_duesenplan_an(const DuesenPlan &plan, DynamicPrintConfig &cfg, size_t filamente)
{
    const bool mehr = plan.modus == Modus::Mehrdurchmesser;
    ergaenze_projekt_je_filament(cfg, filamente);
    auto &nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter", true)->values;
    std::vector<Duese> duesen = plan.duesen;
    const int          n_ext  = plan.werkzeugwechsler ? 1 : 2; // Werkzeugwechsler (H3C/P3C): alle Plätze am Extruder 1
    // Links ist immer ein Hotend eingebaut (H2C; beim Werkzeugwechsler stehen nur die Werkzeuge aus dem Plan in der Liste). Fehlt es im Plan, gilt der Profildurchmesser (Typ Standard), unbenutzt.
    // auto_spuelen verlangt die linke Düse ausdrücklich (lese_duesenplan), weil Bambu dorthin verteilen darf.
    if (!plan.werkzeugwechsler && std::none_of(duesen.begin(), duesen.end(), [](const Duese &d) { return d.seite == 0; })) {
        Duese l;
        l.seite = 0; l.platz = 0;
        l.durchmesser = primary_nozzle_diameter(cfg) > 0 ? primary_nozzle_diameter(cfg) : (nd.empty() ? 0.4 : nd.front());
        if (!mehr) l.durchmesser = plan.duesen.front().durchmesser;
        duesen.insert(duesen.begin(), l);
    }

    // Düsenliste je Platz (flach, links zuerst) – Bambus Struktur, aus der build_nozzle_list_from_extruder_nozzles liest.
    // Mit extruder_nozzle_slot gilt: Index in der Düsenliste = Platz = group_id (MultiNozzleUtils.cpp 36–98).
    std::vector<int>    anzahl(n_ext, 0), plaetze;
    std::vector<int>    typen;
    std::vector<double> durchmesser;
    std::vector<std::map<NozzleVolumeType, int>> statistik(n_ext);
    for (const Duese &d : duesen) {
        ++anzahl[d.seite];
        plaetze.push_back(d.platz);
        typen.push_back(int(d.typ));
        durchmesser.push_back(d.durchmesser);
        ++statistik[d.seite][d.typ];
    }
    cfg.option<ConfigOptionInts>("extruder_nozzle_count", true)->values               = anzahl;
    cfg.option<ConfigOptionEnumsGeneric>("extruder_nozzle_volume_type", true)->values = typen;
    cfg.option<ConfigOptionFloats>("extruder_nozzle_diameter", true)->values          = durchmesser;
    cfg.option<ConfigOptionInts>("extruder_nozzle_slot", true)->values                = plaetze;
    if (print_config_def.has("extruder_nozzle_stats"))
        cfg.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = save_extruder_nozzle_stats_to_string(statistik);

    // Je Extruder: Durchmesser = kleinste Düse der Seite (bei gleicher Größe = Profilwert), Typ einheitlich oder Hybrid.
    nd.resize(n_ext, nd.empty() ? 0.4 : nd.front());
    auto &nvt = cfg.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values;
    nvt.resize(n_ext, int(nvtStandard));
    for (int s = 0; s < n_ext; ++s) {
        double kleinste = 0.;
        std::set<int> seitentypen;
        for (const Duese &d : duesen)
            if (d.seite == s) {
                kleinste = kleinste <= 0. ? d.durchmesser : std::min(kleinste, d.durchmesser);
                seitentypen.insert(int(d.typ));
            }
        // Werkzeugwechsler: nozzle_diameter bleibt der Wert des Druckerprofils (so rechnet der Kern dort: „nozzle_diameter
        // stays on the printer preset's value“, ToolOrdering.cpp validate_manual_diameter_or_throw); die Größen stehen
        // je Platz in extruder_nozzle_diameter.
        if (kleinste > 0. && !plan.werkzeugwechsler) nd[s] = kleinste;
        if (!seitentypen.empty()) nvt[s] = seitentypen.size() == 1 ? *seitentypen.begin() : int(nvtHybrid);
    }

    cfg.set_key_value("multi_nozzle_diameter_mode", new ConfigOptionBool(mehr));
    auto &fmap = cfg.option<ConfigOptionInts>("filament_map", true)->values;
    auto &vmap = cfg.option<ConfigOptionInts>("filament_volume_map", true)->values;
    auto &nmap = cfg.option<ConfigOptionInts>("filament_nozzle_map", true)->values;
    auto &dmap = cfg.option<ConfigOptionStrings>("filament_diameter_map", true)->values;
    fmap.assign(filamente, 1);
    vmap.assign(filamente, int(nvtStandard));
    nmap.assign(filamente, 0);
    // Durchmesser je Filament: im Mehrdurchmesser-Modus die Auswahl, sonst überall die eine Größe (dann liest
    // nozzle_diameter_for_filament nicht nozzle_diameter[Filament-Nummer], PrintConfig.cpp 621–641).
    dmap.assign(filamente, format_diameter_to_str(plan.duesen.front().durchmesser));

    if (plan.modus == Modus::AutoSpuelen) {
        // Bambus Gruppierung (FilamentGroup::calc_filament_group_for_flush) verteilt die Filamente auf die Düsen
        // der Liste und schreibt filament_map/_volume_map/_nozzle_map nach dem Slicen zurück.
        cfg.set_key_value("filament_map_mode", new ConfigOptionEnum<FilamentMapMode>(fmmAutoForFlush));
        // Typ je Filament: der eine Typ aller Düsen (pruefe_gegen_drucker; Hybrid ergäbe je Filament
        // „unsupported NozzleVolumeType=2“).
        vmap.assign(filamente, int(duesen.front().typ));
    } else {
        // je_filament: "Nozzle Manual", filament_nozzle_map = Index in der Düsenliste (= Platz). Seite und Typ müssen
        // zur Düse passen, sonst deutet Print::resolve_manual_nozzle_map die Werte als alte Gruppen-Schlüssel um.
        // mehrdurchmesser: "Manual" wie bisher, Düse wählt Bambu nach Seite/Durchmesser/Typ.
        // pp8: Werkzeugwechsler + mehrdurchmesser: "Nozzle Manual" wie die Studio-Oberfläche; der Kern wählt die Düse nach
        // filament_diameter_map/filament_volume_map. Zwei Extruder ohne Lager (H2D, X2D): "Manual" über filament_map.
        const bool nozzle_manual = plan.werkzeugwechsler || (!mehr && !plan.ohne_lager);
        cfg.set_key_value("filament_map_mode", new ConfigOptionEnum<FilamentMapMode>(nozzle_manual ? fmmNozzleManual : fmmManual));
        for (size_t i = 0; i < filamente && i < plan.filament_platz.size(); ++i) {
            const Duese *d = duese_auf_platz(duesen, plan.filament_platz[i]);
            if (!d) fehler("Filament " + std::to_string(i + 1) + ": keine Düse auf Platz " + std::to_string(plan.filament_platz[i]));
            fmap[i] = d->seite + 1;
            vmap[i] = int(d->typ);
            dmap[i] = format_diameter_to_str(d->durchmesser);
            nmap[i] = d->platz;
        }
    }

    if (plan.schichthoehe > 0.) cfg.set_key_value("layer_height", new ConfigOptionFloat(plan.schichthoehe));

    // Filamentweiche: wie Bambu Studio, wenn der verbundene Drucker die Weiche eingebaut und bereit meldet
    // (Plater.cpp: has_filament_switcher = enable_filament_dynamic_map = is_fila_switch_ready()). Wirkung in
    // libslic3r: keine AMS-Grenze je Seite beim Gruppieren (ToolOrdering.cpp), dynamische Düsenzuordnung bei
    // auto_spuelen (Print::is_dynamic_group_reorder, nicht im Mehrdurchmesser-Modus), Turm-/PETG-Sonderwege.
    if (plan.filamentweiche) {
        cfg.set_key_value("has_filament_switcher", new ConfigOptionBool(true));
        cfg.set_key_value("enable_filament_dynamic_map", new ConfigOptionBool(true));
    }
}

Model lade_teile(const DuesenPlan &plan)
{
    Model        model;
    ModelObject *gemeinsam = nullptr;
    for (const Teil &t : plan.teile) {
        Model quelle;
        try {
            quelle = Model::read_from_file(t.datei, nullptr, nullptr, LoadStrategy::LoadModel);
        } catch (const std::exception &e) {
            fehler("Teil nicht lesbar: " + t.datei + " (" + e.what() + ")");
        }
        if (quelle.objects.empty()) fehler("Teil ohne Inhalt: " + t.datei);
        ModelObject *ziel = gemeinsam;
        if (plan.teile_einzeln || ziel == nullptr) {
            ziel       = model.add_object();
            ziel->name = fs::path(t.datei).filename().string();
            if (plan.teile_einzeln) ziel->config.set("extruder", t.filament);
            else gemeinsam = ziel;
        }
        for (const ModelObject *qo : quelle.objects)
            for (const ModelVolume *qv : qo->volumes) {
                ModelVolume *v = ziel->add_volume(qv->mesh(), false);
                v->set_transformation(qv->get_transformation());
                v->name = fs::path(t.datei).stem().string();
                v->config.set("extruder", t.filament);
            }
    }
    for (ModelObject *o : model.objects) {
        o->add_instance();
        o->center_around_origin();
        o->invalidate_bounding_box();
    }
    return model;
}

void ordne_teile_zu(const DuesenPlan &plan, Model &model, size_t filamente)
{
    for (const Zuordnung &z : plan.zuordnung) {
        if (z.objekt < 1 || size_t(z.objekt) > model.objects.size())
            fehler("Zuordnung: Objekt " + std::to_string(z.objekt) + " gibt es nicht (" + std::to_string(model.objects.size()) + " Objekte)");
        ModelObject *o = model.objects[z.objekt - 1];
        if (z.teil < 1 || size_t(z.teil) > o->volumes.size())
            fehler("Zuordnung: Objekt " + std::to_string(z.objekt) + " hat kein Teil " + std::to_string(z.teil));
        o->volumes[z.teil - 1]->config.set("extruder", z.filament);
    }
    // Jedes benutzte Filament muss es geben (und außer bei auto_spuelen eine Düse haben).
    const size_t bekannt = plan.modus == Modus::AutoSpuelen ? filamente : std::min(filamente, plan.filament_platz.size());
    for (const ModelObject *o : model.objects)
        for (const ModelVolume *v : o->volumes) {
            if (!v->is_model_part()) continue;
            int f = filament_des_teils(*o, *v);
            if (size_t(f) > bekannt)
                fehler("Objekt \"" + o->name + "\" nutzt Filament " + std::to_string(f) + ", es gibt nur " + std::to_string(bekannt));
        }
}

namespace {

// Bambu im Mehrdurchmesser-Modus: Schichtraster = Einstellwert / round(Hauptdüse / 0,2), das Raster ist immer an die
// 0,2-Düse gebunden (layer_grid_nozzle_diameter, PrintConfig.cpp 461–469). Jede Düse druckt ein Band aus
// round(d / 0,2) Rasterschichten, verkleinert/vergrößert bis ins Fenster 0,2–0,7 × d (adaptive_layer_band_size,
// AdaptiveLayerMerge.cpp 105–122).
constexpr double ANKER        = 0.2;
constexpr double MIN_EINSTELL = 0.08; // E47: Feinschicht-Einstellwert nie darunter (Teil-Feinbereich: gedruckt 0,04 an
                                      // der 0,2-Düse erlaubt, Nutzerentscheidung 16.12.2026)
constexpr double MIN_GEDRUCKT = 0.08; // einheitlich feine Schicht („bringt nichts“): gedruckt an jeder Düse mindestens
constexpr double EPS          = 1e-4; // wie Slic3r::EPSILON in adaptive_layer_band_size

struct Schicht
{
    double d, raster, h, min_h, max_h;
    int    band;
};

int raster_teilung(const DynamicPrintConfig &cfg) { return std::max(1, int(primary_nozzle_diameter(cfg) / ANKER + 0.5)); }

Schicht gedruckt(double d, double einstell, int teilung)
{
    Schicht s{d, einstell / teilung, 0., 0.2 * d, 0.7 * d, std::max(1, int(std::floor(d / ANKER + 0.5)))};
    while (s.band * s.raster + EPS < s.min_h) ++s.band;
    while (s.band > 1 && s.band * s.raster > s.max_h + EPS) --s.band;
    if (s.band * s.raster + EPS < s.min_h) s.band = 1;
    s.h = s.band * s.raster;
    return s;
}

bool ausserhalb(double h, double min_h, double max_h) { return h + EPS < min_h || h > max_h + EPS; }

std::set<double> plan_groessen(const DuesenPlan &plan)
{
    std::set<double> benutzt;
    for (int platz : plan.filament_platz)
        if (const Duese *d = duese_auf_platz(plan.duesen, platz)) benutzt.insert(d->durchmesser);
    return benutzt;
}

std::string mm(double x) { return float_to_string_decimal_point(std::round(x * 1000.) / 1000.); }

// Fehlertexte für Einstellwert h an allen Größen. fein (Feinbereich, Regel wie bisher): an der feinsten Düse muss
// schon das Raster h / Teilung im Fenster liegen (0,07 -> 0,035 an der 0,2-Düse ist zu fein).
std::vector<std::string> schicht_fehler(const std::set<double> &groessen, double h, int teilung, bool fein,
                                        bool einheitlich = false)
{
    std::vector<std::string> f;
    for (double d : groessen) {
        const Schicht s = gedruckt(d, h, teilung);
        if (ausserhalb(s.h, s.min_h, s.max_h))
            f.push_back("Düse " + format_diameter_to_str(d) + " mm druckt " + mm(s.h) + " mm, Fenster " + mm(s.min_h) + "–" + mm(s.max_h) + " mm");
        else if (fein && d == *groessen.begin() && ausserhalb(s.raster, s.min_h, s.max_h))
            f.push_back("Düse " + format_diameter_to_str(d) + " mm: Schichtraster " + mm(s.raster) + " mm außerhalb " + mm(s.min_h) + "–" +
                        mm(s.max_h) + " mm");
        else if (einheitlich && s.h + EPS < MIN_GEDRUCKT)
            f.push_back("Düse " + format_diameter_to_str(d) + " mm druckt " + mm(s.h) + " mm, unter " + mm(MIN_GEDRUCKT) +
                        " mm (einheitlich feine Schicht)");
    }
    return f;
}

std::string verbinde(const std::vector<std::string> &t)
{
    std::string r;
    for (const std::string &x : t) r += (r.empty() ? "" : "; ") + x;
    return r;
}

std::vector<std::pair<double, double>> je_duese(const std::set<double> &groessen, double h, int teilung)
{
    std::vector<std::pair<double, double>> r;
    for (double d : groessen) r.emplace_back(d, gedruckt(d, h, teilung).h);
    return r;
}

// "feinbereich": "auto" mit den Größen der tatsächlich benutzten Teile. Setzt plan.fein, plan.schichthoehe und
// plan.feinbereich (0 = kein Bereich).
void bestimme_auto(DuesenPlan &plan, const std::set<double> &groessen, int teilung)
{
    FeinErgebnis &e = plan.fein;
    const double vorgabe = plan.schichthoehe; // "schichthoehe" aus dem Plan hat Vorrang
    e = FeinErgebnis();
    plan.feinbereich = 0.;
    if (groessen.empty()) {
        e.hinweis = "kein Feinbereich: keine Teile mit Düse";
        return;
    }
    const double dmin = *groessen.begin();
    std::set<double> grob;
    for (double d : groessen)
        if (!gleich(d, dmin)) grob.insert(d);
    const bool fein = dmin < 0.4 - 1e-3;
    auto suche = [&](double von, double bis, double schritt, bool fein, bool einheitlich = false) {
        for (double h = von; schritt > 0 ? h <= bis + 1e-9 : h >= bis - 1e-9; h += schritt) {
            const double r = std::round(h * 100.) / 100.;
            if (schicht_fehler(groessen, r, teilung, fein, einheitlich).empty()) return r;
        }
        return 0.;
    };
    if (fein && grob.empty()) {
        // Nur die feine Düse: überall die feinste erlaubte Schicht.
        e.feine_duese = dmin;
        e.feinschicht = e.grundschicht = vorgabe > 0. ? vorgabe : suche(MIN_EINSTELL, 1.0, 0.01, true, true);
        e.einheitlich = true;
        e.hinweis     = "Feinbereich bringt nichts: nur die feine Düse benutzt, einheitlich feine Schicht";
    } else {
        // Grundschicht: halbe kleinste grobe Düse (ohne feine Düse: halbe kleinste Düse), abwärts bis alle Düsen
        // im Fenster drucken (z. B. 0,2 + 0,6: 0,3 -> 0,28, sonst druckt die 0,2-Düse 0,15 > 0,14).
        const double start = std::round(0.5 * (fein ? *grob.begin() : dmin) * 100.) / 100.;
        e.grundschicht     = vorgabe > 0. ? vorgabe : suche(start, MIN_EINSTELL, -0.01, false);
        if (e.grundschicht <= 0.)
            fehler("feinbereich auto: keine Grundschicht, mit der alle Düsen im Fenster 0,2–0,7 × Düse drucken");
        if (!fein)
            e.hinweis = "kein Feinbereich: keine Düse kleiner als 0,4 mm benutzt";
        else {
            e.feine_duese = dmin;
            e.feinschicht = suche(MIN_EINSTELL, e.grundschicht, 0.01, true);
            if (e.feinschicht <= 0. || e.grundschicht <= e.feinschicht + 1e-9) {
                e.hinweis = "Feinbereich bringt nichts: die Grundschicht ist an der feinen Düse schon so fein";
                if (e.feinschicht <= 0.) e.feinschicht = e.grundschicht;
            } else
                plan.feinbereich = e.feinschicht;
        }
    }
    plan.schichthoehe = e.grundschicht;
}

} // namespace

std::vector<std::string> pruefe_filamentprofile(const DuesenPlan &plan, const DynamicPrintConfig &cfg,
                                                const std::vector<std::vector<std::string>> &kompatibel)
{
    std::vector<std::string> hinweise;
    const std::string modell = cfg.opt_string("printer_model");
    const auto *varianten = cfg.option<ConfigOptionStrings>("filament_extruder_variant");
    for (size_t i = 0; i < kompatibel.size(); ++i) {
        const Duese *d = nullptr;
        if (plan.modus == Modus::AutoSpuelen) d = &plan.duesen.front(); // dort ein Typ und eine Größe für alle
        else if (i < plan.filament_platz.size()) d = duese_auf_platz(plan.duesen, plan.filament_platz[i]);
        if (!d) continue;
        const std::string nr = "Filament " + std::to_string(i + 1);
        if (plan.modus == Modus::Mehrdurchmesser) {
            const std::string soll = modell + " " + format_diameter_to_str(d->durchmesser) + " nozzle";
            if (kompatibel[i].empty())
                fehler(nr + ": Filamentprofil ohne compatible_printers – Passung zur Düse " + format_diameter_to_str(d->durchmesser) +
                       " mm nicht prüfbar. Profil mit \"" + soll + "\" in compatible_printers wählen");
            if (std::find(kompatibel[i].begin(), kompatibel[i].end(), soll) == kompatibel[i].end())
                fehler(nr + ": Filamentprofil passt nicht zur Düse " + format_diameter_to_str(d->durchmesser) +
                       " mm (compatible_printers ohne \"" + soll + "\"). Profil für diese Düsengröße wählen, z. B. \"… @BBL <Modell> " +
                       format_diameter_to_str(d->durchmesser) + " nozzle\"");
        }
        if (varianten && i < varianten->values.size()) {
            const std::string &v = varianten->values[i];
            if (v != "Direct Drive " + typ_text(d->typ) && v != "Bowden " + typ_text(d->typ))
                fehler(nr + ": Filamentprofil hat keine Variante für Düsentyp \"" + typ_text(d->typ) + "\" (gewählt: \"" + v + "\")");
        }
    }
    return hinweise;
}

void pruefe_schichten(const DuesenPlan &plan, const DynamicPrintConfig &cfg)
{
    // "auto" wird erst mit den geladenen Teilen bestimmt und dort geprüft (setze_feinbereich).
    if (plan.modus != Modus::Mehrdurchmesser || plan.feinbereich_auto) return;
    const std::set<double> groessen = plan_groessen(plan);
    const int              t        = raster_teilung(cfg);
    std::vector<std::string> f = schicht_fehler(groessen, cfg.opt_float("layer_height"), t, false);
    if (!f.empty()) fehler("Schichthöhe " + mm(cfg.opt_float("layer_height")) + " mm: " + verbinde(f) + ". Andere \"schichthoehe\" wählen");
    if (plan.feinbereich > 0.) {
        f = schicht_fehler(groessen, plan.feinbereich, t, true);
        if (!f.empty())
            fehler("\"feinbereich\" " + mm(plan.feinbereich) + " mm: " + verbinde(f) + " (Bambu teilt durch " + std::to_string(t) + ")");
    }
}

std::vector<std::string> setze_feinbereich(DuesenPlan &plan, Model &model, DynamicPrintConfig &cfg)
{
    std::vector<std::string> meldungen;
    if (plan.feinbereich <= 0. && !plan.feinbereich_auto) return meldungen;
    auto durchmesser_von = [&plan](int filament) {
        const size_t i = size_t(filament - 1);
        const Duese *d = i < plan.filament_platz.size() ? duese_auf_platz(plan.duesen, plan.filament_platz[i]) : nullptr;
        return d ? d->durchmesser : 0.;
    };
    // Größen der tatsächlich benutzten Teile (nicht der Plan: ein Filament ohne Teil zählt nicht).
    std::set<double> groessen;
    for (const ModelObject *o : model.objects)
        for (const ModelVolume *v : o->volumes)
            if (v->is_model_part()) {
                const double d = durchmesser_von(filament_des_teils(*o, *v));
                if (d > 0.) groessen.insert(d);
            }
    if (groessen.empty()) return meldungen;
    const int t = raster_teilung(cfg);
    if (plan.feinbereich_auto) {
        bestimme_auto(plan, groessen, t);
        cfg.set_key_value("layer_height", new ConfigOptionFloat(plan.schichthoehe));
    }
    const double grund = cfg.opt_float("layer_height");
    const double fein  = *groessen.begin();

    struct Bereich { ModelObject *o; double von, bis; };
    std::vector<Bereich> alle;
    bool alles_fein = true; // jedes Objekt mit feinem Teil: feiner Bereich >= 90 % seiner Höhe
    if (plan.feinbereich > 0.)
        for (ModelObject *o : model.objects) {
            if (o->instances.empty()) continue;
            const BoundingBoxf3 obj_bb = o->instance_bounding_box(0);
            const Transform3d   inst   = o->instances.front()->get_matrix();
            std::vector<std::pair<double, double>> bereiche;
            for (const ModelVolume *v : o->volumes) {
                if (!v->is_model_part() || !gleich(durchmesser_von(filament_des_teils(*o, *v)), fein)) continue;
                BoundingBoxf3 bb = v->mesh().transformed_bounding_box(inst * v->get_matrix());
                bereiche.emplace_back(std::max(0., bb.min.z() - obj_bb.min.z()), bb.max.z() - obj_bb.min.z());
            }
            if (bereiche.empty()) continue;
            std::sort(bereiche.begin(), bereiche.end());
            std::vector<std::pair<double, double>> zusammen;
            for (const auto &b : bereiche)
                if (!zusammen.empty() && b.first <= zusammen.back().second + 1e-6) zusammen.back().second = std::max(zusammen.back().second, b.second);
                else zusammen.push_back(b);
            double summe = 0.;
            for (const auto &b : zusammen) {
                summe += b.second - b.first;
                alle.push_back({o, b.first, b.second});
            }
            const double hoehe = obj_bb.max.z() - obj_bb.min.z();
            if (hoehe > 0. && summe < 0.9 * hoehe) alles_fein = false;
        }

    if (plan.feinbereich_auto && !alle.empty() && alles_fein) {
        // Feiner Bereich fast über die ganze Höhe: ein Höhenbereich brächte nichts, überall die feine Schicht – dann
        // gedruckt an jeder Düse mindestens 0,08 mm (Nutzerentscheidung 16.12.2026).
        double einheitlich = 0.;
        for (double x = plan.feinbereich; x <= grund + 1e-9 && einheitlich <= 0.; x += 0.01) {
            const double r = std::round(x * 100.) / 100.;
            if (schicht_fehler(groessen, r, t, true, true).empty()) einheitlich = r;
        }
        if (einheitlich <= 0.) einheitlich = grund;
        plan.fein.einheitlich  = true;
        plan.fein.feinschicht  = einheitlich;
        plan.fein.grundschicht = einheitlich;
        plan.fein.hinweis      = "Feinbereich bringt nichts: feine Teile reichen über (fast) die ganze Höhe, einheitlich feine Schicht";
        plan.schichthoehe      = einheitlich;
        plan.feinbereich       = 0.;
        alle.clear();
        cfg.set_key_value("layer_height", new ConfigOptionFloat(plan.schichthoehe));
    }

    // Mehrere Objekte mit Reinigungsturm: Bambu verlangt gleiche Schichthöhen aller Objekte; im Mehrdurchmesser-Modus
    // reicht, dass jede Höhe ein ganzes Vielfaches der kleinsten ist (Print.cpp 1596–1626).
    const bool turm = cfg.has("enable_prime_tower") && cfg.opt_bool("enable_prime_tower");
    if (!alle.empty() && model.objects.size() > 1 && turm) {
        const double v = grund / plan.feinbereich;
        if (std::abs(v - std::round(v)) > 1e-6) {
            const std::string grund_text = "mehrere Objekte mit Reinigungsturm: Bambu verlangt Schichthöhen als ganze Vielfache "
                                           "(Grundschicht " + mm(grund) + " / Feinbereich " + mm(plan.feinbereich) + " mm)";
            if (!plan.feinbereich_auto)
                fehler("\"feinbereich\": " + grund_text + ". Objekte einzeln drucken, \"feinbereich\" weglassen oder als Teiler der "
                       "Grundschicht wählen");
            plan.fein.hinweis = "kein Feinbereich: " + grund_text;
            plan.feinbereich  = 0.;
            alle.clear();
        }
    }

    for (const Bereich &b : alle) {
        ModelConfig &bereich = b.o->layer_config_ranges[t_layer_height_range(b.von, b.bis)];
        bereich.set("layer_height", plan.feinbereich);
        std::ostringstream m;
        m << "Feinbereich " << b.o->name << ": Z " << b.von << " – " << b.bis << " mm, Schichthöhe " << plan.feinbereich
          << " mm (Düse " << format_diameter_to_str(fein) << ")";
        meldungen.push_back(m.str());
        if (plan.feinbereich_auto) {
            plan.fein.aktiv = true;
            plan.fein.bereiche.push_back({b.o->name, b.von, b.bis});
        }
    }

    // Prüfen, was wirklich gilt (Grundschicht, Feinbereich), mit den Größen der Teile.
    const double h = cfg.opt_float("layer_height");
    const bool einh = plan.feinbereich_auto && plan.fein.einheitlich;
    std::vector<std::string> f = schicht_fehler(groessen, h, t, einh, einh);
    if (!f.empty()) fehler("Schichthöhe " + mm(h) + " mm: " + verbinde(f));
    if (plan.feinbereich > 0.) {
        f = schicht_fehler(groessen, plan.feinbereich, t, true);
        if (!f.empty()) fehler("\"feinbereich\" " + mm(plan.feinbereich) + " mm: " + verbinde(f));
    }
    if (plan.feinbereich_auto) {
        plan.fein.grundschicht = h;
        plan.fein.gedruckt_grund = je_duese(groessen, h, t);
        if (plan.feinbereich > 0.) plan.fein.gedruckt_fein = je_duese(groessen, plan.feinbereich, t);
        std::ostringstream m;
        m << "Feinbereich auto: Grundschicht " << mm(h) << " mm (gedruckt";
        for (const auto &[d, g] : plan.fein.gedruckt_grund) m << " " << format_diameter_to_str(d) << ":" << mm(g);
        m << ")";
        if (plan.feinbereich > 0.) {
            m << ", Feinschicht " << mm(plan.feinbereich) << " mm (gedruckt";
            for (const auto &[d, g] : plan.fein.gedruckt_fein) m << " " << format_diameter_to_str(d) << ":" << mm(g);
            m << ")";
        }
        if (!plan.fein.hinweis.empty()) m << " – " << plan.fein.hinweis;
        meldungen.insert(meldungen.begin(), m.str());
    }
    return meldungen;
}

std::string feinbereich_json(const DuesenPlan &plan)
{
    const FeinErgebnis &e = plan.fein;
    auto karte = [](const std::vector<std::pair<double, double>> &v) {
        nlohmann::json j = nlohmann::json::object();
        for (const auto &[d, h] : v) j[format_diameter_to_str(d)] = std::round(h * 1000.) / 1000.;
        return j;
    };
    nlohmann::json j = {{"modus", "auto"},           {"aktiv", e.aktiv},
                        {"einheitlich", e.einheitlich}, {"grundschicht", e.grundschicht},
                        {"feinschicht", e.feinschicht},  {"feine_duese", e.feine_duese},
                        {"gedruckt_grund", karte(e.gedruckt_grund)}, {"gedruckt_fein", karte(e.gedruckt_fein)},
                        {"hinweis", e.hinweis},          {"bereiche", nlohmann::json::array()}};
    for (const FeinBereich &b : e.bereiche) j["bereiche"].push_back({{"objekt", b.objekt}, {"von", b.von}, {"bis", b.bis}});
    return j.dump();
}

std::vector<std::string> pruefe_ergebnis(const DuesenPlan &plan, const MultiNozzleUtils::NozzleGroupResultBase *ergebnis,
                                         size_t filamente, const std::set<unsigned int> *nur_benutzte)
{
    std::vector<std::string> hinweise;
    if (!ergebnis) {
        // Ohne Bambus Gruppierung ist nicht prüfbar, welche Düse gedruckt hat; bei fester Zuordnung ist das ein Fehler.
        if (plan.modus != Modus::AutoSpuelen) fehler("Düsenzuordnung nach dem Slicen fehlt (nozzle_group_result), Plan nicht prüfbar");
        hinweise.push_back("Düsenzuordnung nach dem Slicen nicht verfügbar, ungeprüft");
        return hinweise;
    }
    const bool        wz_mehr = plan.werkzeugwechsler && plan.modus == Modus::Mehrdurchmesser;
    std::map<int, int> belegt; // Werkzeugwechsler + mehrdurchmesser: Düse -> Filament
    for (size_t i = 0; i < filamente; ++i) {
        if (nur_benutzte && nur_benutzte->count(unsigned(i)) == 0) continue;
        const std::string nr = "Filament " + std::to_string(i + 1);
        const Duese *soll = nullptr;
        if (plan.modus != Modus::AutoSpuelen && i < plan.filament_platz.size())
            soll = duese_auf_platz(plan.duesen, plan.filament_platz[i]);
        for (const MultiNozzleUtils::NozzleInfo &n : ergebnis->get_nozzles_for_filament(int(i))) {
            const double d = string_to_double_decimal_point(n.diameter);
            if (wz_mehr) {
                // Der Kern darf gleiche Werkzeuge tauschen, aber keine Düse wählen, die nicht im Plan steht („virtuelle“
                // Düse), und keine zweimal.
                if (!duese_auf_platz(plan.duesen, n.group_id))
                    fehler(nr + ": Bambu wählte Düse " + std::to_string(n.group_id) + ", die nicht im Plan steht (am Gerät nicht vorhanden)");
                auto [it, neu] = belegt.emplace(n.group_id, int(i) + 1);
                if (!neu && it->second != int(i) + 1)
                    fehler(nr + " und Filament " + std::to_string(it->second) + " liegen beide auf Düse " + std::to_string(n.group_id));
            }
            if (soll) {
                if (!gleich(d, soll->durchmesser) || n.volume_type != soll->typ || n.extruder_id != soll->seite)
                    fehler(nr + ": Bambu wählte Düse " + std::to_string(n.group_id) + " (" + n.diameter + " mm " +
                           typ_text(n.volume_type) + ", " + seite_text(n.extruder_id) + "), Plan: Platz " +
                           std::to_string(soll->platz) + " (" + format_diameter_to_str(soll->durchmesser) + " mm " +
                           typ_text(soll->typ) + ", " + seite_text(soll->seite) + ")");
                if (n.group_id != soll->platz)
                    hinweise.push_back(nr + ": Platz " + std::to_string(n.group_id) + " statt " + std::to_string(soll->platz) +
                                       " (gleiche Größe und Art, Bambu tauscht gleiche Düsen)");
            } else {
                // auto_spuelen: Düse muss es im Plan geben (Größe und Typ)
                bool da = false;
                for (const Duese &p : plan.duesen) da = da || (gleich(d, p.durchmesser) && n.volume_type == p.typ);
                if (!da)
                    fehler(nr + ": Bambu wählte Düse " + std::to_string(n.group_id) + " (" + n.diameter + " mm " +
                           typ_text(n.volume_type) + "), die es im Plan nicht gibt");
            }
        }
    }
    return hinweise;
}

std::string plan_text(const DuesenPlan &plan, const DynamicPrintConfig &cfg)
{
    std::ostringstream t;
    t << "Düsenplan (Modus " << modus_text(plan.modus) << "):\n";
    for (const Duese &d : plan.duesen)
        t << "  Platz " << d.platz << " " << (plan.werkzeugwechsler ? "Werkzeug" : d.seite == 0 ? "links " : "rechts") << " "
          << format_diameter_to_str(d.durchmesser)
          << " mm " << typ_text(d.typ) << "\n";
    std::set<double> benutzt;
    for (size_t i = 0; i < plan.filament_platz.size(); ++i) {
        const Duese *d = duese_auf_platz(plan.duesen, plan.filament_platz[i]);
        t << "  Filament " << (i + 1) << " -> Platz " << plan.filament_platz[i];
        if (d) {
            t << " (" << format_diameter_to_str(d->durchmesser) << " mm)";
            benutzt.insert(d->durchmesser);
        }
        t << "\n";
    }
    if (plan.modus == Modus::AutoSpuelen)
        t << "  Filamente -> Düsen: Bambus Gruppierung (Auto For Flush, wenig Spülen); Ergebnis in slice_info.config (group_id)\n";
    if (plan.filamentweiche) t << "  Filamentweiche: ja (has_filament_switcher, enable_filament_dynamic_map)\n";
    // Diagnose: womit libslic3r rechnet (Profilvarianten nach Typ)
    auto ints = [&cfg](const char *k) {
        std::string r;
        if (const auto *o = cfg.option(k)) r = o->serialize();
        return r;
    };
    t << "  Werte: nozzle_volume_type=" << ints("nozzle_volume_type") << " extruder_nozzle_stats=" << ints("extruder_nozzle_stats")
      << " filament_map=" << ints("filament_map") << " filament_volume_map=" << ints("filament_volume_map")
      << " filament_nozzle_map=" << ints("filament_nozzle_map") << " filament_extruder_variant=" << ints("filament_extruder_variant")
      << " print_extruder_variant=" << ints("print_extruder_variant") << "\n";
    if (plan.modus == Modus::JeFilament) {
        std::map<int, std::vector<size_t>> je_platz;
        for (size_t i = 0; i < plan.filament_platz.size(); ++i) je_platz[plan.filament_platz[i]].push_back(i + 1);
        for (const auto &[platz, fil] : je_platz)
            if (fil.size() > 1) {
                t << "  Hinweis: Platz " << platz << " teilen sich Filament";
                for (size_t f : fil) t << " " << f;
                t << " (dort wird gespült)\n";
            }
        return t.str();
    }
    if (plan.modus != Modus::Mehrdurchmesser) return t.str();
    const int    teilung = raster_teilung(cfg);
    const double hoehe   = cfg.has("layer_height") ? cfg.opt_float("layer_height") : 0.;
    if (hoehe > 0.) {
        t << "  Schichtraster " << mm(hoehe / teilung) << " mm (Einstellwert " << mm(hoehe) << " mm / " << teilung << ", Anker 0,2-Düse)\n";
        for (double d : plan_groessen(plan)) {
            const Schicht s = gedruckt(d, hoehe, teilung);
            t << "  erwartet Düse " << format_diameter_to_str(d) << ": " << s.band << " x " << mm(s.raster) << " = " << mm(s.h)
              << " mm (Fenster " << mm(s.min_h) << "–" << mm(s.max_h) << ")" << (ausserhalb(s.h, s.min_h, s.max_h) ? "  außerhalb" : "") << "\n";
        }
    }
    if (plan.feinbereich_auto) t << "  Feinbereich: auto (wird mit den geladenen Teilen bestimmt)\n";
    if (plan.feinbereich > 0.) t << "  Feinbereich: " << plan.feinbereich << " mm im Z-Bereich der feinsten Düse\n";
    return t.str();
}

} // namespace printpi
