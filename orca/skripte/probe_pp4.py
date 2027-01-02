#!/usr/bin/env python3
"""Probe pp4 der Orca-Variante: Ereignisse je Schicht, bemalte Modelle mit Kopfzuordnung, Speicher. Nur Standardbibliothek.

Aufruf: probe_pp4.py --programm <printpi-slicer> --resources <resources> --modelle <ordner> --aus <ordner>

Jeder Fall wird mit dem Programm aus dem Paket geslict; der G-Code wird hier unabhängig vom Programm ausgewertet
(Text: Schichtmarken ;LAYER_CHANGE / ;Z:, Marken ;PAUSE_PRINT / ;CUSTOM_GCODE, Werkzeugbefehle T<n>, Rollen ;TYPE:,
Breiten ;WIDTH:, Koordinaten der druckenden Bewegungen).
Pflicht (sonst Exit 1): erwarteter Exitcode und fester Grund je Fall; nach einem Fehler steht keine Zieldatei da; bei
Exit 0 sitzt jedes Ereignis in der erwarteten Schicht, genau einmal, am erwarteten Kopf; gemalte Farben, Stützen und
Naht liegen dort, wo sie gemalt sind, am Kopf laut Plan; ohne neue Schalter sind die Befehle gleich; der Speicher-
Schalter ändert kein Byte am G-Code. Ergebnis: <aus>/pp4.md und <aus>/pp4.json.
"""
import argparse
import glob
import hashlib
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
ap.add_argument('--ohne-speicher', action='store_true', help='Speichermessung am großen Modell auslassen')
A = ap.parse_args()
os.makedirs(A.aus, exist_ok=True)
PROFILE = os.path.join(A.resources, 'profiles')
HER = 'Snapmaker'
PDIR = os.path.join(PROFILE, HER)
M04 = 'Snapmaker U1 (0.4 nozzle)'
P04 = '0.20 Standard @Snapmaker U1 (0.4 nozzle)'
F04 = 'Generic PLA @U1 0.4 nozzle'
# GNU time; am Mac heißt es gtime, das eingebaute /usr/bin/time kennt -v nicht.
ZEIT = ([shutil.which('gtime'), '-v'] if shutil.which('gtime') else
        ['/usr/bin/time', '-v'] if sys.platform.startswith('linux') and os.path.isfile('/usr/bin/time') else [])
PFLICHT = []
ERG = {'ereignisse': [], 'fehler': [], 'bemalung': [], 'gleich': [], 'speicher': []}
EPS = 1e-4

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


def schreibe_flach(typ, name, ziel, zusatz=None, her=HER):
    cfg = flach(typ, name, her=her)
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


def unser(maschine, prozess, filamente, ziel, modell, log, extra=(), pdir=PDIR):
    b = [A.programm, '--profile-dir', pdir, '--resources', A.resources, '--machine', maschine, '--process', prozess]
    for f in filamente:
        b += ['--filament', f]
    return starte(b + list(extra) + ['--out', ziel, modell], log)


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


def befehle(text):
    return [x.split(';', 1)[0].strip() for x in text.splitlines() if x.strip() and not x.strip().startswith(';')]


# ---------------------------------------------------------------------------------------------------------------
def auswerten(text):
    """Schichten (Höhe), Marken (Art, Schicht, Zeile danach, Kopf), je Schicht und Kopf die gedruckte Menge je Rolle,
    je Kopf und Rolle Breiten und der Umriss der druckenden Bewegungen, Start der Außenwand-Schleifen."""
    w = {'z': [], 'marken': [], 'schicht': [], 'kopf': {}, 'werkzeuge': [], 'naht': [], 'einst': {}, 'wechsel_zeilen': []}
    kopf, rolle, breite = None, '', None
    x = y = z = None
    erwarte_z = False
    marke_offen = None
    aussenwand_neu = False
    zeilen = text.splitlines()
    for nr, zeile in enumerate(zeilen, start=1):
        s = zeile.strip()
        if marke_offen is not None:
            marke_offen['danach'] = s
            marke_offen = None
        if s.startswith(';'):
            if erwarte_z:
                m = re.match(r';\s*(?:Z|Z_HEIGHT):\s*([\d.]+)', s)
                w['z'].append(float(m.group(1)) if m else -1.0)
                w['schicht'].append({})
                erwarte_z = False
                continue
            if s in (';LAYER_CHANGE', '; CHANGE_LAYER'):
                erwarte_z = True
                continue
            if s in (';PAUSE_PRINT', '; PAUSE_PRINTING', ';CUSTOM_GCODE', '; CUSTOM_GCODE'):
                marke_offen = {'art': 'pause' if 'PAUSE' in s else 'eigen', 'schicht': len(w['z']), 'zeile': nr, 'kopf': kopf, 'danach': ''}
                w['marken'].append(marke_offen)
                continue
            m = re.match(r';\s*(?:TYPE|FEATURE):\s*(.+)', s)
            if m:
                rolle = m.group(1).strip()
                aussenwand_neu = rolle == 'Outer wall'
            m = re.match(r';\s*(?:WIDTH|LINE_WIDTH):\s*([\d.]+)', s)
            if m:
                breite = float(m.group(1))
            m = re.match(r'; ([a-z][a-z0-9_]+) = (.*)$', s)
            if m:
                w['einst'][m.group(1)] = m.group(2)
            continue
        b = s.split(';', 1)[0].strip()
        if not b:
            continue
        m = re.match(r'T(\d+)\s*$', b)
        if m:
            if kopf is not None and int(m.group(1)) != kopf:
                w['wechsel_zeilen'].append((nr, len(w['z']), kopf, int(m.group(1))))
            kopf = int(m.group(1))
            w['werkzeuge'].append(kopf)
            continue
        if b[:2] in ('G0', 'G1', 'G2', 'G3') and (len(b) == 2 or b[2] == ' '):
            vx, vy = x, y
            mx, my, mz = (re.search(r'\b%s(-?[\d.]+)' % a, b) for a in 'XYZ')
            if mx:
                x = float(mx.group(1))
            if my:
                y = float(my.group(1))
            if mz:
                z = float(mz.group(1))
            me = re.search(r'\bE(-?[\d.]+)', b)
            if me and float(me.group(1)) > 0 and (mx or my) and kopf is not None and w['z']:
                e = float(me.group(1))
                sch = w['schicht'][-1].setdefault(kopf, {})
                sch[rolle] = sch.get(rolle, 0.0) + e
                d = w['kopf'].setdefault(kopf, {}).setdefault(rolle, {'e': 0.0, 'breite': {}, 'x': [1e9, -1e9], 'y': [1e9, -1e9],
                                                                      'z': [1e9, -1e9]})
                d['e'] += e
                if breite is not None:
                    d['breite'][breite] = d['breite'].get(breite, 0.0) + e
                for wert, grenzen in ((x, d['x']), (y, d['y']), (w['z'][-1], d['z'])):
                    if wert is not None:
                        grenzen[0] = min(grenzen[0], wert)
                        grenzen[1] = max(grenzen[1], wert)
                if vx is not None and vy is not None:
                    for wert, grenzen in ((vx, d['x']), (vy, d['y'])):
                        grenzen[0] = min(grenzen[0], wert)
                        grenzen[1] = max(grenzen[1], wert)
                if aussenwand_neu and vx is not None:
                    w['naht'].append((len(w['z']), vx, vy, kopf))
                    aussenwand_neu = False
    return w


def haeufig(d):
    return max(d.items(), key=lambda x: x[1])[0] if d else None


def naechste_schicht(zs, z):
    """Schicht (ab 1) für Pause/eigenen Text: nächstliegende, bei gleichem Abstand die untere."""
    for i, h in enumerate(zs):
        unten = zs[i - 1] if i else 0.0
        if z > 0.5 * (unten + h) and (i + 1 == len(zs) or not z > 0.5 * (h + zs[i + 1])):
            return i + 1
    return 0


def erste_schicht_ab(zs, z):
    """Schicht (ab 1) für einen Filamentwechsel: die erste mit Höhe >= z."""
    for i, h in enumerate(zs):
        if z < h + EPS:
            return i + 1
    return 0


