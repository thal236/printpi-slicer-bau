#!/usr/bin/env python3
"""Probe der Orca-Variante von printpi-slicer. Nur Standardbibliothek.

Aufruf: probe.py --programm <printpi-slicer> --resources <resources> --modelle <ordner> --aus <ordner>
                 [--referenz <orca-slicer aus dem amtlichen AppImage>] [--faelle orca/faelle.json] [--nur kurz,kurz]

Je Drucker aus faelle.json:
  wuerfel       Würfel 20 mm, einfarbig. Dreimal: printpi-slicer mit Profilnamen (prüft das Auflösen der Vererbung),
                printpi-slicer mit flachen Profilen, Referenz (amtliches OrcaSlicer-CLI) mit denselben flachen Profilen.
                Lehnt die Referenz ein Profil wegen eines Wertebereichs ab, beide noch einmal mit dem Grenzwert.
  farben2       zwei Würfel, zwei Filamente, 3MF ohne Platte (unser Programm ordnet an) – nur printpi-slicer.
  farben2p      dasselbe mit Lage aus der Datei und fester Turm-Position – printpi-slicer und Referenz. Weicht es ab,
                Gegenprobe: unser Programm mit den Filamentfarben der Referenz (Spülmengen hängen an den Farben).
Drucker mit mehreren Köpfen (Snapmaker U1) zusätzlich: farben4, farben4p, --koepfe 4,3,2,1, --koepfe 3,1, einfarbig
auf Kopf 3 und Fehlerfälle. Messung (Speicher, Zeit) für die Drucker unter "messen": wuerfel, mittel, gross (Baumstützen).

Vergleich inhaltlich: Schichten, Filament, Druckzeit, Temperaturbefehle, Start- und Endcode, Werkzeugwechsel, dazu
die Zahl abweichender Befehlszeilen (ohne Kommentare). Ergebnis: <aus>/bericht.md und <aus>/ergebnis.json.
Exit 1, wenn ein Pflichtfall nicht das erwartete Ergebnis hat: einfarbiger Würfel je Drucker slict, G-Code mit
Profilnamen = mit flachen Profilen, einfarbig identisch mit der Referenz (wenn sie G-Code liefert), Exitcodes der Fehlerfälle.
"""
import argparse
import base64
import difflib
import glob
import json
import os
import shutil
import re
import struct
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
ap.add_argument('--faelle', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'faelle.json'))
ap.add_argument('--nur', default='')
A = ap.parse_args()
os.makedirs(A.aus, exist_ok=True)
PROFILE = os.path.join(A.resources, 'profiles')
FAELLE = json.load(open(A.faelle, encoding='utf-8'))
NUR = set(x for x in A.nur.split(',') if x)


# ----------------------------------------------------------------------------------------------
# Profile flach machen (Vererbung auflösen), auch über die Orca-Filamentbibliothek
# ----------------------------------------------------------------------------------------------
_index = {}


def index(hersteller, typ):
    key = (hersteller, typ)
    if key not in _index:
        nach_name = {}
        orte = [os.path.join(PROFILE, hersteller, typ)]
        if typ == 'filament':
            orte.insert(0, os.path.join(PROFILE, 'OrcaFilamentLibrary', 'filament'))
        for ort in orte:  # der Hersteller zuletzt: er geht vor der Bibliothek
            for f in glob.glob(os.path.join(ort, '**', '*.json'), recursive=True):
                try:
                    with open(f, encoding='utf-8') as h:
                        d = json.load(h)
                except (OSError, ValueError):
                    continue
                if isinstance(d, dict) and 'name' in d and d.get('type') != 'machine_model':
                    nach_name[d['name']] = d
        _index[key] = nach_name
    return _index[key]


def flach(hersteller, typ, name, tiefe=0):
    idx = index(hersteller, typ)
    if tiefe > 30 or name not in idx:
        raise KeyError(f'Profil nicht gefunden ({hersteller}/{typ}): {name}')
    d = idx[name]
    erg = {}
    if d.get('inherits'):
        erg.update(flach(hersteller, typ, d['inherits'], tiefe + 1))
    inc = d.get('include') or []
    for i in ([inc] if isinstance(inc, str) else inc):
        erg.update(flach(hersteller, typ, i, tiefe + 1))
    erg.update(d)
    if tiefe == 0:
        for k in ('inherits', 'include'):
            erg.pop(k, None)
    return erg


def schreibe_flach(hersteller, typ, name, ziel, zusatz=None):
    cfg = flach(hersteller, typ, name)
    if zusatz:
        cfg.update(zusatz)
    with open(ziel, 'w', encoding='utf-8') as h:
        json.dump(cfg, h, indent=1, ensure_ascii=False)
    return cfg


# ----------------------------------------------------------------------------------------------
# Programme starten
# ----------------------------------------------------------------------------------------------
# GNU time; am Mac heißt es gtime, das eingebaute /usr/bin/time kennt -v nicht.
ZEIT = ([shutil.which('gtime'), '-v'] if shutil.which('gtime') else
        ['/usr/bin/time', '-v'] if sys.platform.startswith('linux') and os.path.isfile('/usr/bin/time') else [])


def starte(befehl, log, grenze=1800):
    """Mit /usr/bin/time -v. Gibt (exit, speicher_mb, sekunden) zurück."""
    with open(log, 'w', encoding='utf-8', errors='replace') as h:
        try:
            p = subprocess.run(ZEIT + befehl, stdout=h, stderr=subprocess.STDOUT, timeout=grenze,
                               env={k: v for k, v in os.environ.items() if k not in ('DISPLAY', 'WAYLAND_DISPLAY')})
            rc = p.returncode
        except subprocess.TimeoutExpired:
            rc = 124
    text = open(log, encoding='utf-8', errors='replace').read()
    m = re.search(r'Maximum resident set size \(kbytes\): (\d+)', text)
    mb = int(m.group(1)) / 1024 if m else None
    m = re.search(r'Elapsed \(wall clock\) time.*: (?:(\d+):)?(\d+):([\d.]+)', text)
    sek = (int(m.group(1) or 0) * 3600 + int(m.group(2)) * 60 + float(m.group(3))) if m else None
    return rc, mb, sek


