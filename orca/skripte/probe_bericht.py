#!/usr/bin/env python3
"""Probe pp5: Bericht (--bericht) und --projekt-aus-3mf der Orca-Variante. Nur Standardbibliothek.

Aufruf: probe_bericht.py --programm <printpi-slicer> --resources <resources> --aus <ordner>

Erzeugt eigene 3MF-Dateien (Würfel mit Projekt-Einstellungen, Platten-Einstellungen, Einstellungen am Objekt,
Höhenbereich, Schichthöhen-Profil) und prüft je Fall den Bericht und den G-Code inhaltlich (keine Dateivergleiche):
Stand und Grund je Eintrag, Farben/Spülmengen/Turm im Einstellungsblock am Ende des G-Codes, Schichthöhen je Schicht.
Ergebnis: <aus>/bericht_probe.md. Exit 1, wenn ein Fall nicht das erwartete Ergebnis hat.
"""
import argparse
import glob
import json
import os
import re
import subprocess
import sys
import zipfile

sys.dont_write_bytecode = True
ap = argparse.ArgumentParser()
ap.add_argument('--programm', required=True)
ap.add_argument('--resources', required=True)
ap.add_argument('--aus', required=True)
A = ap.parse_args()
os.makedirs(A.aus, exist_ok=True)
PROFILE = os.path.join(A.resources, 'profiles')


# ---------- Profile (Namen aus dem Druckerprofil) ----------
def lade(her, typ, name, tiefe=0):
    for f in glob.glob(os.path.join(PROFILE, her, typ, '**', '*.json'), recursive=True) + \
            glob.glob(os.path.join(PROFILE, 'OrcaFilamentLibrary', typ, '**', '*.json'), recursive=True):
        try:
            d = json.load(open(f, encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if d.get('name') == name and d.get('type') != 'machine_model':
            erg = lade(her, typ, d['inherits'], tiefe + 1) if d.get('inherits') and tiefe < 30 else {}
            erg.update(d)
            return erg
    raise KeyError(name)


DRUCKER = {}
for kurz, her, ma in (('u1', 'Snapmaker', 'Snapmaker U1 (0.4 nozzle)'), ('ecc', 'Elegoo', 'Elegoo Centauri Carbon 0.4 nozzle')):
    m = lade(her, 'machine', ma)
    fil = m['default_filament_profile']
    DRUCKER[kurz] = dict(her=her, ma=ma, pz=m['default_print_profile'], fil=fil[0] if isinstance(fil, list) else fil,
                         bett=[tuple(float(x) for x in p.split('x')) for p in m['printable_area']])


# ---------- 3MF schreiben ----------
DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))