def koepfe_der_schicht(w, schicht, ohne=('Prime tower',)):
    return {k for k, rollen in w['schicht'][schicht - 1].items() if any(e > 0 for r, e in rollen.items() if r not in ohne)}


def datei(name, inhalt):
    p = os.path.join(A.aus, name)
    with open(p, 'w', encoding='utf-8') as h:
        h.write(inhalt if isinstance(inhalt, str) else json.dumps(inhalt, indent=1))
    return p


def duesen(*paare):
    return [{'platz': p, 'durchmesser': d} for p, d in paare]


TURM = {'wipe_tower_x': ['170'], 'wipe_tower_y': ['150']}
P46 = duesen((0, 0.4), (1, 0.4), (2, 0.6), (3, 0.6))
WUERFEL = os.path.join(A.modelle, 'wuerfel.stl')


def slice_fall(name, modell, n_fil=1, ereignisse=None, plan=None, koepfe=None, prozess_zusatz=None, maschine_zusatz=None, extra=(), ziel_endung='.gcode'):
    """Slict einen Fall. ereignisse = dict (wird als Datei übergeben), Text (roh) oder None."""
    o = A.aus
    pz = P04
    if prozess_zusatz:
        pz = schreibe_flach('process', P04, f'{o}/prozess_{name}.json', prozess_zusatz)
    mz = M04
    if maschine_zusatz:
        mz = schreibe_flach('machine', M04, f'{o}/maschine_{name}.json', maschine_zusatz)
    args = list(extra)
    if ereignisse is not None:
        args += ['--ereignisse', datei(f'ereignisse_{name}.json', ereignisse)]
    if plan is not None:
        args += ['--duesen', datei(f'plan_{name}.json', plan)]
    if koepfe:
        args += ['--koepfe', koepfe]
    ziel = f'{o}/{name}{ziel_endung}'
    rc, mb, log = unser(mz, pz, [F04] * n_fil, ziel, modell if os.path.isabs(modell) else os.path.join(A.modelle, modell), f'{o}/{name}.log', args)
    meld = [x for x in log.splitlines() if x.startswith('FEHLER')]
    e = {'name': name, 'exit': rc, 'meldung': meld[-1] if meld else '', 'ziel': ziel, 'log': log, 'speicher_mb': mb}
    m = re.search(r'^Ereignisse: (\{.*\})$', log, re.M)
    e['ausgabe'] = json.loads(m.group(1)) if m else None
    m = re.search(r'^Bemalung: (\{.*\})$', log, re.M)
    e['bemalung'] = json.loads(m.group(1)) if m else None
    m = re.search(r'^Geschaetzte Druckzeit: (\d+) s', log, re.M)
    e['zeit'] = int(m.group(1)) if m else None
    t = gcode_aus(ziel) if rc == 0 else None
    e['text'] = t
    e['w'] = auswerten(t) if t else None
    return e


def grund_aus(meldung):
    m = re.search(r'\(([a-z_]+)\)\s*$', meldung)
    return m.group(1) if m else ''


# ---------------------------------------------------------------------------------------------------------------
# 0) Ausgangslage: Würfel ohne alles; Schichthöhen für die Wahl der Ereignis-Höhen
# ---------------------------------------------------------------------------------------------------------------
basis = slice_fall('basis', WUERFEL)
if basis['exit'] != 0 or not basis['w'] or len(basis['w']['z']) < 50:
    PFLICHT.append(f'basis: Würfel ohne Ereignisse slict nicht (Exit {basis["exit"]}, {basis["meldung"][:200]})')
    ZS = []
else:
    ZS = basis['w']['z']
    if basis['w']['marken']:
        PFLICHT.append('basis: Marken für Pause/eigenen G-Code ohne Ereignis')
print(f'-- basis: Exit {basis["exit"]}, {len(ZS)} Schichten, erste {ZS[:3]}, letzte {ZS[-2:]}', flush=True)


def ereignis_fall(name, titel, liste, n_fil=1, erwartet_koepfe=None, modell=WUERFEL, modus='MultiAsSingle', aus_datei=True, pruefe=None, **kw):
    """Fall mit Ereignissen, der gelingen muss. erwartet_koepfe: Liste (z_ab, kopf) – ab welcher Höhe welcher Kopf
    druckt (erster Eintrag z_ab = 0). Geprüft wird unabhängig am G-Code-Text."""
    er = ({'mode': modus, 'gcodes': liste} if modus else {'gcodes': liste}) if aus_datei else None
    e = slice_fall(name, modell, n_fil, ereignisse=er, **kw)
    r = {'name': name, 'titel': titel, 'exit': e['exit'], 'meldung': e['meldung'], 'zeilen': [], 'ausgabe': e['ausgabe']}
    ERG['ereignisse'].append(r)
    fehler = []
    if e['exit'] != 0:
        PFLICHT.append(f'{name}: Exit {e["exit"]}, erwartet 0 ({e["meldung"][:240]})')
        print(f'-- {name}: Exit {e["exit"]} {e["meldung"][:200]}', flush=True)
        return e
    w = e['w']
    zs = w['z']
    r['schichten'] = len(zs)
    benutzt = set()
    for it in liste:
        typ, z = it['type'], it['print_z']
        if typ == 'ToolChange':
            continue
        art = 'pause' if typ == 'PausePrint' else 'eigen'
        soll = naechste_schicht(zs, z)
        treffer = [i for i, m in enumerate(w['marken']) if m['art'] == art and m['schicht'] == soll and i not in benutzt]
        alle = [m['schicht'] for m in w['marken'] if m['art'] == art]
        if len(treffer) != 1:
            fehler.append(f'{typ} bei {z}: erwartet genau eine Marke in Schicht {soll} ({zs[soll - 1] if soll else "?"} mm), Marken dieser Art in Schichten {alle}')
            continue
        benutzt.add(treffer[0])
        m = w['marken'][treffer[0]]
        text = it.get('extra', '')
        if typ in ('Custom', 'ColorChange') and m['danach'] != text.split('\n')[0]:
            fehler.append(f'{typ} bei {z}: nach der Marke steht „{m["danach"]}“, erwartet „{text.split(chr(10))[0]}“')
        if typ == 'PausePrint' and not m['danach']:
            fehler.append(f'{typ} bei {z}: nach der Marke steht kein Pausenbefehl')
        r['zeilen'].append(f'{typ} {z} mm → Schicht {soll} ({zs[soll - 1]:g} mm), Zeile {m["zeile"]}, danach `{m["danach"]}`, Kopf T{m["kopf"]}')
    if len(benutzt) != len(w['marken']):
        fehler.append(f'{len(w["marken"]) - len(benutzt)} Marke(n) ohne Ereignis')
    if erwartet_koepfe:
        beteiligt = {k for _, k in erwartet_koepfe}
        folge = []
        for nr in range(1, len(zs) + 1):
            soll = erwartet_koepfe[0][1]
            for z_ab, k in erwartet_koepfe[1:]:
                if z_ab < zs[nr - 1] + EPS:
                    soll = k
            ist = koepfe_der_schicht(w, nr, ohne=()) & beteiligt
            if ist != {soll}:
                fehler.append(f'Schicht {nr} ({zs[nr - 1]:g} mm): es drucken die Köpfe {sorted(ist)}, erwartet nur T{soll}')
                break
            if not folge or folge[-1][1] != soll:
                folge.append((nr, soll))
        fremd = set(w['kopf']) - beteiligt
        if fremd:
            fehler.append(f'es drucken auch die Köpfe {sorted(fremd)}')
        r['zeilen'].append('Kopf je Schicht: ' + ', '.join(f'ab Schicht {nr} ({zs[nr - 1]:g} mm) T{k}' for nr, k in folge))
        r['wechsel'] = len(folge) - 1
    if e['ausgabe'] is None:
        fehler.append('Zeile „Ereignisse: {…}“ fehlt in der Ausgabe')
    else:
        for x in e['ausgabe']['liste']:
            if x.get('stand') != 'angewandt':
                fehler.append(f'Ausgabe: {x}')
    if pruefe:
        pruefe(e, r, fehler)
    r['fehler'] = fehler
    for f in fehler:
        PFLICHT.append(f'{name}: {f}')
    print(f'-- {name}: Exit 0, {len(fehler)} Fehler; ' + ' | '.join(r['zeilen'])[:400], flush=True)
    return e


