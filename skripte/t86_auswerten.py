#!/usr/bin/env python3
"""T86: Ergebnisse der Fälle auswerten und einen Markdown-Bericht schreiben.

Aufruf: t86_auswerten.py <vorbereitet (faelle.json)> <ergebnis-ordner> <bericht.md>

Je Fall und Variante (voll, schlank): Exitcode, Fehlermeldungen, Schichthöhen, Linienbreiten je Filament/Düse
(laut Kommentar LINE_WIDTH und nachgerechnet aus E-Werten), größter Volumenstrom je Filament, T-Wechsel,
Düsenwechsel, Temperaturbefehle, Angaben in slice_info.config (was Drucker/Firmware zu sehen bekommen).
Der G-Code ist nicht vertrauenswürdig: er wird nur gelesen, nichts daraus ausgeführt.
"""
import json
import math
import os
import re
import statistics
import sys
from collections import Counter, defaultdict

VOR, ERG, BERICHT = sys.argv[1], sys.argv[2], sys.argv[3]
WAND = ('Outer wall', 'Inner wall')
FUELL = ('Sparse infill', 'Internal solid infill', 'Top surface', 'Bottom surface')


def zahl_liste(wert):
    out = []
    for t in re.split(r'[,;]', wert or ''):
        t = t.strip().strip('"')
        try:
            out.append(float(t))
        except ValueError:
            out.append(t)
    return out


def lies(pfad, grenze=None):
    try:
        with open(pfad, encoding='utf-8', errors='replace') as h:
            return h.read(grenze) if grenze else h.read()
    except OSError:
        return None


def konfig_block(text):
    cfg = {}
    m = re.search(r'; CONFIG_BLOCK_START\n(.*?); CONFIG_BLOCK_END', text, re.S)
    for zeile in (m.group(1) if m else '').splitlines():
        if zeile.startswith('; ') and ' = ' in zeile:
            k, v = zeile[2:].split(' = ', 1)
            cfg[k.strip()] = v.strip()
    return cfg


def bogen(x0, y0, x1, y1, i, j, uhrzeiger):
    cx, cy = x0 + i, y0 + j
    r = math.hypot(x0 - cx, y0 - cy)
    a0, a1 = math.atan2(y0 - cy, x0 - cx), math.atan2(y1 - cy, x1 - cx)
    w = (a0 - a1) if uhrzeiger else (a1 - a0)
    while w <= 1e-9:
        w += 2 * math.pi
    return r * w


