#!/usr/bin/env python3
"""Probe für den Düsenplan der Orca-Variante (pp2/pp3): gemischte Düsen am Snapmaker U1. Nur Standardbibliothek.

Aufruf: probe_duesen.py --programm <printpi-slicer> --resources <resources> --modelle <ordner> --aus <ordner>
                        [--referenz <amtliches OrcaSlicer-CLI>]

Jeder Fall wird mit dem Programm aus dem Paket geslict; der G-Code wird hier unabhängig vom Programm ausgewertet:
je Kopf (Werkzeugbefehl T<n>) die gedruckten Breiten und Höhen (Marken ;WIDTH: / ;HEIGHT: bzw. ; LINE_WIDTH: /
; LAYER_HEIGHT:), je Rolle, dazu Heizbefehle und alles, was einen unbenutzten Kopf nach dem Startcode anspricht.
Pflicht (sonst Exit 1): erwarteter Exitcode je Fall; bei Exit 0 druckt jedes Filament am geplanten Kopf, die häufigste
Wandbreite je Kopf liegt bei 90–135 % seiner Düse, die Höhen liegen im Fenster des Kopfs, unbenutzte Köpfe bleiben
kalt und werden nach dem Startcode nicht angesprochen. Ergebnis: <aus>/duesen.md und <aus>/duesen.json.
"""
import argparse
import glob
import json
import os
import shutil
import re
import subprocess
import sys
import zipfile

sys.dont_write_bytecode = True
ap = argparse.ArgumentParser()
ap.add_argument('--programm', required=True)
ap.add_argument('--resources', required=True)
ap.add_argument('--modelle', required=True)
ap.add_argument('--aus', required=True)
ap.add_argument('--referenz', default='')
A = ap.parse_args()
os.makedirs(A.aus, exist_ok=True)
PROFILE = os.path.join(A.resources, 'profiles')
HER = 'Snapmaker'
PDIR = os.path.join(PROFILE, HER)
M04 = 'Snapmaker U1 (0.4 nozzle)'
M06 = 'Snapmaker U1 (0.6 nozzle)'
MMIX = 'Snapmaker U1 (0.4+0.6 nozzle)'
P04 = '0.20 Standard @Snapmaker U1 (0.4 nozzle)'
P06 = '0.20 Standard @Snapmaker U1 (0.6 nozzle)'
PMIX = '0.20 Standard @Snapmaker U1 (0.4+0.6 nozzle)'
F04 = 'Generic PLA @U1 0.4 nozzle'
F06 = 'Generic PLA @U1 0.6 nozzle'
ref_da = bool(A.referenz) and os.path.isfile(A.referenz)
# GNU time; am Mac heißt es gtime, das eingebaute /usr/bin/time kennt -v nicht.
ZEIT = ([shutil.which('gtime'), '-v'] if shutil.which('gtime') else
        ['/usr/bin/time', '-v'] if sys.platform.startswith('linux') and os.path.isfile('/usr/bin/time') else [])
PFLICHT = []
ERG = {'faelle': [], 'fehler': [], 'vergleich': [], 'gleich': []}

# ---------------------------------------------------------------------------------------------------------------
_index = {}


def index(typ, her=HER):
    if (typ, her) not in _index:
        nach_name = {}
        orte = [os.path.join(PROFILE, her, typ)]
        if typ == 'filament':
            orte.insert(0, os.path.join(PROFILE, 'OrcaFilamentLibrary', 'filament'))
        for ort in orte:
            for f in glob.glob(os.path.join(ort, '**', '*.json'), recursive=True):
                try:
                    d = json.load(open(f, encoding='utf-8'))
                except (OSError, ValueError):
                    continue
                if isinstance(d, dict) and 'name' in d and d.get('type') != 'machine_model':
                    nach_name[d['name']] = d
        _index[(typ, her)] = nach_name
    return _index[(typ, her)]


def flach(typ, name, tiefe=0, her=HER):
    d = index(typ, her)[name]
    erg = {}
    if d.get('inherits'):
        erg.update(flach(typ, d['inherits'], tiefe + 1, her))
    inc = d.get('include') or []
    for i in ([inc] if isinstance(inc, str) else inc):
        erg.update(flach(typ, i, tiefe + 1, her))
    erg.update(d)
    if tiefe == 0:
        erg.pop('inherits', None)
        erg.pop('include', None)
    return erg


