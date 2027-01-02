#!/usr/bin/env python3
"""Probe pp5 der Orca-Variante: jedes Druckerprofil der Hersteller im Paket gegen das amtliche OrcaSlicer.
Nur Standardbibliothek.

Aufruf: probe_pp5.py --programm <printpi-slicer> --resources <resources> --modelle <ordner> --aus <ordner>
                     [--referenz <AppRun des amtlichen AppImage>] [--hersteller A,B] [--nur <regex>] [--parallel 4]

Je Druckerprofil (instantiation "true" in <Hersteller>.json, also je Modell und je mitgelieferter Düsengröße):
  einfarbig   Würfel 20 mm (STL). printpi-slicer mit Profilnamen und mit flachen Profilen (Vererbung aufgelöst),
              Referenz mit denselben flachen Profilen. Profilnamen = flach ist Pflicht.
  stuetzen    T-Stück (STL) mit enable_support = 1 (Stützart wie im Prozessprofil), printpi-slicer und Referenz.
  zweifarbig  nur bei Geräten mit Materialwechsler oder mehreren Köpfen (Regel: wechsler_art): zwei Würfel 15 mm,
              Filament 1 und 2 (Kopien desselben Filamentprofils mit eigenem Namen), Lage aus der Datei, Turm fest
              (bettbezogen). printpi-slicer bekommt die 3MF mit Plattenblock, die Referenz dieselbe Geometrie ohne
              (wie in probe.py). Weicht es ab und nennt die Referenz andere Filamentfarben, Gegenprobe mit diesen Farben.
Lehnt die Referenz ein Profil wegen eines Wertebereichs ab ("… not in range [a, b]"), laufen beide noch einmal mit
dem nächsten erlaubten Wert (wie probe.py), das Urteil des Originalfalls bleibt „Referenz lehnt ab“.

Vergleich Befehl für Befehl wie probe.py (alle Befehlszeilen ohne Kommentare). Urteil je Fall: identisch,
gleichwertig (gleiche Schichten, Filament ±0,5 %, Zeit ±1 %, Temperaturen, Start/Ende, Werkzeuge, Turm),
abweichend, Referenz lehnt ab, printpi scheitert.
Ergebnis: <aus>/pp5.md (Bericht), <aus>/pp5.json (alle Werte), <aus>/drucker.tsv (Tabelle für docs/ORCA_PP5.md).
Exit 1, wenn ein Pflichtfall verfehlt ist: printpi-slicer slict den Würfel nicht, obwohl die Referenz ihn slict;
G-Code mit Profilnamen ≠ mit flachen Profilen; printpi-slicer scheitert an Stützen oder zweifarbig, wo die
Referenz G-Code liefert.
"""
import argparse
import concurrent.futures
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

sys.dont_write_bytecode = True

ap = argparse.ArgumentParser()
ap.add_argument('--programm', required=True)
ap.add_argument('--resources', required=True)
ap.add_argument('--modelle', required=True)
ap.add_argument('--aus', required=True)
ap.add_argument('--referenz', default='')
ap.add_argument('--hersteller', default='')
ap.add_argument('--nur', default='')
ap.add_argument('--parallel', type=int, default=4)
A = ap.parse_args()
os.makedirs(A.aus, exist_ok=True)
PROFILE = os.path.join(A.resources, 'profiles')
REF_DA = bool(A.referenz) and os.path.isfile(A.referenz)
HIER = os.path.dirname(os.path.abspath(__file__))
if A.hersteller:
    HERSTELLER = [h for h in A.hersteller.split(',') if h]
else:
    HERSTELLER = [z.strip() for z in open(os.path.join(HIER, '..', 'hersteller.txt'), encoding='utf-8')
                  if z.strip() and not z.strip().startswith('#') and z.strip() != 'OrcaFilamentLibrary']


# ----------------------------------------------------------------------------------------------
# Profile (wie probe.py, dazu Suche nach passendem Ersatz, wenn das Druckerprofil eine Vorgabe nennt, die es nicht gibt)
# ----------------------------------------------------------------------------------------------
_index = {}
_sperre = threading.Lock()


def index(hersteller, typ):
    key = (hersteller, typ)
    with _sperre:
        if key not in _index:
            nach_name = {}
            orte = [os.path.join(PROFILE, hersteller, typ)]
            if typ == 'filament':
                orte.insert(0, os.path.join(PROFILE, 'OrcaFilamentLibrary', 'filament'))
            for ort in orte:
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


def schreibe(ziel, cfg):
    # Das amtliche CLI lehnt "from": "System" (groß geschrieben, einige Flashforge-Profile) ab: "… from System
    # unsupported". Für den Vergleich wie bei allen anderen Profilen "system".
    if str(cfg.get('from', '')).lower() == 'system':
        cfg = dict(cfg, **{'from': 'system'})
    with open(ziel, 'w', encoding='utf-8') as h:
        json.dump(cfg, h, indent=1, ensure_ascii=False)


def passend(hersteller, typ, maschine):
    """Instanziierbare Profile, die die Maschine in compatible_printers nennen."""
    aus = []
    for name, d in index(hersteller, typ).items():
        if d.get('instantiation') == 'false':
            continue
        try:
            cp = flach(hersteller, typ, name).get('compatible_printers') or []
        except KeyError:
            continue
        if maschine in cp:
            aus.append(name)
    return sorted(aus)


def waehle_prozess(her, mcfg):
    soll = mcfg.get('default_print_profile')
    if soll and soll in index(her, 'process'):
        return soll, ''
    liste = passend(her, 'process', mcfg['name'])
    if not liste:
        return None, f'Vorgabe-Prozess „{soll}“ fehlt, kein passender Ersatz'
    bevorzugt = [n for n in liste if '0.20' in n and 'Standard' in n] or [n for n in liste if 'Standard' in n] or liste
    return bevorzugt[0], f'Vorgabe-Prozess „{soll}“ fehlt in OrcaSlicer; Ersatz: passendes Prozessprofil'