def unser(profil_dir, maschine, prozess, filamente, ziel, modell, log, extra=()):
    b = [A.programm, '--profile-dir', profil_dir, '--resources', A.resources, '--machine', maschine, '--process', prozess]
    for f in filamente:
        b += ['--filament', f]
    b += list(extra) + ['--out', ziel, modell]
    return starte(b, log)


def referenz(maschine, prozess, filamente, ordner, modell, log):
    os.makedirs(ordner, exist_ok=True)
    # --allow-newer-file: die Test-3MF tragen eine Bambu-Studio-Versionsangabe, die das Orca-CLI sonst mit -24 abweist.
    b = [A.referenz, '--slice', '0', '--allow-newer-file', '--load-settings', f'{maschine};{prozess}', '--load-filaments', ';'.join(filamente),
         '--outputdir', ordner, '--export-3mf', 'aus.gcode.3mf', modell]
    return starte(b, log)


def gcode_aus(pfad):
    """G-Code-Text aus .gcode oder .gcode.3mf (Metadata/plate_1.gcode); None, wenn nicht vorhanden."""
    if not pfad or not os.path.isfile(pfad):
        return None
    if pfad.endswith('.3mf'):
        try:
            with zipfile.ZipFile(pfad) as z:
                for n in z.namelist():
                    if n.endswith('.gcode'):
                        return z.read(n).decode('utf-8', 'replace')
        except zipfile.BadZipFile:
            return None
        return None
    return open(pfad, encoding='utf-8', errors='replace').read()


def log_ende(log, n=12):
    try:
        z = [x for x in open(log, encoding='utf-8', errors='replace').read().splitlines() if x.strip()]
    except OSError:
        return ''
    z = [x for x in z if not re.match(r'^\s+(Command being timed|User time|System time|Percent of CPU|Average|Major|Minor|'
                                      r'Voluntary|Involuntary|Swaps|File system|Socket|Signals|Page size|Exit status|'
                                      r'Maximum resident|Elapsed)', x)]
    return '\n'.join(z[-n:])


# ----------------------------------------------------------------------------------------------
# G-Code auswerten
# ----------------------------------------------------------------------------------------------
TEMP = re.compile(r'^(M104|M109|M140|M190|M141|M191)\b')
WERKZEUG = re.compile(r'^T(\d+)\s*$')


def auswerten(text):
    w = {'schichten': 0, 'zeit': None, 'filament_mm': None, 'filament_g': None, 'temperaturen': [], 'werkzeuge': [],
         'befehle': [], 'start': [], 'ende': [], 'e_summe': 0.0, 'vorschau': [], 'turm': False, 'objekt_werkzeug': {},
         'geheizt': set(), 'einstellungen': {}}
    aktuell = None
    zeilen = text.splitlines()
    erste_schicht = None
    letzte_custom = None
    letzte_schicht = None
    relativ = True
    e_letzt = 0.0
    for nr, zeile in enumerate(zeilen):
        z = zeile.strip()
        if z.startswith(';'):
            if z.startswith(';LAYER_CHANGE') or z.startswith('; CHANGE_LAYER'):
                w['schichten'] += 1
                letzte_schicht = len(w['befehle'])
                if erste_schicht is None:
                    erste_schicht = len(w['befehle'])
            elif z.startswith(';TYPE:Custom') or z.startswith('; FEATURE: Custom'):
                letzte_custom = len(w['befehle'])
            elif z.startswith(';TYPE:Prime tower') or z.startswith('; FEATURE: Prime tower'):
                w['turm'] = True
            m = re.match(r'; printing object (.+?) id:\d+', z)
            if m and erste_schicht is not None:
                w['objekt_werkzeug'].setdefault(m.group(1), set()).add(aktuell)
            m = re.match(r';\s*(?:model printing time|estimated printing time \(normal mode\))\s*[:=]\s*(.+?)(?:;|$)', z)
            if m and w['zeit'] is None:
                w['zeit'] = dauer(m.group(1))
            m = re.match(r';\s*(?:total )?filament used \[mm\]\s*=\s*(.+)', z)
            if m:
                w['filament_mm'] = summe(m.group(1))
            m = re.match(r';\s*(?:total )?filament used \[g\]\s*=\s*(.+)', z)
            if m:
                w['filament_g'] = summe(m.group(1))
            m = re.match(r'; ([a-z][a-z0-9_]+) = (.*)$', z)
            if m:
                w['einstellungen'][m.group(1)] = m.group(2)
            m = re.match(r';\s*(thumbnail(?:_\w+)?) begin (\d+)x(\d+) (\d+)', z)
            if m:
                w['vorschau'].append((m.group(1), int(m.group(2)), int(m.group(3)), nr))
            continue
        b = z.split(';', 1)[0].strip()
        if not b:
            continue
        w['befehle'].append(b)
        if TEMP.match(b):
            w['temperaturen'].append(b)
            m = re.match(r'M10[49]\b(?=.*\bS([\d.]+))(?=.*\bT(\d+))', b)
            if m and float(m.group(1)) > 0:
                w['geheizt'].add(int(m.group(2)))
        m = WERKZEUG.match(b)
        if m:
            w['werkzeuge'].append(int(m.group(1)))
            aktuell = int(m.group(1))
        m = re.match(r'EXCLUDE_OBJECT_START NAME=(\S+?)(?:_id_\d+_copy_\d+)?$', b)
        if m and erste_schicht is not None:
            w['objekt_werkzeug'].setdefault(m.group(1), set()).add(aktuell)
        teile = b.split()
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
        elif c in ('G1', 'G2', 'G3'):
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
                        w['e_summe'] += d
    w['start'] = w['befehle'][:erste_schicht] if erste_schicht is not None else []
    if letzte_custom is not None and letzte_schicht is not None and letzte_custom > letzte_schicht:
        w['ende'] = w['befehle'][letzte_custom:]
    w['zeilen'] = zeilen
    return w


