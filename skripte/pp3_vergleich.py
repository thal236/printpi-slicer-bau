#!/usr/bin/env python3
"""Bisherige Drucke byte-gleich? G-Code des neuen Programms gegen das Release pp3 vergleichen.

Aufruf: pp3_vergleich.py <ordner-alt> <ordner-neu> <bericht.md> [<ordner-alt-wiederholt>]

Je Fall <name>.gcode.3mf in beiden Ordnern: Metadata/plate_1.gcode wird verglichen, ganz (Byte für Byte). Nur
Vorschaubild-Blöcke im G-Code (; THUMBNAIL_BLOCK_START … END, kommen mit pp4 neu dazu) werden vorher entfernt.
Mit <ordner-alt-wiederholt>: zweiter Lauf von pp3 – zeigt, ob das Slicen selbst gleich bleibt (Determinismus).
Exit 1, wenn ein Fall fehlt oder abweicht (bau.yml sperrt dann das Release).
Nur Text vergleichen, nichts ausführen.
"""
import difflib
import os
import sys
import zipfile

alt, neu, bericht = sys.argv[1], sys.argv[2], sys.argv[3]
wdh = sys.argv[4] if len(sys.argv) > 4 else None


def gcode(pfad):
    try:
        with zipfile.ZipFile(pfad) as z:
            text = z.read('Metadata/plate_1.gcode').decode('utf-8', 'replace')
    except (OSError, KeyError, zipfile.BadZipFile):
        return None
    aus, im_bild = [], False
    for zeile in text.splitlines():
        if zeile.startswith('; THUMBNAIL_BLOCK_START'):
            im_bild = True
        if not im_bild:
            aus.append(zeile)
        if zeile.startswith('; THUMBNAIL_BLOCK_END'):
            im_bild = False
    return aus


faelle = sorted(f[:-len('.gcode.3mf')] for f in os.listdir(alt) if f.endswith('.gcode.3mf'))
zeilen = ['# Vergleich mit pp3 (bisherige Drucke)', '',
          'G-Code (`Metadata/plate_1.gcode`) Byte für Byte, ohne Vorschaubild-Blöcke.', '',
          '| Fall | Zeilen pp3 | Zeilen neu | pp3 = neu | pp3 wiederholt gleich |', '|---|---|---|---|---|']
diffs, schlecht = [], []
for f in faelle:
    a = gcode(os.path.join(alt, f + '.gcode.3mf'))
    n = gcode(os.path.join(neu, f + '.gcode.3mf'))
    w = gcode(os.path.join(wdh, f + '.gcode.3mf')) if wdh else None
    if a is None or n is None:
        zeilen.append(f"| {f} | {'–' if a is None else len(a)} | {'–' if n is None else len(n)} | FEHLT | |")
        schlecht.append(f)
        continue
    gleich = a == n
    det = '–' if w is None else ('ja' if w == a else 'NEIN')
    zeilen.append(f"| {f} | {len(a)} | {len(n)} | {'ja' if gleich else 'NEIN'} | {det} |")
    if not gleich:
        schlecht.append(f)
        d = list(difflib.unified_diff(a, n, 'pp3', 'neu', n=1, lineterm=''))
        diffs += [f'## Diff {f} ({sum(1 for x in d if x[:1] in "+-") - 2} Zeilen)', '```'] + d[:60] + ['```', '']
if not faelle:
    zeilen.append('| – | | | keine Fälle | |')
    schlecht.append('keine Fälle')
urteil = 'identisch' if not schlecht else 'abweichend: ' + ', '.join(schlecht)
zeilen[2:2] = [f'**Urteil: {urteil}**', '']
with open(bericht, 'w', encoding='utf-8') as h:
    h.write('\n'.join(zeilen + [''] + diffs) + '\n')
print(f'pp3-Vergleich: {urteil}')
sys.exit(1 if schlecht else 0)