def z_mitte(i):
    """Höhe genau auf Schicht i (ab 1) des Würfels."""
    return ZS[i - 1]


if ZS:
    # ------------------------------------------------------------------------------------------------------------
    # 1) Ereignisse, die gelingen müssen
    # ------------------------------------------------------------------------------------------------------------
    PAUSE = {'type': 'PausePrint', 'print_z': 5.0}
    TEXT = {'type': 'Custom', 'print_z': 8.0, 'extra': 'M117 Hinweis'}
    W2 = {'type': 'ToolChange', 'print_z': 10.0, 'extruder': 2, 'color': '#FF0000'}
    ereignis_fall('pause', 'Pause bei 5,0 mm, ein Filament', [PAUSE])
    ereignis_fall('text', 'eigener G-Code bei 8,0 mm (zwei Zeilen)', [dict(TEXT, extra='M117 Hinweis\nG4 P100')])
    ereignis_fall('pause_text', 'Pause 5,0 mm und eigener G-Code 8,0 mm', [PAUSE, TEXT])
    ereignis_fall('wechsel', 'Filamentwechsel auf 2 ab 10,0 mm, ohne Angabe (Filament n = Kopf n)', [W2], 2, [(0, 0), (10.0, 1)],
                  prozess_zusatz=TURM)
    ereignis_fall('wechsel_koepfe', 'Filamentwechsel auf 2 ab 10,0 mm, --koepfe 3,1', [W2], 2, [(0, 2), (10.0, 0)], koepfe='3,1', prozess_zusatz=TURM)

    def breite_je_kopf(soll):
        def p(e, r, fehler):
            for k, d in soll.items():
                b = haeufig(e['w']['kopf'].get(k, {}).get('Outer wall', {}).get('breite', {}))
                r['zeilen'].append(f'T{k} Außenwand {b} mm (Düse {d})')
                if b is None or not 0.9 * d <= b <= 1.35 * d:
                    fehler.append(f'Kopf T{k}: Außenwand {b} mm passt nicht zur {d}-mm-Düse')
        return p

    # Mit Plan: der Wechsel geht nur zwischen gleich großen Düsen (sonst Exit 6 gemischte_duesen, Fehlerfälle unten).
    ereignis_fall('wechsel_plan', 'Filamentwechsel auf 2 ab 10,0 mm, Plan 0,4 + 0,6: Filament 1 → Platz 0, Filament 2 → Platz 1 (beide 0,4)', [W2], 2,
                  [(0, 0), (10.0, 1)], plan={'duesen': P46, 'filamente': [0, 1]}, prozess_zusatz=TURM, pruefe=breite_je_kopf({0: 0.4, 1: 0.4}))
    ereignis_fall('wechsel_plan_06', 'dasselbe an den 0,6-Düsen: Filament 1 → Platz 3, Filament 2 → Platz 2', [W2], 2,
                  [(0, 3), (10.0, 2)], plan={'duesen': P46, 'filamente': [3, 2]}, prozess_zusatz=TURM, pruefe=breite_je_kopf({3: 0.6, 2: 0.6}))
    ereignis_fall('wechsel_ohne_turm', 'Filamentwechsel mit Plan (Platz 0 → Platz 1), Turm aus', [W2], 2, [(0, 0), (10.0, 1)],
                  plan={'duesen': P46, 'filamente': [0, 1]}, prozess_zusatz={'enable_prime_tower': '0'})
    MEHR = [{'type': 'PausePrint', 'print_z': 4.0}, {'type': 'ToolChange', 'print_z': 8.0, 'extruder': 2},
            {'type': 'Custom', 'print_z': 12.0, 'extra': 'M117 Schicht zwoelf'}, {'type': 'ToolChange', 'print_z': 14.0, 'extruder': 1},
            {'type': 'ToolChange', 'print_z': 16.0, 'extruder': 3}]
    ereignis_fall('mehrere', 'Pause 4,0 · Wechsel → 2 ab 8,0 · eigener Text 12,0 · Wechsel → 1 ab 14,0 · Wechsel → 3 ab 16,0, ohne Angabe', MEHR, 3,
                  [(0, 0), (8.0, 1), (14.0, 0), (16.0, 2)], prozess_zusatz=TURM)
    P6444 = duesen((0, 0.6), (1, 0.4), (2, 0.4), (3, 0.4))
    ereignis_fall('mehrere_plan', 'dasselbe mit Plan 0,6 + 3 × 0,4: Filament 1 → Platz 1, 2 → Platz 3, 3 → Platz 2 (alle 0,4; Platz 0 mit 0,6 unbenutzt)', MEHR, 3,
                  [(0, 1), (8.0, 3), (14.0, 1), (16.0, 2)], plan={'duesen': P6444, 'filamente': [1, 3, 2]}, prozess_zusatz=TURM,
                  pruefe=breite_je_kopf({1: 0.4, 3: 0.4, 2: 0.4}))

    def pause_vor_wechsel(e, r, fehler):
        w = e['w']
        p = [m for m in w['marken'] if m['art'] == 'pause']
        wz = [x for x in w['wechsel_zeilen'] if x[2] != x[3]]
        if p and wz:
            r['zeilen'].append(f'Pause in Zeile {p[0]["zeile"]}, Werkzeugbefehl in Zeile {wz[0][0]}')
            if not (p[0]['zeile'] < wz[0][0] and p[0]['schicht'] == wz[0][1]):
                fehler.append('die Pause steht nicht in derselben Schicht vor dem Werkzeugwechsel')
        else:
            fehler.append('Pause oder Werkzeugbefehl nicht gefunden')

    ereignis_fall('pause_und_wechsel', 'Pause und Wechsel → 2 beide bei 10,0 mm (Plan, Platz 0 → Platz 1)', [dict(PAUSE, print_z=10.0), W2], 2,
                  [(0, 0), (10.0, 1)], plan={'duesen': P46, 'filamente': [0, 1]}, prozess_zusatz=TURM, pruefe=pause_vor_wechsel)
    # zwischen zwei Schichten: Wechsel gilt ab der ersten Schicht mit Höhe >= z, Pause auf der nächstliegenden
    zw = round(0.5 * (ZS[39] + ZS[40]) + 0.03, 4)
    ereignis_fall('zwischen', f'Pause und Wechsel bei {zw} mm (zwischen Schicht 40 und 41, näher an 41)',
                  [dict(PAUSE, print_z=zw), dict(W2, print_z=zw)], 2, [(0, 0), (zw, 1)], prozess_zusatz=TURM)
    ereignis_fall('vorlage', 'Template: G-Code-Vorlage des Profils (template_custom_gcode gesetzt)', [{'type': 'Template', 'print_z': 6.0}],
                  maschine_zusatz={'template_custom_gcode': 'M117 Vorlage'},
                  pruefe=lambda e, r, f: None if any(m['danach'] == 'M117 Vorlage' for m in e['w']['marken']) else f.append('Text der Vorlage fehlt nach der Marke'))
    ereignis_fall('farbwechsel_text', 'ColorChange mit eigenem Befehl in "extra" (ein Filament)',
                  [{'type': 'ColorChange', 'print_z': 7.0, 'extruder': 1, 'extra': 'M600'}], modus='SingleExtruder')
    ereignis_fall('als_3mf', 'Pause + Wechsel, Ziel .gcode.3mf', [PAUSE, W2], 2, [(0, 0), (10.0, 1)], prozess_zusatz=TURM, ziel_endung='.gcode.3mf')
    # Ereignisse aus der 3MF (Pause 4,0, Wechsel → 2 ab 10,0), ohne --ereignisse
    D3 = [{'type': 'PausePrint', 'print_z': 4.0}, {'type': 'ToolChange', 'print_z': 10.0, 'extruder': 2}]
    ereignis_fall('aus_3mf', 'Ereignisse aus der 3MF (Pause 4,0, Wechsel → 2 ab 10,0), ohne --ereignisse', D3, 2, [(0, 0), (10.0, 1)],
                  modell='ereignis.3mf', aus_datei=False, prozess_zusatz=TURM)
    ereignis_fall('aus_3mf_koepfe', 'Ereignisse aus der 3MF, --koepfe 2,4', D3, 2, [(0, 1), (10.0, 3)], modell='ereignis.3mf', aus_datei=False,
                  koepfe='2,4', prozess_zusatz=TURM)
    ereignis_fall('aus_3mf_plan', 'Ereignisse aus der 3MF, Plan 0,4 + 0,6 (Filament 1 → Platz 3, Filament 2 → Platz 2, beide 0,6)', D3, 2, [(0, 3), (10.0, 2)],
                  modell='ereignis.3mf', aus_datei=False, plan={'duesen': P46, 'filamente': [3, 2]}, prozess_zusatz=TURM,
                  pruefe=breite_je_kopf({3: 0.6, 2: 0.6}))
    ereignis_fall('ersetzt_3mf', '--ereignisse ersetzt die Ereignisse der 3MF (nur eigener Text 6,0 mm)', [dict(TEXT, print_z=6.0)], 2, [(0, 0)],
                  modell='ereignis.3mf', prozess_zusatz=TURM)

    # ------------------------------------------------------------------------------------------------------------
    # 2) Ohne Ereignisse unverändert
    # ------------------------------------------------------------------------------------------------------------
    def gleich(text, a, b):
        ok = a['exit'] == 0 and b['exit'] == 0 and a['text'] is not None and b['text'] is not None and befehle(a['text']) == befehle(b['text'])
        ERG['gleich'].append({'fall': text, 'gleich': ok})
        if not ok:
            PFLICHT.append(f'{text}: Befehle nicht gleich (Exit {a["exit"]}/{b["exit"]})')
        print(f'-- gleich „{text}“: {ok}', flush=True)

    gleich('Würfel: --ereignisse mit leerer Liste = ohne --ereignisse', basis, slice_fall('leer', WUERFEL, ereignisse={'gcodes': []}))
    e_p2 = slice_fall('platte2', 'ereignis_p2.3mf', 2, prozess_zusatz=TURM)
    e_leer = slice_fall('aus_3mf_leer', 'ereignis.3mf', 2, ereignisse={'gcodes': []}, prozess_zusatz=TURM)
    gleich('3MF mit Ereignissen + leere --ereignisse = 3MF, deren Ereignisse zu Platte 2 gehören (nicht benutzt)', e_p2, e_leer)
    if e_p2['w'] and (e_p2['w']['marken'] or set(e_p2['w']['kopf']) != {0}):
        PFLICHT.append('platte2: Ereignisse einer anderen Platte wurden benutzt')
    if 'anderen Platten' not in e_p2['log']:
        PFLICHT.append('platte2: Hinweis auf die Ereignisse der anderen Platte fehlt')

    # ------------------------------------------------------------------------------------------------------------
    # 3) Fehlerfälle: fester Grund, keine Zieldatei
    # ------------------------------------------------------------------------------------------------------------
    def fehlerfall(name, titel, exit_soll, grund_soll, liste=None, roh=None, n_fil=1, modell=WUERFEL, modus='MultiAsSingle', enthaelt=None, **kw):
        er = roh if roh is not None else (None if liste is None else ({'mode': modus, 'gcodes': liste} if modus else {'gcodes': liste}))
        e = slice_fall(name, modell, n_fil, ereignisse=er, **kw)
        grund = grund_aus(e['meldung'])
        r = {'name': name, 'titel': titel, 'exit': e['exit'], 'erwartet': exit_soll, 'grund': grund, 'grund_soll': grund_soll, 'meldung': e['meldung']}
        ERG['fehler'].append(r)
        if e['exit'] != exit_soll:
            PFLICHT.append(f'{name}: Exit {e["exit"]}, erwartet {exit_soll} ({e["meldung"][:240]})')
        elif grund_soll and grund != grund_soll:
            PFLICHT.append(f'{name}: Grund „{grund}“, erwartet „{grund_soll}“ ({e["meldung"][:240]})')
        elif enthaelt and enthaelt not in e['meldung']:
            PFLICHT.append(f'{name}: Meldung ohne „{enthaelt}“ ({e["meldung"][:240]})')
        if os.path.exists(e['ziel']):
            PFLICHT.append(f'{name}: Exit {e["exit"]}, aber die Zieldatei steht noch da')
        print(f'-- {name}: Exit {e["exit"]} ({grund}) {e["meldung"][:160]}', flush=True)
        return e

    fehlerfall('f_kein_json', 'Datei ist kein JSON', 2, '', roh='{das ist kein json')
    fehlerfall('f_ohne_liste', '"gcodes" fehlt', 2, '', roh={'mode': 'MultiAsSingle'})
    fehlerfall('f_typ', 'unbekannter "type"', 2, '', [{'type': 'Tanzen', 'print_z': 5.0}])
    fehlerfall('f_z0', '"print_z" 0', 2, '', [{'type': 'PausePrint', 'print_z': 0}])
    fehlerfall('f_modus', 'unbekannter "mode"', 2, '', roh={'mode': 'Irgendwie', 'gcodes': [PAUSE]})
    fehlerfall('f_datei_fehlt', 'Datei fehlt', 2, '', extra=['--ereignisse', os.path.join(A.aus, 'gibt_es_nicht.json')])
    fehlerfall('f_ein_filament', 'Filamentwechsel mit nur einem --filament', 6, 'nur_ein_filament', [W2])
    fehlerfall('f_filament_fehlt', 'Filamentwechsel auf Filament 3 bei zwei --filament', 6, 'filament_fehlt', [dict(W2, extruder=3)], n_fil=2)
    fehlerfall('f_ueber', 'Pause bei 25 mm am 20-mm-Würfel', 6, 'ueber_objekt', [dict(PAUSE, print_z=25.0)])
    fehlerfall('f_nach_objekt', 'Pause bei „nacheinander drucken“', 6, 'nach_objekt', [PAUSE], prozess_zusatz={'print_sequence': 'by object'})
    fehlerfall('f_mehrfarbig', 'Filamentwechsel, aber zwei Objekte mit verschiedenen Filamenten', 6, 'mehrfarbiges_objekt', [dict(W2, print_z=5.0)],
               n_fil=2, modell='farben2p.3mf', prozess_zusatz=TURM)
    fehlerfall('f_gemalt', 'Filamentwechsel an einem Objekt mit gemalter Farbe', 6, 'mehrfarbiges_objekt', [dict(W2, print_z=5.0)], n_fil=2,
               modell='gemalt.3mf', prozess_zusatz=TURM)
    fehlerfall('f_rollen', 'Filamentwechsel mit Rollen im Plan (Füllung grob)', 6, 'mehrfarbiges_objekt', [W2], n_fil=2,
               plan={'duesen': P46, 'filamente': [0, 2], 'rollen': {'fuellung': 'grob'}}, prozess_zusatz=TURM)
    fehlerfall('f_modus_passt_nicht', 'Filamentwechsel mit "mode": "MultiExtruder"', 6, 'modus_passt_nicht', [W2], n_fil=2, modus='MultiExtruder')
    fehlerfall('f_gemischt', 'Filamentwechsel zwischen verschieden großen Düsen (Plan: Platz 0 mit 0,4 → Platz 2 mit 0,6)', 6, 'gemischte_duesen', [W2],
               n_fil=2, plan={'duesen': P46, 'filamente': [0, 2]}, prozess_zusatz=TURM)
    fehlerfall('f_gemischt_3mf', 'dasselbe mit den Ereignissen aus der 3MF', 6, 'gemischte_duesen', n_fil=2, modell='ereignis.3mf',
               plan={'duesen': P46, 'filamente': [2, 0]}, prozess_zusatz=TURM)
    fehlerfall('f_gleiches', 'Wechsel auf Filament 1, das schon druckt', 6, 'gleiches_filament', [dict(W2, extruder=1)], n_fil=2)
    za, zb = round(ZS[49] - 0.02, 4), round(ZS[49] - 0.01, 4)
    fehlerfall('f_zwei_wechsel', f'zwei Wechsel in derselben Schicht ({za} und {zb} mm)', 6, 'gleiche_schicht',
               [dict(W2, print_z=za), {'type': 'ToolChange', 'print_z': zb, 'extruder': 3}], n_fil=3, prozess_zusatz=TURM)
    fehlerfall('f_zwei_pausen', f'zwei Pausen in derselben Schicht ({za} und {zb} mm)', 6, 'gleiche_schicht',
               [dict(PAUSE, print_z=za), dict(PAUSE, print_z=zb)])
    fehlerfall('f_pause_ohne_befehl', 'Pause, aber das Druckerprofil hat keinen Pausen-G-Code', 6, 'pause_ohne_befehl', [PAUSE],
               maschine_zusatz={'machine_pause_gcode': ''})
    fehlerfall('f_text_leer', 'eigener G-Code ohne Text', 6, 'text_leer', [dict(TEXT, extra='  ')])
    fehlerfall('f_vorlage_leer', 'Template, aber das Profil hat keine Vorlage', 6, 'vorlage_leer', [{'type': 'Template', 'print_z': 6.0}])
    fehlerfall('f_farbwechsel', 'ColorChange ohne Befehl (OrcaSlicer gäbe nur eine Marke aus)', 6, 'farbwechsel_ohne_befehl',
               [{'type': 'ColorChange', 'print_z': 7.0, 'extruder': 1}], modus='SingleExtruder')
    fehlerfall('f_fenster', 'Wechsel auf ein Filament an der 0,8-Düse, Objekt an der 0,2-Düse (kein gemeinsames Schichtfenster)', 6, '',
               [W2], n_fil=2, plan={'duesen': duesen((0, 0.2), (1, 0.8)), 'filamente': [0, 1], 'schichthoehe': 'auto'},
               prozess_zusatz={'enable_prime_tower': '0'}, enthaelt='Düsenplan passt nicht')
    fehlerfall('f_3mf_ein_filament', 'Ereignisse aus der 3MF (Wechsel → 2), aber nur ein --filament', 6, 'nur_ein_filament', modell='ereignis.3mf')

