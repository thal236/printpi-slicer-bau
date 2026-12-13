#!/usr/bin/env python3
"""T86: Testfälle für gemischte Düsen am H2C vorbereiten (nur slicen, kein Druck).

Aufruf: t86_vorbereiten.py <profile/BBL> <ziel-ordner>

Erzeugt im Ziel-Ordner:
  wuerfel.stl            Würfel 20 mm (Körper)
  schrift.stl            Schriftzug „T86“ als Klötzchenschrift, Striche 0,8 mm, 1,2 mm hoch (Feinteil)
  liste_getrennt.json    Assemble-Liste: Würfel und Schrift als zwei Objekte nebeneinander
  liste_aufgesetzt.json  Assemble-Liste: Schrift als Teil oben auf dem Würfel (ein Objekt, zwei Teile)
  faelle.json            alle Fälle mit Profildateien und CLI-Zusatzschaltern
  <fall>/machine.json, process.json, filament1.json, filament2.json   flache Profile je Fall

Filament 1 = Schrift, Filament 2 = Würfel. filament_map [1,2]: Filament 1 → Düse links (Extruder 1),
Filament 2 → Düse rechts (Extruder 2). Laut H2C-Profil ist Extruder 1 links (Druckbereich x 0..325) und
Extruder 2 rechts (x 25..330).
"""
import copy
import json
import os
import struct
import subprocess
import sys

profil_dir, ziel = sys.argv[1], os.path.abspath(sys.argv[2])
os.makedirs(ziel, exist_ok=True)
hier = os.path.dirname(os.path.abspath(__file__))


def flach(typ, name):
    aus = os.path.join(ziel, '_flach.json')
    subprocess.run([sys.executable, '-I', os.path.join(hier, 'profil_flach.py'), profil_dir, typ, name, aus],
                   check=True, stdout=subprocess.DEVNULL)
    with open(aus, encoding='utf-8') as h:
        d = json.load(h)
    os.remove(aus)
    return d


def schreibe(pfad, daten):
    os.makedirs(os.path.dirname(pfad), exist_ok=True)
    with open(pfad, 'w', encoding='utf-8') as h:
        json.dump(daten, h, indent=1, ensure_ascii=False)


# ---------------- Modelle ----------------
def quader(x0, y0, z0, x1, y1, z1):
    v = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
    f = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7), (0, 1, 5), (0, 5, 4), (1, 2, 6), (1, 6, 5), (2, 3, 7), (2, 7, 6),
         (3, 0, 4), (3, 4, 7)]
    return [(v[a], v[b], v[c]) for a, b, c in f]


def stl(pfad, dreiecke):
    with open(pfad, 'wb') as d:
        d.write(b'printpi T86'.ljust(80, b'\0') + struct.pack('<I', len(dreiecke)))
        for t in dreiecke:
            d.write(struct.pack('<3f', 0, 0, 0))
            for p in t:
                d.write(struct.pack('<3f', *p))
            d.write(b'\0\0')


stl(os.path.join(ziel, 'wuerfel.stl'), quader(0, 0, 0, 20, 20, 20))