def schreibe_flach(typ, name, ziel, zusatz=None):
    cfg = flach(typ, name)
    cfg.update(zusatz or {})
    json.dump(cfg, open(ziel, 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
    return ziel


def starte(befehl, log, grenze=1800):
    with open(log, 'w', encoding='utf-8', errors='replace') as h:
        try:
            rc = subprocess.run(ZEIT + befehl, stdout=h, stderr=subprocess.STDOUT, timeout=grenze,
                                env={k: v for k, v in os.environ.items() if k not in ('DISPLAY', 'WAYLAND_DISPLAY')}).returncode
        except subprocess.TimeoutExpired:
            rc = 124
    text = open(log, encoding='utf-8', errors='replace').read()
    m = re.search(r'Maximum resident set size \(kbytes\): (\d+)', text)
    return rc, (int(m.group(1)) / 1024 if m else None), text


def unser(maschine, prozess, filamente, ziel, modell, log, extra=()):
    b = [A.programm, '--profile-dir', PDIR, '--resources', A.resources, '--machine', maschine, '--process', prozess]
    for f in filamente:
        b += ['--filament', f]
    return starte(b + list(extra) + ['--out', ziel, modell], log)


def referenz(maschine, prozess, filamente, ordner, modell, log):
    os.makedirs(ordner, exist_ok=True)
    rc, mb, text = starte([A.referenz, '--slice', '0', '--allow-newer-file', '--load-settings', f'{maschine};{prozess}', '--load-filaments',
                           ';'.join(filamente), '--outputdir', ordner, '--export-3mf', 'aus.gcode.3mf', modell], log)
    return rc, gcode_aus(f'{ordner}/aus.gcode.3mf') or gcode_aus(f'{ordner}/plate_1.gcode')


def gcode_aus(pfad):
    if not pfad or not os.path.isfile(pfad):
        return None
    if pfad.endswith('.3mf'):
        try:
            with zipfile.ZipFile(pfad) as z:
                for n in z.namelist():
                    if n.endswith('.gcode'):
                        return z.read(n).decode('utf-8', 'replace')
        except zipfile.BadZipFile:
            pass
        return None
    return open(pfad, encoding='utf-8', errors='replace').read()


# ---------------------------------------------------------------------------------------------------------------
def auswerten(text):
    """Je Kopf und Rolle: gedruckte Länge (E) je Breite und je Höhe; Befehle; Ansprache unbenutzter Köpfe."""
    w = {'kopf': {}, 'werkzeuge': [], 'befehle': [], 'schichten': 0, 'einst': {}, 'zeit': None, 'filament_mm': None,
         'heiz': {}, 'nach_start': {}, 'start_zeilen': 0, 'vorheizen_start': [], 'objekt': {}, 'turm': False, 'hoehen_z': []}
    kopf, rolle, breite, hoehe = None, '', None, None
    nach_start = False
    erste_schicht = False
    for zeile in text.splitlines():
        z = zeile.strip()
        if z.startswith(';'):
            if 'MACHINE_START_GCODE_END' in z:
                nach_start = True
            if z.startswith(';LAYER_CHANGE') or z.startswith('; CHANGE_LAYER'):
                nach_start = True  # die Marke oben schreibt OrcaSlicer nur für wenige Bambu-Drucker
                w['schichten'] += 1
                erste_schicht = True
            m = re.match(r';\s*(?:TYPE|FEATURE):\s*(.+)', z)
            if m:
                rolle = m.group(1).strip()
                if rolle == 'Prime tower':
                    w['turm'] = True
            m = re.match(r';\s*(?:WIDTH|LINE_WIDTH):\s*([\d.]+)', z)
            if m:
                breite = float(m.group(1))
            m = re.match(r';\s*(?:HEIGHT|LAYER_HEIGHT):\s*([\d.]+)', z)
            if m:
                hoehe = float(m.group(1))
            m = re.match(r';\s*Z:\s*([\d.]+)', z)
            if m:
                w['hoehen_z'].append(float(m.group(1)))
            m = re.match(r'; ([a-z][a-z0-9_]+) = (.*)$', z)
            if m:
                w['einst'][m.group(1)] = m.group(2)
            m = re.match(r';\s*(?:model printing time|estimated printing time \(normal mode\))\s*[:=]\s*(.+?)(?:;|$)', z)
            if m and w['zeit'] is None:
                w['zeit'] = sum(float(a) * {'d': 86400, 'h': 3600, 'm': 60, 's': 1}[b] for a, b in re.findall(r'([\d.]+)\s*([dhms])', m.group(1)))
            m = re.match(r';\s*(?:total )?filament used \[mm\]\s*=\s*(.+)', z)
            if m:
                try:
                    w['filament_mm'] = [float(x) for x in m.group(1).split(',') if x.strip()]
                except ValueError:
                    pass
            continue
        b = z.split(';', 1)[0].strip()
        if not b:
            continue
        w['befehle'].append(b)
        if not nach_start:
            w['start_zeilen'] += 1
        angesprochen = None
        m = re.match(r'T(\d+)\s*$', b)
        if m:
            kopf = int(m.group(1))
            w['werkzeuge'].append(kopf)
            angesprochen = kopf
        heiz = re.match(r'(M104|M109)\b', b)
        mt = re.search(r'(?:^|\s)T(\d+)\b', b) if not m else None
        ms = re.search(r'\bS(-?[\d.]+)', b)
        if heiz:
            k = int(mt.group(1)) if mt else kopf
            s = float(ms.group(1)) if ms else None
            if k is not None and s is not None:
                w['heiz'].setdefault(k, []).append(s)
            if mt and s is not None and s <= 0:
                mt = None  # ausschalten zählt nicht als Ansprechen
            elif mt:
                angesprochen = int(mt.group(1))
        elif mt:
            angesprochen = int(mt.group(1))
        me = re.search(r'\b(?:EXTRUDER|INDEX)=(\d+)', b)
        if me:
            angesprochen = int(me.group(1))
            if not nach_start and 'PREHEAT' in b:
                w['vorheizen_start'].append(b)
        if angesprochen is not None and nach_start:
            w['nach_start'].setdefault(angesprochen, []).append(b)
        m = re.match(r'EXCLUDE_OBJECT_START NAME=(\S+?)(?:_id_\d+_copy_\d+)?$', b)
        if m and erste_schicht:
            w['objekt'].setdefault(m.group(1), set()).add(kopf)
        if b[:2] in ('G1', 'G2', 'G3') and kopf is not None and nach_start:
            m = re.search(r'\bE(-?[\d.]+)', b)
            if m and float(m.group(1)) > 0 and re.search(r'\b[XY]-?[\d.]', b):
                d = w['kopf'].setdefault(kopf, {}).setdefault(rolle, {'breite': {}, 'hoehe': {}, 'e': 0.0})
                e = float(m.group(1))
                d['e'] += e
                if breite is not None:
                    d['breite'][breite] = d['breite'].get(breite, 0.0) + e
                if hoehe is not None:
                    d['hoehe'][hoehe] = d['hoehe'].get(hoehe, 0.0) + e
    return w


def haeufig(d):
    return max(d.items(), key=lambda x: x[1])[0] if d else None


WAND = ('Outer wall', 'Inner wall')
OHNE_HOEHE = ('Bridge', 'Overhang wall', 'Internal Bridge', 'Ironing', 'Custom', 'Support', 'Support interface', 'Support transition', 'Skirt', 'Brim')


def kopf_tabelle(w, duesen):
    """Je druckendem Kopf: Düse, Höhen (ohne Brücken/Stützen), häufigste Breite je Rolle."""
    aus = {}
    for k, rollen in sorted(w['kopf'].items()):
        hoehen = {}
        for r, d in rollen.items():
            if r in OHNE_HOEHE:
                continue
            for h, e in d['hoehe'].items():
                hoehen[h] = hoehen.get(h, 0.0) + e
        breiten = {r: haeufig(d['breite']) for r, d in rollen.items() if d['breite'] and d['e'] > 1.0}
        alle_h = {}
        for r, d in rollen.items():
            for h, e in d['hoehe'].items():
                alle_h.setdefault(r, set()).add(h)
        aus[k] = {'duese': duesen[k] if k < len(duesen) else None, 'h_min': min(hoehen) if hoehen else None,
                  'h_max': max(hoehen) if hoehen else None, 'breiten': breiten, 'e': sum(d['e'] for d in rollen.values()),
                  'rollen': sorted(rollen), 'hoehen_je_rolle': {r: sorted(v) for r, v in alle_h.items()}}
    return aus


def duesen_aus(w):
    try:
        return [float(x) for x in w['einst'].get('nozzle_diameter', '').split(',') if x.strip()]
    except ValueError:
        return []


def plan_datei(name, plan):
    p = os.path.join(A.aus, f'plan_{name}.json')
    json.dump(plan, open(p, 'w', encoding='utf-8'), indent=1)
    return p


def fenster(d, einzel):
    lo, hi = einzel[d]
    return max(0.2 * d, lo), min(0.7 * d, hi)


EINZEL = {}
for d, n in ((0.2, 'Snapmaker U1 (0.2 nozzle)'), (0.4, M04), (0.6, M06), (0.8, 'Snapmaker U1 (0.8 nozzle)')):
    c = flach('machine', n)
    EINZEL[d] = (float(c['min_layer_height'][0]), float(c['max_layer_height'][0]))


def fall(name, titel, plan, n_fil, modell, erwartet=0, prozess_zusatz=None, maschine=M04, prozess=P04, filament=F04, extra=(),
         erwarte_koepfe=None, pruefe=None):
    """Einen Fall slicen und auswerten. plan = dict (wird als Datei übergeben) oder None."""
    o = A.aus
    pz = prozess
    if prozess_zusatz:
        pz = schreibe_flach('process', prozess, f'{o}/prozess_{name}.json', prozess_zusatz)
    args = list(extra)
    if plan is not None:
        args += ['--duesen', plan_datei(name, plan)]
    rc, mb, log = unser(maschine, pz, [filament] * n_fil if isinstance(filament, str) else filament, f'{o}/{name}.gcode',
                        os.path.join(A.modelle, modell), f'{o}/{name}.log', args)
    e = {'name': name, 'titel': titel, 'exit': rc, 'erwartet': erwartet, 'plan': plan, 'speicher_mb': mb}
    meld = [x for x in log.splitlines() if x.startswith('FEHLER')]
    e['meldung'] = meld[-1] if meld else ''
    e['hinweise'] = re.findall(r'^Hinweis \(Düsenplan\): (.+)$', log, re.M)
    e['pruefung'] = re.findall(r'^Düsenplan-Prüfung: (.+)$', log, re.M)
    m = re.search(r'^Duesenplan: (\{.*\})$', log, re.M)
    e['ausgabe'] = json.loads(m.group(1)) if m else None
    m = re.search(r'^Schichthoehe je Duese: (\{.*\})$', log, re.M)
    e['je_duese'] = json.loads(m.group(1)) if m else None
    m = re.search(r'^Rechenzeit: ([\d.]+) s', log, re.M)
    e['rechenzeit'] = float(m.group(1)) if m else None
    if rc != erwartet:
        PFLICHT.append(f'{name}: Exit {rc}, erwartet {erwartet} ({e["meldung"][:200]})')
    if rc != 0 and os.path.exists(f'{o}/{name}.gcode'):
        PFLICHT.append(f'{name}: Exit {rc}, aber die Zieldatei steht noch da')
    t = gcode_aus(f'{o}/{name}.gcode') if rc == 0 else None
    if t:
        w = auswerten(t)
        duesen = duesen_aus(w)
        kt = kopf_tabelle(w, duesen)
        e.update({'wechsel': sum(1 for i, t in enumerate(w['werkzeuge']) if i and t != w['werkzeuge'][i - 1]),
                  'schichten': w['schichten'], 'zeit': w['zeit'], 'filament_mm': w['filament_mm'], 'duesen': duesen, 'koepfe': kt,
                  'werkzeuge': sorted(set(w['werkzeuge'])), 'turm': w['turm'], 'layer_height': w['einst'].get('layer_height'),
                  'erste': w['einst'].get('initial_layer_print_height'),
                  'objekt': {k: sorted(x for x in v if x is not None) for k, v in w['objekt'].items()},
                  'vorheizen_start': len(w['vorheizen_start']), 'volume_type': w['einst'].get('filament_volume_type')})
        benutzt = set(kt)
        if erwarte_koepfe is not None and benutzt != set(erwarte_koepfe):
            PFLICHT.append(f'{name}: es drucken die Köpfe {sorted(benutzt)}, erwartet {sorted(erwarte_koepfe)}')
        # unbenutzte Köpfe
        e['unbenutzt'] = {}
        for k in range(len(duesen)):
            if k in benutzt:
                continue
            heiss = [s for s in w['heiz'].get(k, []) if s > 0]
            nach = w['nach_start'].get(k, [])
            e['unbenutzt'][k] = {'geheizt': heiss, 'nach_start': nach[:3]}
            if heiss:
                PFLICHT.append(f'{name}: unbenutzter Kopf {k} wird geheizt ({heiss[:3]})')
            if nach:
                PFLICHT.append(f'{name}: unbenutzter Kopf {k} wird nach dem Startcode angesprochen ({nach[:2]})')
        # Breite und Höhe je Kopf
        for k, v in kt.items():
            d = v['duese']
            if not d:
                PFLICHT.append(f'{name}: Kopf {k} ohne Düsenangabe im G-Code')
                continue
            for r in WAND:
                b = v['breiten'].get(r)
                if b is not None and not (0.9 * d - 1e-6 <= b <= 1.35 * d + 1e-6):
                    PFLICHT.append(f'{name}: Kopf {k} ({d} mm) druckt {r} überwiegend {b} mm breit')
            lo, hi = fenster(d, EINZEL) if d in EINZEL else (0, 9)
            if plan is not None and v['h_max'] is not None and (v['h_min'] < lo - 0.005 or v['h_max'] > EINZEL.get(d, (0, 9))[1] + 0.005):
                PFLICHT.append(f'{name}: Kopf {k} ({d} mm) druckt Höhen {v["h_min"]}–{v["h_max"]} mm, Fenster {lo:.2f}–{hi:.2f}')
        if pruefe:
            for meldung in pruefe(w, kt, e) or []:
                PFLICHT.append(f'{name}: {meldung}')
        e['_w'] = w
    else:
        e['log'] = '\n'.join(x for x in log.splitlines() if x.strip() and not x.startswith('\t'))[-600:]
    ERG['faelle'].append(e)
    print(f'-- {name}: Exit {rc} {e["meldung"][:150]}', flush=True)
    return e


def duesen(*paare):
    return [{'platz': p, 'durchmesser': d} for p, d in paare]


TURM = {'wipe_tower_x': ['170'], 'wipe_tower_y': ['150']}

# ---------------------------------------------------------------------------------------------------------------
# 1) Gleiche Düsen: Plan = --koepfe = ohne Angabe (Pflicht: Befehl für Befehl gleich)
# ---------------------------------------------------------------------------------------------------------------
e_ohne = fall('gleich_ohne', 'zwei Filamente ohne Plan', None, 2, 'farben2p.3mf', prozess_zusatz=TURM, erwarte_koepfe=[0, 1])
e_koepfe = fall('gleich_koepfe', 'zwei Filamente, --koepfe 1,2', None, 2, 'farben2p.3mf', prozess_zusatz=TURM, extra=['--koepfe', '1,2'],
                erwarte_koepfe=[0, 1])
e_plan = fall('gleich_plan', 'Plan mit 4 x 0,4 (gleiche Düsen), Filamente auf Platz 0 und 1',
              {'duesen': duesen((0, 0.4), (1, 0.4), (2, 0.4), (3, 0.4)), 'filamente': [0, 1]}, 2, 'farben2p.3mf', prozess_zusatz=TURM,
              erwarte_koepfe=[0, 1])
for a, b, text in ((e_ohne, e_koepfe, 'ohne Angabe = --koepfe 1,2'), (e_ohne, e_plan, 'ohne Angabe = Plan mit gleichen Düsen')):
    gleich = '_w' in a and '_w' in b and a['_w']['befehle'] == b['_w']['befehle']
    ERG['gleich'].append({'fall': text, 'gleich': gleich})
    if not gleich:
        PFLICHT.append(f'{text}: G-Code nicht gleich')

# ---------------------------------------------------------------------------------------------------------------
# 2) Gemischte Düsen
# ---------------------------------------------------------------------------------------------------------------
P46 = {'duesen': duesen((0, 0.4), (1, 0.4), (2, 0.6), (3, 0.6)), 'filamente': [0, 2]}
e46 = fall('m46', '0,4 + 0,6 (T0/T1 = 0,4, T2/T3 = 0,6), Filamente auf Platz 0 und 2, Turm an', P46, 2, 'farben2p.3mf',
           prozess_zusatz=TURM, erwarte_koepfe=[0, 2])
fall('m46_ohne_turm', '0,4 + 0,6, Turm aus', P46, 2, 'farben2p.3mf', prozess_zusatz={'enable_prime_tower': '0'}, erwarte_koepfe=[0, 2],
     pruefe=lambda w, kt, e: ['Turm im G-Code, obwohl abgeschaltet'] if w['turm'] else [])
fall('m24', '0,2 + 0,4, Schichthöhe auto', {'duesen': duesen((0, 0.2), (1, 0.4)), 'filamente': [0, 1], 'schichthoehe': 'auto'}, 2,
     'farben2p.3mf', prozess_zusatz=TURM, erwarte_koepfe=[0, 1],
     pruefe=lambda w, kt, e: [] if e['ausgabe'] and abs(e['ausgabe']['schichthoehe'] - 0.14) < 1e-6 else ['auto wählte nicht 0,14 mm'])
fall('m24_zahl', '0,2 + 0,4, Schichthöhe 0,12, erste Schicht 0,12', {'duesen': duesen((0, 0.2), (1, 0.4)), 'filamente': [0, 1], 'schichthoehe': 0.12},
     2, 'farben2p.3mf', prozess_zusatz=dict(TURM, initial_layer_print_height='0.12'), erwarte_koepfe=[0, 1])
fall('m48', '0,4 + 0,8', {'duesen': duesen((0, 0.4), (1, 0.8)), 'filamente': [0, 1]}, 2, 'farben2p.3mf', prozess_zusatz=TURM,
     erwarte_koepfe=[0, 1])
P4 = duesen((0, 0.2), (1, 0.4), (2, 0.6), (3, 0.8))
fall('m4_drei', 'vier verschiedene Köpfe (0,2 / 0,4 / 0,6 / 0,8), gedruckt wird mit 0,4, 0,6 und 0,8', {'duesen': P4, 'filamente': [1, 2, 3]},
     3, 'farben3.3mf', erwarte_koepfe=[1, 2, 3])
fall('m4_alle', 'vier verschiedene Köpfe, alle vier drucken (kein gemeinsames Fenster)', {'duesen': P4, 'filamente': [0, 1, 2, 3]}, 4,
     'farben4.3mf', erwartet=6)
fall('m4_ohne02', 'vier verschiedene Köpfe im Plan, Modell nutzt nur Filament 1 und 2 von dreien (0,4 und 0,6)',
     {'duesen': P4, 'filamente': [1, 2, 3]}, 3, 'farben2.3mf', erwarte_koepfe=[1, 2])
fall('luecke', 'Lücken: nur Platz 0 (0,4) und Platz 3 (0,6), Filament 1 auf Platz 3, Filament 2 auf Platz 0',
     {'duesen': duesen((0, 0.4), (3, 0.6)), 'filamente': [3, 0]}, 2, 'farben2.3mf', erwarte_koepfe=[0, 3],
     pruefe=lambda w, kt, e: [] if e['objekt'].get('objekt_1') == [3] and e['objekt'].get('objekt_2') == [0] else
     [f'Objekt->Kopf {e["objekt"]}, erwartet objekt_1: 3, objekt_2: 0'])
fall('einzeln06', 'einfarbig am 0,6-Kopf auf Platz 2 (Plan 0,4 + 0,6)', {'duesen': duesen((0, 0.4), (2, 0.6)), 'filamente': [2]}, 1,
     'wuerfel.stl', erwarte_koepfe=[2])
fall('m26_ohne_turm', '0,2 + 0,6 ohne Turm, Schichthöhe auto', {'duesen': duesen((0, 0.2), (1, 0.6)), 'filamente': [0, 1], 'schichthoehe': 'auto'},
     2, 'farben2.3mf', prozess_zusatz={'enable_prime_tower': '0'}, erwarte_koepfe=[0, 1])
fall('m26_turm', '0,2 + 0,6 mit Turm (keine gemeinsame Turm-Breite)', {'duesen': duesen((0, 0.2), (1, 0.6)), 'filamente': [0, 1], 'schichthoehe': 'auto'},
     2, 'farben2.3mf', erwartet=6)


def pruefe_rollen(w, kt, e):
    f = []
    r0, r2 = set(kt.get(0, {}).get('rollen', [])), set(kt.get(2, {}).get('rollen', []))
    if 'Outer wall' not in r0 or 'Outer wall' in r2:
        f.append(f'Außenwand nicht nur am feinen Kopf (Kopf 0: {sorted(r0)}, Kopf 2: {sorted(r2)})')
    if 'Sparse infill' not in r2 or 'Sparse infill' in r0:
        f.append(f'Füllung nicht nur am groben Kopf (Kopf 0: {sorted(r0)}, Kopf 2: {sorted(r2)})')
    if 'Inner wall' not in r2 or 'Inner wall' in r0:
        f.append('Innenwand nicht nur am groben Kopf')
    return f


fall('rollen', 'Rollen: Außenwand fein, Innenwand und Füllung grob (ein Würfel, 0,4 + 0,6)',
     dict(P46, rollen={'aussenwand': 'fein', 'innenwand': 'grob', 'fuellung': 'grob'}), 2, 'wuerfel.stl', erwarte_koepfe=[0, 2],
     pruefe=pruefe_rollen)


def pruefe_stuetzen(w, kt, e):
    f = []
    r0, r2 = set(kt.get(0, {}).get('rollen', [])), set(kt.get(2, {}).get('rollen', []))
    if 'Support' not in r2 or 'Support' in r0:
        f.append(f'Stützen nicht nur am groben Kopf (Kopf 0: {sorted(r0)}, Kopf 2: {sorted(r2)})')
    if 'Support interface' not in r0 or 'Support interface' in r2:
        f.append(f'Trennschicht nicht nur am feinen Kopf (Kopf 0: {sorted(r0)}, Kopf 2: {sorted(r2)})')
    return f


STUETZEN = {'enable_support': '1', 'support_type': 'normal(auto)', 'support_interface_top_layers': '2'}
fall('stuetzen', 'Stützen grob, Trennschicht fein (T-Stück, 0,4 + 0,6)', dict(P46, rollen={'stuetzen': 'grob', 'stuetzen_trennschicht': 'fein'}), 2,
     'stuetze.3mf', prozess_zusatz=STUETZEN, erwarte_koepfe=[0, 2], pruefe=pruefe_stuetzen)
fall('stuetzen_baum', 'Baumstützen grob (T-Stück, 0,4 + 0,6)', dict(P46, rollen={'stuetzen': 'grob'}), 2, 'stuetze.3mf',
     prozess_zusatz={'enable_support': '1', 'support_type': 'tree(auto)'}, erwarte_koepfe=[0, 2])
fall('gemalt', 'gemalte Deckfläche (Filament 2) auf Würfel (Filament 1), Filament 2 am 0,6-Kopf auf Platz 2', P46, 2, 'gemalt.3mf',
     prozess_zusatz=TURM, erwarte_koepfe=[0, 2])
fall('gemalt_koepfe', 'gemalte Deckfläche mit --koepfe 3,1 (gleiche Düsen)', None, 2, 'gemalt.3mf', extra=['--koepfe', '3,1'],
     erwarte_koepfe=[0, 2])
fall('typ_hf', 'Düsentyp High Flow am 0,6-Kopf', {'duesen': [{'platz': 0, 'durchmesser': 0.4}, {'platz': 2, 'durchmesser': 0.6, 'typ': 'High Flow'}],
                                                  'filamente': [0, 2]}, 2, 'farben2.3mf', erwarte_koepfe=[0, 2],
     # Der Endcode des U1 schreibt den Düsentyp je Filamentplatz als Kommentar (filament_volume_type).
     pruefe=lambda w, kt, e: [] if w['einst'].get('filament_volume_type', '').split(',')[-1].strip() == 'high_flow' else
     [f'filament_volume_type im G-Code: {w["einst"].get("filament_volume_type")!r}, erwartet high_flow am letzten Platz'])


# Füllung zusammenfassen (Patch 0001): 0,6-Düse, Schicht 0,2. OrcaSlicer fasst bis 0,6 zusammen, mit Plan bis 0,42.
def max_fuellung(e, kopf):
    hs = e.get('koepfe', {}).get(kopf, {}).get('hoehen_je_rolle', {}).get('Sparse infill', [])
    return max(hs) if hs else None


KOMBI = {'infill_combination': '1', 'sparse_infill_density': '15%'}
e_k0 = fall('kombi_ohne', 'Füllung zusammenfassen, 0,6-Düse, ohne Plan (wie OrcaSlicer)', None, 1, 'wuerfel.stl', maschine=M06, prozess=P06,
            filament=F06, prozess_zusatz=KOMBI, erwarte_koepfe=[0])
e_k1 = fall('kombi_plan', 'Füllung zusammenfassen, 0,6-Düse, mit Plan (4 x 0,6)', {'duesen': duesen((0, 0.6), (1, 0.6), (2, 0.6), (3, 0.6)), 'filamente': [0]},
            1, 'wuerfel.stl', maschine=M06, prozess=P06, filament=F06, prozess_zusatz=KOMBI, erwarte_koepfe=[0])
e_k2 = fall('kombi_misch', 'Füllung zusammenfassen, Füllung am 0,6-Kopf (0,4 + 0,6, Rolle Füllung grob)',
            dict(P46, rollen={'fuellung': 'grob'}), 2, 'wuerfel.stl', prozess_zusatz=KOMBI, erwarte_koepfe=[0, 2])
ERG['kombi'] = {'ohne': max_fuellung(e_k0, 0), 'plan': max_fuellung(e_k1, 0), 'misch': max_fuellung(e_k2, 2)}
if ERG['kombi']['ohne'] is None or abs(ERG['kombi']['ohne'] - 0.6) > 0.011:
    PFLICHT.append(f'kombi_ohne: höchste Füllschicht {ERG["kombi"]["ohne"]}, erwartet 0,6 (unverändertes OrcaSlicer)')
for k in ('plan', 'misch'):
    if ERG['kombi'][k] is None or ERG['kombi'][k] > 0.42 + 0.005 or ERG['kombi'][k] < 0.39:
        PFLICHT.append(f'kombi_{k}: höchste Füllschicht {ERG["kombi"][k]}, erwartet 0,4 (Grenze 0,42)')
if ref_da and e_k0['exit'] == 0:
    schreibe_flach('machine', M06, f'{A.aus}/ref_m06.json')
    schreibe_flach('process', P06, f'{A.aus}/ref_p06.json', KOMBI)
    schreibe_flach('filament', F06, f'{A.aus}/ref_f06.json')
    rc_r, rt = referenz(f'{A.aus}/ref_m06.json', f'{A.aus}/ref_p06.json', [f'{A.aus}/ref_f06.json'], f'{A.aus}/ref_kombi',
                        os.path.join(A.modelle, 'wuerfel.stl'), f'{A.aus}/ref_kombi.log')
    gleich = bool(rt) and auswerten(rt)['befehle'] == e_k0['_w']['befehle']
    ERG['gleich'].append({'fall': 'Füllung zusammenfassen ohne Plan = amtliches Programm (Patch ohne Plan wirkungslos)', 'gleich': gleich})
    if not gleich:
        PFLICHT.append(f'kombi_ohne: nicht identisch mit dem amtlichen Programm (Exit Referenz {rc_r})')

# ---------------------------------------------------------------------------------------------------------------
# 2b) pp3: eigene Schichthöhe der groben Düse (Füllung in Bändern). Vergleich: eine Düse / einfach / Bänder.
# ---------------------------------------------------------------------------------------------------------------
JE = []
for mname, modell, dichte in (('wuerfel', 'wuerfel.stl', '15%'), ('mittel', 'mittel.stl', '15%'), ('mittel40', 'mittel.stl', '40%')):
    zus = {'sparse_infill_density': dichte}
    eine = fall(f'je_{mname}_eine04', f'{mname}, Füllung {dichte}: nur die 0,4-Düse (ohne Plan)', None, 1, modell, prozess_zusatz=zus, erwarte_koepfe=[0])
    einf = fall(f'je_{mname}_einfach', f'{mname}, Füllung {dichte}: 0,4 + 0,6, Füllung grob, gleiche Schichthöhe',
                dict(P46, rollen={'fuellung': 'grob'}), 2, modell, prozess_zusatz=zus, erwarte_koepfe=[0, 2])
    band = fall(f'je_{mname}_baender', f'{mname}, Füllung {dichte}: 0,4 + 0,6, "schichthoehe_je_duese": true',
                dict(P46, schichthoehe_je_duese=True), 2, modell, prozess_zusatz=zus, erwarte_koepfe=[0, 2])
    auto = fall(f'je_{mname}_auto', f'{mname}, Füllung {dichte}: 0,4 + 0,6, "schichthoehe_je_duese": "auto"',
                dict(P46, schichthoehe_je_duese='auto'), 2, modell, prozess_zusatz=zus)
    JE.append({'modell': mname, 'dichte': dichte, 'eine': eine, 'einfach': einf, 'baender': band, 'auto': auto})
    hb = max_fuellung(band, 2)
    if band['exit'] == 0 and (hb is None or abs(hb - 0.4) > 0.011):
        PFLICHT.append(f'je_{mname}_baender: Füllung der 0,6-Düse höchstens {hb} mm hoch, erwartet 0,4')
    if band['exit'] == 0 and einf['exit'] == 0 and not band['wechsel'] <= einf['wechsel'] + 2:
        PFLICHT.append(f'je_{mname}_baender: {band["wechsel"]} Wechsel, einfach {einf["wechsel"]}')
    if auto['exit'] == 0 and band['exit'] == 0 and einf['exit'] == 0 and auto.get('je_duese'):
        soll = 'baender' if band['zeit'] < eine['zeit'] else 'einfach'
        if auto['je_duese'].get('gewaehlt') != soll:
            PFLICHT.append(f'je_{mname}_auto: gewählt {auto["je_duese"].get("gewaehlt")}, schneller wäre {soll}')
ERG['je_duese'] = [{k: (v if k in ('modell', 'dichte') else {x: v.get(x) for x in ('exit', 'zeit', 'wechsel', 'schichten', 'je_duese', 'filament_mm', 'rechenzeit', 'speicher_mb')})
                    for k, v in j.items()} for j in JE]
# Drei Schichten je Band: 0,4 + 0,8 bei 0,16 mm (Grenze der 0,8-Düse 0,56 mm) – hier spart das Band Wechsel.
P48 = {'duesen': duesen((0, 0.4), (1, 0.8)), 'filamente': [0, 1], 'schichthoehe': 0.16}
Z48 = {'sparse_infill_density': '40%', 'initial_layer_print_height': '0.2'}
b3e = fall('je_n3_eine04', 'mittel, Füllung 40 %, Schicht 0,16: nur die 0,4-Düse', {'duesen': duesen((0, 0.4)), 'filamente': [0], 'schichthoehe': 0.16},
           1, 'mittel.stl', prozess_zusatz=Z48, erwarte_koepfe=[0])
b3a = fall('je_n3_einfach', 'mittel, Füllung 40 %, Schicht 0,16: 0,4 + 0,8, Füllung grob, gleiche Schichthöhe', dict(P48, rollen={'fuellung': 'grob'}),
           2, 'mittel.stl', prozess_zusatz=Z48, erwarte_koepfe=[0, 1])
b3b = fall('je_n3_baender', 'mittel, Füllung 40 %, Schicht 0,16: 0,4 + 0,8, Bänder aus 3 Schichten (0,48 mm)', dict(P48, schichthoehe_je_duese=True),
           2, 'mittel.stl', prozess_zusatz=Z48, erwarte_koepfe=[0, 1])
b3h = fall('je_n3_baender_hf', 'wie zuvor, 0,8-Düse als High Flow',
           dict(P48, duesen=[{'platz': 0, 'durchmesser': 0.4}, {'platz': 1, 'durchmesser': 0.8, 'typ': 'High Flow'}], schichthoehe_je_duese=True),
           2, 'mittel.stl', prozess_zusatz=Z48, erwarte_koepfe=[0, 1])
ERG['je_n3'] = {k: {x: v.get(x) for x in ('exit', 'zeit', 'wechsel', 'je_duese')} for k, v in (('eine', b3e), ('einfach', b3a), ('baender', b3b), ('baender_hf', b3h))}
hb = max_fuellung(b3b, 1)
if b3b['exit'] == 0 and (hb is None or abs(hb - 0.48) > 0.011):
    PFLICHT.append(f'je_n3_baender: Füllung der 0,8-Düse höchstens {hb} mm hoch, erwartet 0,48')
if b3b['exit'] == 0 and b3a['exit'] == 0 and not b3b['wechsel'] < 0.8 * b3a['wechsel']:
    PFLICHT.append(f'je_n3_baender: {b3b["wechsel"]} Wechsel, einfach {b3a["wechsel"]} – Bänder aus 3 Schichten sparen keine Wechsel')
fall('je_turm', 'zwei Würfel + Bänder: Würfel 2 ganz an der 0,6-Düse, Füllung von Würfel 1 in Bändern, Turm an',
     dict(P46, schichthoehe_je_duese=True), 2, 'farben2p.3mf', prozess_zusatz=dict(TURM, sparse_infill_density='15%'), erwarte_koepfe=[0, 2])

# ---------------------------------------------------------------------------------------------------------------
# 3) Fehlerfälle
# ---------------------------------------------------------------------------------------------------------------
def roh_plan(name, text):
    p = os.path.join(A.aus, f'plan_{name}.json')
    open(p, 'w', encoding='utf-8').write(text)
    return p


def fehlerfall(name, titel, erwartet, plan=None, roh=None, n_fil=2, modell='farben2.3mf', maschine=M04, prozess=P04, filament=F04, extra=(),
               muss=None, her=None):
    args = list(extra)
    if roh is not None:
        args += ['--duesen', roh_plan(name, roh)]
    elif plan is not None:
        args += ['--duesen', plan_datei(name, plan)]
    pdir = os.path.join(PROFILE, her) if her else PDIR
    b = [A.programm, '--profile-dir', pdir, '--resources', A.resources, '--machine', maschine, '--process', prozess]
    for f in ([filament] * n_fil if isinstance(filament, str) else filament):
        b += ['--filament', f]
    rc, _, log = starte(b + args + ['--out', f'{A.aus}/{name}.gcode', os.path.join(A.modelle, modell)], f'{A.aus}/{name}.log', 600)
    meld = [x for x in log.splitlines() if x.startswith('FEHLER')]
    m = meld[-1] if meld else ''
    ERG['fehler'].append({'name': name, 'titel': titel, 'exit': rc, 'erwartet': erwartet, 'meldung': m})
    if rc != erwartet:
        PFLICHT.append(f'{name}: Exit {rc}, erwartet {erwartet} ({m[:160]})')
    elif muss and muss not in m:
        PFLICHT.append(f'{name}: Meldung ohne „{muss}“: {m[:200]}')
    if os.path.exists(f'{A.aus}/{name}.gcode'):
        PFLICHT.append(f'{name}: Zieldatei steht trotz Fehler da')
    print(f'-- {name}: Exit {rc} {m[:150]}', flush=True)


fehlerfall('f_json', 'Plan ist kein JSON', 2, roh='{"duesen": [')
fehlerfall('f_schluessel', 'unbekannter Schlüssel im Plan', 2, plan=dict(P46, farbe='rot'), muss='farbe')
fehlerfall('f_bambu', 'Schlüssel nur der Bambu-Fassung (feinbereich)', 2, plan=dict(P46, feinbereich='auto'), muss='Bambu')
fehlerfall('f_durchmesser', 'Durchmesser 0,5', 2, plan={'duesen': duesen((0, 0.4), (1, 0.5)), 'filamente': [0, 1]}, muss='0.5')
fehlerfall('f_platz', 'Platz 7 gibt es nicht', 6, plan={'duesen': duesen((0, 0.4), (7, 0.6)), 'filamente': [0, 7]}, muss='Platz 7')
fehlerfall('f_doppelt', 'zwei Filamente auf einem Platz', 6, plan=dict(P46, filamente=[2, 2]), muss='zwei Filamente')
fehlerfall('f_anzahl', '"filamente" mit 3 Einträgen für 2 Filamente', 6, plan=dict(P46, filamente=[0, 1, 2]))
fehlerfall('f_hoehe', 'Schichthöhe 0,4 bei 0,4 + 0,6 (Vorschlag erwartet)', 6, plan=dict(P46, schichthoehe=0.4), muss='Vorschlag')
fehlerfall('f_hoehe_profil', 'Prozess 0,20 bei 0,2 + 0,4 ohne "schichthoehe"', 6, plan={'duesen': duesen((0, 0.2), (1, 0.4)), 'filamente': [0, 1]},
           muss='Vorschlag')
fehlerfall('f_beides', '--duesen und --koepfe zusammen', 2, plan=P46, extra=['--koepfe', '1,3'])
fehlerfall('f_maschine', '--machine ist schon ein gemischtes Profil', 2, plan=P46, maschine=MMIX, prozess=PMIX, filament='Snapmaker PLA @U1')
fehlerfall('f_filament', 'Filament ohne Profil für die 0,6-Düse (Snapmaker PLA @U1)', 6, plan=P46, filament='Snapmaker PLA @U1', muss='0.6')
fehlerfall('f_prozess', 'Prozessprofil gehört zu einer anderen Düse', 6, plan=P46, prozess=P06, muss='freigegeben')
fehlerfall('f_rollen', 'Rollen fein/grob bei gleichen Düsen', 6, plan={'duesen': duesen((0, 0.4), (1, 0.4)), 'filamente': [0, 1],
                                                                        'rollen': {'aussenwand': 'fein'}}, muss='verschieden')
fehlerfall('f_je_gleich', '"schichthoehe_je_duese": true bei gleichen Düsen', 6,
           plan={'duesen': duesen((0, 0.4), (1, 0.4)), 'filamente': [0, 1], 'schichthoehe_je_duese': True}, muss='verschieden')
fehlerfall('f_je_wert', '"schichthoehe_je_duese": "vielleicht"', 2, plan=dict(P46, schichthoehe_je_duese='vielleicht'))
fehlerfall('f_modell', 'Modell braucht Filament 3, angegeben sind 2', 6, plan=P46, modell='farben3.3mf')
fehlerfall('f_typ', 'unbekannter Düsentyp', 2, plan={'duesen': [{'platz': 0, 'durchmesser': 0.4, 'typ': 'Riesig'}], 'filamente': [0]}, n_fil=1,
           modell='wuerfel.stl')
ecc = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'faelle.json'), encoding='utf-8'))['drucker'][1]
ecc_flach = flach('machine', ecc['maschine'], her=ecc['hersteller'])
ecc_fil = ecc_flach.get('default_filament_profile')
fehlerfall('f_einkopf', 'Plan am Drucker mit einem Kopf', 6, plan={'duesen': duesen((0, 0.4)), 'filamente': [0]}, n_fil=1, modell='wuerfel.stl',
           maschine=ecc['maschine'], prozess=ecc_flach.get('default_print_profile'), filament=ecc_fil[0] if isinstance(ecc_fil, list) else ecc_fil,
           her=ecc['hersteller'], muss='nur einen Druckkopf')

