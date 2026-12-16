#!/usr/bin/env python3
"""T86 mehr Größen: Testmodelle und Düsenpläne für printpi-slicer --duesen erzeugen (selbst erzeugt, keine Fremdlizenz).

Aufruf: t86_mehr_vorbereiten.py <ziel-ordner> [Fall ...]   (ohne Fälle: alle)

Modell (ein Objekt aus drei Teilen, Lage zueinander fest):
  sockel.stl   Platte 30 x 30 x 1,2 mm               -> links, 0,4
  wuerfel.stl  Würfel 20 mm auf dem Sockel (Z 1,2–21,2) -> rechts Lager, 0,6
  schrift.stl  Klötzchenschrift „T86“ oben auf dem Würfel, Striche 0,8 mm, 1,2 mm hoch -> rechts Lager, 0,2

Fälle (je Ordner <fall>/plan.json; Filamente in der Reihenfolge der --filament-Angaben im Workflow):
  M3   3 Größen: links 0,4 / Lager Platz 1 = 0,2 / Platz 2 = 0,6, Prozess 0,20 mm
  M3F  wie M3, Prozess 0,28 mm, Feinbereich 0,08 mm im Z-Bereich der Schrift (0,07 ergäbe an der 0,2-Düse
       0,035 mm Schichten, unter Bambus Fenster 0,2–0,7 × Düse; pp4-Lauf 15.12.2026)
  M2   Gegenprobe 2 Größen: links 0,4 (Sockel + Schrift) / Lager 0,6 (Würfel)
  N1   wie M3, aber ohne H2C-Regelsatz (Workflow übergibt --resources ohne Patch 0001) -> Fehler erwartet
  N2   wie M3, 7 Düsen rechts -> Fehler erwartet
Gleiche Größe (alle 0,4, ohne Mehrdurchmesser-Modus; der Workflow nimmt die Ressourcen OHNE Patch 0001):
  G4   je_filament, 4 Filamente, links + Lager 1–3, "filamente" weggelassen -> F1..F4 auf Platz 0, 1, 2, 3
  G4X  je_filament, "filamente": [3, 2, 1, 0] (umgekehrt) -> genaue Platzwahl prüfen
  G4R  je_filament, nur Lager 1–4 (links unbenutzt) -> F1..F4 auf Platz 1..4
  G4A  auto_spuelen, gleiche Düsen -> Bambu verteilt (Erwartung: je Filament eine Düse, nicht fest)
  G3L  je_filament, Lücke im Lager: links + rechts Platz 1 und 3, 3 Filamente -> Platz 0, 1, 3
  G4T  je_filament, Düse geteilt: "filamente": [0, 1, 1, 2] -> Filament 2 und 3 auf Platz 1 (dort wird gespült)
  NG1  je_filament, 5 Filamente, 4 Düsen -> Fehler „zu viele Filamente“
  NG2  je_filament, Düsen 0,6 mit 0,4-Profil -> Fehler „Druckerprofil ist für“
  NG3  je_filament, rechts Typ „TPU High Flow“ (gibt es am H2C rechts nicht) -> Fehler „gibt es rechts nicht“
  NG4  auto_spuelen, gemischte Typen (Platz 2 High Flow) -> Fehler „nur mit einem Düsentyp“
  NG5  verschiedene Größen ohne "modus" -> Fehler „gleicher Größe“ (Mehrdurchmesser nur ausdrücklich, pp4)
  NG6  mehrdurchmesser, 0,4-Filamentprofil auf der 0,2-Düse -> Fehler „passt nicht zur Düse“ (Exit 6)
  NG7  wie M3F mit Feinbereich 0,07 -> Fehler „Schichten an der Düse“ (0,035 mm, Exit 6)
  NG8  wie P1, aber --machine 0,6-Variante (maschine.txt) -> Fehler „0,4-Variante“ (Exit 2)
  NG9  wie G4 mit Tippfehler-Schlüssel "filament_weiche" -> Fehler „unbekannter Schlüssel“ (Exit 2)
pp4 Probe-Slices (docs/PP4_BERICHT.md; Mehrdurchmesser braucht Patch 0001, im pp4-Release enthalten):
  P1   links 0,4 / rechts 0,6 (mehrdurchmesser)
  P2   = M3 (links 0,4, Lager 0,2 + 0,6)
  P3   Standard + High Flow gleicher Größe (je_filament): links 0,4 Std, Lager 1 = 0,4 HF, Lager 2 = 0,4 Std
  P3L  High Flow links, Standard rechts (je_filament)
  P3A  alle Düsen High Flow (auto_spuelen)
  P4   0,4 Standard links + 0,6 High Flow rechts (mehrdurchmesser)
  P5   zwei gleiche Düsen im Lager (0,6 auf Platz 1 und 2) + 0,2 (mehrdurchmesser)
  P6   mit Stützen und Reinigungsturm (mehrdurchmesser, Prozess mit Stützen, Teil mit Überhang)
  U1   Nutzer-H2C: links 0,4, rechts montiert 0,4 (Vortek-Platz 6), Vortek 1–3 0,4, 4–5 0,6 (mehrdurchmesser)
  U2   Nutzer-H2C nur 0,4-Düsen (links, 1–3, 6), 5 Filamente je eigene Düse (je_filament)
  U3   wie U2, auto_spuelen mit Filamentweiche
  W1   Filamentweiche, je_filament gleiche Größe (wie G4)
  W2   Filamentweiche + mehrdurchmesser (wie P1)
"feinbereich": "auto" (E47, 16.12.2026):
  FA1  wie M3 (Schrift 0,2 oben auf dem Würfel) -> Feinbereich nur oben, Grundschicht 0,2, Feinschicht 0,08
  FA2  Sockel 0,4 + Würfel 0,2 (feines Teil über fast die ganze Höhe) -> „Feinbereich bringt nichts“, einheitlich 0,16 (gedruckt 0,08 an 0,2, 0,16 an 0,4)
  FA3  wie P1 (0,4 + 0,6, keine feinere Düse) -> kein Bereich
  FA4  0,2 + 0,6 ohne 0,4 (links 0,6) -> Grundschicht 0,28 (0,3 ließe die 0,2-Düse 0,15 > 0,14 drucken), Feinschicht 0,08
  FA5  zwei Objekte (Block 0,4 + Deckplatte 0,2) mit Reinigungsturm -> kein Bereich, Hinweis „mehrere Objekte“
  NG10 wie FA5 mit "feinbereich": 0.08 -> Fehler „mehrere Objekte“ (Exit 6)
"""
import importlib.util
import json
import os
import struct
import sys

