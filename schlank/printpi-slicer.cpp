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
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/Platform.hpp"
#include "libslic3r/Log.hpp"
#include "libslic3r/LocalesUtils.hpp"

#include "nlohmann/json.hpp"

#include "vorschau.hpp"
#include "duesen.hpp"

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
    int code;
    Fehler(int c, const std::string &m) : std::runtime_error(m), code(c) {}
};

// Merktexte der Fähigkeiten, fest im Programm (printpi sucht sie im Programmtext oder in --version/--help).
const char *const FAEHIGKEITEN[] = {"printpi-duesen-v1", printpi::MERKTEXT_DUESEN_GLEICH, printpi::MERKTEXT_DUESEN_MIX,
                                    "printpi-projektwerte-v1", printpi::MERKTEXT_WERKZEUG};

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

std::string faehigkeiten_text()
{
    std::string t;
    for (const char *f : FAEHIGKEITEN) t += (t.empty() ? "" : " ") + std::string(f);
    return t;
}

void version()
{
    std::cout << "printpi-slicer (libslic3r aus Bambu Studio)\n"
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
        "                      \"filamente\" = Werkzeug je Filament; ohne --duesen wie das Bambu-CLI (alle Werkzeuge)\n"
        "  --log N             Protokollstufe 0..5 (Standard 1 = nur Fehler)\n"
        "  --version           Version und Fähigkeiten (Merktexte)\n"
        "  --help              diese Hilfe\n"
        "\n"
        "Ausgabe (stdout): Fertig, Geschaetzte Druckzeit, Filament, Rechenzeit; mit Turm zusätzlich\n"
        "  \"Turm: x0 x1 y0 y1\" (Grundfläche mit Rand, mm). Gesetzte Turm-Position auf einem Teil oder neben dem\n"
        "  Bett = Exit 6\n"
        "\n"
        "Exitcodes: 0 ok, 2 Parameter/Plan ungültig, 3 Profil, 4 Modell, 5 Bett/Platz, 6 Prüfung (Plan passt nicht zu\n"
        "Drucker/Profil/Modell), 7 Slicen, 8 Export, 9 H2C mit mehreren Filamenten ohne --duesen\n"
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

int lauf(int argc, char **argv)
{
    std::string              profil_dir, resources, maschine, prozess, ziel, eingabe, duesen_datei;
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
        else if (a == "--duesen") duesen_datei = wert("--duesen");
        else if (!a.empty() && a[0] == '-') throw Fehler(E_PARAM, "Unbekannte Option: " + a);
        else if (eingabe.empty()) eingabe = a;
        else throw Fehler(E_PARAM, "Version 1 nimmt nur eine Modelldatei: " + a);
    }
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

    // Modell
    bool               hat_platten = false;
    Model              model;
    DynamicPrintConfig projekt_3mf;
    try {
        model = teile_aus_plan ? printpi::lade_teile(*plan) : lade_modell(eingabe, hat_platten, projekt_aus_3mf ? &projekt_3mf : nullptr);
    } catch (const std::invalid_argument &e) {
        throw Fehler(E_MODELL, e.what());
    }
    // Zuordnung Teil -> Filament passt nicht zum Modell: Plan-Prüfung (Exit 6), nicht Modellfehler.
    try {
        if (plan) printpi::ordne_teile_zu(*plan, model, filament_p.size());
    } catch (const std::invalid_argument &e) {
        throw Fehler(E_PRUEFUNG, e.what());
    }
    if (hat_platten)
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
        DynamicPrintConfig werte = projekt_3mf;
        for (const std::string &k : lader.projektwerte().keys()) werte.erase(k);
        wende_projektwerte_an(cfg, werte, "3MF");
        wende_projektwerte_an(cfg, lader.projektwerte(), "Prozessdatei");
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
    std::vector<StringObjectException> warnungen;
    StringObjectException              fehler = print.validate(&warnungen);
    for (const auto &w : warnungen)
        if (!w.string.empty()) boost::nowide::cerr << "Warnung: " << w.string << std::endl;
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
        gcode_pfad = print.export_gcode(gcode_pfad, &result, nullptr);
    } catch (const Fehler &) {
        throw;
    } catch (const std::exception &e) {
        throw Fehler(E_SLICEN, std::string("Slicen fehlgeschlagen: ") + e.what());
    }
    if (plan) {
        // Hat Bambu je Filament die geplante Düse (Größe, Typ, Seite) genommen? Quelle wie group_id in slice_info.config.
        try {
            for (const std::string &h : printpi::pruefe_ergebnis(*plan, result.nozzle_group_result.get(), filament_p.size()))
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
