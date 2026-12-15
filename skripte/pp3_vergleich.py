#!/usr/bin/env python3
"""Bisherige Drucke gleich? G-Code des neuen Programms gegen das Release pp3 vergleichen.

Aufruf: pp3_vergleich.py <ordner-neu> <bericht.md> <ordner-pp3-lauf1> [<ordner-pp3-lauf2> …]

Je Fall <name>.gcode.3mf: Metadata/plate_1.gcode, ohne Vorschaubild-Blöcke (; THUMBNAIL_BLOCK_START … END, kommen mit
pp4 neu dazu). Bambu Studio slict H2C-Fälle nicht ganz deterministisch (Läufe von pp3 untereinander weichen in wenigen
Zeilen ab, gesehen 15.12.2026). Darum mehrere pp3-Läufe:
- „identisch“: neu ist Byte für Byte gleich zu einem pp3-Lauf.
- „wie pp3 schwankend“: neu gleicht keinem Lauf, aber pp3 schwankt selbst und neu liegt nicht weiter weg vom
  nächsten pp3-Lauf als die pp3-Läufe voneinander (Zeilen im diff).
- sonst „ABWEICHUNG“ -> Exit 1 (bau.yml sperrt dann das Release). Fehlende Fälle ebenso.
Vergleich mit dem Programm diff (nur Textdateien, Eingaben werden nicht ausgeführt).
"""
import os
import subprocess
import sys
import tempfile
import zipfile

neu, bericht, alte = sys.argv[1], sys.argv[2], sys.argv[3:]
tmp = tempfile.mkdtemp()


def gcode(pfad, ziel):
    """Schreibt den G-Code ohne Vorschaubild-Blöcke nach ziel; gibt die Zeilenzahl zurück (None = fehlt)."""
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
    with open(ziel, 'w', encoding='utf-8') as h:
        h.write('\n'.join(aus) + '\n')
    return len(aus)


def abstand(a, b):
    """Anzahl unterschiedlicher Zeilen laut diff (0 = gleich)."""
    r = subprocess.run(['diff', a, b], capture_output=True, text=True, check=False)
    return sum(1 for z in r.stdout.splitlines() if z[:1] in '<>')


faelle = sorted(f[:-len('.gcode.3mf')] for f in os.listdir(alte[0]) if f.endswith('.gcode.3mf'))
zeilen = ['# Vergleich mit pp3 (bisherige Drucke)', '',
          f'G-Code ohne Vorschaubild-Blöcke, neu gegen {len(alte)} Läufe von pp3 (Bambu slict H2C-Fälle nicht ganz '
          'deterministisch).', '',
          '| Fall | Zeilen neu | pp3-Läufe | Abstand neu → nächster pp3-Lauf | größter Abstand pp3 ↔ pp3 | Urteil |',
          '|---|---|---|---|---|---|']
schlecht, schwankend = [], []
for f in faelle:
    pn = os.path.join(tmp, f'neu-{f}')
    zn = gcode(os.path.join(neu, f + '.gcode.3mf'), pn)
    laeufe = []
    for i, o in enumerate(alte):
        pa = os.path.join(tmp, f'alt{i}-{f}')
        if gcode(os.path.join(o, f + '.gcode.3mf'), pa) is not None:
            laeufe.append(pa)
    if zn is None or not laeufe:
        zeilen.append(f"| {f} | {zn if zn is not None else '–'} | {len(laeufe)} | | | FEHLT |")
        schlecht.append(f)
        continue
    nah = min(abstand(pa, pn) for pa in laeufe)
    streu = max((abstand(a, b) for i, a in enumerate(laeufe) for b in laeufe[i + 1:]), default=0)
    if nah == 0:
        u = 'identisch'
    elif streu > 0 and nah <= streu:
        u = 'wie pp3 schwankend'
        schwankend.append(f)
    else:
        u = 'ABWEICHUNG'
        schlecht.append(f)
    zeilen.append(f'| {f} | {zn} | {len(laeufe)} | {nah} | {streu} | {u} |')
if not faelle:
    schlecht.append('keine Fälle')
urteil = ('identisch' if not schwankend else 'identisch bzw. wie pp3 schwankend (' + ', '.join(schwankend) + ')') \
    if not schlecht else 'ABWEICHUNG: ' + ', '.join(schlecht)
zeilen[2:2] = [f'**Urteil: {urteil}**', '']
with open(bericht, 'w', encoding='utf-8') as h:
    h.write('\n'.join(zeilen) + '\n')
print(f'pp3-Vergleich: {urteil}')
sys.exit(1 if schlecht else 0)