# Bambu-3MF-Erzeuger aus demselben Ordner (python -I nimmt den Skriptordner nicht in sys.path)
_spec = importlib.util.spec_from_file_location('mehrfarbig_3mf', os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                                              'mehrfarbig_3mf.py'))
mf = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mf)

ziel = sys.argv[1]
nur = set(sys.argv[2:])
os.makedirs(ziel, exist_ok=True)


def quader(x0, y0, z0, x1, y1, z1):
    v = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
         (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
    f = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7), (0, 1, 5), (0, 5, 4),
         (1, 2, 6), (1, 6, 5), (2, 3, 7), (2, 7, 6), (3, 0, 4), (3, 4, 7)]
    return [(v[a], v[b], v[c]) for a, b, c in f]


def schreibe_stl(name, dreiecke):
    with open(os.path.join(ziel, name), 'wb') as d:
        d.write(b'\0' * 80 + struct.pack('<I', len(dreiecke)))
        for tri in dreiecke:
            d.write(struct.pack('<3f', 0, 0, 0))
            for p in tri:
                d.write(struct.pack('<3f', *p))
            d.write(b'\0\0')


# Sockel und Würfel
schreibe_stl('sockel.stl', quader(-15, -15, 0, 15, 15, 1.2))
schreibe_stl('wuerfel.stl', quader(-10, -10, 1.2, 10, 10, 21.2))

# Klötzchenschrift „T86“: Striche 0,8 mm, Zeichen 4 x 7 mm, auf dem Würfel (Z 21,2–22,4), leicht eingesenkt (0,0)
S, H, B = 0.8, 7.0, 4.0
Z0, Z1 = 21.2, 22.4
zeichen = {
    'T': [(0, H - S, B, H), (B / 2 - S / 2, 0, B / 2 + S / 2, H - S)],
    '8': [(0, 0, S, H), (B - S, 0, B, H), (S, 0, B - S, S), (S, H / 2 - S / 2, B - S, H / 2 + S / 2), (S, H - S, B - S, H)],
    '6': [(0, 0, S, H), (B - S, 0, B, H / 2 + S / 2), (S, 0, B - S, S), (S, H / 2 - S / 2, B - S, H / 2 + S / 2),
          (S, H - S, B, H)],
}
dreiecke = []
x = -(3 * B + 2 * 1.2) / 2
for z in 'T86':
    for (a, b, c, d) in zeichen[z]:
        dreiecke += quader(x + a, -H / 2 + b, Z0, x + c, -H / 2 + d, Z1)
    x += B + 1.2
