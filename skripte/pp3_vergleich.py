#!/usr/bin/env python3
"""Bisherige Drucke gleich? Das neue Programm inhaltlich gegen das Release pp3 vergleichen.

Aufruf: pp3_vergleich.py <bericht.md> --neu <ordner> [<ordner> …] --alt <ordner-pp3> [<ordner-pp3> …]

Bambu Studio slict den H2C schon gegen sich selbst nicht deterministisch (pp3 gegen pp3: 160–210 Zeilen Unterschied,
gesehen 15.12.2026). Darum kein Byte-Vergleich, sondern Kennwerte je Fall <name>.gcode.3mf (Entscheidung 15.12.2026):
- Zahl der Schichten (; total layer number)
- Filament je Filament in mm und g (G-Code-Kopf) innerhalb ±0,5 % (mindestens die Rundung 0,01)
- Druckzeit laut slice_info.config (prediction) innerhalb ±1 %
- Düsen-/Extruderzuordnung in slice_info.config gleich: filament_maps, Modus, Düsentypen, je Filament group_id,
  nozzle_diameter, volume_type, alle <nozzle>-Angaben
- Zahl der Werkzeugwechsel (T-Befehle)
- Temperaturbefehle (M104/M109/M140/M190/M141/M191, als Menge mit Anzahl) und Startbefehle (bis
  ; MACHINE_START_GCODE_END bzw. erste Schicht, ohne M73 Fortschritt/Restzeit) gleich
Zeitstempel, Kommentare und Reihenfolge innerhalb einer Schicht zählen nicht.
Ein Fall ist „gleich“, wenn jeder neue Lauf mit mindestens einem pp3-Lauf in allen Kennwerten übereinstimmt.
Sonst „ABWEICHUNG“ -> Exit 1 (bau.yml sperrt dann das Release). Fehlende Fälle ebenso.
Eingaben werden nur gelesen (zip + XML + Text), nie ausgeführt.
"""
import os
import re
import sys
import xml.etree.ElementTree as ET  # nosec B405 - eigene Slicer-Ausgabe, nur Attribute lesen
import zipfile
from collections import Counter

bericht = sys.argv[1]
args = sys.argv[2:]
neue = args[args.index('--neu') + 1:args.index('--alt')]
alte = args[args.index('--alt') + 1:]

TEMP = re.compile(r'^M(104|109|140|190|141|191)\b')
WERKZEUG = re.compile(r'^T\d+\b')
ZUORDNUNG = ('filament_maps', 'multi_nozzle_diameter_mode', 'nozzle_diameters', 'nozzle_volume_type',
             'extruder_type', 'has_filament_switcher', 'enable_filament_dynamic_map')


def zahlen(zeile):
    return [float(x) for x in zeile.split(':', 1)[1].split(',') if x.strip()]


def kennwerte(pfad):
    """Kennwerte eines Laufs; None = Datei fehlt oder kaputt."""
    try:
        with zipfile.ZipFile(pfad) as z:
            text = z.read('Metadata/plate_1.gcode').decode('utf-8', 'replace')
            info = z.read('Metadata/slice_info.config').decode('utf-8', 'replace')
    except (OSError, KeyError, zipfile.BadZipFile):
        return None
    k = {'schichten': None, 'mm': [], 'g': []}
    start, temp, wechsel = [], Counter(), 0
    im_start, start_fertig = False, False
    for zeile in text.splitlines():
        if zeile.startswith('; total layer number:'):
            k['schichten'] = int(zeile.split(':', 1)[1])
        elif zeile.startswith('; total filament length [mm]'):
            k['mm'] = zahlen(zeile)
        elif zeile.startswith('; total filament weight [g]'):
            k['g'] = zahlen(zeile)
        elif zeile.startswith('; EXECUTABLE_BLOCK_START'):
            im_start = True
        elif zeile.startswith('; MACHINE_START_GCODE_END') or zeile.startswith('; CHANGE_LAYER'):
            start_fertig = True
        befehl = ' '.join(zeile.split(';', 1)[0].split())
        if not befehl:
            continue
        if im_start and not start_fertig and not befehl.startswith('M73'):  # M73 = Fortschritt/Restzeit
            start.append(befehl)
        if TEMP.match(befehl):
            temp[befehl] += 1
        if WERKZEUG.match(befehl):
            wechsel += 1
    k['start'] = start
    k['temp'] = temp
    k['wechsel'] = wechsel
    platte = ET.fromstring(info).find('plate')  # nosec B314 - eigene Slicer-Ausgabe
    meta = {m.get('key'): m.get('value') for m in platte.findall('metadata')}
    k['zeit'] = float(meta.get('prediction') or 0)
    k['zuordnung'] = {s: meta.get(s) for s in ZUORDNUNG}
    k['filamente'] = [(f.get('id'), f.get('group_id'), f.get('nozzle_diameter'), f.get('volume_type'))
                      for f in platte.findall('filament')]
    k['duesen'] = [tuple(sorted(d.attrib.items())) for d in platte.findall('nozzle')]
    return k