# ---------------------------------------------------------------------------------------------------------------
# 4) Bemalte Modelle mit Kopfzuordnung
# ---------------------------------------------------------------------------------------------------------------
OX, OY = 100.0, 100.0  # Lage der Objekte in den pp4-Dateien (modelle.py, schreibe_pp4)
OHNE_RAND = {'skirt_loops': '0', 'brim_type': 'no_brim'}
OBJEKT_ROLLEN_OHNE = ('Prime tower', 'Skirt', 'Brim', 'Custom')


def umriss(w, kopf, rollen=None, ohne=OBJEKT_ROLLEN_OHNE):
    x, y, z, e = [1e9, -1e9], [1e9, -1e9], [1e9, -1e9], 0.0
    for r, d in w['kopf'].get(kopf, {}).items():
        if r in ohne or (rollen and r not in rollen):
            continue
        e += d['e']
        for ziel, quelle in ((x, d['x']), (y, d['y']), (z, d['z'])):
            ziel[0] = min(ziel[0], quelle[0])
            ziel[1] = max(ziel[1], quelle[1])
    return {'x': x, 'y': y, 'z': z, 'e': e}


def mal_fall(name, titel, modell, n_fil, pruefe, erwarte_koepfe=None, erwartet=0, **kw):
    e = slice_fall(name, modell, n_fil, **kw)
    r = {'name': name, 'titel': titel, 'exit': e['exit'], 'meldung': e['meldung'], 'zeilen': [], 'bemalung': e['bemalung']}
    ERG['bemalung'].append(r)
    fehler = []
    if e['exit'] != erwartet:
        PFLICHT.append(f'{name}: Exit {e["exit"]}, erwartet {erwartet} ({e["meldung"][:240]})')
    elif erwartet != 0 and os.path.exists(e['ziel']):
        PFLICHT.append(f'{name}: Exit {e["exit"]}, aber die Zieldatei steht noch da')
    elif erwartet == 0:
        w = e['w']
        benutzt = {k for k in w['kopf'] if umriss(w, k, ohne=())['e'] > 0}
        r['koepfe'] = sorted(benutzt)
        if erwarte_koepfe is not None and benutzt != set(erwarte_koepfe):
            fehler.append(f'es drucken die Köpfe {sorted(benutzt)}, erwartet {sorted(erwarte_koepfe)}')
        if pruefe:
            pruefe(e, r, fehler)
    r['fehler'] = fehler
    for f in fehler:
        PFLICHT.append(f'{name}: {f}')
    print(f'-- {name}: Exit {e["exit"]}, {len(fehler)} Fehler; ' + ' | '.join(r['zeilen'])[:500] + (' ' + e['meldung'][:160] if e['exit'] else ''), flush=True)
    return e