def schreibe_3mf(datei, objekte, projekt=None, platte=None, profile=None, bereiche=None):
    """objekte = [dict(pos=(x, y), kante, filament, einst={...})]; projekt = dict für project_settings.config;
    platte = dict zusätzlicher Metadaten der Platte 1 (oder None: kein Plattenblock); profile = {objektnr: [z, h, …]};
    bereiche = {objektnr: [(z_von, z_bis, {schlüssel: wert})]}."""
    res, items, einst, block = [], [], [], []
    nid = 1
    for n, o in enumerate(objekte, start=1):
        k = o.get('kante', 20)
        punkte = [(a, b, c) for a in (0, k) for b in (0, k) for c in (0, k)]
        v = ''.join(f'<vertex x="{a}" y="{b}" z="{c}"/>' for a, b, c in punkte)
        t = ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in DREIECKE)
        res.append(f'<object id="{nid}" type="model"><mesh><vertices>{v}</vertices><triangles>{t}</triangles></mesh></object>')
        oid = nid + 1
        res.append(f'<object id="{oid}" type="model"><components><component objectid="{nid}" transform="1 0 0 0 1 0 0 0 1 0 0 0"/></components></object>')
        x, y = o['pos']
        items.append(f'<item objectid="{oid}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0" printable="1"/>')
        zeilen = [f'  <object id="{oid}">', f'    <metadata key="name" value="objekt_{n}"/>',
                  f'    <metadata key="extruder" value="{o.get("filament", 1)}"/>']
        zeilen += [f'    <metadata key="{a}" value="{b}"/>' for a, b in o.get('einst', {}).items()]
        zeilen += [f'    <part id="{nid}" subtype="normal_part">', '      <metadata key="name" value="teil_1"/>', '    </part>', '  </object>']
        einst.append('\n'.join(zeilen) + '\n')
        block += ['    <model_instance>', f'      <metadata key="object_id" value="{oid}"/>', '      <metadata key="instance_id" value="0"/>',
                  f'      <metadata key="identify_id" value="{100 + n}"/>', '    </model_instance>']
        nid += 2
    platten = ''
    if platte is not None:
        platten = '\n'.join(['  <plate>', '    <metadata key="plater_id" value="1"/>', '    <metadata key="plater_name" value=""/>',
                             '    <metadata key="locked" value="false"/>'] +
                            [f'    <metadata key="{a}" value="{b}"/>' for a, b in platte.items()] + block + ['  </plate>']) + '\n'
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
        if projekt is not None:
            z.writestr('Metadata/project_settings.config', json.dumps(projekt, indent=1))
        if profile:
            z.writestr('Metadata/layer_heights_profile.txt', '\n'.join(f'object_id={n}|' + ';'.join(str(v) for v in p) for n, p in profile.items()) + '\n')
        if bereiche:
            x = ['<?xml version="1.0" encoding="utf-8"?>', '<objects>']
            for n, liste in bereiche.items():
                x.append(f' <object id="{n}">')
                for a, b, werte in liste:
                    x.append(f'  <range min_z="{a}" max_z="{b}">')
                    x += [f'   <option opt_key="{k}">{w}</option>' for k, w in werte.items()]
                    x.append('  </range>')
                x.append(' </object>')
            x.append('</objects>')
            z.writestr('Metadata/layer_config_ranges.xml', '\n'.join(x) + '\n')


# ---------- Läufe und Auswertung ----------
def slice_(name, dr, datei, filamente=1, extra=(), bericht=True, prozess=None):
    d = DRUCKER[dr]
    b = [A.programm, '--profile-dir', os.path.join(PROFILE, d['her']), '--resources', A.resources, '--machine', d['ma'],
         '--process', prozess or d['pz']] + sum((['--filament', d['fil']] for _ in range(filamente)), []) + list(extra)
    if bericht:
        b += ['--bericht', os.path.join(A.aus, f'{name}.json')]
    b += ['--out', os.path.join(A.aus, f'{name}.gcode'), datei]
    with open(os.path.join(A.aus, f'{name}.log'), 'w') as h:
        rc = subprocess.run(b, stdout=h, stderr=subprocess.STDOUT, timeout=900).returncode
    j = None
    try:
        j = json.load(open(os.path.join(A.aus, f'{name}.json'), encoding='utf-8'))
    except (OSError, ValueError):
        pass
    g = None
    if os.path.isfile(os.path.join(A.aus, f'{name}.gcode')):
        g = open(os.path.join(A.aus, f'{name}.gcode'), encoding='utf-8', errors='replace').read()
    return rc, j, g


def einst(g, k):
    m = re.search(rf'^; {re.escape(k)} = (.*)$', g or '', re.M)
    return m.group(1) if m else None


def zahl(t):
    try:
        return float(t)
    except (TypeError, ValueError):
        return None


def befehle(g):
    return [z.split(';', 1)[0].strip() for z in (g or '').splitlines() if z.split(';', 1)[0].strip()]


def hoehen(g):
    return [float(x) for x in re.findall(r'^;\s*HEIGHT:\s*([\d.]+)', g or '', re.M)]


def pw(j, k, quelle='3mf'):
    for e in (j or {}).get('projektwerte', []):
        if e['schluessel'] == k and e.get('quelle') == quelle:
            return e
    return {}


ERG = []


def pruefe(fall, beschreibung, bedingungen, rc, j):
    falsch = [t for t, ok in bedingungen if not ok]
    ERG.append({'fall': fall, 'beschreibung': beschreibung, 'exit': rc, 'falsch': falsch, 'ok': not falsch})
    print(f'{"ok    " if not falsch else "FALSCH"} {fall}: {beschreibung}' + (f' – verfehlt: {falsch}' if falsch else ''), flush=True)


