#!/usr/bin/env python3
"""T86 mehr Größen: Slice-Ergebnisse auswerten und Bericht schreiben.

Aufruf: t86_mehr_auswerten.py <fall-ordner> <bericht.md>

Erwartet je Fall <ordner>/<fall>/ mit plan.json, exitcode.txt, slice.log und ggf. aus.gcode.3mf.
Wertet aus: Exitcode, Fehler/Warnungen, Werkzeug- und Düsenwechsel (T…/H…, M620 … H…), angekündigte
Durchmesser (M620.10 … H…), Linienbreiten und Schichthöhen je Werkzeug, Kopf in slice_info.config.
Gleiche Größe (Plan mit "modus"): group_id je Filament gegen den Plan, filament_maps (Extruder je Filament)
gegen group_id (Platz 0 = links = 1, Lager = rechts = 2).
Exit 1, wenn ein Fall ABWEICHUNG, UNERWARTET oder keinen G-Code hat (bau.yml sperrt dann das Release).
Nur Text auswerten, nichts ausführen (Eingaben sind nicht vertrauenswürdig).
"""
import json
import os
import re
import sys
import zipfile
from collections import Counter, defaultdict

ordner, bericht = sys.argv[1], sys.argv[2]
ERWARTET_FEHLER = {'N1': 'Mehrdurchmesser-Regelsatz', 'N2': 'Plätze', 'NG1': 'zu viele Filamente',
                   'NG2': 'Druckerprofil ist für', 'NG3': 'Düsentyp "High Flow" (rechts, Platz 3) geht im Modus je_filament',
                   'NG4': 'Düsentyp "High Flow" (rechts, Platz 2) geht im Modus auto_spuelen'}

# Fälle, die die Düsenplan-Prüfung mit Exit 6 abweisen muss
EXIT_6 = {'NG1', 'NG2', 'NG3', 'NG4'}

def lies(p, n=None):
    try:
        with open(p, encoding='utf-8', errors='replace') as h:
            return h.read() if n is None else h.read(n)
    except OSError:
        return ''


def gcode_und_info(pfad):
    if not os.path.isfile(pfad):
        return '', ''
    try:
        with zipfile.ZipFile(pfad) as z:
            namen = z.namelist()
            g = z.read('Metadata/plate_1.gcode').decode('utf-8', 'replace') if 'Metadata/plate_1.gcode' in namen else ''
            i = z.read('Metadata/slice_info.config').decode('utf-8', 'replace') if 'Metadata/slice_info.config' in namen else ''
            return g, i
    except (zipfile.BadZipFile, KeyError, OSError):
        return '', ''


def auswerten(gcode):
    werkzeug = None
    breite = None
    schicht = None
    breiten = defaultdict(Counter)        # werkzeug -> Counter(Breite)
    schichten = defaultdict(Counter)      # werkzeug -> Counter(Schichthöhe) beim Extrudieren
    t_folge, h_folge, m620_h, ankuendigung = [], [], [], Counter()
    for zeile in gcode.splitlines():
        if zeile.startswith(';'):
            if zeile.startswith('; LINE_WIDTH: '):
                breite = zeile.split(':', 1)[1].strip()
            elif zeile.startswith('; LAYER_HEIGHT: '):
                schicht = zeile.split(':', 1)[1].strip()
            continue
        befehl = zeile.split(';', 1)[0].strip()
        if not befehl:
            continue
        m = re.match(r'^T(\d+)(?:\s+H(-?\d+))?$', befehl)
        if m:
            t = int(m.group(1))
            if t < 255:  # T255/T1000 usw. sind Sonderbefehle
                werkzeug = t
                t_folge.append(t)
                if m.group(2) is not None:
                    h_folge.append(int(m.group(2)))
            continue
        m = re.match(r'^M620 S(\d+)A?(?:\s+H(-?\d+))?', befehl)
        if m and m.group(2) is not None:
            m620_h.append((int(m.group(1)), int(m.group(2))))
            continue
        m = re.match(r'^M620\.10 A[01] .*\bH([0-9.]+)', befehl)
        if m:
            ankuendigung[m.group(1)] += 1
            continue
        if werkzeug is not None and befehl.startswith(('G1 ', 'G2 ', 'G3 ')) and re.search(r'\bE[0-9.]', befehl) \
                and ('X' in befehl or 'Y' in befehl):
            if breite:
                breiten[werkzeug][breite] += 1
            if schicht:
                schichten[werkzeug][schicht] += 1
    return t_folge, h_folge, m620_h, ankuendigung, breiten, schichten


