#!/usr/bin/env python3
"""Großes Testmodell und Prozessprofil mit Stützen erzeugen (selbst erzeugt, keine Fremdlizenz).

Aufruf: testmodelle.py <profile/BBL> <prozessname> <ziel-ordner>
Erzeugt:
  pilz.stl         Pilz (Stiel + weit überhängender Hut, gewellte Oberfläche), rund 1,9 Mio. Dreiecke, ~96 MB.
                   Mitte bei (128, 128), passt auf X1C/H2C. Der Hut-Unterbau braucht Stützen.
  stuetzen.json    Prozessprofil: <prozessname> mit aufgelöster Vererbung, Stützen an (tree(auto)).
                   Beide Slicer (voll, schlank) bekommen dieselbe vollständige Datei.
"""
import glob
import json
import math
import os
import struct
import sys

profil_dir, prozess, ziel = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(ziel, exist_ok=True)

# ---------- Prozessprofil: Vererbung (inherits/include) auflösen, Stützen einschalten ----------
nach_name = {}
for f in glob.glob(os.path.join(profil_dir, 'process', '**', '*.json'), recursive=True):
    try:
        d = json.load(open(f, encoding='utf-8'))
    except (OSError, ValueError):
        continue
    if isinstance(d, dict) and 'name' in d:
        nach_name[d['name']] = d


def aufloesen(name, tiefe=0):
    if tiefe > 20 or name not in nach_name:
        raise SystemExit(f'Profil nicht gefunden: {name}')
    d = nach_name[name]
    erg = {}
    if d.get('inherits'):
        erg.update(aufloesen(d['inherits'], tiefe + 1))
    for inc in d.get('include', []) or []:
        erg.update(aufloesen(inc, tiefe + 1))
    erg.update(d)
    return erg


cfg = aufloesen(prozess)
for k in ('inherits', 'include', 'base_id', 'setting_id', 'filament_id'):
    cfg.pop(k, None)
cfg.update({'name': 'printpi Test Stuetzen', 'enable_support': '1', 'support_type': 'tree(auto)'})
json.dump(cfg, open(os.path.join(ziel, 'stuetzen.json'), 'w', encoding='utf-8'), indent=1)

# ---------- Pilz als Rotationskörper ----------
NT, NZ = 1200, 800          # Punkte je Ring, Anzahl Ringe -> 2*NT*(NZ-1) + 2*NT Dreiecke
H, CX, CY = 50.0, 128.0, 128.0


def radius(z):
    if z <= 28:
        return 10.0
    if z <= 36:
        return 10.0 + (z - 28) / 8 * 30.0          # flacher Überhang: braucht Stützen
    t = min((z - 36) / 14, 1.0)
    return 40.0 * math.sqrt(max(1 - t * t, 0.0))


zs = [H * i / NZ for i in range(NZ)]                # letzter Ring knapp unter der Spitze
cos_t = [math.cos(2 * math.pi * j / NT) for j in range(NT)]
sin_t = [math.sin(2 * math.pi * j / NT) for j in range(NT)]
welle = [1 + 0.02 * math.sin(24 * 2 * math.pi * j / NT) for j in range(NT)]
ringe = []
for z in zs:
    r = radius(z)
    ringe.append([(CX + r * welle[j] * cos_t[j], CY + r * welle[j] * sin_t[j], z) for j in range(NT)])

n_drei = 2 * NT * (NZ - 1) + 2 * NT
pack = struct.Struct('<12fH').pack
with open(os.path.join(ziel, 'pilz.stl'), 'wb') as o:
    o.write(b'printpi Testmodell Pilz'.ljust(80, b'\0') + struct.pack('<I', n_drei))
    puffer = []

    def dreieck(a, b, c):
        puffer.append(pack(0, 0, 0, *a, *b, *c, 0))
        if len(puffer) >= 100000:
            o.write(b''.join(puffer))
            puffer.clear()

    unten, spitze = (CX, CY, 0.0), (CX, CY, H)
    for j in range(NT):
        k = (j + 1) % NT
        dreieck(unten, ringe[0][k], ringe[0][j])
        for i in range(NZ - 1):
            a, b, c, d = ringe[i][j], ringe[i][k], ringe[i + 1][k], ringe[i + 1][j]
            dreieck(a, b, c)
            dreieck(a, c, d)
        dreieck(ringe[-1][j], ringe[-1][k], spitze)
    o.write(b''.join(puffer))
print(f'pilz.stl: {n_drei} Dreiecke, {os.path.getsize(os.path.join(ziel, "pilz.stl")) / 1e6:.0f} MB')