schreibe_stl('schrift.stl', dreiecke)

teile = [{'datei': '../sockel.stl', 'filament': 1},
         {'datei': '../wuerfel.stl', 'filament': 3},
         {'datei': '../schrift.stl', 'filament': 2}]
drei = [{'seite': 'links', 'platz': 0, 'durchmesser': 0.4, 'typ': 'Standard'},
        {'seite': 'rechts', 'platz': 1, 'durchmesser': 0.2, 'typ': 'Standard'},
        {'seite': 'rechts', 'platz': 2, 'durchmesser': 0.6, 'typ': 'Standard'}]
# Fünfter Teil (pp4): Säule mit Arm, der frei über dem Sockel hängt (braucht Stützen)
schreibe_stl('arm.stl', quader(-12, 10.5, 1.2, -8, 14.5, 12) + quader(-8, 10.5, 10, 8, 14.5, 12))
# Vierter Teil für die Gleich-Größe-Fälle: Klotz auf der Sockelecke
schreibe_stl('klotz.stl', quader(10.5, 10.5, 1.2, 14.5, 14.5, 6.2))
teile4 = [{'datei': '../sockel.stl', 'filament': 1},
          {'datei': '../wuerfel.stl', 'filament': 2},
          {'datei': '../schrift.stl', 'filament': 3},
          {'datei': '../klotz.stl', 'filament': 4}]
gleich = [{'seite': 'links', 'platz': 0, 'durchmesser': 0.4}] + \
         [{'seite': 'rechts', 'platz': p, 'durchmesser': 0.4} for p in (1, 2, 3)]
lager4 = [{'seite': 'rechts', 'platz': p, 'durchmesser': 0.4} for p in (1, 2, 3, 4)]
teile5 = teile4 + [{'datei': '../klotz.stl', 'filament': 5}]
teile3 = teile4[:3]
luecke = [gleich[0], gleich[1], gleich[3]]  # links 0, rechts 1 und 3 (Platz 2 leer)
teile2 = [{'datei': '../sockel.stl', 'filament': 1}, {'datei': '../wuerfel.stl', 'filament': 2}]
teile3b = teile4[:3]  # Sockel F1, Würfel F2, Schrift F3
teile_u = teile4 + [{'datei': '../arm.stl', 'filament': 5}]
teile_p6 = [{'datei': '../sockel.stl', 'filament': 1}, {'datei': '../wuerfel.stl', 'filament': 2},
            {'datei': '../schrift.stl', 'filament': 3}, {'datei': '../arm.stl', 'filament': 1}]


def duese(seite, platz, d, typ='Standard'):
    return {'seite': seite, 'platz': platz, 'durchmesser': d, 'typ': typ}


# Zwei Objekte (Block = Teil 1, Deckplatte = Teil 2), Modell modell.3mf aus mehrfarbig_3mf.tuerme
ZWEI_TUERME = [{'objekt': o, 'teil': t, 'filament': t} for o in (1, 2) for t in (1, 2)]
MODELL_3MF = {'FA5': 2, 'NG10': 2}
nutzer = [duese('links', 0, 0.4)] + [duese('rechts', p, 0.4) for p in (1, 2, 3)] + \
         [duese('rechts', p, 0.6) for p in (4, 5)] + [duese('rechts', 6, 0.4)]
