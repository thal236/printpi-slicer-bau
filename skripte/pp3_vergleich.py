#!/usr/bin/env python3
"""Bisherige Drucke gleich? Das neue Programm inhaltlich gegen das Release pp3 vergleichen.

Aufruf: pp3_vergleich.py <bericht.md> --faelle <fall> [<fall> …] --neu <ordner> [<ordner> …]
                         --alt <ordner-pp3> [<ordner-pp3> …] [--erwarteter-abbruch <fall>=<exit> …]

Bambu Studio slict den H2C schon gegen sich selbst nicht deterministisch (pp3 gegen pp3: 160–210 Zeilen Unterschied,
gesehen 15.12.2026). Darum kein Byte-Vergleich, sondern Kennwerte je Fall <name>.gcode.3mf (Entscheidung 15.12.2026):
- Zahl der Schichten (; total layer number)
- Filament je Filament in mm und g (G-Code-Kopf) innerhalb ±0,5 % (mindestens die Rundung 0,01)
- Druckzeit laut slice_info.config (prediction) innerhalb ±1 %
- Düsen-/Extruderzuordnung in slice_info.config gleich: filament_maps, Modus, Düsentypen, je Filament group_id,
  nozzle_diameter, volume_type, alle <nozzle>-Angaben
- T-Befehle je Werkzeug (Anzahl)
- Temperaturbefehle (M104/M109/M140/M190/M141/M191, als Menge mit Anzahl) und Startbefehle (bis
  ; MACHINE_START_GCODE_END bzw. erste Schicht, ohne M73 Fortschritt/Restzeit) gleich
- CONFIG_BLOCK Schlüssel für Schlüssel gleich (alle Einstellungen, mit denen geslict wurde)
- übrige Befehle (alles außer G0–G3 Fahrten, G17 XY-Bogenebene und M73 Fortschritt; G17 schwankt schon pp3 gegen pp3) als Menge mit Anzahl gleich, z. B. Rückzug,
  M620/M621, M900, Lüfter
Zeitstempel, Kommentare und Reihenfolge innerhalb einer Schicht zählen nicht.
Ein Fall ist „gleich“, wenn jeder neue Lauf mit mindestens einem pp3-Lauf in allen Kennwerten übereinstimmt.
Sonst „ABWEICHUNG“ -> Exit 1 (bau.yml sperrt dann das Release). Ein Fall aus --faelle, der fehlt, und ein fehlender
Kennwert gelten ebenfalls als ABWEICHUNG. Ausnahme nur für Fälle aus --erwarteter-abbruch <fall>=<exit>: dort muss
JEDER neue Lauf mit genau diesem Exitcode enden (sauberer Abbruch) und JEDER pp3-Lauf entweder ebenso oder mit
einem Signal/Absturz (Exit >= 128); Exitcodes aus <ordner>/<fall>.exit. Alles andere ist ABWEICHUNG. (Fall
h2c_mehrfarbig: pp3 stürzt ab, neu weist mit Exit 9 ab.) Dass die Eingabe vorhanden und nicht leer ist, prüft
bau.yml vorher.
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
faelle = args[args.index('--faelle') + 1:args.index('--neu')]
neue = args[args.index('--neu') + 1:args.index('--alt')]
ende = args.index('--erwarteter-abbruch') if '--erwarteter-abbruch' in args else len(args)
alte = args[args.index('--alt') + 1:ende]
abbruch = {x.split('=')[0]: int(x.split('=')[1]) for x in args[ende + 1:]}


def exitcode(ordner, fall):
    try:
        with open(os.path.join(ordner, fall + '.exit'), encoding='utf-8') as d:
            return int(d.read().strip())
    except (OSError, ValueError):
        return None

TEMP = re.compile(r'^M(104|109|140|190|141|191)\b')
WERKZEUG = re.compile(r'^T\d+\b')
FAHRT = re.compile(r'^(G[0-3]|G17|M73)\b')  # Fahrten, Bögen samt XY-Ebene (G17 schwankt pp3 gegen pp3), Fortschritt
ZUORDNUNG = ('filament_maps', 'multi_nozzle_diameter_mode', 'nozzle_diameters', 'nozzle_volume_type',
             'extruder_type', 'has_filament_switcher', 'enable_filament_dynamic_map')
# Kennwerte, ohne die ein Lauf nicht vergleichbar ist
PFLICHT = ('schichten', 'mm', 'g', 'zeit', 'start', 'konfig', 'filamente')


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
    start, temp, werkzeug, befehle, konfig = [], Counter(), Counter(), Counter(), {}
    im_start, start_fertig, im_konfig = False, False, False
    for zeile in text.splitlines():
        if zeile.startswith('; total layer number:'):
            k['schichten'] = int(zeile.split(':', 1)[1])
        elif zeile.startswith('; total filament length [mm]'):
            k['mm'] = zahlen(zeile)
        elif zeile.startswith('; total filament weight [g]'):
            k['g'] = zahlen(zeile)
        elif zeile.startswith('; CONFIG_BLOCK_START'):
            im_konfig = True
        elif zeile.startswith('; CONFIG_BLOCK_END'):
            im_konfig = False
        elif im_konfig and ' = ' in zeile:
            schluessel, wert = zeile[2:].split(' = ', 1)
            konfig[schluessel.strip()] = wert.strip()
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
            werkzeug[befehl.split()[0]] += 1  # je Werkzeug (T1 H-1 und T1 H0 zählen als T1)
        if not FAHRT.match(befehl):
            befehle[befehl] += 1
    k.update(start=start, temp=temp, werkzeug=werkzeug, befehle=befehle, konfig=konfig)
    platte = ET.fromstring(info).find('plate')  # nosec B314 - eigene Slicer-Ausgabe
    if platte is None:
        return None
    meta = {m.get('key'): m.get('value') for m in platte.findall('metadata')}
    k['zeit'] = float(meta.get('prediction') or 0)
    k['zuordnung'] = {s: meta.get(s) for s in ZUORDNUNG}
    k['filamente'] = [(f.get('id'), f.get('group_id'), f.get('nozzle_diameter'), f.get('volume_type'))
                      for f in platte.findall('filament')]
    k['duesen'] = [tuple(sorted(d.attrib.items())) for d in platte.findall('nozzle')]
    return k


def fehlend(k):
    return [p for p in PFLICHT if k.get(p) in (None, [], {}, 0, 0.0)]


def nah(a, b, rel, absolut):
    return abs(a - b) <= max(rel * max(abs(a), abs(b)), absolut)


def mengen_text(a, b, n=4):
    """Kurz: was in a mehr bzw. weniger vorkommt als in b."""
    plus, minus = a - b, b - a
    teile = [f'+{x} ×{c}' for x, c in plus.most_common(n)] + [f'−{x} ×{c}' for x, c in minus.most_common(n)]
    return ', '.join(teile)


def unterschiede(a, b):
    """Liste der Kennwerte, in denen zwei Läufe abweichen (leer = inhaltlich gleich)."""
    u = [f'Kennwert fehlt: {p}' for p in fehlend(a) + fehlend(b)]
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
    if a['werkzeug'] != b['werkzeug']:
        u.append(f"T-Befehle je Werkzeug {dict(sorted(a['werkzeug'].items()))}/{dict(sorted(b['werkzeug'].items()))}")
    if a['temp'] != b['temp']:
        u.append('Temperaturbefehle: ' + mengen_text(a['temp'], b['temp']))
    if a['start'] != b['start']:
        u.append('Startbefehle')
    if a['konfig'] != b['konfig']:
        schl = sorted(x for x in set(a['konfig']) | set(b['konfig']) if a['konfig'].get(x) != b['konfig'].get(x))
        u.append('Einstellungen: ' + ', '.join(schl[:8]) + (' …' if len(schl) > 8 else ''))
    if a['befehle'] != b['befehle']:
        u.append('Befehle: ' + mengen_text(a['befehle'], b['befehle']))
    return u


zeilen = ['# Vergleich mit pp3 (bisherige Drucke, inhaltlich)', '']
kopf = [f'{len(neue)} Läufe neu gegen {len(alte)} Läufe pp3. Gleich = Schichten, Filament je Filament (±0,5 %), '
        'Druckzeit (±1 %), Düsen-/Extruderzuordnung, T-Befehle je Werkzeug, Temperatur- und Startbefehle, '
        'alle Einstellungen (CONFIG_BLOCK) und alle Befehle außer G0–G3/M73; Kommentare, Zeitstempel und '
        'Reihenfolge in der Schicht zählen nicht.', '',
        '| Fall | Schichten | T-Befehle | Druckzeit s | Läufe neu/pp3 | Urteil | Abweichung |',
        '|---|---|---|---|---|---|---|']
schlecht = []
vorhanden = {f[:-len('.gcode.3mf')] for o in alte + neue for f in os.listdir(o) if f.endswith('.gcode.3mf')}
for f in sorted(vorhanden - set(faelle)):
    kopf.append(f'| {f} | | | | | nicht erwartet (nicht geprüft) | |')
for f in faelle:
    alt_k = [k for k in (kennwerte(os.path.join(o, f + '.gcode.3mf')) for o in alte) if k]
    neu_k = [k for k in (kennwerte(os.path.join(o, f + '.gcode.3mf')) for o in neue) if k]
    if f in abbruch:
        soll = abbruch[f]
        neu_x = [exitcode(o, f) for o in neue]
        alt_x = [exitcode(o, f) for o in alte]
        ok = (all(x == soll for x in neu_x) and all(x is not None and (x == soll or x >= 128) for x in alt_x)
              and not neu_k)
        kopf.append(f"| {f} | | | | Exit neu {neu_x} / pp3 {alt_x} | "
                    f"{'erwarteter Abbruch' if ok else 'ABWEICHUNG'} | {'' if ok else f'erwartet neu Exit {soll}, pp3 Exit {soll} oder >= 128'} |")
        if not ok:
            schlecht.append(f)
        continue
    if not alt_k or len(neu_k) < len(neue):
        kopf.append(f'| {f} | | | | {len(neu_k)}/{len(alt_k)} | FEHLT = ABWEICHUNG | |')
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
    kopf.append(f"| {f} | {n['schichten']} | {sum(n['werkzeug'].values())} | {n['zeit']:.0f} | {len(neu_k)}/{len(alt_k)} | "
                f"{u} | {'; '.join(rest)} |")
if not faelle:
    schlecht.append('keine Fälle')
urteil = 'gleich' if not schlecht else 'ABWEICHUNG: ' + ', '.join(schlecht)
zeilen += [f'**Urteil: {urteil}**', ''] + kopf
with open(bericht, 'w', encoding='utf-8') as d:
    d.write('\n'.join(zeilen) + '\n')
print(f'pp3-Vergleich: {urteil}')
sys.exit(1 if schlecht else 0)
