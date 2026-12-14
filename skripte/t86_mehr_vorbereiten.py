#!/usr/bin/env python3
"""T86 mehr Größen: Testmodelle und Düsenpläne für printpi-slicer --duesen erzeugen (selbst erzeugt, keine Fremdlizenz).

Aufruf: t86_mehr_vorbereiten.py <ziel-ordner> [Fall ...]   (ohne Fälle: alle)

Modell (ein Objekt aus drei Teilen, Lage zueinander fest):
  sockel.stl   Platte 30 x 30 x 1,2 mm               -> links, 0,4
  wuerfel.stl  Würfel 20 mm auf dem Sockel (Z 1,2–21,2) -> rechts Lager, 0,6
  schrift.stl  Klötzchenschrift „T86“ oben auf dem Würfel, Striche 0,8 mm, 1,2 mm hoch -> rechts Lager, 0,2

Fälle (je Ordner <fall>/plan.json; Filamente in der Reihenfolge der --filament-Angaben im Workflow):
  M3   3 Größen: links 0,4 / Lager Platz 1 = 0,2 / Platz 2 = 0,6, Prozess 0,20 mm
  M3F  wie M3, Prozess 0,28 mm, Feinbereich 0,07 mm im Z-Bereich der Schrift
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
  NG3  je_filament, Platz 3 High Flow -> Fehler „Düsentyp“ (vorerst nur Standard)
  NG4  auto_spuelen, Platz 2 High Flow -> Fehler „Düsentyp“ (vorerst nur Standard)
"""
import json
import os
import struct
import sys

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
faelle = {
    'M3': {'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile},
    'M3F': {'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile, 'schichthoehe': 0.28, 'feinbereich': 0.07},
    'M2': {'duesen': [drei[0], drei[2]], 'filamente': [0, 0, 2], 'teile': teile},
    'N1': {'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile},
    'N2': {'duesen': [drei[0]] + [{'seite': 'rechts', 'platz': p, 'durchmesser': 0.4} for p in range(1, 8)],
           'filamente': [0, 1, 2], 'teile': teile},
    'G4': {'modus': 'je_filament', 'duesen': gleich, 'teile': teile4},
    'G4X': {'modus': 'je_filament', 'duesen': gleich, 'filamente': [3, 2, 1, 0], 'teile': teile4},
    'G4R': {'modus': 'je_filament', 'duesen': lager4, 'teile': teile4},
    'G4A': {'modus': 'auto_spuelen', 'duesen': gleich, 'teile': teile4},
    'G3L': {'modus': 'je_filament', 'duesen': luecke, 'teile': teile3},
    'G4T': {'modus': 'je_filament', 'duesen': gleich, 'filamente': [0, 1, 1, 2], 'teile': teile4},
    'NG1': {'modus': 'je_filament', 'duesen': gleich, 'teile': teile5},
    'NG2': {'modus': 'je_filament', 'duesen': [dict(d, durchmesser=0.6) for d in gleich], 'teile': teile4},
    'NG3': {'modus': 'je_filament', 'duesen': gleich[:3] + [dict(gleich[3], typ='High Flow')], 'teile': teile4},
    'NG4': {'modus': 'auto_spuelen', 'duesen': gleich[:2] + [dict(gleich[2], typ='High Flow'), gleich[3]],
            'teile': teile4},
}
# Anzahl --filament je Fall, wenn "filamente" fehlt (Gleich-Größe-Fälle)
ANZAHL = {'G4': 4, 'G4R': 4, 'G4A': 4, 'G3L': 3, 'NG1': 5, 'NG2': 4, 'NG3': 4, 'NG4': 4}
# Erwarteter Platz (= group_id in slice_info.config) je Filament; None = Bambu entscheidet
ERWARTET = {'G4': [0, 1, 2, 3], 'G4X': [3, 2, 1, 0], 'G4R': [1, 2, 3, 4], 'G4A': None,
            'G3L': [0, 1, 3], 'G4T': [0, 1, 1, 2]}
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
            h.write(PLA[platz_d.get(platz, 0.4)] + '\n')
    if fall in ERWARTET:
        with open(os.path.join(ziel, fall, 'erwartet.json'), 'w', encoding='utf-8') as h:
            json.dump({'filament_platz': ERWARTET[fall]}, h)
print('Modelle und Pläne in', ziel, ':', ', '.join(faelle))