bett = DRUCKER['u1']['bett']
mx = (min(p[0] for p in bett) + max(p[0] for p in bett)) / 2
my = (min(p[1] for p in bett) + max(p[1] for p in bett)) / 2
FARBEN = ['#FF0000', '#00FF00', '#0000FF', '#FFFFFF']
MATRIX4 = [str(float(100 + 10 * i + j) if i != j else 0.0) for d in range(4) for i in range(4) for j in range(4)]
PROJEKT_U1 = {'filament_colour': FARBEN, 'flush_volumes_matrix': MATRIX4, 'flush_multiplier': ['0.5'],
              'wipe_tower_x': ['30', '200'], 'wipe_tower_y': ['30', '200'], 'nozzle_diameter': ['0.4'] * 4,
              'layer_height': '0.28', 'sparse_infill_density': '42%'}
zwei = [dict(pos=(mx - 30, my - 10), kante=15, filament=1, einst={'sparse_infill_density': '30%', 'wall_loops': '3'}),
        dict(pos=(mx + 10, my - 10), kante=15, filament=2)]
d_proj = os.path.join(A.aus, 'projekt_u1.3mf')
schreibe_3mf(d_proj, zwei, projekt=PROJEKT_U1, platte={'print_sequence': 'by object', 'bed_type': 'Textured PEI Plate'})

# P1: --projekt-aus-3mf, zwei Filamente am U1: Farben/Matrix gekürzt, Faktor auf 4 Köpfe, Turm von Platte 1
rc, j, g = slice_('P1', 'u1', d_proj, 2, ['--projekt-aus-3mf'])
pruefe('P1', 'U1, 2 Filamente, 3MF mit 4 Farben, Matrix 4×4×4, Faktor 0,5, Turm je Platte; --projekt-aus-3mf', [
    ('Exit 0', rc == 0), ('Bericht exit 0', (j or {}).get('exit') == 0),
    ('filament_colour umgerechnet/auf_filamente_gekuerzt', pw(j, 'filament_colour').get('stand') == 'umgerechnet' and pw(j, 'filament_colour').get('grund') == 'auf_filamente_gekuerzt'),
    ('G-Code filament_colour = #FF0000;#00FF00', einst(g, 'filament_colour') == '#FF0000;#00FF00'),
    ('flush_volumes_matrix umgerechnet', pw(j, 'flush_volumes_matrix').get('stand') == 'umgerechnet'),
    # Im G-Code steht die Matrix schon mit dem Faktor 0,5 malgenommen (101 -> 51, 110 -> 55).
    ('Bericht wert_ziel = Teilmatrix 2×2 je Kopf', pw(j, 'flush_volumes_matrix').get('wert_ziel') == ','.join(['0,101,110,0'] * 4)),
    ('G-Code Matrix = Teilmatrix × 0,5', einst(g, 'flush_volumes_matrix') == ','.join(['0,51,55,0'] * 4)),
    ('flush_multiplier umgerechnet auf_duesenzahl', pw(j, 'flush_multiplier').get('grund') == 'auf_duesenzahl'),
    ('G-Code flush_multiplier = 0.5 ×4', einst(g, 'flush_multiplier') == '0.5,0.5,0.5,0.5'),
    ('wipe_tower_x umgerechnet nur_platte_1', pw(j, 'wipe_tower_x').get('grund') == 'nur_platte_1'),
    ('G-Code wipe_tower_x = 30', zahl(einst(g, 'wipe_tower_x')) == 30.0),
    ('Platte: print_sequence verworfen nicht_unterstuetzt', any(e['schluessel'] == 'print_sequence' and e['stand'] == 'verworfen' and e['grund'] == 'nicht_unterstuetzt' for e in (j or {}).get('platte', {}).get('einstellungen', []))),
    ('G-Code print_sequence = by layer', einst(g, 'print_sequence') == 'by layer'),
    ('nicht_benutzt: project_settings, layer_height abweichend', (j or {}).get('nicht_benutzt', {}).get('project_settings') is True and 'layer_height' in (j or {}).get('nicht_benutzt', {}).get('project_settings_abweichend', [])),
    ('Objekt 1: sparse_infill_density 30% angewandt', any(e['schluessel'] == 'sparse_infill_density' and e['stand'] == 'angewandt' and e['wert'] == '30%' for e in ((j or {}).get('objekte') or [{}])[0].get('einstellungen', []))),
    ('duesen_je_filament: Platz 0 und 1', [d['platz'] for d in (j or {}).get('duesen_je_filament', [])] == [0, 1]),
    ('Merkmale version/slicer/variante/drucker', (j or {}).get('version') == 1 and (j or {}).get('variante') == 'orca' and (j or {}).get('drucker') == DRUCKER['u1']['ma']),
], rc, j)
g_p1 = g