def waehle_filament(her, mcfg):
    soll = mcfg.get('default_filament_profile')
    sollliste = soll if isinstance(soll, list) else ([soll] if soll else [])
    for s in sollliste:
        if s in index(her, 'filament'):
            return s, ''
    liste = passend(her, 'filament', mcfg['name'])
    if not liste:
        # Wie die Oberfläche: ein Filament ohne Einschränkung auf Drucker passt zu allen.
        if 'Generic PLA @System' in index(her, 'filament'):
            return 'Generic PLA @System', f'Vorgabe-Filament „{", ".join(sollliste)}“ fehlt; Ersatz: Generic PLA @System (für alle Drucker)'
        return None, f'Vorgabe-Filament „{", ".join(sollliste)}“ fehlt, kein passender Ersatz'
    bevorzugt = [n for n in liste if 'PLA' in n and 'Generic' in n] or [n for n in liste if 'PLA' in n] or liste
    return bevorzugt[0], f'Vorgabe-Filament „{", ".join(sollliste)}“ fehlt in OrcaSlicer; Ersatz: passendes Filamentprofil'


WECHSEL_CODE = re.compile(r'next_extruder|FLUSH_START|TOOL_CHANGE|CHANGE_FILAMENT_GCODE|z_after_toolchange|change filament start|Change Tool')
WECHSEL_NAME = re.compile(r'MMU|CFS|AD5X|Guider ?4')


def wechsler_art(mcfg):
    """'koepfe' (mehrere Düsen/Köpfe), 'wechsler' (Materialwechsler vor einer Düse) oder '' (keiner)."""
    if len(mcfg.get('nozzle_diameter') or [1]) > 1:
        return 'koepfe'
    g = mcfg.get('change_filament_gcode') or ''
    g = ''.join(g) if isinstance(g, list) else g
    if WECHSEL_CODE.search(g) or WECHSEL_NAME.search(mcfg.get('name', '')):
        return 'wechsler'
    return ''


# ----------------------------------------------------------------------------------------------
# Programme
# ----------------------------------------------------------------------------------------------
# GNU time; am Mac heißt es gtime, das eingebaute /usr/bin/time kennt -v nicht.
ZEIT = ([shutil.which('gtime'), '-v'] if shutil.which('gtime') else
        ['/usr/bin/time', '-v'] if sys.platform.startswith('linux') and os.path.isfile('/usr/bin/time') else [])
OHNE_FENSTER = {k: v for k, v in os.environ.items() if k not in ('DISPLAY', 'WAYLAND_DISPLAY')}


def starte(befehl, log, grenze=900):
    t0 = time.time()
    with open(log, 'w', encoding='utf-8', errors='replace') as h:
        try:
            rc = subprocess.run(ZEIT + befehl, stdout=h, stderr=subprocess.STDOUT, timeout=grenze, env=OHNE_FENSTER).returncode
        except subprocess.TimeoutExpired:
            rc = 124
    return rc, time.time() - t0


def unser(pdir, maschine, prozess, filamente, ziel, modell, log, extra=()):
    b = [A.programm, '--profile-dir', pdir, '--resources', A.resources, '--machine', maschine, '--process', prozess]
    for f in filamente:
        b += ['--filament', f]
    return starte(b + list(extra) + ['--out', ziel, modell], log)


_daten = threading.local()


def referenz(maschine, prozess, filamente, ordner, modell, log):
    """Amtliches CLI; je Rechenfaden ein eigener Datenordner (--datadir), damit parallele Läufe sich nicht stören."""
    os.makedirs(ordner, exist_ok=True)
    if not hasattr(_daten, 'ordner'):
        _daten.ordner = os.path.join(A.aus, '_datadir', threading.current_thread().name.replace(' ', '_'))
        os.makedirs(_daten.ordner, exist_ok=True)
    b = [A.referenz, '--datadir', _daten.ordner, '--slice', '0', '--allow-newer-file', '--load-settings', f'{maschine};{prozess}',
         '--load-filaments', ';'.join(filamente), '--outputdir', ordner, '--export-3mf', 'aus.gcode.3mf', modell]
    rc, sek = starte(b, log)
    text = gcode_aus(os.path.join(ordner, 'aus.gcode.3mf')) or gcode_aus(os.path.join(ordner, 'plate_1.gcode'))
    shutil.rmtree(ordner, ignore_errors=True)
    return rc, sek, text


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
            return None
        return None
    return open(pfad, encoding='utf-8', errors='replace').read()


