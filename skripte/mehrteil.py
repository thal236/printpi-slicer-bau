#!/usr/bin/env python3
"""Mehrteil-Probe (E53 printpi): Projekt aus mehreren Modelldateien slicen – anordnen, Anzahl, mehrere Platten,
eine Platte je Teil, Filament je Teil. Selbst erzeugte Testmodelle, keine Fremdlizenz.

Aufruf:
  mehrteil.py vorbereiten <ordner>
      Schreibt STL-Teile (boden.stl 70x50x8, deckel.stl 40x40x4, gross.stl 115x115x3), daraus Bambu-3MF ohne Platte
      (für schlank: je Kopie ein Objekt, Filament je Objekt in model_settings.config), Assemble-Listen (für voll,
      --load-assemble-list) und Düsenpläne (für schlank am H2C, --duesen mit "teile").
  mehrteil.py stl3mf <ziel.3mf> <datei.stl>:<anzahl>:<filament> [...]
      Wie printpi es bauen kann: STL-Dateien zu einem Bambu-3MF ohne Platte zusammenfassen (je Kopie ein Objekt).
  mehrteil.py auswerten <ergebnis-ordner> <bericht.md> [<ergebnis-ordner> ...]
      Je Probe (Unterordner mit exit.txt): Exit-Code, Anzahl Platten, Objekte je Platte, Filament je Objekt (aus
      Metadata/slice_info.config und Metadata/model_settings.config der .gcode.3mf). Schreibt eine Tabelle.
"""
import glob
import json
import os
import re
import struct
import sys
import xml.etree.ElementTree as ET
import zipfile

# ---------------------------------------------------------------------------------------------------------------
# Testteile
# ---------------------------------------------------------------------------------------------------------------
DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))  # Ecke i = 4·x + 2·y + z

TEILE = {  # Name: Quader (Breite x Tiefe x Höhe in mm)
    'boden': (70, 50, 8),
    'deckel': (40, 40, 4),
    'gross': (115, 115, 3),
}


def schreibe_stl(pfad, b, t, h):
    punkte = [(x, y, z) for x in (0, b) for y in (0, t) for z in (0, h)]
    with open(pfad, 'wb') as d:
        d.write(b'printpi mehrteil'.ljust(80, b' ') + struct.pack('<I', len(DREIECKE)))
        for a, c, e in DREIECKE:
            d.write(struct.pack('<3f', 0, 0, 0))
            for i in (a, c, e):
                d.write(struct.pack('<3f', *punkte[i]))
            d.write(b'\0\0')


def lies_stl(pfad):
    """Binär- oder ASCII-STL -> (Punkte, Dreiecke) mit zusammengelegten Punkten."""
    daten = open(pfad, 'rb').read()
    dreiecke_roh = []
    n = struct.unpack('<I', daten[80:84])[0] if len(daten) >= 84 else -1
    if n >= 0 and len(daten) == 84 + 50 * n:
        for k in range(n):
            w = struct.unpack('<12f', daten[84 + 50 * k:84 + 50 * k + 48])
            dreiecke_roh.append((w[3:6], w[6:9], w[9:12]))
    else:
        ecken = [tuple(float(v) for v in m.groups())
                 for m in re.finditer(rb'vertex\s+(\S+)\s+(\S+)\s+(\S+)', daten)]
        dreiecke_roh = [tuple(ecken[i:i + 3]) for i in range(0, len(ecken) - 2, 3)]
    punkte, index, dreiecke = [], {}, []
    for dr in dreiecke_roh:
        ids = []
        for p in dr:
            if p not in index:
                index[p] = len(punkte)
                punkte.append(p)
            ids.append(index[p])
        dreiecke.append(tuple(ids))
    return punkte, dreiecke