def pruefe_gemalt3(basis_kopf, deck_kopf, seite_kopf, duesen_soll=None):
    """Würfel 15 mm bei (OX, OY): Deckfläche gemalt -> deck_kopf nur in den obersten Schichten; Seite +X gemalt ->
    seite_kopf nur in der Hälfte zur Seite +X; der Grundkörper am basis_kopf ab der ersten Schicht."""
    def p(e, r, fehler):
        w = e['w']
        ub, ud, us = umriss(w, basis_kopf), umriss(w, deck_kopf), umriss(w, seite_kopf)
        r['zeilen'].append(f'Grundkörper T{basis_kopf}: z {ub["z"][0]:g}–{ub["z"][1]:g}; Deckfläche T{deck_kopf}: z {ud["z"][0]:g}–{ud["z"][1]:g}; '
                           f'Seite +X T{seite_kopf}: x {us["x"][0]:.1f}–{us["x"][1]:.1f}, z {us["z"][0]:g}–{us["z"][1]:g}')
        if not (ud['e'] > 0 and ud['z'][0] >= 15.0 - 2.5 and ud['z'][1] >= 14.9):
            fehler.append(f'Deckfläche: Kopf T{deck_kopf} druckt bei z {ud["z"]}, erwartet nur oben (ab 12,5 mm bis 15 mm)')
        if not (us['e'] > 0 and us['x'][0] >= OX + 7.5 - 0.6 and us['x'][1] <= OX + 15.3 and us['z'][0] <= 0.5):
            fehler.append(f'Seite +X: Kopf T{seite_kopf} druckt bei x {us["x"]}, z {us["z"]}; erwartet x {OX + 7.5:g}–{OX + 15:g} ab der ersten Schicht')
        if not (ub['e'] > 0 and ub['z'][0] <= 0.5 and ub['x'][0] <= OX + 0.6):
            fehler.append(f'Grundkörper: Kopf T{basis_kopf} druckt bei x {ub["x"]}, z {ub["z"]}')
        for k, d in (duesen_soll or {}).items():
            b = haeufig(w['kopf'].get(k, {}).get('Outer wall', {}).get('breite', {}))
            r['zeilen'].append(f'T{k} Außenwand {b} mm (Düse {d})')
            if b is None or not 0.9 * d <= b <= 1.35 * d:
                fehler.append(f'Kopf T{k}: Außenwand {b} mm passt nicht zur {d}-mm-Düse')
        bm = e['bemalung']
        if not bm or sorted(x['platz'] for x in bm['farben']) != sorted({deck_kopf, seite_kopf}) or not all(x['druckt'] for x in bm['farben']):
            fehler.append(f'Ausgabe „Bemalung“ nennt nicht die Köpfe der gemalten Farben: {bm}')
    return p


mal_fall('gemalt3', 'Würfel mit zwei gemalten Farben (Deckfläche Filament 2, Seite +X Filament 3), ohne Angabe', 'gemalt3.3mf', 3,
         pruefe_gemalt3(0, 1, 2), [0, 1, 2], prozess_zusatz=dict(TURM, **OHNE_RAND))