# Klötzchenschrift 5x7, Zeile 0 = oben
ZEICHEN = {
    'T': ['#####', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..'],
    '8': ['.###.', '#...#', '#...#', '.###.', '#...#', '#...#', '.###.'],
    '6': ['.###.', '#....', '#....', '####.', '#...#', '#...#', '.###.'],
}
PIXEL, HOEHE, UEBERLAPP = 0.8, 1.2, 0.01   # Strichbreite 0,8 mm: fein für 0,6, gut für 0,2
schrift = []
for n, z in enumerate('T86'):
    for zeile, muster in enumerate(ZEICHEN[z]):
        y0 = (6 - zeile) * PIXEL
        s = 0
        while s < 5:                         # waagrechte Läufe zu einem Quader zusammenfassen
            if muster[s] != '#':
                s += 1
                continue
            e = s
            while e < 5 and muster[e] == '#':
                e += 1
            x0 = (n * 6 + s) * PIXEL
            schrift += quader(x0 - UEBERLAPP, y0 - UEBERLAPP, 0, (n * 6 + e) * PIXEL + UEBERLAPP, y0 + PIXEL + UEBERLAPP, HOEHE)
            s = e
stl(os.path.join(ziel, 'schrift.stl'), schrift)

wuerfel, schriftteil = os.path.join(ziel, 'wuerfel.stl'), os.path.join(ziel, 'schrift.stl')
schreibe(os.path.join(ziel, 'liste_getrennt.json'), {'plates': [{
    'plate_name': 't86', 'need_arrange': False,
    'objects': [
        {'path': schriftteil, 'count': 1, 'filaments': [1], 'pos_x': [185.0], 'pos_y': [165.0], 'pos_z': [0.0]},
        {'path': wuerfel, 'count': 1, 'filaments': [2], 'pos_x': [150.0], 'pos_y': [160.0], 'pos_z': [0.0]},
    ]}]})
# Schrift als Teil des Würfels: gleiche assemble_index = ein Objekt mit zwei Teilen
schreibe(os.path.join(ziel, 'liste_aufgesetzt.json'), {'plates': [{
    'plate_name': 't86', 'need_arrange': False,
    'objects': [
        {'path': wuerfel, 'count': 1, 'filaments': [2], 'assemble_index': [0],
         'pos_x': [150.0], 'pos_y': [160.0], 'pos_z': [0.0]},
        {'path': schriftteil, 'count': 1, 'filaments': [1], 'assemble_index': [0],
         'pos_x': [152.0], 'pos_y': [167.0], 'pos_z': [20.0]},
    ]}]})

# ---------------- Profile ----------------
MASCHINE = flach('machine', 'Bambu Lab H2C 0.4 nozzle')
PROZESS = flach('process', '0.20mm Standard @BBL H2C')
PLA_04 = flach('filament', 'Bambu PLA Basic @BBL H2C')
PLA_02 = flach('filament', 'Bambu PLA Basic @BBL H2C 0.2 nozzle')
PLA_06 = flach('filament', 'Bambu PLA Basic @BBL H2C 0.6 nozzle')
M02 = flach('machine', 'Bambu Lab H2C 0.2 nozzle')
M06 = flach('machine', 'Bambu Lab H2C 0.6 nozzle')


def maschine_02_06(m):
    """Druckerprofil aus H2C 0.4 abgeleitet: links 0,2, rechts 0,6.

    Name bleibt „Bambu Lab H2C 0.4 nozzle“, damit die Prozess-Verträglichkeit der Bambu-CLI (Namensvergleich)
    greift; printer_variant bleibt 0.4 (Bezugsdüse des Prozessprofils). Werte je Extruder: links aus dem
    0.2-Profil, rechts aus dem 0.6-Profil. Variantenlisten (5 Einträge: links Std/HF/E3D, rechts Std/HF)
    bleiben in der Form des 0.4-Profils.
    """
    m = copy.deepcopy(m)
    m['nozzle_diameter'] = ['0.2', '0.6']
    m['min_layer_height'] = [M02['min_layer_height'][0], M06['min_layer_height'][1]]
    m['max_layer_height'] = [M02['max_layer_height'][0], M06['max_layer_height'][1]]
    ids = m['printer_extruder_id']
    m['retraction_length'] = [M02['retraction_length'][0] if i == '1' else M06['retraction_length'][0] for i in ids]
    return m


def prozess(**aend):
    p = copy.deepcopy(PROZESS)
    p.update({k: str(v) for k, v in aend.items()})
    return p


AUFGESETZT = 'liste_aufgesetzt.json'
GETRENNT = 'liste_getrennt.json'
faelle = [
    {'fall': 'A', 'titel': 'beide 0,4 Standard (Referenz)', 'maschine': MASCHINE, 'prozess': prozess(),
     'filamente': [PLA_04, PLA_04], 'liste': GETRENNT, 'schalter': ['--nozzle-volume-type', 'Standard,Standard'],
     'schlank': True},
    {'fall': 'B', 'titel': 'links 0,4 Standard, rechts 0,4 High Flow', 'maschine': MASCHINE, 'prozess': prozess(),
     'filamente': [PLA_04, PLA_04], 'liste': GETRENNT, 'schalter': ['--nozzle-volume-type', 'Standard,High Flow'],
     'schlank': False},
    {'fall': 'C1', 'titel': 'links 0,2, rechts 0,6, Prozess 0,20 mm (0,4-Profil) unverändert',
     'maschine': maschine_02_06(MASCHINE), 'prozess': prozess(), 'filamente': [PLA_02, PLA_06], 'liste': GETRENNT,
     'schalter': ['--nozzle-volume-type', 'Standard,Standard'], 'schlank': True},
    {'fall': 'C2', 'titel': 'links 0,2, rechts 0,6, Schichthöhe 0,12 mm (Schnittmenge beider Düsen)',
     'maschine': maschine_02_06(MASCHINE), 'prozess': prozess(layer_height=0.12, initial_layer_print_height=0.12),
     'filamente': [PLA_02, PLA_06], 'liste': GETRENNT, 'schalter': ['--nozzle-volume-type', 'Standard,Standard'],
     'schlank': False},
    {'fall': 'C3', 'titel': 'wie C2, Mehrdüsen-Modus verlangt (multi_nozzle_diameter_mode=1)',
     'maschine': maschine_02_06(MASCHINE), 'prozess': prozess(layer_height=0.12, initial_layer_print_height=0.12),
     'filamente': [PLA_02, PLA_06], 'liste': GETRENNT,
     'schalter': ['--nozzle-volume-type', 'Standard,Standard', '--multi-nozzle-diameter-mode', '1',
                  '--filament-diameter-map', '0.2;0.6'], 'schlank': False},
    {'fall': 'C4', 'titel': 'wie C3, H2C testweise in resources/info/multi_nozzle_rules.json eingetragen (Werte H2D)',
     'maschine': maschine_02_06(MASCHINE), 'prozess': prozess(layer_height=0.12, initial_layer_print_height=0.12),
     'filamente': [PLA_02, PLA_06], 'liste': GETRENNT,
     'schalter': ['--nozzle-volume-type', 'Standard,Standard', '--multi-nozzle-diameter-mode', '1',
                  '--filament-diameter-map', '0.2;0.6'], 'regeln_h2c': True, 'schlank': False},
    {'fall': 'D', 'titel': 'wie C2, Schrift als Teil oben auf dem Würfel (ein Objekt, zwei Düsen)',
     'maschine': maschine_02_06(MASCHINE), 'prozess': prozess(layer_height=0.12, initial_layer_print_height=0.12),
     'filamente': [PLA_02, PLA_06], 'liste': AUFGESETZT, 'schalter': ['--nozzle-volume-type', 'Standard,Standard'],
     'schlank': False},
]

uebersicht = []
for f in faelle:
    d = os.path.join(ziel, f['fall'])
    schreibe(os.path.join(d, 'machine.json'), f['maschine'])
    schreibe(os.path.join(d, 'process.json'), f['prozess'])
    for i, fil in enumerate(f['filamente'], 1):
        schreibe(os.path.join(d, f'filament{i}.json'), fil)
    uebersicht.append({
        'fall': f['fall'], 'titel': f['titel'], 'liste': os.path.join(ziel, f['liste']),
        'schalter': ['--filament-map-mode', 'Manual', '--filament-map', '1,2'] + f['schalter'],
        'regeln_h2c': f.get('regeln_h2c', False), 'schlank': f['schlank'],
        'soll_duesen': [float(x) for x in f['maschine']['nozzle_diameter']],
        'filament_namen': [fil.get('name') for fil in f['filamente']],
    })
    print(f"{f['fall']}: {f['titel']}")
schreibe(os.path.join(ziel, 'faelle.json'), uebersicht)
print(f'{len(faelle)} Fälle in {ziel}')