def nah(a, b, rel, absolut):
    return abs(a - b) <= max(rel * max(abs(a), abs(b)), absolut)


def unterschiede(a, b):
    """Liste der Kennwerte, in denen zwei Läufe abweichen (leer = inhaltlich gleich)."""
    u = []
    if a['schichten'] != b['schichten']:
        u.append(f"Schichten {a['schichten']}/{b['schichten']}")
    for art in ('mm', 'g'):
        if len(a[art]) != len(b[art]) or not all(nah(x, y, 0.005, 0.0101) for x, y in zip(a[art], b[art])):
            u.append(f'Filament {art} {a[art]}/{b[art]}')
    if not nah(a['zeit'], b['zeit'], 0.01, 0):
        u.append(f"Druckzeit {a['zeit']:.0f}/{b['zeit']:.0f} s")
    for s in ('zuordnung', 'filamente', 'duesen'):
        if a[s] != b[s]:
            u.append(f'Zuordnung ({s})')
    if a['wechsel'] != b['wechsel']:
        u.append(f"Werkzeugwechsel {a['wechsel']}/{b['wechsel']}")
    if a['temp'] != b['temp']:
        u.append('Temperaturbefehle')
    if a['start'] != b['start']:
        u.append('Startbefehle')
    return u


faelle = sorted({f[:-len('.gcode.3mf')] for o in alte + neue for f in os.listdir(o) if f.endswith('.gcode.3mf')})
zeilen = ['# Vergleich mit pp3 (bisherige Drucke, inhaltlich)', '']
kopf = [f'{len(neue)} Läufe neu gegen {len(alte)} Läufe pp3. Gleich = Schichten, Filament je Filament (±0,5 %), '
        'Druckzeit (±1 %), Düsen-/Extruderzuordnung, Werkzeugwechsel, Temperatur- und Startbefehle; Kommentare, '
        'Zeitstempel und Reihenfolge in der Schicht zählen nicht.', '',
        '| Fall | Schichten | Wechsel | Druckzeit s | Läufe neu/pp3 | Urteil | Abweichung |',
        '|---|---|---|---|---|---|---|']
schlecht = []
for f in faelle:
    alt_k = [k for k in (kennwerte(os.path.join(o, f + '.gcode.3mf')) for o in alte) if k]
    neu_k = [k for k in (kennwerte(os.path.join(o, f + '.gcode.3mf')) for o in neue) if k]
    if not alt_k or not neu_k or len(neu_k) < len(neue):
        kopf.append(f'| {f} | | | | {len(neu_k)}/{len(alt_k)} | FEHLT | |')
        schlecht.append(f)
        continue
    rest = []
    for n in neu_k:
        diffs = [unterschiede(n, a) for a in alt_k]
        if not any(not d for d in diffs):
            rest = min(diffs, key=len)
            break
    u = 'gleich' if not rest else 'ABWEICHUNG'
    if rest:
        schlecht.append(f)
    n = neu_k[0]
    kopf.append(f"| {f} | {n['schichten']} | {n['wechsel']} | {n['zeit']:.0f} | {len(neu_k)}/{len(alt_k)} | {u} | "
                f"{'; '.join(rest)} |")
if not faelle:
    schlecht.append('keine Fälle')
urteil = 'gleich' if not schlecht else 'ABWEICHUNG: ' + ', '.join(schlecht)
zeilen += [f'**Urteil: {urteil}**', ''] + kopf
with open(bericht, 'w', encoding='utf-8') as d:
    d.write('\n'.join(zeilen) + '\n')
print(f'pp3-Vergleich: {urteil}')
sys.exit(1 if schlecht else 0)