mal_fall('gemalt3_koepfe', 'dasselbe mit --koepfe 2,4,1', 'gemalt3.3mf', 3, pruefe_gemalt3(1, 3, 0), [0, 1, 3], koepfe='2,4,1',
         prozess_zusatz=dict(TURM, **OHNE_RAND))
mal_fall('gemalt3_plan', 'dasselbe mit Plan 0,4 + 0,6: Filament 1 → Platz 1 (0,4), 2 → Platz 3 (0,6), 3 → Platz 2 (0,6)', 'gemalt3.3mf', 3,
         pruefe_gemalt3(1, 3, 2, {1: 0.4, 3: 0.6, 2: 0.6}), [1, 2, 3], plan={'duesen': P46, 'filamente': [1, 3, 2]},
         prozess_zusatz=dict(TURM, **OHNE_RAND))
mal_fall('gemalt3_plan_um', 'dasselbe, Grundkörper an der 0,6-Düse: Filament 1 → Platz 2 (0,6), 2 → Platz 0 (0,4), 3 → Platz 1 (0,4)', 'gemalt3.3mf', 3,
         pruefe_gemalt3(2, 0, 1, {2: 0.6, 0: 0.4, 1: 0.4}), [0, 1, 2], plan={'duesen': P46, 'filamente': [2, 0, 1]},
         prozess_zusatz=dict(TURM, **OHNE_RAND))
mal_fall('gemalt3_zu_wenig', 'gemalt mit Filament 3, angegeben sind zwei Filamente (ohne Angabe)', 'gemalt3.3mf', 2, None, erwartet=6, prozess_zusatz=TURM)
mal_fall('gemalt3_zu_wenig_plan', 'gemalt mit Filament 3, angegeben sind zwei Filamente (Plan)', 'gemalt3.3mf', 2, None, erwartet=6,
         plan={'duesen': P46, 'filamente': [0, 2]}, prozess_zusatz=TURM)

STUETZEN_HAND = {'enable_support': '1', 'support_type': 'normal(manual)'}


def pruefe_stuetzen(objekt_kopf, stuetz_kopf, links=True, rechts=False):
    """T-Stück bei (OX, OY): linker Arm x 0–15, rechter Arm x 25–40. Stützen nur dort, wo erwartet, und am Kopf laut Plan."""
    def p(e, r, fehler):
        w = e['w']
        st = umriss(w, stuetz_kopf, rollen=('Support', 'Support interface', 'Support transition'))
        andere = [k for k in w['kopf'] if k != stuetz_kopf and umriss(w, k, rollen=('Support', 'Support interface', 'Support transition'))['e'] > 0]
        teil = umriss(w, objekt_kopf, rollen=('Outer wall',))
        r['zeilen'].append(f'Stützen T{stuetz_kopf}: Menge {st["e"]:.1f} mm, x {st["x"][0]:.1f}–{st["x"][1]:.1f}; Teil (Außenwand) T{objekt_kopf}: {teil["e"]:.1f} mm')
        if andere:
            fehler.append(f'Stützen auch an den Köpfen {andere}')
        if teil['e'] <= 0:
            fehler.append(f'das Teil druckt nicht am Kopf T{objekt_kopf}')
        if not links and not rechts:
            if st['e'] > 0:
                fehler.append('Stützen, obwohl keine gemalt sind')
            return
        if st['e'] <= 0:
            fehler.append('keine Stützen im G-Code')
            return
        # Die Stützen sind unten breiter als der Arm (Rand der ersten Schicht) und laufen seitlich an der Säule vorbei;
        # entscheidend ist die Seite: nichts jenseits der Säulenmitte (x = OX + 20).
        if links and not rechts and not (st['x'][1] < OX + 20 and st['x'][0] < OX + 5):
            fehler.append(f'Stützen bei x {st["x"][0]:.1f}–{st["x"][1]:.1f}, gemalt ist nur der linke Arm ({OX:g}–{OX + 15:g})')
        if rechts and not links and not (st['x'][0] > OX + 20 and st['x'][1] > OX + 35):
            fehler.append(f'Stützen bei x {st["x"][0]:.1f}–{st["x"][1]:.1f}, frei ist nur der rechte Arm ({OX + 25:g}–{OX + 40:g})')
        bm = e['bemalung']
        if not bm or bm['stuetzen']['erzwingen'] + bm['stuetzen']['sperren'] < 1:
            fehler.append(f'Ausgabe „Bemalung“ nennt die gemalten Stützen nicht: {bm}')
    return p


mal_fall('stuetzen_gemalt', 'gemalte Stützen (nur linker Arm), Stützart „nur gemalt“, ohne Angabe', 'gemalt_stuetze.3mf', 1,
         pruefe_stuetzen(0, 0), [0], prozess_zusatz=dict(STUETZEN_HAND, **OHNE_RAND))
mal_fall('stuetzen_ungemalt', 'Gegenprobe: dasselbe T-Stück ohne Bemalung, Stützart „nur gemalt“', 'stuetze_pp4.3mf', 1,
         pruefe_stuetzen(0, 0, links=False), [0], prozess_zusatz=dict(STUETZEN_HAND, **OHNE_RAND))
mal_fall('stuetzen_gemalt_plan', 'gemalte Stützen, Plan 0,4 + 0,6: Teil an Platz 0 (0,4), Rolle Stützen „grob“ → Platz 2 (0,6)', 'gemalt_stuetze.3mf', 2,
         pruefe_stuetzen(0, 2), [0, 2], plan={'duesen': P46, 'filamente': [0, 2], 'rollen': {'stuetzen': 'grob', 'stuetzen_trennschicht': 'grob'}},
         prozess_zusatz=dict(STUETZEN_HAND, **OHNE_RAND, **TURM))
mal_fall('stuetzen_gesperrt', 'gesperrte Stützen (linker Arm gemalt „keine Stützen“), Stützart automatisch, --koepfe 3', 'gemalt_sperre.3mf', 1,
         pruefe_stuetzen(2, 2, links=False, rechts=True), [2], koepfe='3',
         prozess_zusatz=dict({'enable_support': '1', 'support_type': 'normal(auto)'}, **OHNE_RAND))
mal_fall('stuetzen_filament_profil', 'Stützfilament 2 im Prozessprofil (support_filament), --koepfe 3,1: Teil an T2, Stützen an T0', 'gemalt_stuetze.3mf', 2,
         pruefe_stuetzen(2, 0), [0, 2], koepfe='3,1',
         prozess_zusatz=dict(STUETZEN_HAND, support_filament='2', support_interface_filament='2', **OHNE_RAND, **TURM))
mal_fall('stuetzen_filament_objekt', 'Stützfilament 2 am Objekt (support_filament in der 3MF), --koepfe 3,1: Teil an T2, Stützen an T0', 'stuetze_objekt.3mf', 2,
         pruefe_stuetzen(2, 0), [0, 2], koepfe='3,1', prozess_zusatz=dict(STUETZEN_HAND, **OHNE_RAND, **TURM))


def pruefe_naht(kopf, gemalt):
    """Quader 20 mm bei (OX, OY): Streifen x = 20, y 8–12. Anteil der Schichten, deren Außenwand im Streifen beginnt."""
    def p(e, r, fehler):
        w = e['w']
        starts = {}
        for schicht, x, y, k in w['naht']:
            starts.setdefault(schicht, (x, y, k))
        im = sum(1 for x, y, k in starts.values() if x >= OX + 20 - 1.0 and OY + 8 - 1.0 <= y <= OY + 12 + 1.0)
        anteil = im / max(1, len(starts))
        r['zeilen'].append(f'Außenwand beginnt in {im} von {len(starts)} Schichten im gemalten Streifen ({100 * anteil:.0f} %), Kopf T{kopf}')
        r['naht_anteil'] = anteil
        if any(k != kopf for _, _, k in starts.values()):
            fehler.append(f'Außenwand nicht am Kopf T{kopf}')
        if gemalt and anteil < 0.9:
            fehler.append(f'nur {100 * anteil:.0f} % der Schichten beginnen die Außenwand im gemalten Streifen')
        if not gemalt and anteil > 0.2:
            fehler.append(f'Gegenprobe: ohne Bemalung beginnen {100 * anteil:.0f} % der Schichten im Streifen')
        if gemalt and (not e['bemalung'] or e['bemalung']['naht']['erzwingen'] < 1):
            fehler.append(f'Ausgabe „Bemalung“ nennt die gemalte Naht nicht: {e["bemalung"]}')
    return p