def dauer(t):
    sek = 0.0
    for zahl, einheit in re.findall(r'([\d.]+)\s*([dhms])', t):
        sek += float(zahl) * {'d': 86400, 'h': 3600, 'm': 60, 's': 1}[einheit]
    return sek


def summe(t):
    try:
        return sum(float(x) for x in t.split(',') if x.strip())
    except ValueError:
        return None


def startbefehl(u):
    for b in u['start']:
        if re.match(r'(PRINT_START|START_PRINT|M1002|M190|M140)', b):
            return b[:170]
    return u['start'][0][:170] if u['start'] else ''


def objekt_text(w):
    def t(x):
        return '?' if x is None else f'T{x}'
    return ', '.join(f'{o}:{"+".join(t(x) for x in sorted(v, key=lambda y: -1 if y is None else y))}'
                     for o, v in sorted(w['objekt_werkzeug'].items())) or '–'


def wert_gleich(a, b):
    """Einstellungswerte gleich? Das amtliche CLI schreibt Filamentwerte teils nur einmal ("10"), wo printpi-slicer je
    Filament einen Wert schreibt ("10,10"); bei lauter gleichen Einträgen ist das dasselbe."""
    if a == b:
        return True
    if a is None or b is None:
        return False
    a, b = a.replace('"', ''), b.replace('"', '')
    for x, y in ((a, b), (b, a)):
        for trenner in (',', ';'):
            teile = x.split(trenner)
            if len(teile) > 1 and all(t == teile[0] for t in teile) and teile[0] == y:
                return True
    return a == b


def werkzeug_text(liste):
    if not liste:
        return 'keine'
    zahl = {}
    for t in liste:
        zahl[t] = zahl.get(t, 0) + 1
    return ', '.join(f'T{t}×{n}' for t, n in sorted(zahl.items()))


def nah(a, b, anteil):
    if a is None or b is None:
        return a is None and b is None
    return abs(a - b) <= anteil * max(abs(a), abs(b), 1e-9)


def vergleiche(u, r):
    """u = unser, r = Referenz (beide auswerten()). Gibt (zeile-dict, urteil) zurück."""
    d = sum(1 for x in difflib.unified_diff(r['befehle'], u['befehle'], lineterm='', n=0)
            if x[:1] in '+-' and not x.startswith(('+++', '---'))) if u['befehle'] != r['befehle'] else 0
    z = {
        'schichten': (u['schichten'], r['schichten'], u['schichten'] == r['schichten']),
        'filament_mm': (u['filament_mm'], r['filament_mm'], nah(u['filament_mm'], r['filament_mm'], 0.005)),
        'zeit': (u['zeit'], r['zeit'], nah(u['zeit'], r['zeit'], 0.01)),
        'temperaturen': (len(u['temperaturen']), len(r['temperaturen']), u['temperaturen'] == r['temperaturen']),
        'start': (len(u['start']), len(r['start']), u['start'] == r['start']),
        'ende': (len(u['ende']), len(r['ende']), u['ende'] == r['ende']),
        'werkzeuge': (werkzeug_text(u['werkzeuge']), werkzeug_text(r['werkzeuge']), u['werkzeuge'] == r['werkzeuge']),
        'turm': ('ja' if u['turm'] else 'nein', 'ja' if r['turm'] else 'nein', u['turm'] == r['turm']),
        'abweichende_zeilen': d,
    }
    if d == 0:
        urteil = 'identisch'
    elif all(v[2] for k, v in z.items() if k != 'abweichende_zeilen'):
        urteil = 'gleichwertig'
    else:
        urteil = 'abweichend'
    return z, urteil


def png_kopf(daten):
    if daten[:8] != b'\x89PNG\r\n\x1a\n' or len(daten) < 33:
        return None
    return struct.unpack('>II', daten[16:24])


def pruefe_vorschau_gcode(w, ordner, name):
    """Vorschaubilder im G-Code: Liste von Texten 'thumbnail 300x300 ok (N Byte)'."""
    aus = []
    for tag, b, h, nr in w['vorschau']:
        daten = ''
        for z in w['zeilen'][nr + 1:]:
            z = z.strip()
            if z.startswith(f'; {tag} end'):
                break
            daten += z.lstrip('; ').strip()
        try:
            roh = base64.b64decode(daten)
        except ValueError:
            aus.append(f'{tag} {b}x{h} nicht lesbar')
            continue
        kopf = png_kopf(roh)
        if kopf:
            ok = kopf == (b, h) and len(roh) > 150
            open(os.path.join(ordner, f'{name}_{b}x{h}.png'), 'wb').write(roh)
            aus.append(f'{b}x{h} PNG {"ok" if ok else "FALSCH"} ({len(roh)} Byte)')
        else:
            aus.append(f'{tag} {b}x{h} ({len(roh)} Byte, kein PNG)')
    return aus


def pruefe_vorschau_3mf(pfad, ordner, name):
    try:
        with zipfile.ZipFile(pfad) as z:
            namen = z.namelist()
            if 'Metadata/plate_1.png' not in namen:
                return 'kein plate_1.png'
            roh = z.read('Metadata/plate_1.png')
            open(os.path.join(ordner, f'{name}_plate_1.png'), 'wb').write(roh)
            kopf = png_kopf(roh)
            mehr = [n for n in ('Metadata/plate_1_small.png', 'Metadata/plate_no_light_1.png', 'Metadata/top_1.png',
                                'Metadata/pick_1.png') if n in namen]
            return f'plate_1.png {kopf[0]}x{kopf[1]} ({len(roh)} Byte), dazu {len(mehr)} von 4 weiteren' if kopf else 'plate_1.png kein PNG'
    except (zipfile.BadZipFile, OSError) as e:
        return f'3MF nicht lesbar ({e})'