# P2: dasselbe mit --koepfe 3,1: Farben und Matrix auf die Köpfe umgestellt
rc, j, g = slice_('P2', 'u1', d_proj, 2, ['--projekt-aus-3mf', '--koepfe', '3,1'])
pruefe('P2', 'wie P1 mit --koepfe 3,1', [
    ('Exit 0', rc == 0),
    ('filament_colour umgerechnet filament_auf_kopf', pw(j, 'filament_colour').get('grund') == 'filament_auf_kopf'),
    ('G-Code filament_colour = #00FF00;#FF0000;#FF0000 (Platz 1 = Filament 2, Platz 2 Platzhalter, Platz 3 = Filament 1)',
     einst(g, 'filament_colour') == '#00FF00;#FF0000;#FF0000'),
    ('Objekt 1: extruder 1 -> 3 umgerechnet', any(e['schluessel'] == 'extruder' and e['stand'] == 'umgerechnet' and e.get('wert_ziel') == '3' for e in ((j or {}).get('objekte') or [{}])[0].get('einstellungen', []))),
    ('duesen_je_filament: Platz 2 und 0', [d['platz'] for d in (j or {}).get('duesen_je_filament', [])] == [2, 0]),
], rc, j)

# P3: ohne Schalter: alle Projektwerte verworfen (ohne_schalter), G-Code mit eigenen Werten
rc, j, g = slice_('P3', 'u1', d_proj, 2)
pruefe('P3', 'wie P1 ohne --projekt-aus-3mf', [
    ('Exit 0', rc == 0),
    ('alle Projektwerte aus der 3MF verworfen ohne_schalter', all(e['stand'] == 'verworfen' and e['grund'] == 'ohne_schalter' for e in (j or {}).get('projektwerte', []) if e.get('quelle') == '3mf') and pw(j, 'filament_colour')),
    ('G-Code filament_colour nicht aus der 3MF', einst(g, 'filament_colour') not in (None, '#FF0000;#00FF00')),
    ('Spülmengen berechnet (aus_farben)', pw(j, 'flush_volumes_matrix', 'berechnet').get('grund') == 'aus_farben'),
], rc, j)

# P4: Prozessdatei nennt filament_colour: geht vor
pz = lade('Snapmaker', 'process', DRUCKER['u1']['pz'])
pz.update({'filament_colour': ['#123456', '#654321'], 'gibt_es_nicht_pp5': '1'})
pz_datei = os.path.join(A.aus, 'prozess_farben.json')
json.dump(pz, open(pz_datei, 'w', encoding='utf-8'), indent=1)
rc, j, g = slice_('P4', 'u1', d_proj, 2, ['--projekt-aus-3mf'], prozess=pz_datei)
pruefe('P4', 'wie P1, Prozessdatei mit filament_colour und unbekanntem Schlüssel', [
    ('Exit 0', rc == 0),
    ('3MF-Farben verworfen prozessdatei_geht_vor', pw(j, 'filament_colour').get('grund') == 'prozessdatei_geht_vor'),
    ('Prozessdatei-Farben angewandt', pw(j, 'filament_colour', 'prozessdatei').get('stand') == 'angewandt'),
    ('G-Code filament_colour = #123456;#654321', einst(g, 'filament_colour') == '#123456;#654321'),
    ('profil_schluessel_entfernt.prozess nennt gibt_es_nicht_pp5', 'gibt_es_nicht_pp5' in (j or {}).get('profil_schluessel_entfernt', {}).get('prozess', [])),
], rc, j)