mal_fall('naht_gemalt', 'gemalte Naht (Streifen auf der Seite +X), ohne Angabe', 'gemalt_naht.3mf', 1, pruefe_naht(0, True), [0], prozess_zusatz=OHNE_RAND)
mal_fall('naht_ungemalt', 'Gegenprobe: derselbe Quader ohne Bemalung', 'naht_ohne.3mf', 1, pruefe_naht(0, False), [0], prozess_zusatz=OHNE_RAND)
mal_fall('naht_gemalt_plan', 'gemalte Naht, Plan 0,4 + 0,6: Teil an Platz 3 (0,6)', 'gemalt_naht.3mf', 1, pruefe_naht(3, True), [3],
         plan={'duesen': P46, 'filamente': [3]}, prozess_zusatz=OHNE_RAND)


def pruefe_modifier(kopf_a, kopf_b):
    """Teil A x 0–15 (Filament 1), Teil B x 20–35 (Filament 2), Modifier ohne Filament in B: B druckt ganz am Kopf von
    Filament 2, auch im Modifier."""
    def p(e, r, fehler):
        w = e['w']
        ua, ub = umriss(w, kopf_a), umriss(w, kopf_b)
        r['zeilen'].append(f'Teil A T{kopf_a}: x {ua["x"][0]:.1f}–{ua["x"][1]:.1f}; Teil B T{kopf_b}: x {ub["x"][0]:.1f}–{ub["x"][1]:.1f}')
        if not (ua['e'] > 0 and ua['x'][1] <= OX + 15.5):
            fehler.append(f'Kopf T{kopf_a} (Filament 1) druckt bis x {ua["x"][1]:.1f}, Teil A endet bei {OX + 15:g} – er druckt in Teil B hinein')
        if not (ub['e'] > 0 and ub['x'][0] >= OX + 20 - 0.5):
            fehler.append(f'Kopf T{kopf_b} (Filament 2) druckt ab x {ub["x"][0]:.1f}, Teil B beginnt bei {OX + 20:g}')
    return p


mal_fall('modifier', 'Teil A (Filament 1), Teil B (Filament 2), Modifier ohne Filament in B, ohne Angabe', 'modifier.3mf', 2, pruefe_modifier(0, 1), [0, 1],
         prozess_zusatz=dict(TURM, **OHNE_RAND))
mal_fall('modifier_koepfe', 'dasselbe mit --koepfe 3,1 (in pp2 druckte der Modifier-Bereich am Kopf von Filament 1)', 'modifier.3mf', 2,
         pruefe_modifier(2, 0), [0, 2], koepfe='3,1', prozess_zusatz=dict(TURM, **OHNE_RAND))
mal_fall('modifier_plan', 'dasselbe mit Plan 0,4 + 0,6 (Filament 1 → Platz 0, Filament 2 → Platz 2)', 'modifier.3mf', 2, pruefe_modifier(0, 2), [0, 2],
         plan={'duesen': P46, 'filamente': [0, 2]}, prozess_zusatz=dict(TURM, **OHNE_RAND))

# Drucker mit einem Kopf (Elegoo Centauri Carbon): gemalte Farben ohne Filament entfallen mit Hinweis (einfarbiger
# Druck eines gemalten Modells bleibt möglich); eine Pause sitzt in der erwarteten Schicht.
def ein_kopf():
    her, name = 'Elegoo', 'Elegoo Centauri Carbon 0.4 nozzle'
    try:
        m = flach('machine', name, her=her)
    except KeyError:
        PFLICHT.append(f'ein_kopf: Druckerprofil „{name}“ fehlt im Paket')
        return
    prozess = m.get('default_print_profile')
    fil = m.get('default_filament_profile')
    fil = fil[0] if isinstance(fil, list) else fil
    o = A.aus
    pd = os.path.join(PROFILE, her)
    rc, _, log = unser(name, prozess, [fil], f'{o}/ein_kopf_gemalt.gcode', os.path.join(A.modelle, 'gemalt3.3mf'), f'{o}/ein_kopf_gemalt.log', pdir=pd)
    hinweis = 'die Farbe entfällt' in log
    r = {'name': 'ein_kopf_gemalt', 'titel': f'{name}: Würfel mit zwei gemalten Farben, ein Filament', 'exit': rc, 'meldung': '', 'bemalung': None,
         'zeilen': ['Hinweis „die Farbe entfällt“: ' + ('ja' if hinweis else 'nein')], 'fehler': []}
    if rc != 0 or not hinweis or not os.path.isfile(f'{o}/ein_kopf_gemalt.gcode'):
        r['fehler'].append(f'Exit {rc}, Hinweis {hinweis}')
        PFLICHT.append(f'ein_kopf_gemalt: Exit {rc} oder Hinweis fehlt')
    ERG['bemalung'].append(r)
    er = datei('ereignisse_ein_kopf.json', {'gcodes': [{'type': 'PausePrint', 'print_z': 5.0}]})
    rc, _, log = unser(name, prozess, [fil], f'{o}/ein_kopf_pause.gcode', WUERFEL, f'{o}/ein_kopf_pause.log', ['--ereignisse', er], pdir=pd)
    t = gcode_aus(f'{o}/ein_kopf_pause.gcode') if rc == 0 else None
    r = {'name': 'ein_kopf_pause', 'titel': f'{name}: Pause bei 5,0 mm', 'exit': rc, 'meldung': '', 'zeilen': [], 'fehler': [], 'ausgabe': None}
    if t:
        w = auswerten(t)
        soll = naechste_schicht(w['z'], 5.0)
        treffer = [m for m in w['marken'] if m['art'] == 'pause']
        r['schichten'] = len(w['z'])
        if len(treffer) == 1 and treffer[0]['schicht'] == soll and treffer[0]['danach']:
            r['zeilen'].append(f'PausePrint 5.0 mm → Schicht {soll} ({w["z"][soll - 1]:g} mm), Zeile {treffer[0]["zeile"]}, danach `{treffer[0]["danach"]}`')
        else:
            r['fehler'].append(f'Pause nicht genau einmal in Schicht {soll}: {[(m["schicht"], m["danach"]) for m in treffer]}')
    else:
        r['fehler'].append(f'Exit {rc}')
    for f in r['fehler']:
        PFLICHT.append(f'ein_kopf_pause: {f}')
    ERG['ereignisse'].append(r)
    print(f'-- ein_kopf: gemalt Hinweis {hinweis}; Pause {r["zeilen"]} {r["fehler"]}', flush=True)


ein_kopf()

# ---------------------------------------------------------------------------------------------------------------
# 5) Speicher beim großen Modell: wie ausgeliefert (ohne die Zwischenpunkte für die Geschwindigkeitsanzeige) gegen
#    --bewegungen-voll (libslic3r unverändert). Pflicht: G-Code Byte für Byte gleich, gleiche Zeitangaben.
# ---------------------------------------------------------------------------------------------------------------
def ohne_datum(pfad):
    """Inhalt der G-Code-Datei ohne die eine Kopfzeile mit Datum und Uhrzeit („generated by … on …“)."""
    with open(pfad, 'rb') as h:
        zeilen = h.read().split(b'\n')
    raus = [z for z in zeilen if not (z.startswith(b'; generated by') and b' on ' in z)]
    return b'\n'.join(raus), len(zeilen) - len(raus)


