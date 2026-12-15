#!/usr/bin/env python3
"""Bisherige Drucke gleich? G-Code des neuen Programms gegen das Release pp3 vergleichen.

Aufruf: pp3_vergleich.py <bericht.md> --neu <ordner> [<ordner> …] --alt <ordner-pp3> [<ordner-pp3> …]

Je Fall <name>.gcode.3mf: Metadata/plate_1.gcode, ohne Vorschaubild-Blöcke (; THUMBNAIL_BLOCK_START … END, kommen mit
pp4 neu dazu). Bambu Studio slict H2C-Fälle nicht ganz deterministisch (Läufe von pp3 untereinander weichen in wenigen
Zeilen ab, gesehen 15.12.2026; derselbe Fall kann in drei Läufen gleich und im vierten anders ausfallen). Darum laufen
beide Programme mehrmals:
- „identisch“: ein neuer Lauf ist Byte für Byte gleich zu einem pp3-Lauf.
- „schwankend“: kein Paar gleich, aber eines der beiden Programme schwankt in diesem Fall selbst, und der kleinste
  Abstand neu ↔ pp3 ist nicht größer als die größte Eigen-Schwankung (Zeilen im diff).
- sonst „ABWEICHUNG“ -> Exit 1 (bau.yml sperrt dann das Release). Fehlende Fälle ebenso.
Vergleich mit dem Programm diff (nur Textdateien, Eingaben werden nicht ausgeführt).
"""
import os
import subprocess
import sys
import tempfile
import zipfile

bericht = sys.argv[1]
args = sys.argv[2:]
neue = args[args.index('--neu') + 1:args.index('--alt')]
alte = args[args.index('--alt') + 1:]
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


faelle = sorted({f[:-len('.gcode.3mf')] for o in alte + neue for f in os.listdir(o) if f.endswith('.gcode.3mf')})
zeilen = ['# Vergleich mit pp3 (bisherige Drucke)', '',
          f'G-Code ohne Vorschaubild-Blöcke, {len(neue)} Läufe neu gegen {len(alte)} Läufe pp3 (Bambu slict H2C-Fälle '
          'nicht ganz deterministisch).', '',
          '| Fall | Zeilen neu | Läufe neu/pp3 | kleinster Abstand neu ↔ pp3 | Schwankung pp3 | Schwankung neu | Urteil |',
          '|---|---|---|---|---|---|---|']
schlecht, schwankend = [], []
def laeufe_von(ordner, kennung, f):
    aus, zeilenzahl = [], None
    for i, o in enumerate(ordner):
        pfad = os.path.join(tmp, f'{kennung}{i}-{f}')
        z = gcode(os.path.join(o, f + '.gcode.3mf'), pfad)
        if z is not None:
            aus.append(pfad)
            zeilenzahl = z
    return aus, zeilenzahl


def streuung(laeufe):
    return max((abstand(a, b) for i, a in enumerate(laeufe) for b in laeufe[i + 1:]), default=0)


for f in faelle:
    alt_l, _ = laeufe_von(alte, 'alt', f)
    neu_l, zn = laeufe_von(neue, 'neu', f)
    if not alt_l or not neu_l:
        zeilen.append(f"| {f} | {zn if zn is not None else '–'} | {len(neu_l)}/{len(alt_l)} | | | | FEHLT |")
        schlecht.append(f)
        continue
    nah = min(abstand(a, n) for a in alt_l for n in neu_l)
    s_alt, s_neu = streuung(alt_l), streuung(neu_l)
    if nah == 0:
        u = 'identisch'
    elif max(s_alt, s_neu) > 0 and nah <= max(s_alt, s_neu):
        u = 'schwankend'
        schwankend.append(f)
    else:
        u = 'ABWEICHUNG'
        schlecht.append(f)
    zeilen.append(f'| {f} | {zn} | {len(neu_l)}/{len(alt_l)} | {nah} | {s_alt} | {s_neu} | {u} |')
if not faelle:
    schlecht.append('keine Fälle')
urteil = ('identisch' if not schwankend else 'identisch bzw. schwankend wie pp3 (' + ', '.join(schwankend) + ')') \
    if not schlecht else 'ABWEICHUNG: ' + ', '.join(schlecht)
zeilen[2:2] = [f'**Urteil: {urteil}**', '']
with open(bericht, 'w', encoding='utf-8') as h:
    h.write('\n'.join(zeilen) + '\n')
print(f'pp3-Vergleich: {urteil}')
sys.exit(1 if schlecht else 0)