def gcode_auswerten(text):
    cfg = konfig_block(text)
    fil_d = zahl_liste(cfg.get('filament_diameter', '1.75'))
    a = {
        'cfg': cfg, 't_befehle': Counter(), 't_wechsel': 0, 'duesenwechsel': text.count('; NOZZLE_CHANGE_START'),
        'schichthoehen': Counter(), 'schichten': 0, 'temperaturen': Counter(),
        'breite_kommentar': defaultdict(Counter), 'breite_rechnung': defaultdict(lambda: defaultdict(list)),
        'volumen_max': defaultdict(float), 'laenge': defaultdict(float), 'z_werte': set(),
    }
    start = text.find('; MACHINE_START_GCODE_END')
    ende = text.find('; MACHINE_END_GCODE_START')
    koerper = text[start if start >= 0 else 0: ende if ende > 0 else len(text)]
    x = y = 0.0
    absolut, e_relativ, e_abs = True, True, 0.0
    fil, merkmal, schicht_h, f = None, '', 0.0, 0.0
    letzter_t = None
    for zeile in koerper.splitlines():
        if zeile.startswith(';'):
            if zeile.startswith('; FEATURE: '):
                merkmal = zeile[11:].strip()
            elif zeile.startswith('; LINE_WIDTH: '):
                try:
                    if fil is not None:
                        a['breite_kommentar'][fil][round(float(zeile[14:]), 3)] += 1
                except ValueError:
                    pass
            elif zeile.startswith('; LAYER_HEIGHT: '):
                try:
                    schicht_h = float(zeile[16:])
                    a['schichthoehen'][round(schicht_h, 3)] += 1
                except ValueError:
                    pass
            elif zeile.startswith('; CHANGE_LAYER'):
                a['schichten'] += 1
            continue
        code = zeile.split(';', 1)[0].strip()
        if not code:
            continue
        teile = code.split()
        befehl = teile[0].upper()
        werte = {}
        for t in teile[1:]:
            try:
                werte[t[0].upper()] = float(t[1:])
            except (ValueError, IndexError):
                pass
        m = re.match(r'^T(\d+)$', befehl)
        if m:
            n = int(m.group(1))
            if n < 255:
                a['t_befehle'][n] += 1
                if letzter_t is not None and n != letzter_t:
                    a['t_wechsel'] += 1
                letzter_t = fil = n
            continue
        if befehl in ('M104', 'M109') and 'S' in werte:
            a['temperaturen'][(befehl, int(werte['S']), int(werte['T']) if 'T' in werte else None)] += 1
        elif befehl == 'G90':
            absolut = True
        elif befehl == 'G91':
            absolut = False
        elif befehl == 'M83':
            e_relativ = True
        elif befehl == 'M82':
            e_relativ = False
        elif befehl == 'G92' and 'E' in werte:
            e_abs = werte['E']
        elif befehl in ('G0', 'G1', 'G2', 'G3'):
            if 'F' in werte:
                f = werte['F']
            nx = (werte['X'] if absolut else x + werte['X']) if 'X' in werte else x
            ny = (werte['Y'] if absolut else y + werte['Y']) if 'Y' in werte else y
            if 'Z' in werte and absolut:
                a['z_werte'].add(round(werte['Z'], 3))
            if befehl in ('G2', 'G3') and ('I' in werte or 'J' in werte):
                laenge = bogen(x, y, nx, ny, werte.get('I', 0.0), werte.get('J', 0.0), befehl == 'G2')
            else:
                laenge = math.hypot(nx - x, ny - y)
            if 'E' in werte:
                de = werte['E'] if e_relativ else werte['E'] - e_abs
                if not e_relativ:
                    e_abs = werte['E']
                if de > 0 and laenge > 0.5 and fil is not None:
                    d = fil_d[fil] if fil < len(fil_d) and isinstance(fil_d[fil], float) else 1.75
                    flaeche = de * math.pi * d * d / 4 / laenge          # mm² Querschnitt
                    a['laenge'][fil] += laenge
                    if f > 0:
                        a['volumen_max'][fil] = max(a['volumen_max'][fil], flaeche * f / 60)
                    if schicht_h > 0 and merkmal in WAND + FUELL:
                        a['breite_rechnung'][fil][merkmal].append(flaeche / schicht_h + schicht_h * (1 - math.pi / 4))
            x, y = nx, ny
    return a


def slice_info(text):
    if not text:
        return {}
    info = {}
    for k in ('nozzle_diameters', 'nozzle_volume_type', 'printer_model_id', 'multi_nozzle_diameter_mode'):
        m = re.search(r'key="%s" value="([^"]*)"' % k, text)
        if m:
            info[k] = m.group(1)
    info['filamente'] = re.findall(r'<filament [^>]*>', text)
    return info


def wert_fuer(cfg, key, idx):
    w = zahl_liste(cfg.get(key, ''))
    return w[idx] if idx < len(w) else (w[0] if w else None)