def speicher_paar(kurz, titel, modell, fil, extra_fest, mz, pz, varianten):
    o = A.aus
    erste = None
    for vt, extra in varianten:
        ziel = f'{o}/sp_{kurz}.gcode'
        rc, mb, log = unser(mz, pz, fil, ziel, modell, f'{o}/sp_{kurz}.log', ['--speicher'] + extra_fest + extra)
        inhalt, weg = ohne_datum(ziel) if rc == 0 and os.path.isfile(ziel) else (None, 0)
        summe = hashlib.sha256(inhalt).hexdigest() if inhalt is not None else None
        m = re.search(r'Elapsed \(wall clock\) time.*: (?:(\d+):)?(\d+):([\d.]+)', log)
        sek = (int(m.group(1) or 0) * 3600 + int(m.group(2)) * 60 + float(m.group(3))) if m else None
        stufen = {k: int(v) for k, v in re.findall(r'^Speicher (vor dem Slicen|nach dem Slicen|nach Freigabe|nach dem G-Code|am Ende): (\d+) MB', log, re.M)}
        m = re.search(r'^Geschaetzte Druckzeit: (\d+) s', log, re.M)
        zeit = int(m.group(1)) if m else None
        m = re.search(r'^Bewegungen: (.+)$', log, re.M)
        x = {'modell': titel, 'titel': vt, 'exit': rc, 'mb': mb, 'sek': sek, 'stufen': stufen, 'zeit': zeit, 'sha': summe, 'bytes': len(inhalt) if inhalt else 0,
             'datumszeilen': weg, 'bewegungen': m.group(1) if m else ''}
        if erste is None:
            erste = x
        x['gleich'] = summe is not None and summe == erste['sha'] and zeit == erste['zeit']
        ERG['speicher'].append(x)
        if rc != 0 or not x['gleich']:
            PFLICHT.append(f'Speicher {titel} „{vt}“: Exit {rc} oder G-Code/Zeit nicht Byte für Byte gleich dem ersten Lauf')
        print(f'-- Speicher {titel} {vt}: {mb} MB, {sek} s, Zeit {zeit} s, sha {str(summe)[:12]}, {x["bewegungen"]}', flush=True)
        if os.path.exists(ziel):
            os.remove(ziel)


VAR = (('wie ausgeliefert', []), ('wie ausgeliefert, zweiter Lauf', []), ('--bewegungen-voll (libslic3r unverändert, wie pp2)', ['--bewegungen-voll']))
if not A.ohne_speicher and os.path.isfile(os.path.join(A.modelle, 'gross.stl')):
    o = A.aus
    mz = schreibe_flach('machine', M04, f'{o}/sp_maschine.json')
    pz = schreibe_flach('process', P04, f'{o}/sp_prozess.json', {'name': 'printpi Test Stuetzen', 'enable_support': '1', 'support_type': 'tree(auto)'})
    spf = flach('machine', M04).get('default_filament_profile')
    fz = schreibe_flach('filament', spf[0] if isinstance(spf, list) else spf, f'{o}/sp_filament.json')
    speicher_paar('gross', 'großes Modell (1,92 Mio. Dreiecke, Baumstützen)', os.path.join(A.modelle, 'gross.stl'), [fz], [], mz, pz,
                  VAR + (('--threads 2', ['--threads', '2']), ('--threads 1', ['--threads', '1'])))
    speicher_paar('mittel', 'mittleres Modell (120 000 Dreiecke)', os.path.join(A.modelle, 'mittel.stl'), [fz], [], mz, pz, VAR)
    # mit Düsenplan, zwei Köpfen und Ereignissen: die Prüfungen nach dem Slicen lesen die Bewegungsliste
    pe = datei('sp_ereignisse.json', {'mode': 'MultiAsSingle', 'gcodes': [{'type': 'PausePrint', 'print_z': 5.0},
                                                                       {'type': 'ToolChange', 'print_z': 10.0, 'extruder': 2}]})
    pp = datei('sp_plan.json', {'duesen': P46, 'filamente': [3, 2]})
    pz2 = schreibe_flach('process', P04, f'{o}/sp_prozess2.json', TURM)
    speicher_paar('plan', 'Würfel mit Plan 0,4 + 0,6 (Platz 3 → Platz 2), Pause und Filamentwechsel', WUERFEL, [F04, F04], ['--duesen', pp, '--ereignisse', pe], M04, pz2, VAR)

# ---------------------------------------------------------------------------------------------------------------
# Bericht
# ---------------------------------------------------------------------------------------------------------------
B = ['# Probe pp4 der Orca-Variante: Ereignisse, Bemalung, Speicher', '',
     f'Maschine `{M04}`, Prozess `{P04}`, Filament `{F04}`. Ausgewertet am G-Code-Text, unabhängig vom Programm.', '']
B += ['## Ereignisse je Schicht (müssen gelingen)', '', '| Fall | Exit | Schichten | Befund am G-Code | Fehler |', '|---|---|---|---|---|']
for r in ERG['ereignisse']:
    B.append(f'| {r["titel"]} (`{r["name"]}`) | {r["exit"]} | {r.get("schichten", "–")} | {"<br>".join(r["zeilen"]) or r["meldung"][:200]} | '
             f'{"; ".join(r.get("fehler", [])) or "–"} |')
B += ['', '## Ohne Ereignisse unverändert', '', '| Vergleich | Befehl für Befehl gleich |', '|---|---|']
for g in ERG['gleich']:
    B.append(f'| {g["fall"]} | {"ja" if g["gleich"] else "NEIN"} |')
B += ['', '## Fehlerfälle (fester Grund, keine Zieldatei)', '', '| Fall | Exit (erwartet) | Grund | Meldung |', '|---|---|---|---|']
for r in ERG['fehler']:
    B.append(f'| {r["titel"]} (`{r["name"]}`) | {r["exit"]} ({r["erwartet"]}) | {r["grund"] or "–"} | {r["meldung"][:230].replace("|", "/")} |')
B += ['', '## Bemalte Modelle mit Kopfzuordnung', '', '| Fall | Exit | druckende Köpfe | Befund am G-Code | Ausgabe „Bemalung“ | Fehler |', '|---|---|---|---|---|---|']
for r in ERG['bemalung']:
    B.append(f'| {r["titel"]} (`{r["name"]}`) | {r["exit"]} | {r.get("koepfe", "–")} | {"<br>".join(r["zeilen"]) or r["meldung"][:200].replace("|", "/")} | '
             f'{json.dumps(r["bemalung"], ensure_ascii=False) if r["bemalung"] else "–"} | {"; ".join(r.get("fehler", [])) or "–"} |')
if ERG['speicher']:
    B += ['', '## Speicher (Spitze des Prozesses) und Gleichheit des G-Codes', '',
          '| Modell | Lauf | Spitze MB | Rechenzeit s | nach dem Slicen MB | nach Freigabe MB | nach dem G-Code MB | Bewegungsliste | Druckzeit s | G-Code Byte für Byte gleich dem ersten Lauf (ohne Datumszeile) |',
          '|---|---|---|---|---|---|---|---|---|---|']
    for x in ERG['speicher']:
        st = x['stufen']
        B.append(f'| {x["modell"]} | {x["titel"]} | {x["mb"]:.0f} | {x["sek"]} | {st.get("nach dem Slicen", "–")} | {st.get("nach Freigabe", "–")} | '
                 f'{st.get("nach dem G-Code", "–")} | {x["bewegungen"] or "–"} | {x["zeit"]} | {"ja" if x["gleich"] else "NEIN"} ({x["bytes"]} Byte, sha256 {str(x["sha"])[:16]}…) |'
                 if x['mb'] is not None else f'| {x["modell"]} | {x["titel"]} | – | – | – | – | – | – | – | Exit {x["exit"]} |')
B += ['', '## Pflichtfälle', ''] + ([f'- FEHLER: {x}' for x in PFLICHT] or ['- alle in Ordnung'])
open(os.path.join(A.aus, 'pp4.md'), 'w', encoding='utf-8').write('\n'.join(B) + '\n')
json.dump(ERG, open(os.path.join(A.aus, 'pp4.json'), 'w', encoding='utf-8'), indent=1, ensure_ascii=False, default=str)
print('\n'.join(B))
# große Dateien nicht ins Artefakt
for f in glob.glob(os.path.join(A.aus, '*.gcode')):
    if os.path.getsize(f) > 20 * 1024 * 1024:
        os.remove(f)
sys.exit(1 if PFLICHT else 0)
