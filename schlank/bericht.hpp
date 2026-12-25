// Bericht für printpi-slicer (--bericht DATEI): was aus dem Modell angewandt, umgerechnet oder verworfen wurde.
// Dazu die Suche nach den Marken für Pause und eigenen G-Code im geschriebenen G-Code.
// Nur Standardbibliothek und nlohmann::json, kein libslic3r (eigenständig prüfbar, schlank/test/bericht_test.cpp).
// Lizenz: AGPL-3.0 wie Bambu Studio.
#ifndef printpi_bericht_hpp_
#define printpi_bericht_hpp_

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace printpi {

// Merktext der Fähigkeit (steht in --version/--help): --bericht, --ereignisse, --schichtprofil, --platte-aus-3mf, --platte.
extern const char *const MERKTEXT_STUDIO;
// Zähler unserer Änderungen an derselben Studio-Version („pp7“), Teil der Angabe "slicer" im Bericht.
extern const char *const PP_STAND;

// Feste Wörter für "stand".
extern const char *const ANGEWANDT;
extern const char *const UMGERECHNET;
extern const char *const VERWORFEN;
extern const char *const NICHT_VORHANDEN;

struct Bericht {
    std::string    datei; // leer = kein Bericht
    nlohmann::json j;     // Inhalt, wird beim Lauf gefüllt

    Bericht();
    void warnung(const std::string &text);
    // Schreibt über eine Zwischendatei und Umbenennen. exit_code und (bei Abbruch) fehler/grund kommen dazu.
    // Gibt false zurück, wenn die Datei nicht geschrieben werden konnte. Wirft nicht.
    bool schreibe(int exit_code, const std::string &fehler = std::string(), const std::string &grund = std::string()) noexcept;
};

// Eine Marke im G-Code: Art "pause" oder "eigen", Schicht (1 = erste) und Höhe der Schicht, in der sie steht.
struct Marke {
    std::string art;
    int         schicht = 0;
    double      z       = 0.;
    bool        benutzt = false;
};

struct GcodeMarken {
    std::vector<double> schicht_z; // Höhe je Schicht in der Reihenfolge des G-Codes
    std::vector<Marke>  marken;
};

// Liest den G-Code einmal. zeile_schicht/zeile_pause/zeile_eigen sind die ganzen Kommentarzeilen (mit „;“),
// z. B. "; CHANGE_LAYER"; die Höhe steht in der Zeile "; Z_HEIGHT: <z>" danach.
GcodeMarken suche_marken(const std::string &gcode_pfad, const std::string &zeile_schicht, const std::string &zeile_pause,
                         const std::string &zeile_eigen);

// Nächstliegende Schicht zu z wie Bambu (ToolOrdering::assign_custom_gcodes): bei gleichem Abstand die obere;
// über der obersten Schicht (mehr als 1e-6) keine. Rückgabe: Index in schicht_z oder -1.
int naechste_schicht(const std::vector<double> &schicht_z, double z);

} // namespace printpi

#endif
