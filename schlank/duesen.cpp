// printpi-slicer – Düsenplan (T86): mehrere Düsengrößen am H2C (links + Lager rechts) in einem Druck.
// Lizenz: AGPL-3.0 (wie Bambu Studio). Schnittstelle: docs/T86_MEHR_GROESSEN.md
//
// Weg: Bambu Studio 02.09.02.65 kennt eine Düsenliste je Platz (extruder_nozzle_count/_volume_type/_diameter/_slot)
// und den Mehrdurchmesser-Modus (multi_nozzle_diameter_mode, filament_diameter_map). Die Bambu-CLI füllt beim H2C
// nur Anzahl und Typ je Platz, nicht den Durchmesser; dann gilt ein Durchmesser je Extruder. Hier wird die Liste
// vollständig gefüllt, damit jede Düse ihren eigenen Durchmesser hat (has_authoritative_per_slot_nozzle_diameters).
// Für den H2C braucht der Modus zusätzlich den Regelsatz aus patches/t86-mehr/0001.

#include "duesen.hpp"

#include "libslic3r/Utils.hpp"

#include "nlohmann/json.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cmath>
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

    DuesenPlan plan;
    try {
        // ---- Düsen ----
        if (!j.contains("duesen") || !j["duesen"].is_array() || j["duesen"].empty())
            fehler("\"duesen\" fehlt oder ist leer");
        int naechster_rechts = 1;
        std::set<int> belegt;
        for (const auto &e : j["duesen"]) {
            if (!e.is_object()) fehler("jeder Eintrag in \"duesen\" muss ein Objekt sein");
            Duese d;
            d.seite = seite_aus_json(e.value("seite", nlohmann::json()));
            if (!e.contains("durchmesser") || !e["durchmesser"].is_number()) fehler("\"durchmesser\" fehlt");
            d.durchmesser = e["durchmesser"].get<double>();
            if (std::none_of(erlaubte_durchmesser().begin(), erlaubte_durchmesser().end(),
                             [&](double w) { return gleich(w, d.durchmesser); }))
                fehler("Durchmesser " + format_diameter_to_str(d.durchmesser) + " mm nicht erlaubt (0.2, 0.4, 0.6, 0.8)");
            d.typ = typ_aus_text(e.value("typ", std::string("Standard")));
            if (e.contains("platz")) {
                if (!e["platz"].is_number_integer()) fehler("\"platz\" muss eine ganze Zahl sein");
                d.platz = e["platz"].get<int>();
            } else {
                if (d.seite == 0) d.platz = 0;
                else {
                    while (belegt.count(naechster_rechts)) ++naechster_rechts;
                    d.platz = naechster_rechts;
                }
            }
            if (d.seite == 0 && d.platz != 0) fehler("links gibt es nur Platz 0");
            if (d.seite == 1 && d.platz < 1) fehler("rechts beginnen die Plätze bei 1");
            if (!belegt.insert(d.platz).second) fehler("Platz " + std::to_string(d.platz) + " doppelt");
            plan.duesen.push_back(d);
        }
        std::sort(plan.duesen.begin(), plan.duesen.end(),
                  [](const Duese &a, const Duese &b) { return a.seite != b.seite ? a.seite < b.seite : a.platz < b.platz; });

        // ---- Filament -> Platz ----
        if (!j.contains("filamente") || !j["filamente"].is_array() || j["filamente"].empty())
            fehler("\"filamente\" fehlt (je Filament der Platz der Düse, z. B. [0, 1, 2])");
        for (const auto &e : j["filamente"]) {
            int platz = -1;
            if (e.is_number_integer()) platz = e.get<int>();
            else if (e.is_object() && e.contains("platz") && e["platz"].is_number_integer()) platz = e["platz"].get<int>();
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
                fs::path p(e["datei"].get<std::string>());
                if (p.is_relative() && !fs::exists(p)) p = basis / p;
                t.datei    = p.string();
                t.filament = e.value("filament", 1);
                if (t.filament < 1 || size_t(t.filament) > plan.filament_platz.size())
                    fehler("Teil " + t.datei + ": Filament " + std::to_string(t.filament) + " gibt es nicht");
                plan.teile.push_back(t);
            }
            plan.teile_einzeln = j.value("teile_einzeln", false);
        }
        if (j.contains("zuordnung")) {
            if (!j["zuordnung"].is_array()) fehler("\"zuordnung\" muss eine Liste sein");
            for (const auto &e : j["zuordnung"]) {
                Zuordnung z;
                z.objekt   = e.value("objekt", 1);
                z.teil     = e.value("teil", 1);
                z.filament = e.value("filament", 1);
                if (z.filament < 1 || size_t(z.filament) > plan.filament_platz.size())
                    fehler("Zuordnung: Filament " + std::to_string(z.filament) + " gibt es nicht");
                plan.zuordnung.push_back(z);
            }
        }

        // ---- Schichten ----
        plan.schichthoehe = j.value("schichthoehe", 0.0);
        plan.feinbereich  = j.value("feinbereich", 0.0);
        if (plan.schichthoehe < 0. || plan.schichthoehe > 1. || plan.feinbereich < 0. || plan.feinbereich > 1.)
            fehler("\"schichthoehe\"/\"feinbereich\" in mm (0 < h <= 1)");
    } catch (const nlohmann::json::exception &e) {
        fehler(std::string("falscher Wertetyp (") + e.what() + ")");
    }
    return plan;
}