def zahl(x, stellen=1):
    return '–' if x is None else (f'{x:.{stellen}f}' if isinstance(x, float) else str(x))


# ----------------------------------------------------------------------------------------------
# Läufe
# ----------------------------------------------------------------------------------------------
ERG = {'drucker': [], 'vergleich': [], 'mehrfarbig': [], 'fehler': [], 'messung': [], 'referenz_log': {}}
PFLICHT_FEHLER = []
ref_da = bool(A.referenz) and os.path.isfile(A.referenz)


REF_EINST = {}


def vergleichszeile(titel, u, r_text, rc_u, rc_r, log_r):
    zeile = {'fall': titel, 'exit_unser': rc_u, 'exit_ref': rc_r}
    if u is None:
        zeile['urteil'] = 'unser Programm ohne G-Code'
        return zeile
    if r_text is None:
        zeile['urteil'] = 'Referenz ohne G-Code' if ref_da else 'keine Referenz'
        zeile['unser'] = {'schichten': u['schichten'], 'filament_mm': u['filament_mm'], 'zeit': u['zeit'],
                          'werkzeuge': werkzeug_text(u['werkzeuge'])}
        if ref_da:
            ERG['referenz_log'][titel] = log_ende(log_r, 25)
        return zeile
    r = auswerten(r_text)
    z, urteil = vergleiche(u, r)
    zeile.update(z)
    REF_EINST[titel] = r['einstellungen']
    zeile['urteil'] = urteil
    if urteil != 'identisch':
        # Einstellungen, die die Programme in den G-Code schreiben (Kommentarzeilen „; schlüssel = wert“) und die sich unterscheiden
        eu, er = u['einstellungen'], r['einstellungen']
        zeile['einstellungen'] = [f'{k}: printpi `{eu.get(k, "(fehlt)")[:90]}` / Referenz `{er.get(k, "(fehlt)")[:90]}`'
                                  for k in sorted(set(eu) | set(er)) if not wert_gleich(eu.get(k), er.get(k))][:45]
        zeile['einstellungen_anzahl'] = (len(eu), len(er))
        ohne = lambda liste: [x for x in liste if not x.startswith('M73')]  # Fortschrittsanzeige folgt nur aus der Zeit
        zeile['diff'] = [x for x in difflib.unified_diff(ohne(r['befehle']), ohne(u['befehle']), 'referenz', 'printpi', lineterm='', n=0)][:40]
    return zeile