# ---------------------------------------------------------------------------------------------------------------
# 4) Vergleich 0,4 + 0,6 mit dem amtlichen Programm und dessen fertigem Profil
# ---------------------------------------------------------------------------------------------------------------
if ref_da:
    o = A.aus
    schreibe_flach('machine', MMIX, f'{o}/amt_maschine.json')
    schreibe_flach('process', PMIX, f'{o}/amt_prozess.json', TURM)
    amt_f = flach('machine', MMIX).get('default_filament_profile')
    amt_f = amt_f[0] if isinstance(amt_f, list) else amt_f
    fl = []
    for k in (1, 2, 3):
        c = flach('filament', amt_f)
        c['name'] = f'{c["name"]} ({k})'
        json.dump(c, open(f'{o}/amt_filament_{k}.json', 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
        fl.append(f'{o}/amt_filament_{k}.json')
    # (a) amtliches Programm mit seinem fertigen Profil: Würfel an Filament 1 (T0, 0,4) und Filament 3 (T2, 0,6)
    rc_r, rt = referenz(f'{o}/amt_maschine.json', f'{o}/amt_prozess.json', fl, f'{o}/ref_amt', os.path.join(A.modelle, 'farben13.3mf'), f'{o}/ref_amt.log')
    ERG['amt_hinweis'] = ''
    if not rt:
        # Das amtliche CLI prüft Wertebereiche und lehnt auch mitgelieferte Profile ab ("… not in range [a, b]"). Dann
        # beide Programme mit dem nächsten erlaubten Wert.
        rlog = open(f'{o}/ref_amt.log', encoding='utf-8', errors='replace').read()
        grenzen = re.findall(r'(\w+): (-?[\d.]+) not in range \[(-?[\d.]+), (-?[\d.]+)\]', rlog)
        ERG['amt_log'] = '\n'.join(x for x in rlog.splitlines() if x.strip() and not x.startswith('\t'))[-1500:]
        ERG['amt_hinweis'] = f'Das amtliche Programm lehnt sein fertiges Profil ab (Exit {rc_r}): ' + (
            '; '.join(f'{k}: {w} nicht in [{lo}, {hi}]' for k, w, lo, hi in grenzen) or
            ' / '.join(x.strip() for x in rlog.splitlines() if 'rror' in x or 'nvalid' in x or 'not in range' in x or 'ompatible' in x)[-900:])
        geaendert = []
        for datei in [f'{o}/amt_maschine.json', f'{o}/amt_prozess.json'] + fl:
            cfg = json.load(open(datei, encoding='utf-8'))
            for key, wert, lo, hi in grenzen:
                if key in cfg:
                    neu = hi if float(wert) > float(hi) else lo
                    cfg[key] = [neu] * len(cfg[key]) if isinstance(cfg[key], list) else neu
                    geaendert.append(f'{key} {wert}→{neu}')
            json.dump(cfg, open(datei, 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
        if 'bridge_line_width' in rlog:
            # Die Wertprüfung des amtlichen Programms (PrintConfig.cpp 12649–12668) rechnet die Brückenbreite in Prozent
            # gegen die GRÖSSTE Düse und vergleicht mit der KLEINSTEN: 100 % (Vorgabe) von 0,6 = 0,6 > 0,4 -> abgelehnt.
            # Für den Vergleich darum eine feste Breite, die beide Düsen erfüllen.
            cfg = json.load(open(f'{o}/amt_prozess.json', encoding='utf-8'))
            geaendert.append(f'bridge_line_width {cfg.get("bridge_line_width", "100% (Vorgabe)")}→0.4')
            cfg['bridge_line_width'] = '0.4'
            json.dump(cfg, open(f'{o}/amt_prozess.json', 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
        if geaendert:
            ERG['amt_hinweis'] += '. Für den Vergleich angepasst: ' + ', '.join(sorted(set(geaendert)))
            rc_r, rt = referenz(f'{o}/amt_maschine.json', f'{o}/amt_prozess.json', fl, f'{o}/ref_amt2', os.path.join(A.modelle, 'farben13.3mf'), f'{o}/ref_amt2.log')
    # (b) unser Programm mit demselben fertigen Profil, ohne Plan
    rc_u, _, _ = unser(f'{o}/amt_maschine.json', f'{o}/amt_prozess.json', fl, f'{o}/amt_unser.gcode', os.path.join(A.modelle, 'farben13p.3mf'),
                       f'{o}/amt_unser.log')
    ut = gcode_aus(f'{o}/amt_unser.gcode')
    zeilen = []
    for titel, t in (('amtliches Programm, fertiges Profil 0.4+0.6', rt), ('printpi-slicer, fertiges Profil 0.4+0.6, ohne Plan', ut),
                     ('printpi-slicer, Plan 0,4 + 0,6 aus den Einzelprofilen', gcode_aus(f'{o}/m46.gcode'))):
        if not t:
            zeilen.append({'titel': titel, 'fehlt': True})
            continue
        w = auswerten(t)
        kt = kopf_tabelle(w, duesen_aus(w))
        zeilen.append({'titel': titel, 'schichten': w['schichten'], 'zeit': w['zeit'], 'filament_mm': w['filament_mm'], 'koepfe': kt,
                       'start_zeilen': w['start_zeilen'], 'werkzeuge': len(w['werkzeuge']), 'turm': w['turm'],
                       'einst': {k: w['einst'].get(k) for k in ('layer_height', 'initial_layer_print_height', 'line_width', 'outer_wall_line_width',
                                                               'inner_wall_line_width', 'sparse_infill_line_width', 'retraction_length',
                                                               'retract_length_toolchange', 'z_hop_types', 'max_layer_height', 'min_layer_height',
                                                               'nozzle_diameter', 'prime_volume', 'prime_tower_width')},
                       'start': (w['befehle'][0] if w['befehle'] else '')[:80], 'wechselcode': 'SM_PRINT_PREEXTRUDE_FILAMENT' in t})
    ERG['vergleich'] = zeilen
    gleich = bool(rt) and bool(ut) and auswerten(rt)['befehle'] == auswerten(ut)['befehle']
    ERG['gleich'].append({'fall': 'fertiges Profil 0.4+0.6: printpi-slicer ohne Plan = amtliches Programm', 'gleich': gleich})
    if not gleich:
        ab = None
        if rt and ut:
            a, b = auswerten(rt)['befehle'], auswerten(ut)['befehle']
            ab = sum(1 for x, y in zip(a, b) if x != y) + abs(len(a) - len(b))
        ERG['gleich'][-1]['abweichend'] = ab
        ERG['gleich'][-1]['exit'] = (rc_u, rc_r)

# ---------------------------------------------------------------------------------------------------------------
# 5) Speicher beim großen Modell (1,9 Mio. Dreiecke, Baumstützen): Einfluss von Freigabe, Fäden, Arenen
# ---------------------------------------------------------------------------------------------------------------
ERG['speicher'] = []
if os.path.isfile(os.path.join(A.modelle, 'gross.stl')):
    o = A.aus
    schreibe_flach('machine', M04, f'{o}/sp_maschine.json')
    schreibe_flach('process', P04, f'{o}/sp_prozess.json', {'name': 'printpi Test Stuetzen', 'enable_support': '1', 'support_type': 'tree(auto)'})
    spf = flach('machine', M04).get('default_filament_profile')
    schreibe_flach('filament', spf[0] if isinstance(spf, list) else spf, f'{o}/sp_filament.json')
    erste = None
    for titel, extra in (('wie ausgeliefert (Freigabe nach dem Slicen, alle Kerne)', []), ('wie ausgeliefert, zweiter Lauf', []),
                         ('ohne Freigabe (wie pp1)', ['--ohne-freigabe']), ('--threads 2', ['--threads', '2']),
                         ('--threads 1', ['--threads', '1']), ('--arenen 1', ['--arenen', '1']), ('--arenen 2', ['--arenen', '2'])):
        rc, mb, log = unser(f'{o}/sp_maschine.json', f'{o}/sp_prozess.json', [f'{o}/sp_filament.json'], f'{o}/sp.gcode',
                            os.path.join(A.modelle, 'gross.stl'), f'{o}/sp.log', ['--speicher'] + extra)
        t = gcode_aus(f'{o}/sp.gcode') if rc == 0 else None
        bef = [x.split(';', 1)[0].strip() for x in t.splitlines() if x.strip() and not x.strip().startswith(';')] if t else None
        if erste is None:
            erste = bef
        m = re.search(r'Elapsed \(wall clock\) time.*: (?:(\d+):)?(\d+):([\d.]+)', log)
        sek = (int(m.group(1) or 0) * 3600 + int(m.group(2)) * 60 + float(m.group(3))) if m else None
        stufen = {k: v for k, v in re.findall(r'^Speicher (vor dem Slicen|nach dem Slicen|nach Freigabe|nach dem G-Code): (\d+) MB', log, re.M)}
        ERG['speicher'].append({'titel': titel, 'exit': rc, 'mb': mb, 'sek': sek, 'gleich': bef is not None and bef == erste, 'stufen': stufen})
        if rc != 0 or bef != erste:
            PFLICHT.append(f'Speicher „{titel}“: Exit {rc} oder G-Code nicht gleich dem ersten Lauf')
        print(f'-- Speicher {titel}: {mb} MB, {sek} s', flush=True)
    if os.path.exists(f'{o}/sp.gcode'):
        os.remove(f'{o}/sp.gcode')

# ---------------------------------------------------------------------------------------------------------------
# Bericht
# ---------------------------------------------------------------------------------------------------------------
def z(x, s=2):
    return '–' if x is None else (f'{x:.{s}f}' if isinstance(x, float) else str(x))


def kopf_text(kt):
    teile = []
    for k, v in sorted(kt.items(), key=lambda x: int(x[0])):
        br = ', '.join(f'{r} {z(b)}' for r, b in sorted(v['breiten'].items()) if r in ('Outer wall', 'Inner wall', 'Sparse infill', 'Support',
                                                                                         'Support interface', 'Prime tower'))
        teile.append(f'T{k} ({z(v["duese"], 1)}): Höhe {z(v["h_min"])}–{z(v["h_max"])}; {br}')
    return '<br>'.join(teile)


B = ['# Orca pp2: Probe Düsenplan (Snapmaker U1)', '',
     f'Programm: `{A.programm}`, Referenz: {"amtliches OrcaSlicer-CLI" if ref_da else "keine"}. Maschine `{M04}`, Prozess `{P04}`, Filament `{F04}`, wo nichts anderes steht.',
     'Breiten und Höhen sind hier unabhängig vom Programm aus dem G-Code gelesen (häufigste Breite je Kopf und Rolle, Höhen ohne Brücken und Stützen).', '']
B += ['## Fälle', '', '| Fall | Inhalt | Exit (erwartet) | Schichthöhe / erste | Köpfe im G-Code | je Kopf: Düse, Höhe mm, häufigste Breite mm | Turm (Linienbreite) | Schichten | Zeit s | unbenutzte Köpfe |',
      '|---|---|---|---|---|---|---|---|---|---|']
for e in ERG['faelle']:
    if 'koepfe' not in e:
        B.append(f'| {e["name"]} | {e["titel"]} | {e["exit"]} ({e["erwartet"]}) | – | – | {e["meldung"].replace("|", "/")[:400]} | – | – | – | – |')
        continue
    tb = (e.get('ausgabe') or {}).get('turm', {}).get('linienbreite')
    unb = '; '.join(f'T{k}: {"geheizt " + str(v["geheizt"][:2]) if v["geheizt"] else "kalt"}, '
                    f'{"angesprochen" if v["nach_start"] else "nach Start nicht angesprochen"}' for k, v in sorted(e['unbenutzt'].items())) or 'keine'
    B.append(f'| {e["name"]} | {e["titel"]} | {e["exit"]} ({e["erwartet"]}) | {e["layer_height"]} / {e["erste"]} | '
             f'{", ".join("T" + str(k) for k in sorted(e["koepfe"]))} | {kopf_text(e["koepfe"])} | '
             f'{"ja" if e["turm"] else "nein"}{" (" + z(tb) + ")" if tb else ""} | {e["schichten"]} | {z(e["zeit"], 0)} | {unb} |')
B.append('')
B += ['### Hinweise und Prüfzeilen des Programms', '']
for e in ERG['faelle']:
    for h in e.get('hinweise', []):
        B.append(f'- {e["name"]}: Hinweis: {h}')
    for h in e.get('pruefung', []):
        B.append(f'- {e["name"]}: Prüfung: {h}')
    if e.get('ausgabe') and e['ausgabe'].get('turm'):
        B.append(f'- {e["name"]}: Turm laut Programm: {json.dumps(e["ausgabe"]["turm"], ensure_ascii=False)}')
    if e.get('volume_type') and 'high' in e['volume_type']:
        B.append(f'- {e["name"]}: Düsentyp je Filamentplatz laut Endcode: {e["volume_type"]}')
    if e.get('vorheizen_start'):
        B.append(f'- {e["name"]}: im Startcode des Herstellers stehen {e["vorheizen_start"]} Vorheiz-Zeilen (SM_PRINT_EXTRUDER_PREHEAT) für alle Köpfe')
B.append('')
B += ['## Gleichheit', '', '| Prüfung | Ergebnis |', '|---|---|']
for g in ERG['gleich']:
    B.append(f'| {g["fall"]} | {"Befehl für Befehl gleich" if g["gleich"] else "NICHT gleich " + str({k: v for k, v in g.items() if k not in ("fall", "gleich")})} |')
B.append('')
if 'kombi' in ERG:
    B += ['## Füllung zusammenfassen (infill_combination, Patch 0001)', '', '| Fall | höchste Füllschicht mm |', '|---|---|',
          f'| 0,6-Düse ohne Plan (OrcaSlicer unverändert) | {z(ERG["kombi"]["ohne"])} |', f'| 0,6-Düse mit Plan | {z(ERG["kombi"]["plan"])} |',
          f'| 0,4 + 0,6, Füllung am 0,6-Kopf | {z(ERG["kombi"]["misch"])} |', '']
if ERG.get('je_duese'):
    B += ['## pp3: eigene Schichthöhe der groben Düse (Füllung in Bändern)', '',
          'Zeit = Druckzeit laut Schätzung des Slicers (kein Druck), Wechsel = Werkzeugwechsel im G-Code. Kein Turm (ein Objekt).', '',
          '| Modell | Füllung | nur 0,4: Zeit s | einfach (Füllung grob, gleiche Höhe): Zeit s / Wechsel | Bänder: Zeit s / Wechsel | Bänder gegen nur 0,4 | auto wählt | Grund laut Programm |',
          '|---|---|---|---|---|---|---|---|']
    for j in ERG['je_duese']:
        a, b, c, d = j['eine'], j['einfach'], j['baender'], j['auto']
        gewinn = f'{(c["zeit"] / a["zeit"] - 1) * 100:+.1f} %' if a.get('zeit') and c.get('zeit') else '–'
        jd = d.get('je_duese') or {}
        B.append(f'| {j["modell"]} | {j["dichte"]} | {z(a.get("zeit"), 0)} | {z(b.get("zeit"), 0)} / {z(b.get("wechsel"))} | '
                 f'{z(c.get("zeit"), 0)} / {z(c.get("wechsel"))} | {gewinn} | {jd.get("gewaehlt", "–")} | {str(jd.get("grund", "–")).replace("|", "/")} |')
    if ERG.get('je_n3'):
        n3 = ERG['je_n3']
        B += ['', 'Drei Schichten je Band (0,4 + 0,8, Schicht 0,16 mm, mittel, Füllung 40 %):', '', '| Lauf | Zeit s | Wechsel |', '|---|---|---|']
        for k, t in (('eine', 'nur 0,4'), ('einfach', 'Füllung grob, gleiche Höhe'), ('baender', 'Bänder 0,48 mm'), ('baender_hf', 'Bänder 0,48 mm, 0,8 High Flow')):
            B.append(f'| {t} | {z(n3[k].get("zeit"), 0)} | {z(n3[k].get("wechsel"))} |')
    B.append('')
B += ['## Fehlerfälle', '', '| Fall | Inhalt | Exit | erwartet | Meldung |', '|---|---|---|---|---|']
for f in ERG['fehler']:
    B.append(f'| {f["name"]} | {f["titel"]} | {f["exit"]} | {f["erwartet"]} | {f["meldung"].replace("|", "/")[:330]} |')
B.append('')
if ERG['vergleich']:
    B += ['## Vergleich 0,4 + 0,6 mit dem amtlichen Programm und dessen fertigem Profil', '',
          'Zwei Würfel 15 mm, einer am 0,4-Kopf T0, einer am 0,6-Kopf T2, Turm fest bei x 170 / y 150.', '', ERG.get('amt_hinweis', ''), '',
          '| Lauf | Schichten | Zeit s | Filament mm je Platz | Startcode Befehle | Werkzeugbefehle | je Kopf | Einstellungen im G-Code |', '|---|---|---|---|---|---|---|---|']
    for v in ERG['vergleich']:
        if v.get('fehlt'):
            B.append(f'| {v["titel"]} | kein G-Code | – | – | – | – | – | – |')
            continue
        ein = '; '.join(f'{k} {val}' for k, val in v['einst'].items() if val is not None)
        B.append(f'| {v["titel"]} | {v["schichten"]} | {z(v["zeit"], 0)} | {v["filament_mm"]} | {v["start_zeilen"]} (beginnt `{v["start"]}`) | '
                 f'{v["werkzeuge"]} | {kopf_text(v["koepfe"])} | {ein} |')
    B.append('')
if ERG.get('amt_log'):
    B += ['Ende des Protokolls des amtlichen Programms:', '```', ERG['amt_log'], '```', '']
if ERG.get('speicher'):
    B += ['## Speicher beim großen Modell (Spitze des Prozesses, GitHub-Läufer arm64, 4 Kerne)', '',
          '| Lauf | Spitze MB | Zeit s | vor dem Slicen MB | nach dem Slicen MB | nach Freigabe MB | nach dem G-Code MB | G-Code gleich dem ersten Lauf |', '|---|---|---|---|---|---|---|---|']
    for x in ERG['speicher']:
        st = x['stufen']
        B.append(f'| {x["titel"]} | {z(x["mb"], 0)} | {z(x["sek"], 1)} | {st.get("vor dem Slicen", "–")} | {st.get("nach dem Slicen", "–")} | '
                 f'{st.get("nach Freigabe", "–")} | {st.get("nach dem G-Code", "–")} | {"ja" if x["gleich"] else "NEIN"} |')
    B.append('')
B += ['## Pflichtfälle', ''] + ([f'- FEHLER: {x}' for x in PFLICHT] or ['- alle in Ordnung'])
for e in ERG['faelle']:
    e.pop('_w', None)
open(os.path.join(A.aus, 'duesen.md'), 'w', encoding='utf-8').write('\n'.join(B) + '\n')
json.dump(ERG, open(os.path.join(A.aus, 'duesen.json'), 'w', encoding='utf-8'), indent=1, ensure_ascii=False, default=str)
print('\n'.join(B))
sys.exit(1 if PFLICHT else 0)