void pruefe_gegen_drucker(const DuesenPlan &plan, const DynamicPrintConfig &cfg, size_t filamente)
{
    const auto *nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter");
    if (nd == nullptr || nd->values.size() != 2)
        fehler("nur für Drucker mit zwei Extrudern (H2C); Profil hat " + std::to_string(nd ? nd->values.size() : 0));
    const auto *max_anzahl = cfg.option<ConfigOptionIntsNullable>("extruder_max_nozzle_count");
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
            fehler(std::string(s == 0 ? "links" : "rechts") + " sind höchstens " + std::to_string(max_s) + " Düse(n) möglich");
    }
    if (plan.filament_platz.size() != filamente)
        fehler("\"filamente\" hat " + std::to_string(plan.filament_platz.size()) + " Einträge, es gibt aber " +
               std::to_string(filamente) + " --filament");
    if (!supports_multi_nozzle_diameter_mode(cfg))
        fehler("Druckermodell \"" + cfg.opt_string("printer_model") +
               "\" hat keinen Mehrdurchmesser-Regelsatz (resources/info/multi_nozzle_rules.json). "
               "Für den H2C nur mit Patch patches/t86-mehr/0001 gebaut.");
}

void wende_duesenplan_an(const DuesenPlan &plan, DynamicPrintConfig &cfg, size_t filamente)
{
    auto &nd = cfg.option<ConfigOptionFloatsNullable>("nozzle_diameter", true)->values;
    std::vector<Duese> duesen = plan.duesen;
    // Links ist immer ein Hotend eingebaut. Fehlt es im Plan, gilt der Profildurchmesser (unbenutzt).
    if (std::none_of(duesen.begin(), duesen.end(), [](const Duese &d) { return d.seite == 0; })) {
        Duese l;
        l.seite = 0; l.platz = 0;
        l.durchmesser = primary_nozzle_diameter(cfg) > 0 ? primary_nozzle_diameter(cfg) : (nd.empty() ? 0.4 : nd.front());
        duesen.insert(duesen.begin(), l);
    }

    // Düsenliste je Platz (flach, links zuerst) – Bambus Struktur, aus der build_nozzle_list_from_extruder_nozzles liest.
    std::vector<int>    anzahl(2, 0), plaetze;
    std::vector<int>    typen;
    std::vector<double> durchmesser;
    std::vector<std::map<NozzleVolumeType, int>> statistik(2);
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

    // Je Extruder: Durchmesser = kleinste Düse der Seite (bestimmt Schichtgrenzen je Extruder), Typ einheitlich oder Hybrid.
    nd.resize(2, nd.empty() ? 0.4 : nd.front());
    auto &nvt = cfg.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values;
    nvt.resize(2, int(nvtStandard));
    for (int s = 0; s < 2; ++s) {
        double kleinste = 0.;
        std::set<int> seitentypen;
        for (const Duese &d : duesen)
            if (d.seite == s) {
                kleinste = kleinste <= 0. ? d.durchmesser : std::min(kleinste, d.durchmesser);
                seitentypen.insert(int(d.typ));
            }
        if (kleinste > 0.) nd[s] = kleinste;
        if (!seitentypen.empty()) nvt[s] = seitentypen.size() == 1 ? *seitentypen.begin() : int(nvtHybrid);
    }

    // Mehrdurchmesser-Modus und Zuordnung Filament -> Seite / Durchmesser / Typ / Platz.
    cfg.set_key_value("multi_nozzle_diameter_mode", new ConfigOptionBool(true));
    cfg.option<ConfigOptionEnum<FilamentMapMode>>("filament_map_mode", true)->value = fmmManual;
    auto &fmap = cfg.option<ConfigOptionInts>("filament_map", true)->values;
    auto &vmap = cfg.option<ConfigOptionInts>("filament_volume_map", true)->values;
    auto &dmap = cfg.option<ConfigOptionStrings>("filament_diameter_map", true)->values;
    auto &nmap = cfg.option<ConfigOptionInts>("filament_nozzle_map", true)->values;
    fmap.assign(filamente, 1);
    vmap.assign(filamente, int(nvtStandard));
    dmap.assign(filamente, std::string());
    nmap.assign(filamente, 0);
    for (size_t i = 0; i < filamente && i < plan.filament_platz.size(); ++i) {
        const Duese *d = duese_auf_platz(duesen, plan.filament_platz[i]);
        if (!d) fehler("Filament " + std::to_string(i + 1) + ": keine Düse auf Platz " + std::to_string(plan.filament_platz[i]));
        fmap[i] = d->seite + 1;
        vmap[i] = int(d->typ);
        dmap[i] = format_diameter_to_str(d->durchmesser);
        nmap[i] = d->platz; // nur Auskunft: bei fmmManual wählt Bambus Gruppierung die Düse passender Größe/Typ auf der Seite
    }

    if (plan.schichthoehe > 0.) cfg.set_key_value("layer_height", new ConfigOptionFloat(plan.schichthoehe));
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

void ordne_teile_zu(const DuesenPlan &plan, Model &model)
{
    for (const Zuordnung &z : plan.zuordnung) {
        if (z.objekt < 1 || size_t(z.objekt) > model.objects.size())
            fehler("Zuordnung: Objekt " + std::to_string(z.objekt) + " gibt es nicht (" + std::to_string(model.objects.size()) + " Objekte)");
        ModelObject *o = model.objects[z.objekt - 1];
        if (z.teil < 1 || size_t(z.teil) > o->volumes.size())
            fehler("Zuordnung: Objekt " + std::to_string(z.objekt) + " hat kein Teil " + std::to_string(z.teil));
        o->volumes[z.teil - 1]->config.set("extruder", z.filament);
    }
    // Jedes benutzte Filament muss eine Düse haben (Filament-Nummer im Bereich).
    for (const ModelObject *o : model.objects)
        for (const ModelVolume *v : o->volumes) {
            if (!v->is_model_part()) continue;
            int f = filament_des_teils(*o, *v);
            if (size_t(f) > plan.filament_platz.size())
                fehler("Objekt \"" + o->name + "\" nutzt Filament " + std::to_string(f) + ", \"filamente\" kennt nur " +
                       std::to_string(plan.filament_platz.size()));
        }
}

std::vector<std::string> setze_feinbereich(const DuesenPlan &plan, Model &model)
{
    std::vector<std::string> meldungen;
    if (plan.feinbereich <= 0.) return meldungen;
    auto durchmesser_von = [&plan](int filament) {
        const Duese *d = duese_auf_platz(plan.duesen, plan.filament_platz.at(size_t(filament - 1)));
        return d ? d->durchmesser : 0.;
    };
    double fein = 0.;
    for (const ModelObject *o : model.objects)
        for (const ModelVolume *v : o->volumes)
            if (v->is_model_part()) {
                double d = durchmesser_von(filament_des_teils(*o, *v));
                if (d > 0.) fein = fein <= 0. ? d : std::min(fein, d);
            }
    if (fein <= 0.) return meldungen;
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
        for (const auto &b : zusammen) {
            ModelConfig &bereich = o->layer_config_ranges[t_layer_height_range(b.first, b.second)];
            bereich.set("layer_height", plan.feinbereich);
            std::ostringstream m;
            m << "Feinbereich " << o->name << ": Z " << b.first << " – " << b.second << " mm, Schichthöhe " << plan.feinbereich
              << " mm (Düse " << format_diameter_to_str(fein) << ")";
            meldungen.push_back(m.str());
        }
    }
    return meldungen;
}