def bewerten(a, soll):
    """Plausibilitätsprüfungen. soll = Düsendurchmesser je Extruder aus dem Druckerprofil."""
    cfg, hinweise = a['cfg'], []
    fmap = [int(v) for v in zahl_liste(cfg.get('filament_map', '1,1')) if isinstance(v, float)]
    duese = {}
    for fil in sorted(set(a['laenge']) | set(a['breite_kommentar'])):
        ext = fmap[fil] - 1 if fil < len(fmap) else 0
        d = soll[ext] if ext < len(soll) else soll[0]
        duese[fil] = (ext, d)
        breiten = [b for liste in a['breite_rechnung'][fil].values() for b in liste]
        if breiten:
            med = statistics.median(breiten)
            if med > 1.6 * d:
                hinweise.append(f'Filament {fil + 1} (Düse {d}): Linienbreite ~{med:.2f} mm > 1,6 × Düse – zu breit')
            elif med < 0.95 * d:
                hinweise.append(f'Filament {fil + 1} (Düse {d}): Linienbreite ~{med:.2f} mm < Düse – zu schmal')
        for h in a['schichthoehen']:
            if h > 0.7 * d + 1e-6 or h < 0.2 * d - 1e-6:
                hinweise.append(f'Schichthöhe {h} mm außerhalb des Fensters der Düse {d} '
                                f'({0.2 * d:.2f}–{0.7 * d:.2f} mm), genutzt von Filament {fil + 1}')
        vmax = wert_fuer(cfg, 'filament_max_volumetric_speed', fil)
        if isinstance(vmax, float) and a['volumen_max'][fil] > vmax * 1.05:
            hinweise.append(f'Filament {fil + 1}: Volumenstrom bis {a["volumen_max"][fil]:.1f} mm³/s > '
                            f'Grenze {vmax:g} mm³/s')
    return duese, sorted(set(hinweise))


def fmt_counter(c, n=6):
    return ', '.join(f'{k} ×{v}' for k, v in c.most_common(n)) or '–'