def kopf(info):
    werte = {}
    for k in ('nozzle_diameters', 'nozzle_volume_type', 'multi_nozzle_diameter_mode', 'printer_model_id',
              'filament_maps', 'enable_filament_dynamic_map'):
        m = re.search(r'key="%s" value="([^"]*)"' % k, info)
        if m:
            werte[k] = m.group(1)
    duesen = re.findall(r'<nozzle ([^/]*)/>', info)
    filamente = re.findall(r'<filament ([^/]*)/>', info)
    return werte, duesen, filamente


def kurz(counter, n=6):
    return ', '.join(f'{k} ({v})' for k, v in counter.most_common(n)) or '–'


zeilen = ['# T86 mehr Größen – Slice-Bericht', '',
          'Nur Slicen, kein Druck. Erwartungen und Hintergrund: `docs/T86_MEHR_GROESSEN.md`.', '']
urteil = []
schlecht = []  # Fälle mit ABWEICHUNG/UNERWARTET/kein G-Code -> Exit 1
for fall in sorted(d for d in os.listdir(ordner) if os.path.isdir(os.path.join(ordner, d))):
    p = os.path.join(ordner, fall)
    if not os.path.isfile(os.path.join(p, 'plan.json')):
        continue
    plan = json.loads(lies(os.path.join(p, 'plan.json')) or '{}')
    code = lies(os.path.join(p, 'exitcode.txt')).strip() or '?'
    log = lies(os.path.join(p, 'slice.log'))
    gcode, info = gcode_und_info(os.path.join(p, 'aus.gcode.3mf'))
    platz_d = {d['platz']: d['durchmesser'] for d in plan.get('duesen', [])}
    erwartet = json.loads(lies(os.path.join(p, 'erwartet.json')) or '{}').get('filament_platz')
    zeilen += [f'## Fall {fall}', '', f"Modus: {plan.get('modus', 'ohne Angabe')}",
               'Düsen: ' + ', '.join(f"Platz {d['platz']} {d['seite']} {d['durchmesser']} {d.get('typ', 'Standard')}"
                                     for d in plan.get('duesen', [])),
               'Filament → Platz: ' + ', '.join(f'F{i + 1}→{pl} ({platz_d.get(pl, "?")} mm)'
                                                for i, pl in enumerate(plan.get('filamente') or erwartet or [])),
               f"Schichthöhe: {plan.get('schichthoehe', 'Profil')}, Feinbereich: {plan.get('feinbereich', 'aus')}",
               '', f'**Exitcode: {code}**', '']
    meldungen = [z for z in log.splitlines()
                 if re.search(r'FEHLER|Warnung|Hinweis|error|Düsenplan|erwartet|Schichtraster|Feinbereich|Platz', z)]
    if meldungen:
        zeilen += ['```'] + meldungen[:60] + ['```', '']
    if fall in ERWARTET_FEHLER:
        ok = code not in ('0', '?') and ERWARTET_FEHLER[fall] in log
        if fall in EXIT_6 and code != '6':
            ok = False
        urteil.append(f'{fall}: ' + ('Fehler wie erwartet' if ok else 'UNERWARTET'))
        if not ok:
            schlecht.append(fall)
        continue
    if not gcode:
        urteil.append(f'{fall}: kein G-Code (Exit {code})')
        schlecht.append(fall)
        zeilen += ['Kein G-Code.', '']
        continue
    t_folge, h_folge, m620_h, ankuendigung, breiten, schichten = auswerten(gcode)
    wechsel = sum(1 for a, b in zip(t_folge, t_folge[1:]) if a != b)
    zeilen += [f'- Werkzeugwechsel: {wechsel} (T-Befehle {len(t_folge)}, Werkzeuge {sorted(set(t_folge))})',
               f'- Düsen-Nr. an T (H…): {kurz(Counter(h_folge))}',
               f'- M620 S… H… (Filament, Düse): {kurz(Counter(m620_h))}',
               f'- angekündigte Durchmesser M620.10 H…: {kurz(ankuendigung)}', '',
               '| Werkzeug (Filament) | Düse laut Plan | Linienbreiten (Anzahl Züge) | Schichthöhen (Anzahl Züge) |',
               '|---|---|---|---|']
    filamente = plan.get('filamente') or erwartet or []
    for w in sorted(set(breiten) | set(schichten)):
        d = platz_d.get(filamente[w], '?') if w < len(filamente) else '?'
        zeilen.append(f'| T{w} (F{w + 1}) | {d} mm | {kurz(breiten[w])} | {kurz(schichten[w])} |')
    werte, duesen, fil = kopf(info)
    zeilen += ['', '`slice_info.config`: ' + ', '.join(f'{k}={v}' for k, v in werte.items())]
    zeilen += [f'- `<nozzle {d.strip()}/>`' for d in duesen]
    zeilen += [f'- `<filament {f.strip()[:160]}/>`' for f in fil]
    zeilen.append('')
    # Gleich-Größe-Fälle: Filament -> Düse (group_id) aus slice_info.config gegen den Plan
    gruppen = {}
    for f in fil:
        mi, mg = re.search(r'\bid="(\d+)"', f), re.search(r'group_id="([^"]*)"', f)
        if mi and mg:
            gruppen[int(mi.group(1))] = mg.group(1)
    if 'modus' in plan:
        ist = [gruppen.get(i + 1, '?') for i in range(len(erwartet or gruppen))]
        # filament_maps (Extruder je Filament, 1 = links, 2 = rechts) muss zu group_id passen
        fmaps = (werte.get('filament_maps') or '').split()
        maps_ok = len(fmaps) >= len(ist) and bool(ist)
        for i, g in enumerate(ist):
            seiten = {1 if x.strip() == '0' else 2 for x in g.split(',') if x.strip().isdigit()}
            if len(seiten) != 1 or i >= len(fmaps) or fmaps[i] != str(seiten.pop()):
                maps_ok = False
        maps_text = f'filament_maps {fmaps} ' + ('passt' if maps_ok else 'ABWEICHUNG')
        if erwartet is not None:
            ok = ist == [str(x) for x in erwartet]
            urteil.append(f'{fall}: Exit {code}, group_id je Filament {ist}, Plan {erwartet} -> '
                          + ('passt' if ok else 'ABWEICHUNG') + f', {maps_text}, {wechsel} Wechsel')
        else:
            ok = bool(ist) and '?' not in ist
            eigene = len(set(ist)) == len(ist)
            urteil.append(f'{fall}: Exit {code}, Bambu wählte group_id {ist} ('
                          + ('je Filament eigene Düse' if eigene else 'Düsen geteilt') + ')'
                          + ('' if ok else ' UNERWARTET') + f', {maps_text}, {wechsel} Wechsel')
        if not ok or not maps_ok or code != '0':
            schlecht.append(fall)
        continue
    # Kurzurteil: alle Größen benutzt und angekündigt?
    benutzt = {platz_d.get(filamente[w]) for w in breiten if w < len(filamente)}
    angekuendigt = {float(k) for k in ankuendigung}
    fehlt = sorted(d for d in benutzt if d is not None and all(abs(d - a) > 1e-3 for a in angekuendigt))
    urteil.append(f'{fall}: Exit {code}, {len(benutzt)} Größen gedruckt {sorted(x for x in benutzt if x)}, '
                  f'{wechsel} Wechsel' + (f', nicht angekündigt: {fehlt}' if fehlt else ''))

zeilen[4:4] = ['## Kurzurteil', ''] + [f'- {u}' for u in urteil] + ['']
with open(bericht, 'w', encoding='utf-8') as h:
    h.write('\n'.join(zeilen) + '\n')
print('\n'.join(urteil))
if schlecht:
    print('NICHT IN ORDNUNG:', ', '.join(schlecht))
    sys.exit(1)