std::string plan_text(const DuesenPlan &plan, const DynamicPrintConfig &cfg)
{
    std::ostringstream t;
    t << "Düsenplan (Mehrdurchmesser-Modus):\n";
    for (const Duese &d : plan.duesen)
        t << "  Platz " << d.platz << " " << (d.seite == 0 ? "links " : "rechts") << " " << format_diameter_to_str(d.durchmesser)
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
    // Erwartung nach Bambus Regeln (PrintConfig.cpp layer_grid_*, AdaptiveLayerMerge.cpp adaptive_layer_band_size);
    // die echten Höhen zeigt erst der G-Code.
    const double primaer = primary_nozzle_diameter(cfg);
    const double hoehe   = cfg.has("layer_height") ? cfg.opt_float("layer_height") : 0.;
    if (primaer > 0. && hoehe > 0. && !benutzt.empty()) {
        const int    teilung = std::max(1, int(primaer / 0.2 + 0.5));
        const double raster  = hoehe / teilung;
        const double kleinste = *benutzt.begin();
        t << "  Schichtraster " << raster << " mm (Prozess " << hoehe << " mm / " << teilung << ")\n";
        for (double d : benutzt) {
            const double min_h = 0.2 * d, max_h = 0.7 * d;
            int band = std::max(1, int(std::floor(d / kleinste + 0.5)));
            while (band * raster + 1e-9 < min_h) ++band;
            while (band > 1 && band * raster > max_h + 1e-9) --band;
            const double h = band * raster;
            t << "  erwartet Düse " << format_diameter_to_str(d) << ": " << band << " x " << raster << " = " << h
              << " mm (Fenster " << min_h << "–" << max_h << ")" << (h + 1e-9 < min_h || h > max_h + 1e-9 ? "  WARNUNG: außerhalb" : "")
              << "\n";
        }
    }
    if (plan.feinbereich > 0.) t << "  Feinbereich: " << plan.feinbereich << " mm im Z-Bereich der feinsten Düse\n";
    return t.str();
}

} // namespace printpi
