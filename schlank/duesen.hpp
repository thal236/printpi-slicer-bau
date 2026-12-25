// printpi-slicer – Düsenplan (T86): Düsen am H2C (links + Lager rechts) je Platz belegen.
// Gleiche Größe: je Filament eine eigene Düse (Bambu "Nozzle Manual") oder automatisch mit wenig Spülen
// ("Auto For Flush"), ohne Mehrdurchmesser-Modus. Mehrere Größen: Mehrdurchmesser-Modus (Patch 0001), nur wenn der
// Plan "modus": "mehrdurchmesser" sagt. Düsentypen Standard/High Flow je Düse (pp4), Filamentweiche (Track Switch).
// Lizenz: AGPL-3.0 (wie Bambu Studio). Beschreibung der Schnittstelle: docs/T86_MEHR_GROESSEN.md
#pragma once

#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/MultiNozzleUtils.hpp"

#include <set>
#include <string>
#include <vector>

namespace printpi {

// Merktext für printpi: steht in --help und --version, damit die Fähigkeit ohne Start erkennbar ist.
inline constexpr const char *MERKTEXT_DUESEN_GLEICH = "printpi-duesen-gleich-v1";
// pp4: verschiedene Größen und Typen (Standard/High Flow) in einem Druck, links ≠ rechts und mehrere Düsen im Lager,
// dazu "filamentweiche" im Plan. Ohne diesen Merktext kann der Slicer nur gleiche Größe und Typ Standard.
inline constexpr const char *MERKTEXT_DUESEN_MIX = "printpi-duesen-mix-v1";

// Wie Filamente auf Düsen kommen.
enum class Modus {
    JeFilament,      // "je_filament": gleiche Größe, Filament -> genau eine Düse (Platz), Bambu "Nozzle Manual"
    AutoSpuelen,     // "auto_spuelen": gleiche Größe, Bambus Gruppierung wählt Düsen nach wenig Spülen ("Auto For Flush")
    Mehrdurchmesser  // "mehrdurchmesser": mehrere Größen, multi_nozzle_diameter_mode (braucht Patch 0001 beim H2C)
};

const char *modus_text(Modus m);

// Eine eingebaute Düse. seite: 0 = links (Extruder 1), 1 = rechts (Extruder 2, Lager); -1 = ohne Angabe im Plan
// (Werkzeugwechsler H3C/P3C: ein Extruder, pruefe_gegen_drucker setzt 0).
// platz: physischer Platz in Bambus flacher Düsenliste (links 0, rechts 1..6), = group_id im G-Code (H…).
struct Duese
{
    int                      seite       = 0;
    int                      platz       = 0;
    double                   durchmesser = 0.4;
    Slic3r::NozzleVolumeType typ         = Slic3r::nvtStandard;
};

// Ein Modellteil aus einer eigenen Datei, gedruckt mit einem Filament (1-basiert, Reihenfolge wie --filament).
struct Teil
{
    std::string datei;
    int         filament = 1;
};

// Zuordnung eines Teils (Volumen) eines geladenen Modells zu einem Filament, alles 1-basiert.
struct Zuordnung
{
    int objekt   = 1;
    int teil     = 1;
    int filament = 1;
};

// Ergebnis des automatischen Feinbereichs ("feinbereich": "auto"), für printpi maschinenlesbar (feinbereich_json).
struct FeinBereich
{
    std::string objekt;
    double      von = 0., bis = 0.; // Z in mm, ab Objektunterkante
};
struct FeinErgebnis
{
    bool                     aktiv       = false; // Höhenbereich(e) gesetzt
    bool                     einheitlich = false; // feiner Bereich fast über die ganze Höhe -> überall feine Schicht
    double                   grundschicht = 0.;
    double                   feinschicht  = 0.;
    double                   feine_duese  = 0.;   // 0 = keine feinere Düse benutzt
    std::vector<FeinBereich> bereiche;
    std::vector<std::pair<double, double>> gedruckt_grund, gedruckt_fein; // je Düsengröße: gedruckte Höhe in mm
    std::string              hinweis;
};

struct DuesenPlan
{
    Modus                  modus = Modus::JeFilament;
    std::vector<Duese>     duesen;          // nach Seite, dann Platz sortiert
    std::vector<int>       filament_platz;  // je Filament (1, 2, …): Platz der Düse, die es druckt (leer bei AutoSpuelen;
                                            // bei JeFilament ohne Angabe von pruefe_gegen_drucker der Reihe nach gefüllt)
    std::vector<Teil>      teile;           // optional: Teile aus eigenen Dateien
    bool                   teile_einzeln = false; // true: jedes Teil ein eigenes Objekt; sonst ein Objekt aus Teilen
    std::vector<Zuordnung> zuordnung;       // optional: Teile eines geladenen Modells (z. B. 3MF) zuordnen
    double                 schichthoehe = 0.; // 0 = aus dem Prozessprofil
    double                 feinbereich  = 0.; // > 0: diese Schichthöhe nur im Z-Bereich der Teile mit der feinsten Düse
    bool                   feinbereich_auto = false; // "feinbereich": "auto" (E47): Grund-/Feinschicht und Bereich selbst wählen
    FeinErgebnis           fein;            // Ergebnis bei feinbereich_auto
    bool                   werkzeugwechsler = false; // gesetzt von pruefe_gegen_drucker: H3C/P3C (ein Extruder, Werkzeuge
                                                     // je Platz, Bambu handle_hotend_as_extruder)
    bool                   ohne_lager = false; // gesetzt von pruefe_gegen_drucker: zwei Extruder mit je einer Düse (H2D,
                                               // H2D Pro, X2D), pp8: Platz 0 = links, Platz 1 = rechts
    bool                   filamentweiche = false; // Filamentweiche (Track Switch) eingebaut und bereit: wie Bambu Studio
                                                   // has_filament_switcher + enable_filament_dynamic_map
};

// pp6: Werkzeugwechsler (H3C/P3C) mit --duesen; ohne Plan wie das Bambu-CLI (alle Plätze, Auto For Flush).
inline constexpr const char *MERKTEXT_WERKZEUG = "printpi-werkzeug-v1";

// pp8: Filamentwechsel je Schicht an Druckern mit mehreren Düsen; Düsenplan an H2D/H2D Pro/X2D (je Seite eine Düse);
// Modus mehrdurchmesser an H3C/P3C und H2D/H2D Pro.
inline constexpr const char *MERKTEXT_DUESEN_WECHSEL = "printpi-duesen-wechsel-v1";

// Plan wie das Bambu-Studio-CLI ohne Düsenangaben beim Werkzeugwechsler: alle Plätze (extruder_max_nozzle_count) mit
// dem Profildurchmesser, Typ Standard, Modus auto_spuelen (Auto For Flush).
DuesenPlan werkzeugplan_wie_bambu_cli(const Slic3r::DynamicPrintConfig &cfg);

// JSON lesen und prüfen. Wirft std::invalid_argument mit deutscher Meldung.
DuesenPlan lese_duesenplan(const std::string &pfad);

// Prüft den Plan gegen das Druckerprofil (Anzahl Plätze je Seite, Durchmesser, Filamentanzahl, beim
// Mehrdurchmesser-Modus der Regelsatz). Bei JeFilament ohne "filamente": jedes Filament bekommt der Reihe nach
// eine eigene Düse. Wirft std::invalid_argument.
void pruefe_gegen_drucker(DuesenPlan &plan, const Slic3r::DynamicPrintConfig &cfg, size_t filamente);

// Düsentyp je Seite vor PresetBundle::construct_full_config: Bambu wählt dort die Profilvarianten (Drucker, Prozess,
// Filament) nach nozzle_volume_type/extruder_nozzle_stats und Typ je Filament. Nur nötig, wenn der Plan einen anderen
// Typ als Standard hat (sonst bleibt alles wie bisher). Gibt true zurück, wenn projekt/seiten/typen gesetzt wurden und
// construct_full_config damit neu aufgerufen werden muss. Nach pruefe_gegen_drucker aufrufen.
bool setze_typen_vorab(const DuesenPlan &plan, Slic3r::DynamicPrintConfig &projekt, std::vector<int> &seiten,
                       std::vector<int> &typen, size_t filamente);

// Schreibt Düsenliste je Platz, Modus und Zuordnung Filament -> Düse in cfg.
void wende_duesenplan_an(const DuesenPlan &plan, Slic3r::DynamicPrintConfig &cfg, size_t filamente);

// Filamentprofile gegen den Plan (nach construct_full_config und wende_duesenplan_an): im Mehrdurchmesser-Modus muss
// compatible_printers jedes Filaments "<Druckermodell> <d> nozzle" seiner Düse enthalten (leer = für alle, nur Hinweis);
// in allen Modi muss die gewählte Profilvariante (filament_extruder_variant) zum Düsentyp passen.
// kompatibel[i] = compatible_printers des Filaments i. Gibt Hinweise zurück, wirft std::invalid_argument.
std::vector<std::string> pruefe_filamentprofile(const DuesenPlan &plan, const Slic3r::DynamicPrintConfig &cfg,
                                                const std::vector<std::vector<std::string>> &kompatibel);

// Schichthöhen im Mehrdurchmesser-Modus (nach wende_duesenplan_an): erwartete Höhe je Düse und Feinbereich müssen im
// Fenster 0,2–0,7 × Düse liegen, sonst std::invalid_argument (vorher nur WARNUNG im Plantext).
void pruefe_schichten(const DuesenPlan &plan, const Slic3r::DynamicPrintConfig &cfg);

// Nach dem Slicen: gewählte Düse je Filament (Bambus Gruppierung, = group_id in slice_info.config) gegen den Plan.
// Andere Größe oder anderer Typ -> std::invalid_argument; nur anderer Platz bei gleicher Größe/Art -> Hinweis.
// nur_benutzte (pp8): wenn gesetzt, werden nur diese Filamente (0-basiert) geprüft. Für ein Filament, das nicht druckt,
// nennt Bambus Gruppierung Düse 0 – das ist keine Wahl. Ohne Angabe wie bisher alle Filamente.
std::vector<std::string> pruefe_ergebnis(const DuesenPlan &plan, const Slic3r::MultiNozzleUtils::NozzleGroupResultBase *ergebnis,
                                         size_t filamente, const std::set<unsigned int> *nur_benutzte = nullptr);

// Lädt plan.teile als ein Objekt (Teile behalten ihre Lage zueinander) oder als einzelne Objekte.
Slic3r::Model lade_teile(const DuesenPlan &plan);

// Setzt das Filament je Teil (aus plan.teile bzw. plan.zuordnung). Wirft std::invalid_argument.
void ordne_teile_zu(const DuesenPlan &plan, Slic3r::Model &model, size_t filamente);

// plan.feinbereich: Schichthöhen-Bereich im Z-Bereich der Teile mit der feinsten Düse. Nach dem Platzieren aufrufen.
// Bei "auto" (E47) mit den Größen der geladenen Teile: feine Düse = kleinste, wenn kleiner als 0,4; Grundschicht =
// halbe kleinste grobe Düse, abwärts bis alle Düsen im Fenster drucken; Feinschicht = kleinster Einstellwert, bei dem
// jede Düse gedruckt mindestens 0,08 mm und im Fenster 0,2–0,7 × Düse druckt (Bambu teilt durch das Raster).
// Bei "auto": reicht der feine Bereich bei jedem betroffenen Objekt über (fast) die ganze Höhe (>= 90 %), gilt die feine
// Schicht überall (layer_height in cfg) – „Feinbereich bringt nichts“. Gibt eine Zeile je Bereich/Hinweis zurück.
// Mehrere Objekte mit Reinigungsturm: Feinbereich nur, wenn die Grundschicht ein ganzes Vielfaches ist (Bambu,
// Print.cpp 1596–1626); sonst bei Zahl std::invalid_argument, bei "auto" kein Bereich mit Hinweis.
// Wirft std::invalid_argument, wenn die Schichthöhen danach nicht ins Fenster passen.
std::vector<std::string> setze_feinbereich(DuesenPlan &plan, Slic3r::Model &model, Slic3r::DynamicPrintConfig &cfg);

// Eine Zeile JSON mit plan.fein (Grundschicht, Feinschicht, Bereiche, Hinweis) für printpi.
std::string feinbereich_json(const DuesenPlan &plan);

// Projektwerte je Filament (filament_colour, filament_multi_colour, filament_colour_type, flush_volumes_vector/-matrix,
// flush_multiplier) auf n Filamente auffüllen. Nötig für JEDEN Druck mit mehreren Filamenten, auch ohne Düsenplan
// (X1C, P1S, A1, H2D): Bambu zählt die Filamente über filament_colour.
void ergaenze_projekt_je_filament(Slic3r::DynamicPrintConfig &cfg, size_t n);

// Lesbarer Plan (Düsen, Zuordnung, erwartete Schichthöhen je Düse) für stderr.
std::string plan_text(const DuesenPlan &plan, const Slic3r::DynamicPrintConfig &cfg);

} // namespace printpi