faelle = json.load(open(os.path.join(VOR, 'faelle.json'), encoding='utf-8'))
zeilen, details = [], []
for f in faelle:
    for variante in ('voll', 'schlank'):
        o = os.path.join(ERG, f['fall'], variante)
        if not os.path.isdir(o):
            continue
        exitcode = (lies(os.path.join(o, 'exitcode.txt')) or '?').strip()
        log = lies(os.path.join(o, 'log.txt')) or ''
        result = lies(os.path.join(o, 'result.json'))
        gcode = lies(os.path.join(o, 'plate_1.gcode'))
        si = slice_info(lies(os.path.join(o, 'slice_info.config')))
        log_auszug = [z for z in log.splitlines()
                      if re.search(r'error|fehler|warn|multi_nozzle|diameter|nozzle|not compatible|invalid', z, re.I)
                      and 'Maximum resident' not in z][-25:]
        titel = f"### Fall {f['fall']} – {variante}: {f['titel']}"
        det = [titel, '', f"Schalter: `{' '.join(f['schalter'])}`  ", f"Filamente: {', '.join(map(str, f['filament_namen']))}  ",
               f"Düsen laut Druckerprofil (links, rechts): {f['soll_duesen']}  ", f'Exitcode: **{exitcode}**', '']
        if result:
            det += ['result.json:', '```', result.strip()[:1500], '```', '']
        if gcode:
            a = gcode_auswerten(gcode)
            duese, hinweise = bewerten(a, f['soll_duesen'])
            cfg = a['cfg']
            det += [f"- nozzle_diameter (Konfig im G-Code): `{cfg.get('nozzle_diameter')}`, filament_map: "
                    f"`{cfg.get('filament_map')}`, nozzle_volume_type: `{cfg.get('nozzle_volume_type')}`",
                    f"- filament_diameter_map: `{cfg.get('filament_diameter_map')}`, multi_nozzle_diameter_mode: "
                    f"`{cfg.get('multi_nozzle_diameter_mode')}`",
                    f"- layer_height: `{cfg.get('layer_height')}`, erste Schicht: `{cfg.get('initial_layer_print_height')}`; "
                    f"Schichten: {a['schichten']}; LAYER_HEIGHT im G-Code: {fmt_counter(a['schichthoehen'])}",
                    f"- T-Befehle: {fmt_counter(a['t_befehle'])}; Wechsel: {a['t_wechsel']}; "
                    f"NOZZLE_CHANGE-Blöcke: {a['duesenwechsel']}",
                    f"- Temperaturbefehle: {fmt_counter(Counter({f'{k[0]} S{k[1]}' + (f' T{k[2]}' if k[2] is not None else ''): v for k, v in a['temperaturen'].items()}), 10)}",
                    f"- max. Volumenstrom laut Profil: `{cfg.get('filament_max_volumetric_speed')}`"]
            for fil in sorted(duese):
                ext, d = duese[fil]
                rech = {m: statistics.median(v) for m, v in a['breite_rechnung'][fil].items() if v}
                det.append(f"- Filament {fil + 1} → Extruder {ext + 1} (Düse {d}): Strecke {a['laenge'][fil]:.0f} mm, "
                           f"LINE_WIDTH {fmt_counter(a['breite_kommentar'][fil], 5)}; nachgerechnet "
                           + (', '.join(f'{m} {w:.2f}' for m, w in sorted(rech.items())) or '–')
                           + f"; max. Volumenstrom {a['volumen_max'][fil]:.1f} mm³/s")
            if si:
                det.append(f"- slice_info.config: nozzle_diameters=`{si.get('nozzle_diameters')}`, "
                           f"nozzle_volume_type=`{si.get('nozzle_volume_type')}`, Drucker=`{si.get('printer_model_id')}`")
                for fz in si.get('filamente', [])[:4]:
                    det.append(f'  - `{fz}`')
            det += ['', '**Auffällig:** ' + ('; '.join(hinweise) if hinweise else 'nichts'), '']
            breiten = '; '.join(
                f"F{fil + 1}/{duese[fil][1]}: " + (f"{statistics.median([b for v in a['breite_rechnung'][fil].values() for b in v]):.2f}"
                                                   if any(a['breite_rechnung'][fil].values()) else '–')
                for fil in sorted(duese))
            urteil = 'plausibel' if not hinweise else f'{len(hinweise)} Auffälligkeit(en)'
            zeilen.append(f"| {f['fall']} | {variante} | {exitcode} | {fmt_counter(a['schichthoehen'], 3)} | "
                          f"{a['t_wechsel']} / {a['duesenwechsel']} | {breiten} | {urteil} |")
        else:
            fehler = '; '.join(z.strip()[:160] for z in log_auszug[-3:]) or 'kein G-Code'
            zeilen.append(f"| {f['fall']} | {variante} | {exitcode} | – | – | – | kein G-Code: {fehler.replace('|', '/')} |")
            det += ['Kein G-Code erzeugt.', '']
        det += ['<details><summary>Protokoll-Auszug</summary>', '', '```', *log_auszug, '```', '</details>', '']
        details += det

with open(BERICHT, 'w', encoding='utf-8') as h:
    h.write('# T86 – gemischte Düsen am H2C (nur Slicen, kein Druck)\n\n')
    h.write('Filament 1 = Schrift (Düse links, Extruder 1), Filament 2 = Würfel (Düse rechts, Extruder 2).\n'
            'Linienbreite „nachgerechnet“ = aus E-Wert, Strecke und Schichthöhe (Wände und Füllung). '
            'Prüffenster Schichthöhe je Düse: 0,2–0,7 × Durchmesser (wie libslic3r `adaptive_layer_height_range`). '
            'Linienbreite auffällig bei > 1,6 × oder < 1,0 × Düse.\n\n')
    h.write('| Fall | Variante | Exit | Schichthöhen | T-Wechsel / Düsenwechsel | Linienbreite je Filament/Düse (mm) | Urteil |\n')
    h.write('|---|---|---|---|---|---|---|\n')
    h.write('\n'.join(zeilen) + '\n\n')
    h.write('\n'.join(details) + '\n')
print(f'Bericht: {BERICHT} ({len(zeilen)} Läufe)')
