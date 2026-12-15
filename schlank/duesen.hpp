// printpi-slicer – Düsenplan (T86): Düsen am H2C (links + Lager rechts) je Platz belegen.
// Gleiche Größe: je Filament eine eigene Düse (Bambu "Nozzle Manual") oder automatisch mit wenig Spülen
// ("Auto For Flush"), ohne Mehrdurchmesser-Modus. Mehrere Größen: Mehrdurchmesser-Modus (Patch 0001).
// Lizenz: AGPL-3.0 (wie Bambu Studio). Beschreibung der Schnittstelle: docs/T86_MEHR_GROESSEN.md
#pragma once

#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Model.hpp"

#include <string>
#include <vector>

namespace printpi {

// Merktext für printpi: steht in --help und --version, damit die Fähigkeit ohne Start erkennbar ist.
inline constexpr const char *MERKTEXT_DUESEN_GLEICH = "printpi-duesen-gleich-v1";

// Wie Filamente auf Düsen kommen.
enum class Modus {
    JeFilament,      // "je_filament": gleiche Größe, Filament -> genau eine Düse (Platz), Bambu "Nozzle Manual"
    AutoSpuelen,     // "auto_spuelen": gleiche Größe, Bambus Gruppierung wählt Düsen nach wenig Spülen ("Auto For Flush")
    Mehrdurchmesser  // "mehrdurchmesser": mehrere Größen, multi_nozzle_diameter_mode (braucht Patch 0001 beim H2C)
};

const char *modus_text(Modus m);

// Eine eingebaute Düse. seite: 0 = links (Extruder 1), 1 = rechts (Extruder 2, Lager).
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
};

// JSON lesen und prüfen. Wirft std::invalid_argument mit deutscher Meldung.
DuesenPlan lese_duesenplan(const std::string &pfad);

// Prüft den Plan gegen das Druckerprofil (Anzahl Plätze je Seite, Durchmesser, Filamentanzahl, beim
// Mehrdurchmesser-Modus der Regelsatz). Bei JeFilament ohne "filamente": jedes Filament bekommt der Reihe nach
// eine eigene Düse. Wirft std::invalid_argument.
void pruefe_gegen_drucker(DuesenPlan &plan, const Slic3r::DynamicPrintConfig &cfg, size_t filamente);

// Schreibt Düsenliste je Platz, Modus und Zuordnung Filament -> Düse in cfg.
void wende_duesenplan_an(const DuesenPlan &plan, Slic3r::DynamicPrintConfig &cfg, size_t filamente);

// Lädt plan.teile als ein Objekt (Teile behalten ihre Lage zueinander) oder als einzelne Objekte.
Slic3r::Model lade_teile(const DuesenPlan &plan);

// Setzt das Filament je Teil (aus plan.teile bzw. plan.zuordnung). Wirft std::invalid_argument.
void ordne_teile_zu(const DuesenPlan &plan, Slic3r::Model &model, size_t filamente);

// plan.feinbereich: Schichthöhen-Bereich im Z-Bereich der Teile mit der feinsten Düse. Nach dem Platzieren aufrufen.
// Gibt eine Zeile je gesetztem Bereich zurück.
std::vector<std::string> setze_feinbereich(const DuesenPlan &plan, Slic3r::Model &model);

// Lesbarer Plan (Düsen, Zuordnung, erwartete Schichthöhen je Düse) für stderr.
std::string plan_text(const DuesenPlan &plan, const Slic3r::DynamicPrintConfig &cfg);

} // namespace printpi