for dr in FAELLE['drucker']:
    kurz, her, ma = dr['kurz'], dr['hersteller'], dr['maschine']
    if NUR and kurz not in NUR:
        continue
    o = os.path.join(A.aus, kurz)
    os.makedirs(o, exist_ok=True)
    info = {'kurz': kurz, 'hersteller': her, 'maschine': ma}
    ERG['drucker'].append(info)
    pdir = os.path.join(PROFILE, her)
    try:
        mcfg = schreibe_flach(her, 'machine', ma, f'{o}/maschine.json')
        prozess = dr.get('prozess') or mcfg.get('default_print_profile')
        fil = dr.get('filament') or mcfg.get('default_filament_profile')
        if isinstance(fil, list):
            fil = fil[0] if fil else None
        if not prozess or not fil:
            raise KeyError(f'Druckerprofil ohne default_print_profile/default_filament_profile: {ma}')
        info.update({'prozess': prozess, 'filament': fil, 'flavor': mcfg.get('gcode_flavor'),
                     'duesen': len(mcfg.get('nozzle_diameter') or [1]), 'thumbnails': mcfg.get('thumbnails')})
        schreibe_flach(her, 'process', prozess, f'{o}/prozess.json')
        schreibe_flach(her, 'filament', fil, f'{o}/filament.json')
    except KeyError as e:
        info['fehler'] = str(e)
        PFLICHT_FEHLER.append(f'{kurz}: {e}')
        continue
    print(f'== {kurz}: {ma} | {prozess} | {fil}', flush=True)
    wuerfel = os.path.join(A.modelle, 'wuerfel.stl')

    # 1) Würfel mit Profilnamen (.gcode) und mit flachen Profilen (.gcode.3mf)
    rc_n, mb_n, s_n = unser(pdir, ma, prozess, [fil], f'{o}/wuerfel_namen.gcode', wuerfel, f'{o}/wuerfel_namen.log')
    rc_f, mb_f, s_f = unser(pdir, f'{o}/maschine.json', f'{o}/prozess.json', [f'{o}/filament.json'],
                            f'{o}/wuerfel_flach.gcode.3mf', wuerfel, f'{o}/wuerfel_flach.log')
    tn, tf = gcode_aus(f'{o}/wuerfel_namen.gcode'), gcode_aus(f'{o}/wuerfel_flach.gcode.3mf')
    un = auswerten(tn) if tn else None
    uf = auswerten(tf) if tf else None
    info.update({'exit_namen': rc_n, 'exit_flach': rc_f, 'speicher_mb': mb_n, 'sekunden': s_n})
    if un:
        info.update({'schichten': un['schichten'], 'zeit': un['zeit'], 'filament_mm': un['filament_mm'],
                     'filament_g': un['filament_g'], 'vorschau_gcode': pruefe_vorschau_gcode(un, o, 'wuerfel'),
                     'namen_gleich_flach': bool(uf) and un['befehle'] == uf['befehle']})
        if un['schichten'] < 50 or not un['e_summe'] > 100:
            PFLICHT_FEHLER.append(f'{kurz}: Würfel unplausibel (Schichten {un["schichten"]}, E {un["e_summe"]:.0f} mm)')
        if not info['namen_gleich_flach']:
            PFLICHT_FEHLER.append(f'{kurz}: G-Code mit Profilnamen ≠ G-Code mit flachen Profilen')
    else:
        info['log'] = log_ende(f'{o}/wuerfel_namen.log')
        PFLICHT_FEHLER.append(f'{kurz}: Würfel einfarbig Exit {rc_n}')
    if rc_f == 0:
        info['vorschau_3mf'] = pruefe_vorschau_3mf(f'{o}/wuerfel_flach.gcode.3mf', o, 'wuerfel')

    # 2) Referenz mit denselben flachen Profilen
    rc_r, r_text = None, None
    if ref_da:
        rc_r, _, _ = referenz(f'{o}/maschine.json', f'{o}/prozess.json', [f'{o}/filament.json'], f'{o}/ref_wuerfel', wuerfel,
                              f'{o}/ref_wuerfel.log')
        r_text = gcode_aus(f'{o}/ref_wuerfel/aus.gcode.3mf') or gcode_aus(f'{o}/ref_wuerfel/plate_1.gcode')
        if r_text:
            open(f'{o}/ref_wuerfel.gcode', 'w', encoding='utf-8').write(r_text)
    ERG['vergleich'].append(vergleichszeile(f'{kurz} Würfel', uf, r_text, rc_f, rc_r, f'{o}/ref_wuerfel.log'))
    if r_text is not None and ERG['vergleich'][-1].get('urteil') != 'identisch':
        # Seit Lauf 51842360538 ist der einfarbige Würfel bei jedem Drucker Befehl für Befehl gleich der Referenz.
        PFLICHT_FEHLER.append(f'{kurz}: einfarbiger Würfel nicht mehr identisch mit der Referenz ({ERG["vergleich"][-1].get("urteil")})')
    if ref_da and r_text is None:
        # Das amtliche CLI prüft Wertebereiche und lehnt manche mitgelieferten Profile ab ("… not in range [a, b]").
        # Dann beide Programme noch einmal mit dem nächsten erlaubten Wert, damit es überhaupt einen Vergleich gibt.
        rlog = open(f'{o}/ref_wuerfel.log', encoding='utf-8', errors='replace').read()
        grenzen = re.findall(r'^(\w+): (-?[\d.]+) not in range \[(-?[\d.]+), (-?[\d.]+)\]', rlog, re.M)
        if grenzen:
            geaendert = []
            for typ in ('maschine', 'prozess', 'filament'):
                cfg = json.load(open(f'{o}/{typ}.json', encoding='utf-8'))
                for key, wert, lo, hi in grenzen:
                    if key in cfg:
                        neu = hi if float(wert) > float(hi) else lo
                        cfg[key] = [neu] * len(cfg[key]) if isinstance(cfg[key], list) else neu
                        geaendert.append(f'{key} {wert}→{neu}')
                json.dump(cfg, open(f'{o}/{typ}_grenze.json', 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
            rc_g, _, _ = unser(pdir, f'{o}/maschine_grenze.json', f'{o}/prozess_grenze.json', [f'{o}/filament_grenze.json'],
                               f'{o}/wuerfel_grenze.gcode', wuerfel, f'{o}/wuerfel_grenze.log')
            rc_r2, _, _ = referenz(f'{o}/maschine_grenze.json', f'{o}/prozess_grenze.json', [f'{o}/filament_grenze.json'],
                                   f'{o}/ref_grenze', wuerfel, f'{o}/ref_grenze.log')
            tg = gcode_aus(f'{o}/wuerfel_grenze.gcode')
            rt = gcode_aus(f'{o}/ref_grenze/aus.gcode.3mf') or gcode_aus(f'{o}/ref_grenze/plate_1.gcode')
            ERG['vergleich'].append(vergleichszeile(f'{kurz} Würfel, angepasst ({", ".join(sorted(set(geaendert)))})',
                                                    auswerten(tg) if tg else None, rt, rc_g, rc_r2, f'{o}/ref_grenze.log'))

    # 3) Mehrfarbig: 2 Filamente (alle Drucker), 4 Filamente und Kopfzuordnung (Drucker mit mehreren Köpfen)
    # farbenN: 3MF ohne Platte (unser Programm ordnet an, Turm an Orcas Vorgabe-Stelle) – nur unser Programm.
    # farbenNp: 3MF mit Platte (Lage aus der Datei) und fester Turm-Position für beide Programme – Vergleich mit der Referenz.
    schreibe_flach(her, 'process', prozess, f'{o}/prozess_turm.json', {'wipe_tower_x': ['170'], 'wipe_tower_y': ['150']})
    versuche = [('farben2', 2, [], 'farben2.3mf', False), ('farben2p', 2, [], 'farben2p.3mf', True)]
    if dr.get('koepfe', 1) >= 4:
        versuche += [('farben4', 4, [], 'farben4.3mf', False), ('farben4p', 4, [], 'farben4p.3mf', True),
                     ('farben4_koepfe4321', 4, ['--koepfe', '4,3,2,1'], 'farben4.3mf', False),
                     ('farben2_koepfe31', 2, ['--koepfe', '3,1'], 'farben2.3mf', False),
                     ('wuerfel_kopf3', 1, ['--koepfe', '3'], 'wuerfel.stl', False)]
    for name, n, extra, mdatei, mit_ref in versuche:
        modell = os.path.join(A.modelle, mdatei)
        fl = [f'{o}/filament.json'] * n
        if mit_ref:
            # Das amtliche CLI schaltet den Turm ab, wenn alle geladenen Filamentprofile denselben Namen tragen
            # (OrcaSlicer.cpp 2556: "map all the filaments to the same one"). Darum je Filament eine Kopie mit eigenem Namen.
            fl = [f'{o}/filament.json']
            basis_f = json.load(open(f'{o}/filament.json', encoding='utf-8'))
            for k in range(2, n + 1):
                kopie = dict(basis_f)
                kopie['name'] = f'{basis_f.get("name")} ({k})'
                json.dump(kopie, open(f'{o}/filament_{k}.json', 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
                fl.append(f'{o}/filament_{k}.json')
        pz = f'{o}/prozess_turm.json' if mit_ref else f'{o}/prozess.json'
        rc, mb, sek = unser(pdir, f'{o}/maschine.json', pz, fl, f'{o}/{name}.gcode.3mf', modell, f'{o}/{name}.log', extra)
        t = gcode_aus(f'{o}/{name}.gcode.3mf')
        u = auswerten(t) if t else None
        if t:
            open(f'{o}/{name}.gcode', 'w', encoding='utf-8').write(t)
        e = {'fall': f'{kurz} {name}', 'exit': rc, 'option': ' '.join(extra), 'filamente': n}
        logtext = open(f'{o}/{name}.log', encoding='utf-8', errors='replace').read()
        m = re.search(r'Köpfe \(Filament->Kopf\): (.+)', logtext)
        e['koepfe'] = m.group(1) if m else ''
        if u:
            e.update({'schichten': u['schichten'], 'werkzeuge': werkzeug_text(u['werkzeuge']), 'zeit': u['zeit'],
                      'objekte': objekt_text(u), 'geheizt': ', '.join(f'T{x}' for x in sorted(u['geheizt'])) or '–',
                      'hinweise': re.findall(r'^Hinweis: (.+)$', logtext, re.M) + re.findall(r'^(Spülmengen aus den Farben.+)$', logtext, re.M),
                      'filament_mm': u['filament_mm'], 'erstes_werkzeug': u['werkzeuge'][0] if u['werkzeuge'] else None,
                      'turm': bool(re.search(r'^Turm: ', logtext, re.M))})
        else:
            e['log'] = log_ende(f'{o}/{name}.log', 6)
        if ref_da and mit_ref:
            # Gleiche Lage für beide: das amtliche CLI übernimmt die Lage aus der 3MF ohne Platte unverändert, verschiebt
            # aber eine 3MF mit Platte um den halben Unterschied der Bettgröße (Läufe 51842360538 und 51844692513).
            # printpi-slicer ordnet eine 3MF ohne Platte neu an und übernimmt die Lage nur mit Platte. Darum bekommt die
            # Referenz dieselbe Geometrie ohne Plattenblock.
            rc_r, _, _ = referenz(f'{o}/maschine.json', pz, fl, f'{o}/ref_{name}', modell.replace('p.3mf', '.3mf'), f'{o}/ref_{name}.log')
            e['ref_exit'] = rc_r
            rt = gcode_aus(f'{o}/ref_{name}/aus.gcode.3mf') or gcode_aus(f'{o}/ref_{name}/plate_1.gcode')
            if rt:
                open(f'{o}/ref_{name}.gcode', 'w', encoding='utf-8').write(rt)
            ERG['vergleich'].append(vergleichszeile(f'{kurz} {name}', u, rt, rc, rc_r, f'{o}/ref_{name}.log'))
            re_einst = REF_EINST.get(f'{kurz} {name}', {})
            if ERG['vergleich'][-1].get('urteil') not in ('identisch', None) and u and rt and re_einst.get('filament_colour'):
                # Gegenprobe: das amtliche CLI rechnet die Spülmengen aus den Filamentfarben und nimmt ohne Angabe eigene
                # Vorgabefarben. Unser Programm bekommt dieselben Farben (Projektwert filament_colour in der Prozessdatei)
                # und rechnet selbst – bleibt dann noch ein Unterschied?
                zus = {'wipe_tower_x': ['170'], 'wipe_tower_y': ['150'], 'filament_colour': re_einst['filament_colour'].split(';')}
                schreibe_flach(her, 'process', prozess, f'{o}/prozess_farben.json', zus)
                rc_s, _, _ = unser(pdir, f'{o}/maschine.json', f'{o}/prozess_farben.json', fl, f'{o}/{name}_farben.gcode', modell,
                                   f'{o}/{name}_farben.log', extra)
                ts = gcode_aus(f'{o}/{name}_farben.gcode')
                ERG['vergleich'].append(vergleichszeile(f'{kurz} {name}, mit den Farben der Referenz ({re_einst["filament_colour"]})',
                                                        auswerten(ts) if ts else None, rt, rc_s, rc_r, f'{o}/ref_{name}.log'))
                if not ts:
                    e.setdefault('hinweise', []).append('Gegenprobe mit den Farben der Referenz: ' + log_ende(f'{o}/{name}_farben.log', 2))
        ERG['mehrfarbig'].append(e)

    # 4) Fehlerfälle (nur am ersten Drucker mit mehreren Köpfen und am ersten mit einem Kopf)
    def fehlerfall(titel, erwartet, *args):
        rc, _, _ = starte([A.programm] + list(args), f'{o}/fehler.log', 300)
        meld = [x for x in open(f'{o}/fehler.log', encoding='utf-8', errors='replace').read().splitlines() if x.startswith('FEHLER')]
        ERG['fehler'].append({'fall': f'{kurz} {titel}', 'exit': rc, 'erwartet': erwartet, 'meldung': meld[-1] if meld else log_ende(f'{o}/fehler.log', 1)})
        if rc != erwartet:
            PFLICHT_FEHLER.append(f'{kurz} {titel}: Exit {rc}, erwartet {erwartet}')

    basis = ['--profile-dir', pdir, '--resources', A.resources]
    mpf = ['--machine', ma, '--process', prozess]
    if dr.get('koepfe', 1) >= 4:
        f4 = sum((['--filament', fil] for _ in range(4)), [])
        f5 = sum((['--filament', fil] for _ in range(5)), [])
        fehlerfall('--koepfe 5,1,1,1 (Kopf 5 gibt es nicht)', 2, *basis, *mpf, *f4, '--koepfe', '5,1,1,1', '--out', f'{o}/x.gcode',
                   os.path.join(A.modelle, 'farben4.3mf'))
        fehlerfall('--koepfe 1,1 (Kopf doppelt)', 2, *basis, *mpf, '--filament', fil, '--filament', fil, '--koepfe', '1,1', '--out',
                   f'{o}/x.gcode', os.path.join(A.modelle, 'farben2.3mf'))
        fehlerfall('--koepfe mit 3 Angaben für 4 Filamente', 2, *basis, *mpf, *f4, '--koepfe', '1,2,3', '--out', f'{o}/x.gcode',
                   os.path.join(A.modelle, 'farben4.3mf'))
        fehlerfall('5 Filamente ohne --koepfe', 6, *basis, *mpf, *f5, '--out', f'{o}/x.gcode', os.path.join(A.modelle, 'farben5.3mf'))
    elif not any(' Profil fehlt' in f['fall'] for f in ERG['fehler']):
        fehlerfall('--koepfe am Drucker mit einem Kopf', 2, *basis, *mpf, '--filament', fil, '--koepfe', '1', '--out', f'{o}/x.gcode', wuerfel)
        fehlerfall('Profil fehlt', 3, *basis, '--machine', 'gibt es nicht', '--process', prozess, '--filament', fil, '--out',
                   f'{o}/x.gcode', wuerfel)
        fehlerfall('Modell fehlt', 2, *basis, *mpf, '--filament', fil, '--out', f'{o}/x.gcode', f'{o}/fehlt.stl')
        open(f'{o}/kaputt.stl', 'w').write('kein Modell')
        fehlerfall('Modell kaputt', 4, *basis, *mpf, '--filament', fil, '--out', f'{o}/x.gcode', f'{o}/kaputt.stl')
        fehlerfall('falsche Endung bei --out', 2, *basis, *mpf, '--filament', fil, '--out', f'{o}/x.txt', wuerfel)
        fehlerfall('--duesen mit fehlender Plandatei', 2, *basis, *mpf, '--filament', fil, '--duesen', 'x.json', '--out', f'{o}/x.gcode', wuerfel)

    # 5) Messung: mittleres und großes Modell
    if kurz in FAELLE.get('messen', []):
        schreibe_flach(her, 'process', prozess, f'{o}/prozess_stuetzen.json',
                       {'name': 'printpi Test Stuetzen', 'enable_support': '1', 'support_type': 'tree(auto)'})
        for name, modell, proz in (('wuerfel', 'wuerfel.stl', 'prozess.json'), ('mittel', 'mittel.stl', 'prozess.json'),
                                   ('gross', 'gross.stl', 'prozess_stuetzen.json')):
            rc, mb, sek = unser(pdir, f'{o}/maschine.json', f'{o}/{proz}', [f'{o}/filament.json'], f'{o}/mess_{name}.gcode.3mf',
                                os.path.join(A.modelle, modell), f'{o}/mess_{name}.log')
            t = gcode_aus(f'{o}/mess_{name}.gcode.3mf')
            u = auswerten(t) if t else None
            m = {'fall': f'{kurz} {name}', 'exit': rc, 'speicher_mb': mb, 'sekunden': sek,
                 'gcode_mb': len(t) / 1e6 if t else None, 'schichten': u['schichten'] if u else None,
                 'datei_mb': os.path.getsize(f'{o}/mess_{name}.gcode.3mf') / 1e6 if rc == 0 else None}
            if ref_da and name != 'wuerfel':
                rc_r, mb_r, sek_r = referenz(f'{o}/maschine.json', f'{o}/{proz}', [f'{o}/filament.json'], f'{o}/ref_mess_{name}',
                                             os.path.join(A.modelle, modell), f'{o}/ref_mess_{name}.log')
                rt = gcode_aus(f'{o}/ref_mess_{name}/aus.gcode.3mf') or gcode_aus(f'{o}/ref_mess_{name}/plate_1.gcode')
                m.update({'ref_exit': rc_r, 'ref_speicher_mb': mb_r, 'ref_sekunden': sek_r})
                ERG['vergleich'].append(vergleichszeile(f'{kurz} {name}', u, rt, rc, rc_r, f'{o}/ref_mess_{name}.log'))
                for f in glob.glob(f'{o}/ref_mess_{name}/*'):
                    os.remove(f)
            ERG['messung'].append(m)
            if rc == 0 and name == 'gross':
                os.remove(f'{o}/mess_{name}.gcode.3mf')  # groß, nicht ins Artefakt

# ----------------------------------------------------------------------------------------------
# Bericht
# ----------------------------------------------------------------------------------------------
B = ['# Orca-Variante: Probe-Slices', '']
B += [f'Programm: `{A.programm}`  ', f'Referenz: {"amtliches OrcaSlicer-CLI (`" + A.referenz + "`)" if ref_da else "keine"}', '']

B += ['## Einfarbig je Drucker (Würfel 20 mm, Vorgabe-Prozess und -Filament des Druckerprofils)', '',
      '| Drucker | Prozess | Filament | G-Code | Exit | Schichten | Druckzeit s | Filament mm | Speicher MB | Rechenzeit s | Profilnamen = flach | Vorschau im G-Code | Vorschau in .gcode.3mf |',
      '|---|---|---|---|---|---|---|---|---|---|---|---|---|']
for i in ERG['drucker']:
    if 'fehler' in i:
        B.append(f'| {i["maschine"]} | – | – | – | – | – | – | – | – | – | – | {i["fehler"]} | – |')
        continue
    B.append(f'| {i["maschine"]} | {i["prozess"]} | {i["filament"]} | {i.get("flavor")} | {i.get("exit_namen")} | {zahl(i.get("schichten"))} | '
             f'{zahl(i.get("zeit"), 0)} | {zahl(i.get("filament_mm"))} | {zahl(i.get("speicher_mb"), 0)} | {zahl(i.get("sekunden"))} | '
             f'{"ja" if i.get("namen_gleich_flach") else "NEIN"} | {"; ".join(i.get("vorschau_gcode") or []) or "keine"} | {i.get("vorschau_3mf", "–")} |')
B.append('')
for i in ERG['drucker']:
    if i.get('log'):
        B += [f'Protokoll {i["kurz"]}:', '```', i['log'], '```', '']

B += ['## Vergleich mit der Referenz (gleiche flache Profile, gleiches Modell)', '',
      'Angaben „printpi / Referenz“. Urteil: identisch = alle Befehlszeilen gleich; gleichwertig = Schichten, Filament (±0,5 %), '
      'Zeit (±1 %), Temperaturen, Start-/Endcode und Werkzeugwechsel gleich, aber einzelne Befehlszeilen verschieden; sonst abweichend.', '',
      '| Fall | Exit | Schichten | Filament mm | Druckzeit s | Temperaturbefehle | Startcode (Zeilen) | Endcode (Zeilen) | Werkzeugwechsel | Turm | abweichende Befehlszeilen | Urteil |',
      '|---|---|---|---|---|---|---|---|---|---|---|---|']


def paar(v, stellen=None):
    a, b, gleich = v
    f = (lambda x: zahl(x, stellen)) if stellen is not None else (lambda x: '–' if x is None else str(x))
    return (f(a) if gleich and a == b else f'{f(a)} / {f(b)}') + ('' if gleich else ' ≠')


for z in ERG['vergleich']:
    if 'schichten' not in z:
        B.append(f'| {z["fall"]} | {z["exit_unser"]} / {z["exit_ref"]} | – | – | – | – | – | – | – | – | – | {z["urteil"]} |')
        continue
    B.append(f'| {z["fall"]} | {z["exit_unser"]} / {z["exit_ref"]} | {paar(z["schichten"])} | {paar(z["filament_mm"], 2)} | {paar(z["zeit"], 0)} | '
             f'{paar(z["temperaturen"])} | {paar(z["start"])} | {paar(z["ende"])} | {paar(z["werkzeuge"])} | {paar(z["turm"])} | '
             f'{z["abweichende_zeilen"]} | {z["urteil"]} |')
B.append('')
for z in ERG['vergleich']:
    if z.get('diff'):
        B += [f'<details><summary>Anfang des Unterschieds: {z["fall"]}</summary>', '']
        if 'einstellungen' in z:
            B += [f'Einstellungen im G-Code (printpi {z["einstellungen_anzahl"][0]}, Referenz {z["einstellungen_anzahl"][1]} Zeilen), verschieden:', '']
            B += [f'- {x}' for x in z['einstellungen']] or ['- keine']
            B.append('')
        B += ['```diff'] + z['diff'] + ['```', '', '</details>', '']
for titel, text in ERG['referenz_log'].items():
    B += [f'<details><summary>Referenz ohne G-Code: {titel} (Ende des Protokolls)</summary>', '', '```', text, '```', '', '</details>', '']

B += ['## Mehrfarbig (Würfel n mit Filament n, alle Filamente = Vorgabe-Filament; farbenNp = Lage aus der Datei, Turm fest bei x 170 / y 150)', '',
      '| Fall | Option | Exit | Köpfe (Filament->Kopf) | Werkzeugbefehle im G-Code | Objekt gedruckt mit | Temperatur gesetzt für | Schichten | Turm | Druckzeit s |',
      '|---|---|---|---|---|---|---|---|---|---|']
for e in ERG['mehrfarbig']:
    B.append(f'| {e["fall"]} | {e["option"] or "–"} | {e["exit"]} | {e.get("koepfe") or "ein Kopf"} | {e.get("werkzeuge", "–")} | '
             f'{e.get("objekte", "–")} | {e.get("geheizt", "–")} | {zahl(e.get("schichten"))} | '
             f'{"ja" if e.get("turm") else "nein"} | {zahl(e.get("zeit"), 0)} |')
B.append('')
for e in ERG['mehrfarbig']:
    if e.get('log'):
        B += [f'Protokoll {e["fall"]}:', '```', e['log'], '```', '']
    for h in e.get('hinweise') or []:
        B.append(f'- {e["fall"]}: Hinweis des Programms: {h}')
B.append('')

B += ['## Fehlerfälle (Exitcodes)', '', '| Fall | Exit | erwartet | Meldung |', '|---|---|---|---|']
for f in ERG['fehler']:
    B.append(f'| {f["fall"]} | {f["exit"]} | {f["erwartet"]} | {f["meldung"].replace("|", "/")[:160]} |')
B.append('')

B += ['## Messung (Speicher = größter Arbeitsspeicher des Prozesses, Zeit = Wanduhr, GitHub-Läufer arm64 mit 4 Kernen)', '',
      '| Fall | Exit | Speicher MB | Zeit s | Schichten | G-Code MB | .gcode.3mf MB | Referenz Speicher MB | Referenz Zeit s |', '|---|---|---|---|---|---|---|---|---|']
for m in ERG['messung']:
    B.append(f'| {m["fall"]} | {m["exit"]} | {zahl(m["speicher_mb"], 0)} | {zahl(m["sekunden"])} | {zahl(m["schichten"])} | {zahl(m["gcode_mb"])} | '
             f'{zahl(m["datei_mb"])} | {zahl(m.get("ref_speicher_mb"), 0)} | {zahl(m.get("ref_sekunden"))} |')
B.append('')
B += ['## Pflichtfälle', '']
B += [f'- FEHLER: {x}' for x in PFLICHT_FEHLER] or ['- alle in Ordnung']
open(os.path.join(A.aus, 'bericht.md'), 'w', encoding='utf-8').write('\n'.join(B) + '\n')
json.dump(ERG, open(os.path.join(A.aus, 'ergebnis.json'), 'w', encoding='utf-8'), indent=1, ensure_ascii=False, default=str)
print('\n'.join(B))
sys.exit(1 if PFLICHT_FEHLER else 0)
