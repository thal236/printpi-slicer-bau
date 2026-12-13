#!/usr/bin/env python3
"""G-Code der Varianten gegen voll vergleichen. Aufruf: vergleich.py <artefakte-ordner> <ausgabe.md>

Sucht <ordner>/**/gcode/<variante>.gcode, vergleicht jede Variante mit voll:
Zeilen, Kopfkommentare (Zeit, Filament), Bewegungen, Extrusion (E-Summe), Diff ohne Kommentare.
"""
import glob
import os
import re
import subprocess
import sys

ordner, ausgabe = sys.argv[1], sys.argv[2]
dateien = {}
for f in glob.glob(os.path.join(ordner, '**', 'gcode', '*.gcode'), recursive=True):
    dateien[os.path.splitext(os.path.basename(f))[0]] = f

KOPF = re.compile(r'(time|filament|weight|layer|cost|length|volume|printer_model|max_z|total)', re.I)


def auswerten(pfad):
    w = {'zeilen': 0, 'G0': 0, 'G1': 0, 'G2/G3': 0, 'G1 mit E>0': 0, 'E vor (mm)': 0.0, 'E zurück (mm)': 0.0,
         'Schichtwechsel': 0, 'kopf': []}
    relativ = True
    e_letzt = 0.0
    im_kopf = False
    with open(pfad, encoding='utf-8', errors='replace') as f:
        for zeile in f:
            w['zeilen'] += 1
            z = zeile.strip()
            if z.startswith(';'):
                if 'HEADER_BLOCK_START' in z:
                    im_kopf = True
                elif 'HEADER_BLOCK_END' in z:
                    im_kopf = False
                elif im_kopf or (len(w['kopf']) < 40 and KOPF.search(z) and ('estimated' in z or 'filament used' in z
                                                                             or 'total' in z)):
                    if len(w['kopf']) < 40:
                        w['kopf'].append(z)
                if z.startswith('; CHANGE_LAYER') or z.startswith(';LAYER_CHANGE'):
                    w['Schichtwechsel'] += 1
                continue
            befehl = z.split(';', 1)[0].strip()
            if not befehl:
                continue
            teile = befehl.split()
            c = teile[0].upper()
            if c == 'M82':
                relativ = False
            elif c == 'M83':
                relativ = True
            elif c == 'G92':
                for t in teile[1:]:
                    if t[:1].upper() == 'E':
                        try:
                            e_letzt = float(t[1:])
                        except ValueError:
                            pass
            elif c in ('G0', 'G1', 'G2', 'G3'):
                w['G2/G3' if c in ('G2', 'G3') else c] += 1
                for t in teile[1:]:
                    if t[:1].upper() == 'E':
                        try:
                            e = float(t[1:])
                        except ValueError:
                            continue
                        d = e if relativ else e - e_letzt
                        if not relativ:
                            e_letzt = e
                        if d > 0:
                            w['E vor (mm)'] += d
                            if c == 'G1':
                                w['G1 mit E>0'] += 1
                        else:
                            w['E zurück (mm)'] += -d
    return w


def ohne_kommentare(pfad, ziel):
    with open(pfad, encoding='utf-8', errors='replace') as f, open(ziel, 'w') as o:
        for zeile in f:
            b = zeile.split(';', 1)[0].strip()
            if b:
                o.write(b + '\n')


def vergleiche(dateien, titel, tmp):
    """Gibt (Markdown-Zeilen, Urteil) zurück: identisch / abweichend / unvollständig."""
    aus = [f'# G-Code-Vergleich ({titel})', '']
    urteil = 'unvollständig'
    if 'voll' not in dateien:
        aus.append('**Kein G-Code von voll vorhanden** – Vergleich nicht möglich. Gefunden: ' + ', '.join(sorted(dateien)) or '–')
    elif len(dateien) > 1:
        urteil = 'identisch'
        werte = {v: auswerten(p) for v, p in sorted(dateien.items())}
        namen = ['voll'] + [v for v in sorted(werte) if v != 'voll']
        aus += ['| Kennzahl | ' + ' | '.join(namen) + ' |', '|---|' + '---|' * len(namen)]
        for k in ['zeilen', 'Schichtwechsel', 'G0', 'G1', 'G1 mit E>0', 'G2/G3', 'E vor (mm)', 'E zurück (mm)']:
            zellen = []
            for v in namen:
                x = werte[v][k]
                zellen.append(f'{x:.2f}' if isinstance(x, float) else str(x))
            aus.append(f'| {k} | ' + ' | '.join(zellen) + ' |')
        aus.append('')
        for v in namen:
            aus += [f'## Kopf {v}', '```'] + werte[v]['kopf'] + ['```', '']
        os.makedirs(tmp, exist_ok=True)
        ohne_kommentare(dateien['voll'], tmp + '/voll.txt')
        for v in namen[1:]:
            ohne_kommentare(dateien[v], tmp + f'/{v}.txt')
            d = subprocess.run(['diff', tmp + '/voll.txt', tmp + f'/{v}.txt'], capture_output=True, text=True).stdout
            minus = sum(1 for z in d.splitlines() if z.startswith('<'))
            plus = sum(1 for z in d.splitlines() if z.startswith('>'))
            aus += [f'## Diff voll → {v} (ohne Kommentare)', '',
                    f'Befehlszeilen nur in voll: {minus}, nur in {v}: {plus}' + (' – **identisch**' if not d else ''), '']
            if d:
                urteil = 'abweichend'
                aus += ['Anfang des Diffs:', '```'] + d.splitlines()[:80] + ['```', '']
    return aus, urteil

alle, urteile = [], []
proben = [('', 'Würfel 20 mm, X1C, PLA'), ('-gross', 'Pilz 1,9 Mio. Dreiecke, Baumstützen, X1C, PLA')]
for endung, titel in proben:
    teil = {n[:len(n) - len(endung)] if endung else n: p for n, p in dateien.items()
            if (n.endswith(endung) if endung else '-' not in n)}
    aus, urteil = vergleiche(teil, titel, '/tmp/vgl' + endung) if teil else ([f'# {titel}: kein G-Code'], 'unvollständig')
    alle += aus
    urteile.append(f'{titel}: {urteil}')
alle = ['## Urteil', ''] + [f'- {u}' for u in urteile] + [''] + alle
open(ausgabe, 'w').write('\n'.join(alle) + '\n')
# Maschinenlesbar für den Release-Schritt: eine Zeile je Probe, Release nur wenn alle 'identisch'.
open(os.path.join(os.path.dirname(ausgabe) or '.', 'urteil.txt'), 'w').write('\n'.join(urteile) + '\n')
print('\n'.join(alle))