def log_text(log):
    try:
        return open(log, encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def grund_unser(log):
    z = [x for x in log_text(log).splitlines() if x.startswith('FEHLER')]
    return z[-1].replace('FEHLER: ', '').replace('Prüfung fehlgeschlagen: ', '')[:160] if z else ''


def grund_ref(log):
    z = [x.strip() for x in log_text(log).splitlines()
         if re.search(r'not in range|must|cannot|outside|invalid|error', x, re.I) and 'run found error' not in x
         and not x.strip().startswith(('Command', 'Exit status')) and 'Param values in 3mf/config error' not in x]
    return z[0][:160] if z else log_ende(log, 1)[:160]


def log_ende(log, n=4):
    z = [x for x in log_text(log).splitlines() if x.strip()]
    z = [x for x in z if not re.match(r'^\s+(Command being timed|User time|System time|Percent of CPU|Average|Major|Minor|'
                                      r'Voluntary|Involuntary|Swaps|File system|Socket|Signals|Page size|Exit status|'
                                      r'Maximum resident|Elapsed)', x)]
    return ' / '.join(z[-n:])[:400]


# ----------------------------------------------------------------------------------------------
# G-Code auswerten und vergleichen (wie probe.py)
# ----------------------------------------------------------------------------------------------
TEMP = re.compile(r'^(M104|M109|M140|M190|M141|M191)\b')
WERKZEUG = re.compile(r'^T(\d+)\s*$')


def auswerten(text):
    w = {'schichten': 0, 'zeit': None, 'filament_mm': None, 'temperaturen': [], 'werkzeuge': [], 'befehle': [],
         'start': [], 'ende': [], 'turm': False, 'stuetzen': False, 'einstellungen': {}}
    erste_schicht = letzte_custom = letzte_schicht = None
    for zeile in text.splitlines():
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
            elif re.match(r';\s*(TYPE|FEATURE):\s*Support', z):
                w['stuetzen'] = True
            m = re.match(r';\s*(?:model printing time|estimated printing time \(normal mode\))\s*[:=]\s*(.+?)(?:;|$)', z)
            if m and w['zeit'] is None:
                w['zeit'] = dauer(m.group(1))
            m = re.match(r';\s*(?:total )?filament used \[mm\]\s*=\s*(.+)', z)
            if m:
                w['filament_mm'] = summe(m.group(1))
            m = re.match(r'; ([a-z][a-z0-9_]+) = (.*)$', z)
            if m:
                w['einstellungen'][m.group(1)] = m.group(2)
            continue
        b = z.split(';', 1)[0].strip()
        if not b:
            continue
        w['befehle'].append(b)
        if TEMP.match(b):
            w['temperaturen'].append(b)
        m = WERKZEUG.match(b)
        if m:
            w['werkzeuge'].append(int(m.group(1)))
    w['start'] = w['befehle'][:erste_schicht] if erste_schicht is not None else []
    if letzte_custom is not None and letzte_schicht is not None and letzte_custom > letzte_schicht:
        w['ende'] = w['befehle'][letzte_custom:]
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


def nah(a, b, anteil):
    if a is None or b is None:
        return a is None and b is None
    return abs(a - b) <= anteil * max(abs(a), abs(b), 1e-9)


def wert_gleich(a, b):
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


def zeilen_diff(a, b):
    """Zahl verschiedener Zeilen (wie diff: entfernt + hinzugefügt) und Anfang des Unterschieds. Mit GNU diff statt
    difflib: difflib braucht bei großen Abweichungen quadratisch Zeit und hält dabei alle Rechenfäden an."""
    with tempfile.TemporaryDirectory() as t:
        fa, fb = os.path.join(t, 'referenz'), os.path.join(t, 'printpi')
        open(fa, 'w', encoding='utf-8').write('\n'.join(a) + '\n')
        open(fb, 'w', encoding='utf-8').write('\n'.join(b) + '\n')
        p = subprocess.run(['diff', '-U0', fa, fb], capture_output=True, text=True, errors='replace')
    z = p.stdout.splitlines()
    n = sum(1 for x in z if x[:1] in '+-' and not x.startswith(('+++', '---')))
    return n, [x for x in z if not x.startswith(('+++', '---'))]


ZAHL = re.compile(r'^([A-Z])(-?\d*\.?\d+)$')


def nur_rundung(a, b):
    """Unterscheiden sich die Befehlszeilen nur in Zahlen um höchstens 0,0011 (gleiche Befehle, gleiche Buchstaben,
    gleiche Zahl Zeilen; Vorschub F um höchstens 1 mm/min)? Dann die größte Abweichung der übrigen Zahlen, sonst None."""
    if len(a) != len(b):
        return None
    groesste = 0.0
    for x, y in zip(a, b):
        if x == y:
            continue
        tx, ty = x.split(), y.split()
        if len(tx) != len(ty) or tx[0] != ty[0]:
            return None
        for p, q in zip(tx[1:], ty[1:]):
            if p == q:
                continue
            mp, mq = ZAHL.match(p), ZAHL.match(q)
            if not mp or not mq or mp.group(1) != mq.group(1):
                return None
            d = abs(float(mp.group(2)) - float(mq.group(2)))
            if mp.group(1) == 'F':  # Vorschub in mm/min, ganzzahlig gerundet
                if d > 1.0:
                    return None
                continue
            groesste = max(groesste, d)
    return round(groesste, 4) if groesste <= 0.0011 else None


def vergleiche(u, r):
    """Gibt dict mit Urteil, Zahl abweichender Befehlszeilen und (bei Abweichung) Einstellungen/Diff-Anfang zurück."""
    d = 0 if u['befehle'] == r['befehle'] else zeilen_diff(r['befehle'], u['befehle'])[0]
    gleich = {
        'schichten': u['schichten'] == r['schichten'], 'filament': nah(u['filament_mm'], r['filament_mm'], 0.005),
        'zeit': nah(u['zeit'], r['zeit'], 0.01), 'temperaturen': u['temperaturen'] == r['temperaturen'],
        'start': u['start'] == r['start'], 'ende': u['ende'] == r['ende'], 'werkzeuge': u['werkzeuge'] == r['werkzeuge'],
        'turm': u['turm'] == r['turm'], 'stuetzen': u['stuetzen'] == r['stuetzen']}
    e = {'abweichende_zeilen': d, 'schichten': (u['schichten'], r['schichten']), 'filament_mm': (u['filament_mm'], r['filament_mm']),
         'zeit': (u['zeit'], r['zeit']), 'werkzeuge': (len(u['werkzeuge']), len(r['werkzeuge'])),
         'turm': (u['turm'], r['turm']), 'stuetzen': (u['stuetzen'], r['stuetzen'])}
    if d == 0:
        e['urteil'] = 'identisch'
    else:
        e['urteil'] = 'gleichwertig' if all(gleich.values()) else 'abweichend'
        ohne_m73 = lambda liste: [x for x in liste if not x.startswith('M73')]  # Fortschritt folgt aus der Zeit
        r_max = nur_rundung(ohne_m73(r['befehle']), ohne_m73(u['befehle']))
        if r_max is not None:
            e['rundung_mm'] = r_max
        n = len(u['start'])
        if n and n == len(r['start']) and u['start'] != r['start'] and ohne_m73(u['befehle'][n:]) == ohne_m73(r['befehle'][n:]):
            e['nur_startcode'] = True  # M73 (Restzeit) folgt aus dem anderen Startcode
        e['ungleich'] = [k for k, v in gleich.items() if not v]
        eu, er = u['einstellungen'], r['einstellungen']
        e['einstellungen'] = [f'{k}: printpi `{eu.get(k, "(fehlt)")[:80]}` / Referenz `{er.get(k, "(fehlt)")[:80]}`'
                              for k in sorted(set(eu) | set(er)) if not wert_gleich(eu.get(k), er.get(k))][:30]
        ohne = lambda liste: [x for x in liste if not x.startswith('M73')]
        e['diff'] = zeilen_diff(ohne(r['befehle']), ohne(u['befehle']))[1][:24]
        e['farben_ref'] = er.get('filament_colour')
    return e


# ----------------------------------------------------------------------------------------------
# 3MF mit zwei Würfeln an bettbezogener Stelle (Aufbau wie skripte/mehrfarbig_3mf.py)
# ----------------------------------------------------------------------------------------------
DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))