def stl_zu_3mf(ziel, eintraege):
    """eintraege: Liste (stl_pfad, anzahl, filament). Je STL ein Netz, je Kopie ein Objekt mit <components> auf dieses
    Netz (wie Bambu Studio), Filament je Objekt in Metadata/model_settings.config. Kein <plate>: der Slicer ordnet an."""
    res, items, einst = [], [], []
    naechste = 1
    for stl, anzahl, fil in eintraege:
        punkte, dreiecke = lies_stl(stl)
        v = ''.join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in punkte)
        t = ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in dreiecke)
        netz = naechste
        naechste += 1
        res.append(f'<object id="{netz}" type="model"><mesh><vertices>{v}</vertices><triangles>{t}</triangles>'
                   '</mesh></object>')
        name = os.path.splitext(os.path.basename(stl))[0]
        for k in range(1, int(anzahl) + 1):
            oid = naechste
            naechste += 1
            res.append(f'<object id="{oid}" type="model"><components><component objectid="{netz}" '
                       'transform="1 0 0 0 1 0 0 0 1 0 0 0"/></components></object>')
            items.append(f'<item objectid="{oid}" transform="1 0 0 0 1 0 0 0 1 {20 * len(items)} 0 0" printable="1"/>')
            einst.append(f'  <object id="{oid}">\n    <metadata key="name" value="{name}_{k}"/>\n'
                         f'    <metadata key="extruder" value="{fil}"/>\n'
                         f'    <part id="{netz}" subtype="normal_part">\n      <metadata key="name" value="{name}"/>\n'
                         f'      <metadata key="extruder" value="{fil}"/>\n    </part>\n  </object>\n')
    modell = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" '
              'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
              'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021">\n'
              ' <metadata name="Application">BambuStudio-02.09.02.65</metadata>\n'
              ' <metadata name="BambuStudio:3mfVersion">1</metadata>\n'
              f' <resources>{"".join(res)}</resources>\n <build>{"".join(items)}</build>\n</model>\n')
    with zipfile.ZipFile(ziel, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml', '<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/'
                   'vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/'
                   'vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel-1" '
                   'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
        z.writestr('3D/3dmodel.model', modell)
        z.writestr('Metadata/model_settings.config',
                   '<?xml version="1.0" encoding="UTF-8"?>\n<config>\n' + ''.join(einst) + '</config>\n')


def assemble_liste(platten, ordner):
    """platten: Liste (name, need_arrange, [(teil, anzahl, filament)]) -> JSON für --load-assemble-list."""
    return {'plates': [{'plate_name': name, 'need_arrange': anordnen,
                        'objects': [{'path': os.path.abspath(os.path.join(ordner, f'{teil}.stl')), 'count': anzahl,
                                     'filaments': [fil]} for teil, anzahl, fil in objekte]}
                       for name, anordnen, objekte in platten]}


def vorbereiten(ordner):
    os.makedirs(ordner, exist_ok=True)
    for name, masse in TEILE.items():
        schreibe_stl(os.path.join(ordner, f'{name}.stl'), *masse)
    s = lambda n: os.path.join(ordner, f'{n}.stl')  # noqa: E731
    # schlank: STL -> 3MF ohne Platte (so kann printpi es bauen)
    stl_zu_3mf(os.path.join(ordner, 'a_zwei.3mf'), [(s('boden'), 1, 1), (s('deckel'), 1, 1)])
    stl_zu_3mf(os.path.join(ordner, 'b_anzahl.3mf'), [(s('boden'), 1, 1), (s('deckel'), 4, 1)])
    stl_zu_3mf(os.path.join(ordner, 'c_ueberlauf.3mf'), [(s('gross'), 8, 1)])
    stl_zu_3mf(os.path.join(ordner, 'e_filament.3mf'), [(s('boden'), 1, 1), (s('deckel'), 4, 2)])
    # voll: Assemble-Listen
    listen = {
        'd_je_platte': [('Boden', True, [('boden', 1, 1)]), ('Deckel', True, [('deckel', 4, 1)])],
        'g_eine_platte': [('Projekt', True, [('boden', 1, 1), ('deckel', 4, 2)])],
        'c2_ueberlauf_liste': [('Platte 1', True, [('gross', 8, 1)])],
    }
    for name, platten in listen.items():
        with open(os.path.join(ordner, f'{name}.json'), 'w', encoding='utf-8') as h:
            json.dump(assemble_liste(platten, ordner), h, indent=1, ensure_ascii=False)
    # schlank H2C: Düsenplan mit "teile" (je Teil eigenes Objekt), gleich große Düsen links + rechts Lager 1
    duesen = [{'seite': 'links', 'platz': 0, 'durchmesser': 0.4}, {'seite': 'rechts', 'platz': 1, 'durchmesser': 0.4}]
    plaene = {
        'h2c_zwei': [('boden', 1), ('deckel', 2)],
        'h2c_anzahl': [('boden', 1)] + [('deckel', 2)] * 4,
    }
    for name, teile in plaene.items():
        plan = {'modus': 'je_filament', 'duesen': duesen, 'teile_einzeln': True,
                'teile': [{'datei': os.path.abspath(s(t)), 'filament': f} for t, f in teile]}
        with open(os.path.join(ordner, f'{name}.json'), 'w', encoding='utf-8') as h:
            json.dump(plan, h, indent=1, ensure_ascii=False)
    print('vorbereitet:', ', '.join(sorted(os.listdir(ordner))))


# ---------------------------------------------------------------------------------------------------------------
# Auswerten
# ---------------------------------------------------------------------------------------------------------------
def meta(el):
    return {m.get('key'): m.get('value') for m in el.findall('metadata')}


def werkzeuge_je_objekt(gcode):
    """G-Code einer Platte -> {label_id: {Filament (1-basiert), ...}}: aktives Werkzeug (T<n> bzw. M620 S<n>A, n < 255) beim Drucken
    zwischen „; start printing object, unique label id: N“ und „; stop printing object“."""
    werkzeug, obj, je = None, None, {}
    for z in gcode.splitlines():
        m = re.match(r'T(\d+)\b', z) or re.match(r'M620 S(\d+)A', z)  # X1C mit einem Filament: nur M620 S0A
        if m and int(m.group(1)) < 255:
            werkzeug = int(m.group(1)) + 1
        elif z.startswith('; start printing object, unique label id:'):
            obj = z.rsplit(':', 1)[1].strip()
        elif z.startswith('; stop printing object'):
            obj = None
        elif werkzeug is not None and re.match(r'G[123] .*E\d', z):
            je.setdefault(obj if obj is not None else 'ohne', set()).add(werkzeug)
    return je


def lies_3mf(pfad):
    """-> (platten, gcode_dateien); platten = [{nr, objekte: [(name, filament)], filamente: [id:g]}].
    Filament je Objekt aus dem G-Code (Werkzeug beim Drucken des Objekts), Objekte aus slice_info.config."""
    with zipfile.ZipFile(pfad) as z:
        namen = z.namelist()
        gcodes = sorted(n for n in namen if re.fullmatch(r'Metadata/plate_\d+\.gcode', n))
        platten = []
        if 'Metadata/slice_info.config' in namen:
            si = ET.fromstring(z.read('Metadata/slice_info.config'))
            for p in si.findall('plate'):
                m = meta(p)
                g = f'Metadata/plate_{m.get("index")}.gcode'
                je = werkzeuge_je_objekt(z.read(g).decode('utf-8', 'replace')) if g in namen else {}
                obs = [o for o in p.findall('object') if o.get('skipped', 'false') != 'true']
                if len(obs) == 1 and obs[0].get('identify_id') not in je:  # ein Objekt: Bambu schreibt keine Marken
                    je[obs[0].get('identify_id')] = je.get('ohne', set())
                objekte = [(o.get('name'), '+'.join(str(f) for f in sorted(je.get(o.get('identify_id'), ()))) or '?')
                           for o in obs]
                fil = [f"{f.get('id')}:{float(f.get('used_g') or 0):.1f}g" for f in p.findall('filament')]
                platten.append({'nr': m.get('index'), 'objekte': objekte, 'filamente': fil})
    return platten, gcodes


def kurz_objekte(objekte):
    """[(boden_1, 1), (deckel_1, 2), (deckel_2, 2)] -> 'boden×1(F1), deckel×2(F2)'."""
    zaehl = {}
    for name, f in objekte:
        basis = re.sub(r'(_\d+|\.stl)+$', '', name or '?')
        zaehl[(basis, f)] = zaehl.get((basis, f), 0) + 1
    return ', '.join(f'{b}×{n}(F{f})' for (b, f), n in zaehl.items())


def auswerten(ordner_liste, bericht):
    zeilen = ['| Variante | Probe | Aufruf (Kurz) | Exit | Platten | Objekte je Platte (Filament) | Filament je Platte |'
              ' Meldung |', '|---|---|---|---|---|---|---|---|']
    for ordner in ordner_liste:
        for probe in sorted(glob.glob(os.path.join(ordner, '*', 'exit.txt'))):
            d = os.path.dirname(probe)
            name = os.path.basename(d)
            exitc = open(probe).read().strip()
            variante = open(os.path.join(d, 'variante.txt')).read().strip() if os.path.exists(
                os.path.join(d, 'variante.txt')) else os.path.basename(ordner)
            kurz = open(os.path.join(d, 'kurz.txt')).read().strip() if os.path.exists(os.path.join(d, 'kurz.txt')) else ''
            log = open(os.path.join(d, 'slice.log'), errors='replace').read() if os.path.exists(
                os.path.join(d, 'slice.log')) else ''
            meldung = ''
            for z in log.splitlines():
                if (re.search(r'FEHLER|error|Error|failed|Hinweis|passen nicht', z) and 'BOOST' not in z
                        and not re.search(r'pre_start_fan_time|Invalid T command \(T(6|10)', z)):
                    meldung = z.strip()[:160]
                    if 'FEHLER' in z or 'failed' in z:
                        break
            res = os.path.join(d, 'result.json')
            if os.path.exists(res):
                try:
                    r = json.load(open(res))
                    if r.get('return_code', 0) != 0 or r.get('error_string'):
                        meldung = f"result.json: {r.get('return_code')} {r.get('error_string', '')}"[:160]
                except ValueError:
                    pass
            dateien = sorted(glob.glob(os.path.join(d, '*.gcode.3mf')))
            if not dateien:
                zeilen.append(f'| {variante} | {name} | {kurz} | {exitc} | 0 | – | – | {meldung.replace("|", "/")} |')
                continue
            alle_platten, objekte_txt, fil_txt = 0, [], []
            for datei in dateien:
                try:
                    platten, gcodes = lies_3mf(datei)
                except (zipfile.BadZipFile, ET.ParseError) as e:
                    objekte_txt.append(f'{os.path.basename(datei)}: unlesbar ({e})')
                    continue
                pre = f'{os.path.basename(datei).split(".")[0]}: ' if len(dateien) > 1 else ''
                alle_platten += len(gcodes)
                for p in platten:
                    objekte_txt.append(f'{pre}P{p["nr"]}: {kurz_objekte(p["objekte"])}')
                    fil_txt.append(f'{pre}P{p["nr"]}: {" ".join(p["filamente"])}')
            zeilen.append(f'| {variante} | {name} | {kurz} | {exitc} | {alle_platten} | {"<br>".join(objekte_txt)} | '
                          f'{"<br>".join(fil_txt)} | {meldung.replace("|", "/")} |')
    text = '## Mehrteil-Probe (E53): mehrere Modelldateien, Anzahl, Platten, Filament je Teil\n\n' + '\n'.join(zeilen) + '\n'
    with open(bericht, 'w', encoding='utf-8') as h:
        h.write(text)
    print(text)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'vorbereiten':
        vorbereiten(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'stl3mf':
        stl_zu_3mf(sys.argv[2], [tuple(a.rsplit(':', 2)) for a in sys.argv[3:]])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'auswerten':
        auswerten(sys.argv[2:3] + sys.argv[4:], sys.argv[3])
    else:
        sys.exit(__doc__)
