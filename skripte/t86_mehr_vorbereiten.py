#!/usr/bin/env python3
"""T86 mehr Größen: Testmodelle und Düsenpläne für printpi-slicer --duesen erzeugen (selbst erzeugt, keine Fremdlizenz).

Aufruf: t86_mehr_vorbereiten.py <ziel-ordner>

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
"""
import json
import os
import struct
import sys

ziel = sys.argv[1]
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
faelle = {
    'M3': {'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile},
    'M3F': {'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile, 'schichthoehe': 0.28, 'feinbereich': 0.07},
    'M2': {'duesen': [drei[0], drei[2]], 'filamente': [0, 0, 2], 'teile': teile},
    'N1': {'duesen': drei, 'filamente': [0, 1, 2], 'teile': teile},
    'N2': {'duesen': [drei[0]] + [{'seite': 'rechts', 'platz': p, 'durchmesser': 0.4} for p in range(1, 8)],
           'filamente': [0, 1, 2], 'teile': teile},
}
# Filamentprofil je Filament passend zur Düse (Volumenstrom je Durchmesser): filamente.txt, eine Zeile je --filament
PLA = {0.2: 'Bambu PLA Basic @BBL H2C 0.2 nozzle', 0.4: 'Bambu PLA Basic @BBL H2C',
       0.6: 'Bambu PLA Basic @BBL H2C 0.6 nozzle', 0.8: 'Bambu PLA Basic @BBL H2C 0.8 nozzle'}
for fall, plan in faelle.items():
    os.makedirs(os.path.join(ziel, fall), exist_ok=True)
    with open(os.path.join(ziel, fall, 'plan.json'), 'w', encoding='utf-8') as h:
        json.dump(plan, h, indent=1, ensure_ascii=False)
    platz_d = {d['platz']: d['durchmesser'] for d in plan['duesen']}
    with open(os.path.join(ziel, fall, 'filamente.txt'), 'w', encoding='utf-8') as h:
        for platz in plan['filamente']:
            h.write(PLA[platz_d.get(platz, 0.4)] + '\n')
print('Modelle und Pläne in', ziel, ':', ', '.join(faelle))