def schreibe_3mf(datei, wuerfel, platte, quader=None):
    """wuerfel = [(x, y, kante, filament)]; platte: Plattenblock (Lage aus der Datei) ja/nein. quader: statt eines
    Würfels je Objekt eine Liste von Quadern (x0, y0, z0, x1, y1, z1) relativ zu (x, y), als ein Netz."""
    res, items, einst, block = [], [], [], []
    naechste = 1
    for n, (x, y, k, fil) in enumerate(wuerfel, start=1):
        teile = quader or [(0, 0, 0, k, k, k)]
        v, t = '', ''
        for i, (a0, b0, c0, a1, b1, c1) in enumerate(teile):
            v += ''.join(f'<vertex x="{a}" y="{b}" z="{c}"/>' for a in (a0, a1) for b in (b0, b1) for c in (c0, c1))
            t += ''.join(f'<triangle v1="{a + 8 * i}" v2="{b + 8 * i}" v3="{c + 8 * i}"/>' for a, b, c in DREIECKE)
        res.append(f'<object id="{naechste}" type="model"><mesh><vertices>{v}</vertices><triangles>{t}</triangles></mesh></object>')
        oid = naechste + 1
        res.append(f'<object id="{oid}" type="model"><components><component objectid="{naechste}" '
                   'transform="1 0 0 0 1 0 0 0 1 0 0 0"/></components></object>')
        items.append(f'<item objectid="{oid}" transform="1 0 0 0 1 0 0 0 1 {x:.3f} {y:.3f} 0" printable="1"/>')
        einst.append(f'  <object id="{oid}">\n    <metadata key="name" value="objekt_{n}"/>\n    <metadata key="extruder" value="{fil}"/>\n'
                     f'    <part id="{naechste}" subtype="normal_part">\n      <metadata key="name" value="teil_1"/>\n'
                     f'      <metadata key="extruder" value="{fil}"/>\n    </part>\n  </object>\n')
        block += ['    <model_instance>', f'      <metadata key="object_id" value="{oid}"/>', '      <metadata key="instance_id" value="0"/>',
                  f'      <metadata key="identify_id" value="{100 + n}"/>', '    </model_instance>']
        naechste += 2
    platten = ''
    if platte:
        platten = '\n'.join(['  <plate>', '    <metadata key="plater_id" value="1"/>', '    <metadata key="plater_name" value=""/>',
                             '    <metadata key="locked" value="false"/>'] + block + ['  </plate>']) + '\n'
    modell = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" '
              'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
              'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021">\n'
              ' <metadata name="Application">BambuStudio-02.09.02.65</metadata>\n'
              ' <metadata name="BambuStudio:3mfVersion">1</metadata>\n'
              f' <resources>{"".join(res)}</resources>\n <build>{"".join(items)}</build>\n</model>\n')
    with zipfile.ZipFile(datei, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml', '<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/'
                   'vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/'
                   'vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel-1" '
                   'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
        z.writestr('3D/3dmodel.model', modell)
        z.writestr('Metadata/model_settings.config', '<?xml version="1.0" encoding="UTF-8"?>\n<config>\n' + ''.join(einst) + platten + '</config>\n')


def bett(mcfg):
    pts = []
    for p in mcfg.get('printable_area') or []:
        try:
            x, y = p.split('x')
            pts.append((float(x), float(y)))
        except ValueError:
            pass
    if not pts:
        return 0.0, 0.0, 200.0, 200.0
    return min(p[0] for p in pts), min(p[1] for p in pts), max(p[0] for p in pts), max(p[1] for p in pts)


# ----------------------------------------------------------------------------------------------
# Ein Druckerprofil
# ----------------------------------------------------------------------------------------------
def grenzwerte(log):
    """Wertebereich-Fehler der Referenz: (schlüssel, wert, untere, obere). "nil" (Wert nicht gesetzt) zählt mit."""
    return [g for g in re.findall(r'^(\w+): ((?:-?[\d.]+|nil)(?:,(?:-?[\d.]+|nil))*) not in range \[(-?[\d.]+), (-?[\d.]+)\]',
                                  log_text(log), re.M)]


def mit_grenzen(o, dateien, grenzen):
    """Kopien der flachen Profile mit dem nächsten erlaubten Wert. dateien = {art: pfad}. Gibt (neue Pfade, Änderungen)."""
    neu, geaendert = {}, []
    for art, pfad in dateien.items():
        cfg = json.load(open(pfad, encoding='utf-8'))
        for key, wert, lo, hi in grenzen:
            if key in cfg:
                erster = wert.split(',')[0]
                w = lo if erster == 'nil' else (hi if float(erster) > float(hi) else lo)
                cfg[key] = [w] * len(cfg[key]) if isinstance(cfg[key], list) else w
                geaendert.append(f'{key} {erster}→{w}')
        neu[art] = pfad.replace('.json', '_grenze.json')
        schreibe(neu[art], cfg)
    return neu, sorted(set(geaendert))


def fall(o, name, pdir, maschine, prozess, filamente, modell_unser, modell_ref, extra=(), gegenprobe_farben=None, feste_lage=None):
    """printpi-slicer (flach) gegen die Referenz. Gibt dict zurück."""
    e = {'fall': name}
    rc, sek = unser(pdir, maschine, prozess, filamente, f'{o}/{name}.gcode', modell_unser, f'{o}/{name}.log', extra)
    t = gcode_aus(f'{o}/{name}.gcode')
    e.update({'exit': rc, 'sekunden': round(sek, 1)})
    u = auswerten(t) if t else None
    if u:
        e.update({'schichten': u['schichten'], 'zeit': u['zeit'], 'filament_mm': u['filament_mm'],
                  'werkzeuge': len(u['werkzeuge']), 'turm': u['turm'], 'stuetzen': u['stuetzen']})
    else:
        e['meldung'] = log_ende(f'{o}/{name}.log')
        e['grund_unser'] = grund_unser(f'{o}/{name}.log')
    if not REF_DA:
        e['urteil'] = 'keine Referenz' if u else 'printpi scheitert'
        return e
    rc_r, sek_r, rt = referenz(maschine, prozess, filamente, f'{o}/ref_{name}', modell_ref, f'{o}/ref_{name}.log')
    e.update({'exit_ref': rc_r, 'sekunden_ref': round(sek_r, 1)})
    if rt is None:
        e['meldung_ref'] = log_ende(f'{o}/ref_{name}.log')
        e['grund_ref'] = grund_ref(f'{o}/ref_{name}.log')
        e['urteil'] = 'Referenz lehnt ab' if u else 'beide scheitern'
        grenzen = grenzwerte(f'{o}/ref_{name}.log')
        if u and feste_lage and 'return -64,' in log_text(f'{o}/ref_{name}.log'):
            # CLI_OBJECT_COLLISION_IN_LAYER_PRINT: das CLI ordnet die STL selbst an und meldet danach eine Kollision mit
            # einem Sperrbereich des Betts. Gegenprobe: Referenz mit dem Teil an der Stelle, an die printpi-slicer es legt
            # (3MF ohne Plattenblock: die Referenz übernimmt die Lage unverändert).
            rc_l, _, rt_l = referenz(maschine, prozess, filamente, f'{o}/ref_{name}_lage', feste_lage, f'{o}/ref_{name}_lage.log')
            g = {'fall': name + '_lage', 'exit': e['exit'], 'exit_ref': rc_l}
            if rt_l:
                g.update(vergleiche(u, auswerten(rt_l)))
            else:
                g.update({'urteil': 'Referenz lehnt ab', 'grund_ref': grund_ref(f'{o}/ref_{name}_lage.log')})
            g['angepasst'] = ['Referenz mit der Lage von printpi-slicer (Bettmitte)']
            e['mit_grenzwert'] = g
        elif 'return -17,' in log_text(f'{o}/ref_{name}.log') and '_ohne_bedingung' not in name:
            # CLI_PROCESS_NOT_COMPATIBLE: das Prozessprofil passt laut compatible_printers(_condition) nicht zum
            # Drucker (bei einigen Herstellerprofilen sogar die Vorgabe des Druckers). Gegenprobe ohne die Bedingung.
            pcfg = json.load(open(prozess, encoding='utf-8'))
            pcfg.update({'compatible_printers': [], 'compatible_printers_condition': ''})
            neu = prozess.replace('.json', '_ohne_bedingung.json')
            schreibe(neu, pcfg)
            g = fall(o, name + '_ohne_bedingung', pdir, maschine, neu, filamente, modell_unser, modell_ref, extra)
            g['angepasst'] = ['compatible_printers(_condition) leer']
            e['mit_grenzwert'] = g
        elif grenzen and '_grenze' not in name:
            dateien = {'maschine': maschine, 'prozess': prozess}
            dateien.update({f'filament{i}': f for i, f in enumerate(filamente)})
            neu, geaendert = mit_grenzen(o, dateien, grenzen)
            nf = [neu[f'filament{i}'] for i in range(len(filamente))]
            g = fall(o, name + '_grenze', pdir, neu['maschine'], neu['prozess'], nf, modell_unser, modell_ref, extra)
            g['angepasst'] = geaendert
            e['mit_grenzwert'] = g
        return e
    if not u:
        e['urteil'] = 'printpi scheitert'
        return e
    e.update(vergleiche(u, auswerten(rt)))
    if e['urteil'] != 'identisch' and gegenprobe_farben and e.get('farben_ref'):
        # Spülmengen hängen an den Filamentfarben; die Referenz nimmt ohne Angabe eigene Vorgabefarben.
        prozess_f = gegenprobe_farben(e['farben_ref'].split(';'))
        rc_s, _ = unser(pdir, maschine, prozess_f, filamente, f'{o}/{name}_farben.gcode', modell_unser, f'{o}/{name}_farben.log', extra)
        ts = gcode_aus(f'{o}/{name}_farben.gcode')
        if ts:
            g = vergleiche(auswerten(ts), auswerten(rt))
            g['farben'] = e['farben_ref']
            e['mit_farben_der_referenz'] = g
        else:
            e['mit_farben_der_referenz'] = {'urteil': 'printpi scheitert', 'meldung': log_ende(f'{o}/{name}_farben.log')}
    return e


def drucker(her, mname):
    kurz = re.sub(r'[^A-Za-z0-9.+-]+', '_', mname).strip('_')
    o = os.path.join(A.aus, her, kurz)
    os.makedirs(o, exist_ok=True)
    pdir = os.path.join(PROFILE, her)
    info = {'hersteller': her, 'maschine': mname, 'ordner': f'{her}/{kurz}', 'faelle': [], 'pflicht': []}
    try:
        mcfg = flach(her, 'machine', mname)
    except KeyError as ex:
        info['fehler'] = f'Druckerprofil nicht auflösbar: {ex}'
        info['pflicht'].append(info['fehler'])
        return info
    info.update({'modell': mcfg.get('printer_model') or '', 'duesen': mcfg.get('nozzle_diameter') or [],
                 'wechsler': wechsler_art(mcfg), 'flavor': mcfg.get('gcode_flavor')})
    prozess, h1 = waehle_prozess(her, mcfg)
    fil, h2 = waehle_filament(her, mcfg)
    info['hinweise'] = [h for h in (h1, h2) if h]
    info.update({'prozess': prozess, 'filament': fil})
    zufall = 'random(' in str(mcfg.get('machine_start_gcode', ''))
    if not prozess or not fil:
        info['fehler'] = '; '.join(info['hinweise'])
        return info
    schreibe(f'{o}/maschine.json', mcfg)
    pcfg = flach(her, 'process', prozess)
    schreibe(f'{o}/prozess.json', pcfg)
    fcfg = flach(her, 'filament', fil)
    schreibe(f'{o}/filament.json', fcfg)
    wuerfel = os.path.join(A.modelle, 'wuerfel.stl')

    # 1) einfarbig: mit Profilnamen und flach; flach gegen die Referenz
    rc_n, _ = unser(pdir, mname, prozess, [fil], f'{o}/namen.gcode', wuerfel, f'{o}/namen.log', ['--bericht', f'{o}/namen_bericht.json'])
    x0, y0, x1, y1 = bett(mcfg)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    # Nur für den Würfel: beim T-Stück dreht printpi-slicer an i3-Druckern das Netz selbst; ein vorab gedrehtes Netz
    # ergäbe andere Nahtpunkte und taugt nicht als Gegenprobe (lokal ausprobiert).
    schreibe_3mf(f'{o}/lage_wuerfel.3mf', [(cx - 10, cy - 10, 20, 1)], False)
    e = fall(o, 'einfarbig', pdir, f'{o}/maschine.json', f'{o}/prozess.json', [f'{o}/filament.json'], wuerfel, wuerfel,
             feste_lage=f'{o}/lage_wuerfel.3mf')
    e['zufall'] = zufall
    tn, tf = gcode_aus(f'{o}/namen.gcode'), gcode_aus(f'{o}/einfarbig.gcode')
    e['exit_namen'] = rc_n
    e['namen_gleich_flach'] = (auswerten(tn)['befehle'] == auswerten(tf)['befehle']) if (tn and tf) else None  # None: kein G-Code
    if tn and tf and not e['namen_gleich_flach'] and zufall:
        an, af = auswerten(tn), auswerten(tf)
        m = len(an['start'])
        ohne = lambda liste: [x for x in liste if not x.startswith('M73')]
        if m == len(af['start']) and ohne(an['befehle'][m:]) == ohne(af['befehle'][m:]):
            e['namen_gleich_flach'] = True
            e['namen_hinweis'] = 'gleich bis auf den Startcode (Zufallszahl random() im Druckerprofil)'
    if rc_n != 0:
        e['meldung_namen'] = log_ende(f'{o}/namen.log')
    if tn and tf and not e['namen_gleich_flach']:
        # Ungültige Werte in einer Datei der Kette (z. B. "35%" in einem Zahlenfeld): mit Profilnamen bleibt der Wert
        # des Elternprofils (wie in OrcaSlicer), die flach aufgelöste Datei trägt den ungültigen Wert und bekommt die
        # Vorgabe. Erklärt ist der Unterschied, wenn sich nur Einstellungen unterscheiden, die der Bericht so nennt.
        try:
            verworfen = {x['schluessel'] for x in json.load(open(f'{o}/namen_bericht.json', encoding='utf-8')).get('profil_werte_verworfen', [])}
        except (OSError, ValueError):
            verworfen = set()
        en, ef = auswerten(tn)['einstellungen'], auswerten(tf)['einstellungen']
        anders = sorted(k for k in set(en) | set(ef) if not wert_gleich(en.get(k), ef.get(k)))
        e['namen_anders'] = [f'{k}: Namen `{en.get(k)}` / flach `{ef.get(k)}`' for k in anders]
        e['namen_erklaert'] = bool(anders) and set(anders) <= verworfen
    info['faelle'].append(e)
    if tf and not e['namen_gleich_flach'] and not e.get('namen_erklaert'):
        info['pflicht'].append('G-Code mit Profilnamen ≠ mit flachen Profilen')
    if not tf and (e.get('exit_ref') == 0 or not REF_DA):
        info['pflicht'].append(f'Würfel: printpi Exit {e["exit"]} ({e.get("meldung", "")[:160]})')

    # 2) Stützen
    schreibe(f'{o}/prozess_stuetzen.json', dict(pcfg, enable_support='1'))
    stuetze = os.path.join(A.modelle, 'stuetze.stl')
    e = fall(o, 'stuetzen', pdir, f'{o}/maschine.json', f'{o}/prozess_stuetzen.json', [f'{o}/filament.json'], stuetze, stuetze)
    e['zufall'] = zufall
    info['faelle'].append(e)
    if e.get('exit') != 0 and e.get('exit_ref') == 0:
        info['pflicht'].append(f'Stützen: printpi Exit {e["exit"]}, Referenz slict')
    if e.get('exit') == 0 and not e.get('stuetzen'):
        info['hinweise'].append('Stützen: im G-Code von printpi keine Stützen')

    # 3) zweifarbig an Geräten mit Materialwechsler oder mehreren Köpfen
    if info['wechsler']:
        teile = [(cx - 17.5, cy - 7.5, 15, 1), (cx + 2.5, cy - 7.5, 15, 2)]
        schreibe_3mf(f'{o}/zwei_p.3mf', teile, True)
        schreibe_3mf(f'{o}/zwei.3mf', teile, False)
        # Turm vorn links, weit genug innen: manche Prozessprofile drehen ihn um 90° (wipe_tower_rotation_angle), er
        # wächst dann von der Ecke nach links.
        turm = {'wipe_tower_x': [f'{x0 + 0.25 * (x1 - x0):.0f}'], 'wipe_tower_y': [f'{y0 + 0.1 * (y1 - y0):.0f}']}
        schreibe(f'{o}/prozess_turm.json', dict(pcfg, **turm))
        kopie = dict(fcfg, name=f'{fcfg.get("name")} (2)')  # eigener Name: sonst schaltet die Referenz den Turm ab
        schreibe(f'{o}/filament_2.json', kopie)

        def mit_farben(farben):
            schreibe(f'{o}/prozess_farben.json', dict(pcfg, filament_colour=farben, **turm))
            return f'{o}/prozess_farben.json'
        e = fall(o, 'zweifarbig', pdir, f'{o}/maschine.json', f'{o}/prozess_turm.json', [f'{o}/filament.json', f'{o}/filament_2.json'],
                 f'{o}/zwei_p.3mf', f'{o}/zwei.3mf', gegenprobe_farben=mit_farben)
        e['zufall'] = zufall
        info['faelle'].append(e)
        if e.get('exit') != 0 and e.get('exit_ref') == 0:
            info['pflicht'].append(f'zweifarbig: printpi Exit {e["exit"]}, Referenz slict ({e.get("meldung", "")[:160]})')
    # Platz sparen: G-Code nur bei Abweichung behalten
    for f in glob.glob(f'{o}/*.gcode'):
        os.remove(f)
    return info


def gesamturteil(e):
    """Urteil eines Falls samt Gegenproben, kurz."""
    u = e.get('urteil', '?')
    if 'rundung_mm' in e:
        u += f' (nur Rundung: Zahlen höchstens {e["rundung_mm"]:g} auseinander, Vorschub höchstens 1 mm/min)'
    if e.get('nur_startcode'):
        u += ' (nur im Startcode' + (': Zufallszahl random() im Druckerprofil)' if e.get('zufall') else ')')
    if u in ('beide scheitern', 'Referenz lehnt ab') and e.get('grund_ref'):
        u += f' [Referenz: {e["grund_ref"]}]'
    if u.startswith(('beide scheitern', 'printpi scheitert')) and e.get('grund_unser'):
        u += f' [printpi: {e["grund_unser"]}]'
    if 'mit_farben_der_referenz' in e:
        u += f' (mit den Farben der Referenz: {gesamturteil(e["mit_farben_der_referenz"])})'
    if 'mit_grenzwert' in e:
        g = e['mit_grenzwert']
        u += f' (Gegenprobe {", ".join(g.get("angepasst", []))}: {gesamturteil(g)})'
    return u


# ----------------------------------------------------------------------------------------------
# Ablauf
# ----------------------------------------------------------------------------------------------
liste = []
for her in HERSTELLER:
    v = json.load(open(os.path.join(PROFILE, f'{her}.json'), encoding='utf-8'))
    for m in v.get('machine_list', []):
        try:
            d = json.load(open(os.path.join(PROFILE, her, m['sub_path']), encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if d.get('instantiation') == 'true' and (not A.nur or re.search(A.nur, d['name'])):
            liste.append((her, d['name']))
print(f'{len(liste)} Druckerprofile, {A.parallel} parallel, Referenz: {"ja" if REF_DA else "nein"}', flush=True)
t_start = time.time()
ERG = []
with concurrent.futures.ThreadPoolExecutor(max_workers=A.parallel, thread_name_prefix='w') as ex:
    zukunft = {ex.submit(drucker, h, n): (h, n) for h, n in liste}
    for i, z in enumerate(concurrent.futures.as_completed(zukunft), start=1):
        h, n = zukunft[z]
        try:
            r = z.result()
        except Exception as ex2:  # Fehler der Probe selbst
            r = {'hersteller': h, 'maschine': n, 'fehler': f'Probe-Fehler: {ex2!r}', 'faelle': [], 'pflicht': [f'Probe-Fehler: {ex2!r}']}
        ERG.append(r)
        kurz = '; '.join(f'{e["fall"]}: {gesamturteil(e)}' for e in r.get('faelle', []))
        print(f'[{i}/{len(liste)}] {h} | {n} | {kurz or r.get("fehler")}', flush=True)
ERG.sort(key=lambda r: (HERSTELLER.index(r['hersteller']), r.get('modell') or '', r['maschine']))
dauer_ges = time.time() - t_start

# ----------------------------------------------------------------------------------------------
# Bericht
# ----------------------------------------------------------------------------------------------
from collections import Counter  # noqa: E402

zaehl = Counter()
for r in ERG:
    for e in r.get('faelle', []):
        zaehl[(e['fall'], e.get('urteil', '?'))] += 1
pflicht = [f'{r["hersteller"]} | {r["maschine"]}: {p}' for r in ERG for p in r.get('pflicht', [])]

B = ['# Probe pp5: alle Druckerprofile gegen das amtliche OrcaSlicer', '',
     f'{len(ERG)} Druckerprofile ({", ".join(f"{h} {sum(1 for r in ERG if r["hersteller"] == h)}" for h in HERSTELLER)}), '
     f'Dauer {dauer_ges / 60:.0f} min mit {A.parallel} parallelen Läufen. Referenz: {"amtliches OrcaSlicer-CLI" if REF_DA else "keine"}.', '',
     '## Urteile je Fallart', '', '| Fall | Urteil | Zahl |', '|---|---|---|']
for (f, u), n in sorted(zaehl.items()):
    B.append(f'| {f} | {u} | {n} |')
B += ['', '## Je Druckerprofil', '',
      'Urteil: identisch = alle Befehlszeilen gleich; gleichwertig = Schichten, Filament ±0,5 %, Zeit ±1 %, Temperaturen, '
      'Start/Ende, Werkzeuge, Turm, Stützen gleich, einzelne Befehlszeilen verschieden; abweichend = sonst. In Klammern '
      'die Gegenproben. Wechsler: koepfe = mehrere Köpfe, wechsler = Materialwechsler vor einer Düse.', '',
      '| Hersteller | Drucker | Profilname | Düsen | Wechsler | Prozess | Filament | einfarbig | Namen = flach | Stützen | zweifarbig |',
      '|---|---|---|---|---|---|---|---|---|---|---|']
TSV = ['hersteller\tdrucker\tprofil\tduesen\twechsler\tnamen_gleich_flach\teinfarbig\tstuetzen\tzweifarbig\thinweise']
for r in ERG:
    f = {e['fall']: e for e in r.get('faelle', [])}

    def zelle(name):
        e = f.get(name)
        if not e:
            return '–'
        t = gesamturteil(e)
        if e.get('abweichende_zeilen'):
            t += f', {e["abweichende_zeilen"]} Zeilen'
        return t
    d = ', '.join(str(x) for x in r.get('duesen') or [])
    nf = '–' if 'einfarbig' not in f or f['einfarbig'].get('namen_gleich_flach') is None else ('ja' if f['einfarbig'].get('namen_gleich_flach') else
                                          ('nein, erklärt: ' + '; '.join(f['einfarbig'].get('namen_anders', [])) if f['einfarbig'].get('namen_erklaert') else 'NEIN'))
    B.append(f'| {r["hersteller"]} | {r.get("modell", "")} | {r["maschine"]} | {d} | {r.get("wechsler") or "–"} | '
             f'{r.get("prozess") or "–"} | {r.get("filament") or "–"} | {zelle("einfarbig") if f else r.get("fehler", "")} | {nf} | '
             f'{zelle("stuetzen")} | {zelle("zweifarbig")} |')
    TSV.append('\t'.join([r['hersteller'], r.get('modell', ''), r['maschine'], d, r.get('wechsler') or '', nf, zelle('einfarbig') if f else r.get('fehler', ''),
                          zelle('stuetzen'), zelle('zweifarbig'), ' / '.join(r.get('hinweise') or [])]))
B.append('')
hinweise = [(r, h) for r in ERG for h in r.get('hinweise') or []]
if hinweise:
    B += ['## Hinweise (Ersatzprofile, fehlende Stützen)', '']
    B += [f'- {r["hersteller"]} | {r["maschine"]}: {h}' for r, h in hinweise]
    B.append('')
B += ['## Abweichungen im Einzelnen', '']
for r in ERG:
    for e in r.get('faelle', []):
        for titel, x in ((e['fall'], e), (e['fall'] + ', Farben der Referenz', e.get('mit_farben_der_referenz')),
                         (e['fall'] + ', Grenzwert', e.get('mit_grenzwert'))):
            if not x or x.get('urteil') in ('identisch', None):
                continue
            B += [f'<details><summary>{r["maschine"]} – {titel}: {x.get("urteil")}</summary>', '']
            for k in ('meldung', 'meldung_ref', 'ungleich', 'schichten', 'filament_mm', 'zeit', 'werkzeuge', 'turm', 'stuetzen', 'farben_ref'):
                if x.get(k) not in (None, [], ''):
                    B.append(f'- {k}: `{x[k]}`')
            for s in x.get('einstellungen') or []:
                B.append(f'- Einstellung {s}')
            if x.get('diff'):
                B += ['', '```diff'] + x['diff'] + ['```']
            B += ['', '</details>', '']
B += ['## Pflichtfälle', '']
B += [f'- FEHLER: {p}' for p in pflicht] or ['- alle in Ordnung']
open(os.path.join(A.aus, 'pp5.md'), 'w', encoding='utf-8').write('\n'.join(B) + '\n')
open(os.path.join(A.aus, 'drucker.tsv'), 'w', encoding='utf-8').write('\n'.join(TSV) + '\n')
json.dump(ERG, open(os.path.join(A.aus, 'pp5.json'), 'w', encoding='utf-8'), indent=1, ensure_ascii=False, default=str)
print('\n'.join(B[:40]))
print('\n'.join(B[B.index('## Pflichtfälle'):]))
sys.exit(1 if pflicht else 0)