# P5: Centauri Carbon (eine Düse) mit der U1-Datei: Matrix für 4 Düsen passt nicht -> verworfen, Farben gekürzt
rc, j, g = slice_('P5', 'ecc', d_proj, 2, ['--projekt-aus-3mf'])
pruefe('P5', 'Centauri Carbon, 3MF mit Matrix für 4 Düsen', [
    ('Exit 0', rc == 0),
    ('flush_volumes_matrix verworfen andere_duesenzahl', pw(j, 'flush_volumes_matrix').get('grund') == 'andere_duesenzahl'),
    ('Spülmengen stattdessen aus den Farben', pw(j, 'flush_volumes_matrix', 'berechnet').get('grund') == 'aus_farben'),
    ('G-Code filament_colour = #FF0000;#00FF00', einst(g, 'filament_colour') == '#FF0000;#00FF00'),
    ('keine duesen_je_filament (ein Kopf)', 'duesen_je_filament' not in (j or {})),
], rc, j)

# P6: zu wenige Farben in der 3MF
d6 = os.path.join(A.aus, 'projekt_eine_farbe.3mf')
schreibe_3mf(d6, zwei, projekt={'filament_colour': ['#FF0000']}, platte={})
rc, j, g = slice_('P6', 'u1', d6, 2, ['--projekt-aus-3mf'])
pruefe('P6', '3MF mit einer Farbe, zwei Filamente', [
    ('Exit 0 (pp4: Exit 2)', rc == 0),
    ('filament_colour verworfen zu_wenige_werte', pw(j, 'filament_colour').get('grund') == 'zu_wenige_werte'),
], rc, j)

# S1: Höhenbereich 5–10 mm mit 0,1 mm und gültiges Schichthöhen-Profil an Objekt 1, Profil mit falscher Höhe an Objekt 2
eins = [dict(pos=(mx - 30, my - 10), kante=20), dict(pos=(mx + 10, my - 10), kante=20)]
h0 = float(str(lade('Snapmaker', 'process', DRUCKER['u1']['pz']).get('initial_layer_print_height', '0.2')).rstrip('%'))
d_s = os.path.join(A.aus, 'schichten.3mf')
schreibe_3mf(d_s, eins, platte={}, bereiche={2: [(5.0, 10.0, {'layer_height': '0.1'})]},
             profile={1: [0.0, h0, 10.0, 0.2, 10.2, 0.1, 20.0, 0.1], 2: [0.0, h0, 10.0, 0.2, 15.0, 0.2]})
rc, j, g = slice_('S1', 'u1', d_s, 1)
ob = (j or {}).get('objekte') or [{}, {}]
b2 = (ob[1].get('bereiche') or [{}])[0] if len(ob) > 1 else {}
pruefe('S1', 'Objekt 1 mit Schichthöhen-Profil (0,2 bis 10 mm, dann 0,1), Objekt 2 mit Profil bis 15 mm (falsch) und Höhenbereich 5–10 mm zu 0,1 mm', [
    ('Exit 0', rc == 0),
    ('Objekt 1: Profil angewandt', ob[0].get('schichtprofil', {}).get('stand') == 'angewandt'),
    ('Objekt 2: Profil verworfen hoehe_passt_nicht', len(ob) > 1 and ob[1].get('schichtprofil', {}).get('grund') == 'hoehe_passt_nicht'),
    ('Warnung zum verworfenen Profil', any('Schichthöhen-Profil verworfen' in w for w in (j or {}).get('warnungen', []))),
    ('Objekt 2: Bereich angewandt, Schichthöhe 0,1', b2.get('stand') == 'angewandt' and abs(b2.get('schichthoehe_ist', 0) - 0.1) < 1e-6),
    ('G-Code hat Schichten zu 0,1 mm', 0.1 in hoehen(g)),
], rc, j)