nutzer_04 = [d for d in nutzer if d['durchmesser'] == 0.4]
mix = 'mehrdurchmesser'
faelle = {
    'P1': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6)], 'filamente': [0, 1], 'teile': teile2},
    'P3': {'modus': 'je_filament', 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.4, 'High Flow'),
                                              duese('rechts', 2, 0.4)], 'filamente': [0, 1, 2], 'teile': teile3b},
    'P3L': {'modus': 'je_filament', 'duesen': [duese('links', 0, 0.4, 'High Flow'), duese('rechts', 1, 0.4)],
            'filamente': [0, 1], 'teile': teile2},
    'P3A': {'modus': 'auto_spuelen', 'duesen': [duese('links', 0, 0.4, 'High Flow'), duese('rechts', 1, 0.4, 'High Flow'),
                                                duese('rechts', 2, 0.4, 'High Flow')], 'teile': teile3b},
    'P4': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6, 'High Flow')], 'filamente': [0, 1],
           'teile': teile2},
    'P5': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6), duese('rechts', 2, 0.6),
                                    duese('rechts', 3, 0.2)], 'filamente': [0, 1, 3, 2], 'teile': teile4},
    'P6': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6), duese('rechts', 2, 0.2)],
           'filamente': [0, 1, 2], 'teile': teile_p6},
    'U1': {'modus': mix, 'duesen': nutzer, 'filamente': [0, 4, 1, 5], 'teile': teile4},
    'U2': {'modus': 'je_filament', 'duesen': nutzer_04, 'teile': teile_u},
    'U3': {'modus': 'auto_spuelen', 'duesen': nutzer_04, 'teile': teile_u, 'filamentweiche': True},
    'W1': {'modus': 'je_filament', 'duesen': gleich, 'teile': teile4, 'filamentweiche': True},
    'W2': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6)], 'filamente': [0, 1], 'teile': teile2,
           'filamentweiche': True},
    'NG6': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.2)], 'filamente': [0, 1],
            'teile': teile2},
    'NG7': {'modus': mix, 'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile, 'schichthoehe': 0.28,
            'feinbereich': 0.07},
    'NG8': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6)], 'filamente': [0, 1], 'teile': teile2},
    'FA1': {'modus': mix, 'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile, 'feinbereich': 'auto'},
    'FA2': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.2)], 'filamente': [0, 1],
            'teile': teile2, 'feinbereich': 'auto'},
    'FA4': {'modus': mix, 'duesen': [duese('links', 0, 0.6), duese('rechts', 1, 0.2), duese('rechts', 2, 0.6)],
            'filamente': [0, 1, 2], 'teile': teile, 'feinbereich': 'auto'},
    'FA5': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.2)], 'filamente': [0, 1],
            'zuordnung': ZWEI_TUERME, 'feinbereich': 'auto'},
    'NG10': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.2)], 'filamente': [0, 1],
             'zuordnung': ZWEI_TUERME, 'feinbereich': 0.08},
    'FA3': {'modus': mix, 'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6)], 'filamente': [0, 1],
            'teile': teile2, 'feinbereich': 'auto'},
    'NG5': {'duesen': [duese('links', 0, 0.4), duese('rechts', 1, 0.6)], 'filamente': [0, 1], 'teile': teile2},
    'M3': {'modus': mix, 'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile},
    'M3F': {'modus': mix, 'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile, 'schichthoehe': 0.28, 'feinbereich': 0.08},
    'M2': {'modus': mix, 'duesen': [drei[0], drei[2]], 'filamente': [0, 0, 2], 'teile': teile},
    'N1': {'modus': mix, 'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile},
    'N2': {'modus': mix, 'duesen': [drei[0]] + [{'seite': 'rechts', 'platz': p, 'durchmesser': 0.4} for p in range(1, 8)],
           'filamente': [0, 1, 2], 'teile': teile},
    'G4': {'modus': 'je_filament', 'duesen': gleich, 'teile': teile4},
    'G4X': {'modus': 'je_filament', 'duesen': gleich, 'filamente': [3, 2, 1, 0], 'teile': teile4},
    'G4R': {'modus': 'je_filament', 'duesen': lager4, 'teile': teile4},
    'G4A': {'modus': 'auto_spuelen', 'duesen': gleich, 'teile': teile4},
    'G3L': {'modus': 'je_filament', 'duesen': luecke, 'teile': teile3},
    'G4T': {'modus': 'je_filament', 'duesen': gleich, 'filamente': [0, 1, 1, 2], 'teile': teile4},
    'NG1': {'modus': 'je_filament', 'duesen': gleich, 'teile': teile5},
    'NG9': {'modus': 'je_filament', 'duesen': gleich, 'teile': teile4, 'filament_weiche': True},
    'NG2': {'modus': 'je_filament', 'duesen': [dict(d, durchmesser=0.6) for d in gleich], 'teile': teile4},
    'NG3': {'modus': 'je_filament', 'duesen': gleich[:3] + [dict(gleich[3], typ='TPU High Flow')], 'teile': teile4},
    'NG4': {'modus': 'auto_spuelen', 'duesen': gleich[:2] + [dict(gleich[2], typ='High Flow'), gleich[3]],
            'teile': teile4},
}
# Anzahl --filament je Fall, wenn "filamente" fehlt (Gleich-Größe-Fälle)
ANZAHL = {'NG9': 4, 'G4': 4, 'G4R': 4, 'G4A': 4, 'G3L': 3, 'NG1': 5, 'NG2': 4, 'NG3': 4, 'NG4': 4, 'P3A': 3, 'U2': 5, 'U3': 5,
          'W1': 4}
# Erwarteter Platz (= group_id in slice_info.config) je Filament; None = Bambu entscheidet
ERWARTET = {'G4': [0, 1, 2, 3], 'G4X': [3, 2, 1, 0], 'G4R': [1, 2, 3, 4], 'G4A': None,
            'G3L': [0, 1, 3], 'G4T': [0, 1, 1, 2],
            'P3': [0, 1, 2], 'P3L': [0, 1], 'P3A': None, 'U2': [0, 1, 2, 3, 6], 'U3': None, 'W1': [0, 1, 2, 3]}
# Absichtlich falsches Filamentprofil (NG6: 0,4-Profil für alle) bzw. falsche Druckervariante (NG8)
FILAMENT_FEST = {'NG6': 'Bambu PLA Basic @BBL H2C'}
MASCHINE = {'NG8': 'Bambu Lab H2C 0.6 nozzle'}
# Prozess mit Stützen (P6): wird im Workflow mit profil_flach.py aufgelöst (prozess.json -> prozess_flach.json)
PROZESS = {'P6': {'type': 'process', 'name': 'printpi pp4 Stuetzen H2C', 'inherits': '0.20mm Standard @BBL H2C',
                  'enable_support': '1', 'support_type': 'normal(auto)'}}
# Filamentprofil je Filament passend zur Düse (Volumenstrom je Durchmesser): filamente.txt, eine Zeile je --filament
PLA = {0.2: 'Bambu PLA Basic @BBL H2C 0.2 nozzle', 0.4: 'Bambu PLA Basic @BBL H2C',
       0.6: 'Bambu PLA Basic @BBL H2C 0.6 nozzle', 0.8: 'Bambu PLA Basic @BBL H2C 0.8 nozzle'}
unbekannt = nur - set(faelle)
if unbekannt:
    sys.exit('unbekannte Fälle: ' + ', '.join(sorted(unbekannt)))
faelle = {f: p for f, p in faelle.items() if not nur or f in nur}
for fall, plan in faelle.items():
    os.makedirs(os.path.join(ziel, fall), exist_ok=True)
    with open(os.path.join(ziel, fall, 'plan.json'), 'w', encoding='utf-8') as h:
        json.dump(plan, h, indent=1, ensure_ascii=False)
    platz_d = {d['platz']: d['durchmesser'] for d in plan['duesen']}
    plaetze = plan.get('filamente') or [None] * ANZAHL[fall]
    with open(os.path.join(ziel, fall, 'filamente.txt'), 'w', encoding='utf-8') as h:
        for platz in plaetze:
            # Gleich-Größe-Fälle: Profil 0,4 (NG2 absichtlich falsch zur 0,6-Düse)
            h.write(FILAMENT_FEST.get(fall) or PLA[platz_d.get(platz, 0.4)])
            h.write('\n')
    if fall in MODELL_3MF:
        mf.schreibe(os.path.join(ziel, fall, 'modell.3mf'), mf.tuerme(MODELL_3MF[fall]))
    if fall in MASCHINE:
        with open(os.path.join(ziel, fall, 'maschine.txt'), 'w', encoding='utf-8') as h:
            h.write(MASCHINE[fall] + '\n')
    if fall in PROZESS:
        with open(os.path.join(ziel, fall, 'prozess.json'), 'w', encoding='utf-8') as h:
            json.dump(PROZESS[fall], h, indent=1, ensure_ascii=False)
    if fall in ERWARTET:
        with open(os.path.join(ziel, fall, 'erwartet.json'), 'w', encoding='utf-8') as h:
            json.dump({'filament_platz': ERWARTET[fall]}, h)
print('Modelle und Pläne in', ziel, ':', ', '.join(faelle))