# S2: Höhenbereich über dem Objekt
d_s2 = os.path.join(A.aus, 'bereich_drueber.3mf')
schreibe_3mf(d_s2, eins[:1], platte={}, bereiche={1: [(30.0, 40.0, {'layer_height': '0.1'})]})
rc, j, g = slice_('S2', 'u1', d_s2, 1)
b = (((j or {}).get('objekte') or [{}])[0].get('bereiche') or [{}])[0]
pruefe('S2', 'Höhenbereich 30–40 mm am 20-mm-Würfel', [('Exit 0', rc == 0), ('Bereich verworfen ueber_objekt', b.get('grund') == 'ueber_objekt')], rc, j)

# F1–F3: Abbruch mit Bericht
rc, j, g = slice_('F1', 'u1', d_proj, 1, ['--machine', 'gibt es nicht'])
pruefe('F1', 'Druckerprofil fehlt', [('Exit 3', rc == 3), ('Bericht exit 3 mit fehler', (j or {}).get('exit') == 3 and bool((j or {}).get('fehler')))], rc, j)
ev = os.path.join(A.aus, 'wechsel.json')
json.dump({'gcodes': [{'type': 'ToolChange', 'print_z': 5.0, 'extruder': 2}]}, open(ev, 'w'))
rc, j, g = slice_('F2', 'u1', d_s2, 1, ['--ereignisse', ev])
pruefe('F2', 'Filamentwechsel mit einem Filament', [('Exit 6', rc == 6), ('fehler_grund nur_ein_filament', (j or {}).get('fehler_grund') == 'nur_ein_filament')], rc, j)
alt = os.path.join(A.aus, 'F3.json')
open(alt, 'w').write('{"alt": true}')
rc, j, g = slice_('F3', 'u1', os.path.join(A.aus, 'fehlt.3mf'), 1)
pruefe('F3', 'Modelldatei fehlt, alter Bericht liegt da', [('Exit 2', rc == 2), ('alter Bericht ersetzt (exit 2)', (j or {}).get('exit') == 2 and 'alt' not in (j or {}))], rc, j)

# G1: --bericht ändert den G-Code nicht
rc, j, g = slice_('G1', 'u1', d_proj, 2, ['--projekt-aus-3mf'], bericht=False)
pruefe('G1', 'P1 ohne --bericht: G-Code gleich (Befehl für Befehl)', [('Exit 0', rc == 0), ('gleich', bool(g) and befehle(g) == befehle(g_p1))], rc, None)

# V: --version
v = subprocess.run([A.programm, '--version'], capture_output=True, text=True).stdout
her = re.search(r'^Hersteller: (.*)$', v, re.M)
pruefe('V', '--version', [('printpi-orca-bericht-v1', 'printpi-orca-bericht-v1' in v), ('printpi-orca-hersteller-v1', 'printpi-orca-hersteller-v1' in v),
                          ('Hersteller-Zeile nennt Voron, Anycubic, Flashforge', bool(her) and all(h in her.group(1).split() for h in ('Voron', 'Anycubic', 'Flashforge')))], 0, None)
print(v)

B = ['# Probe pp5: Bericht und --projekt-aus-3mf', '', '| Fall | Beschreibung | Exit | Ergebnis |', '|---|---|---|---|']
for e in ERG:
    B.append(f'| {e["fall"]} | {e["beschreibung"]} | {e["exit"]} | {"ok" if e["ok"] else "FALSCH: " + "; ".join(e["falsch"])} |')
B += ['', '## Pflichtfälle', '']
B += [f'- FEHLER: {e["fall"]}: {"; ".join(e["falsch"])}' for e in ERG if not e['ok']] or ['- alle in Ordnung']
B += ['', '## Beispiel: Bericht des Falls P1', '', '```json', open(os.path.join(A.aus, 'P1.json')).read() if os.path.isfile(os.path.join(A.aus, 'P1.json')) else '(fehlt)', '```']
open(os.path.join(A.aus, 'bericht_probe.md'), 'w', encoding='utf-8').write('\n'.join(B) + '\n')
print('\n'.join(B))
for f in glob.glob(os.path.join(A.aus, '*.gcode')):
    os.remove(f)
sys.exit(0 if all(e['ok'] for e in ERG) else 1)
