#!/usr/bin/env python3
"""Testmodelle für die Orca-Probe erzeugen (selbst erzeugt, keine Fremdlizenz). Nur Standardbibliothek.

Aufruf: modelle.py <ziel-ordner>
  wuerfel.stl   Würfel 20 mm (12 Dreiecke)
  mittel.stl    Pilz, rund 120 000 Dreiecke (~6 MB)
  gross.stl     Pilz, rund 1,9 Mio. Dreiecke (~96 MB), braucht Stützen unter dem Hut
  farben2.3mf, farben4.3mf, farben5.3mf   2/4/5 Würfel 15 mm nebeneinander, Würfel n mit Filament n
  farben2p.3mf, farben4p.3mf              dasselbe mit Plattenblock (Lage aus der Datei, kein Anordnen)
  farben3.3mf, farben13p.3mf   drei Würfel (Filament 1–3); zwei Würfel mit Filament 1 und 3, mit Plattenblock (pp2)
  stuetze.3mf   T-Stück (Säule 10 x 10 x 12, Platte 40 x 10 x 3 darauf, ragt beidseits 15 mm über): braucht Stützen
  gemalt.3mf    Würfel 15 mm mit Filament 1, Deckfläche mit Filament 2 gemalt (paint_color)
pp4 (eigener Schreiber unten, schreibe_pp4):
  gemalt3.3mf       Würfel 15 mm (Filament 1), Deckfläche mit Filament 2 und die Seite +X mit Filament 3 gemalt
  gemalt_stuetze.3mf  T-Stück aus Säule und drei Plattenstücken; nur die Unterseite des linken Arms trägt gemalte
                    Stützen (paint_supports erzwingen). Dazu stuetze_pp4.3mf (ohne Bemalung), gemalt_sperre.3mf
                    (linker Arm gesperrt), stuetze_objekt.3mf (gemalt, Stützfilament 2 am Objekt)
  gemalt_naht.3mf   Quader 20 mm, auf der Seite +X ein 4 mm breiter Streifen mit gemalter Naht (paint_seam erzwingen);
                    naht_ohne.3mf derselbe Quader ohne Bemalung
  modifier.3mf      ein Objekt aus Teil A (Filament 1) und Teil B (Filament 2) nebeneinander, dazu ein Modifier ohne
                    eigenes Filament (Fülldichte 50 %) in Teil B
  ereignis.3mf      Würfel 20 mm (Filament 1) mit Ereignissen in der Datei: Pause 4,0 mm, Filamentwechsel auf 2 ab 10,0 mm
  ereignis_p2.3mf   derselbe Würfel, die Ereignisse gehören zu Platte 2
pp5:
  stuetze.stl       T-Stück als STL (Säule 10 x 10 x 12, darauf Platte 40 x 10 x 3, ragt beidseits 15 mm über): braucht
                    Stützen; als STL ordnen beide Programme gleich an (Vergleich mit dem amtlichen Programm)
Die übrigen 3MF schreibt der vorhandene Erzeuger skripte/mehrfarbig_3mf.py (gemeinsam genutzt, unverändert).
"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'skripte'))
sys.dont_write_bytecode = True  # kein __pycache__ in skripte/ anlegen
import mehrfarbig_3mf  # noqa: E402

ziel = sys.argv[1]
os.makedirs(ziel, exist_ok=True)

# ---------- Würfel ----------
v = [(0, 0, 0), (20, 0, 0), (20, 20, 0), (0, 20, 0), (0, 0, 20), (20, 0, 20), (20, 20, 20), (0, 20, 20)]
f = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7), (0, 1, 5), (0, 5, 4), (1, 2, 6), (1, 6, 5), (2, 3, 7), (2, 7, 6),
     (3, 0, 4), (3, 4, 7)]
with open(os.path.join(ziel, 'wuerfel.stl'), 'wb') as d:
    d.write(b'\0' * 80 + struct.pack('<I', len(f)))
    for a, b, c in f:
        d.write(struct.pack('<3f', 0, 0, 0))
        for i in (a, b, c):
            d.write(struct.pack('<3f', *v[i]))
        d.write(b'\0\0')


# ---------- Pilz als Rotationskörper (wie skripte/testmodelle.py) ----------
def pilz(datei, nt, nz):
    h = 50.0

    def radius(z):
        if z <= 28:
            return 10.0
        if z <= 36:
            return 10.0 + (z - 28) / 8 * 30.0
        t = min((z - 36) / 14, 1.0)
        return 40.0 * math.sqrt(max(1 - t * t, 0.0))

    zs = [h * i / nz for i in range(nz)]
    cos_t = [math.cos(2 * math.pi * j / nt) for j in range(nt)]
    sin_t = [math.sin(2 * math.pi * j / nt) for j in range(nt)]
    welle = [1 + 0.02 * math.sin(24 * 2 * math.pi * j / nt) for j in range(nt)]
    ringe = []
    for z in zs:
        r = radius(z)
        ringe.append([(r * welle[j] * cos_t[j], r * welle[j] * sin_t[j], z) for j in range(nt)])
    n_drei = 2 * nt * (nz - 1) + 2 * nt
    pack = struct.Struct('<12fH').pack
    with open(datei, 'wb') as o:
        o.write(b'printpi Testmodell Pilz'.ljust(80, b'\0') + struct.pack('<I', n_drei))
        puffer = []

        def dreieck(a, b, c):
            puffer.append(pack(0, 0, 0, *a, *b, *c, 0))
            if len(puffer) >= 100000:
                o.write(b''.join(puffer))
                puffer.clear()

        unten, spitze = (0.0, 0.0, 0.0), (0.0, 0.0, h)
        for j in range(nt):
            k = (j + 1) % nt
            dreieck(unten, ringe[0][k], ringe[0][j])
            for i in range(nz - 1):
                a, b, c, d = ringe[i][j], ringe[i][k], ringe[i + 1][k], ringe[i + 1][j]
                dreieck(a, b, c)
                dreieck(a, c, d)
            dreieck(ringe[-1][j], ringe[-1][k], spitze)
        o.write(b''.join(puffer))
    print(f'{os.path.basename(datei)}: {n_drei} Dreiecke, {os.path.getsize(datei) / 1e6:.1f} MB')


pilz(os.path.join(ziel, 'mittel.stl'), 300, 200)
pilz(os.path.join(ziel, 'gross.stl'), 1200, 800)


def mit_platte(quelle, datei, anzahl):
    """Kopie der 3MF mit Plattenblock in Metadata/model_settings.config (Platte 1 mit allen Objekten). Damit
    übernehmen printpi-slicer und das amtliche Programm die Lage aus der Datei, statt neu anzuordnen.
    Objekt n hat in mehrfarbig_3mf.py die Kennung 2n (Netz 2n-1)."""
    import zipfile
    block = ['  <plate>', '    <metadata key="plater_id" value="1"/>', '    <metadata key="plater_name" value=""/>',
             '    <metadata key="locked" value="false"/>']
    for n in range(1, anzahl + 1):
        block += ['    <model_instance>', f'      <metadata key="object_id" value="{2 * n}"/>',
                  '      <metadata key="instance_id" value="0"/>', f'      <metadata key="identify_id" value="{100 + n}"/>',
                  '    </model_instance>']
    block.append('  </plate>')
    with zipfile.ZipFile(quelle) as ein, zipfile.ZipFile(datei, 'w', zipfile.ZIP_DEFLATED) as aus:
        for name in ein.namelist():
            daten = ein.read(name)
            if name == 'Metadata/model_settings.config':
                text = daten.decode('utf-8')
                assert '</config>' in text
                daten = text.replace('</config>', '\n'.join(block) + '\n</config>').encode('utf-8')
            aus.writestr(name, daten)


for n in (2, 4, 5):
    mehrfarbig_3mf.schreibe(os.path.join(ziel, f'farben{n}.3mf'), [[(0, 0, 0, 15, 15, 15, i)] for i in range(1, n + 1)])
for n in (2, 4):
    mit_platte(os.path.join(ziel, f'farben{n}.3mf'), os.path.join(ziel, f'farben{n}p.3mf'), n)
# ---------- pp2: Düsenfälle ----------
mehrfarbig_3mf.schreibe(os.path.join(ziel, 'farben3.3mf'), [[(0, 0, 0, 15, 15, 15, i)] for i in range(1, 4)])
mehrfarbig_3mf.schreibe(os.path.join(ziel, 'farben13.3mf'), [[(0, 0, 0, 15, 15, 15, i)] for i in (1, 3)])
mit_platte(os.path.join(ziel, 'farben13.3mf'), os.path.join(ziel, 'farben13p.3mf'), 2)
mehrfarbig_3mf.schreibe(os.path.join(ziel, 'stuetze.3mf'), [[(15, 0, 0, 25, 10, 12, 1), (0, 0, 12, 40, 10, 15, 1)]])


def male_deckflaeche(quelle, datei, farbe):
    """Kopie der 3MF, in der die Dreiecke der Deckfläche (alle Ecken auf der größten Höhe) das Attribut paint_color
    tragen. Kodierung wie TriangleSelector::serialize: ungeteiltes Dreieck, Filament 1 = "4", 2 = "8", 3 = "0C", 4 = "1C"."""
    import re
    import zipfile
    with zipfile.ZipFile(quelle) as ein, zipfile.ZipFile(datei, 'w', zipfile.ZIP_DEFLATED) as aus:
        for name in ein.namelist():
            daten = ein.read(name)
            if name.endswith('.model'):
                text = daten.decode('utf-8')
                hoehen = [float(m) for m in re.findall(r'<vertex x="[^"]+" y="[^"]+" z="([^"]+)"/>', text)]
                oben = max(hoehen)

                def ersetze(m):
                    ecken = [int(m.group(i)) for i in (1, 2, 3)]
                    if all(hoehen[e] == oben for e in ecken):
                        ersetze.zahl += 1
                        return f'<triangle v1="{ecken[0]}" v2="{ecken[1]}" v3="{ecken[2]}" paint_color="{farbe}"/>'
                    return m.group(0)
                ersetze.zahl = 0
                text = re.sub(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"/>', ersetze, text)
                assert ersetze.zahl == 2, ersetze.zahl
                daten = text.encode('utf-8')
            aus.writestr(name, daten)


mehrfarbig_3mf.schreibe(os.path.join(ziel, 'gemalt_roh.3mf'), [[(0, 0, 0, 15, 15, 15, 1)]])
male_deckflaeche(os.path.join(ziel, 'gemalt_roh.3mf'), os.path.join(ziel, 'gemalt.3mf'), '8')
os.remove(os.path.join(ziel, 'gemalt_roh.3mf'))


# ---------- pp4: Bemalung (Farbe, Stützen, Naht), Modifier, Ereignisse in der Datei ----------
def quader(x0, y0, z0, x1, y1, z1):
    """Ecken und Dreiecke eines Quaders; Ecke i = 4·x + 2·y + z (wie mehrfarbig_3mf.DREIECKE)."""
    return [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)], list(mehrfarbig_3mf.DREIECKE)


def prisma(umriss, z0, z1):
    """Prisma über einem konvexen Umriss (gegen den Uhrzeigersinn). Dreiecke: je Kante zwei (Seite k = Dreiecke
    2k und 2k+1), danach Boden und Deckel als Fächer."""
    n = len(umriss)
    ecken = [(x, y, z0) for x, y in umriss] + [(x, y, z1) for x, y in umriss]
    drei = []
    for k in range(n):
        a, b = k, (k + 1) % n
        drei += [(a, b, n + b), (a, n + b, n + a)]
    for k in range(1, n - 1):
        drei.append((0, k + 1, k))
        drei.append((n, n + k, n + k + 1))
    return ecken, drei


def schreibe_pp4(datei, objekte, ereignisse=None, platte=True):
    """3MF im Aufbau von Bambu Studio / OrcaSlicer. objekte = Liste von dict(name, filament, pos=(x, y), teile=[...]),
    Teil = dict(netz=(ecken, dreiecke), filament=None|n, art='normal_part'|'modifier_part', einst={schlüssel: wert},
    farbe/stuetzen/naht={dreiecksnummer: kode}). Kode wie TriangleSelector::serialize für ein ungeteiltes Dreieck:
    Zustand 1 = "4", 2 = "8", 3 = "0C", 4 = "1C" (Farbe: Zustand = Filament; Stützen/Naht: 1 = erzwingen, 2 = sperren).
    ereignisse = (plattennummer, [dict(z, typ, filament, extra)]) -> Metadata/custom_gcode_per_layer.xml, typ wie
    CustomGCode::Type (0 ColorChange, 1 PausePrint, 2 ToolChange, 3 Template, 4 Custom)."""
    import zipfile
    from xml.sax.saxutils import quoteattr
    res, items, einst, block = [], [], [], []
    naechste = 1
    for n, o in enumerate(objekte, start=1):
        comps, parts = [], []
        for k, t in enumerate(o['teile'], start=1):
            ecken, drei = t['netz']
            v = ''.join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in ecken)
            tr = []
            for i, (a, b, c) in enumerate(drei):
                attr = ''
                for name, quelle in (('paint_color', 'farbe'), ('paint_supports', 'stuetzen'), ('paint_seam', 'naht')):
                    if i in t.get(quelle, {}):
                        attr += f' {name}="{t[quelle][i]}"'
                tr.append(f'<triangle v1="{a}" v2="{b}" v3="{c}"{attr}/>')
            res.append(f'<object id="{naechste}" type="model"><mesh><vertices>{v}</vertices><triangles>{"".join(tr)}</triangles>'
                       '</mesh></object>')
            comps.append(f'<component objectid="{naechste}" transform="1 0 0 0 1 0 0 0 1 0 0 0"/>')
            zeilen = [f'    <part id="{naechste}" subtype="{t.get("art", "normal_part")}">',
                      f'      <metadata key="name" value="teil_{k}"/>']
            if t.get('filament'):
                zeilen.append(f'      <metadata key="extruder" value="{t["filament"]}"/>')
            for key, wert in t.get('einst', {}).items():
                zeilen.append(f'      <metadata key="{key}" value="{wert}"/>')
            parts.append('\n'.join(zeilen) + '\n    </part>\n')
            naechste += 1
        oid = naechste
        naechste += 1
        res.append(f'<object id="{oid}" type="model"><components>{"".join(comps)}</components></object>')
        x, y = o.get('pos', (100 + (n - 1) * 30, 100))
        items.append(f'<item objectid="{oid}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0" printable="1"/>')
        zeilen = [f'  <object id="{oid}">', f'    <metadata key="name" value="{o.get("name", f"objekt_{n}")}"/>',
                  f'    <metadata key="extruder" value="{o.get("filament", 1)}"/>']
        for key, wert in o.get('einst', {}).items():
            zeilen.append(f'    <metadata key="{key}" value="{wert}"/>')
        einst.append('\n'.join(zeilen) + '\n' + ''.join(parts) + '  </object>\n')
        block += ['    <model_instance>', f'      <metadata key="object_id" value="{oid}"/>',
                  '      <metadata key="instance_id" value="0"/>', f'      <metadata key="identify_id" value="{100 + n}"/>',
                  '    </model_instance>']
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
        if ereignisse:
            nr, liste = ereignisse
            zeilen = ['<?xml version="1.0" encoding="utf-8"?>', '<custom_gcodes_per_layer>', '<plate>', f'<plate_info id="{nr}"/>']
            for e in liste:
                zeilen.append(f'<layer top_z="{e["z"]}" type="{e["typ"]}" extruder="{e.get("filament", 1)}" color="" '
                              f'extra={quoteattr(e.get("extra", ""))} gcode="{"tool_change" if e["typ"] == 2 else ""}"/>')
            zeilen += ['<mode value="MultiAsSingle"/>', '</plate>', '</custom_gcodes_per_layer>']
            z.writestr('Metadata/custom_gcode_per_layer.xml', '\n'.join(zeilen) + '\n')


def dreiecke_mit(netz, bedingung):
    """Nummern der Dreiecke, deren drei Ecken alle die Bedingung erfüllen."""
    ecken, drei = netz
    return [i for i, t in enumerate(drei) if all(bedingung(ecken[e]) for e in t)]


# Würfel 15 mm: Deckfläche Filament 2 ("8"), Seite +X Filament 3 ("0C")
n = quader(0, 0, 0, 15, 15, 15)
farbe = {i: '8' for i in dreiecke_mit(n, lambda e: e[2] == 15)}
farbe.update({i: '0C' for i in dreiecke_mit(n, lambda e: e[0] == 15)})
assert len(farbe) == 4, farbe
schreibe_pp4(os.path.join(ziel, 'gemalt3.3mf'), [dict(name='gemalt3', filament=1, teile=[dict(netz=n, farbe=farbe)])])

# T-Stück: Säule 10 x 10 x 12 in der Mitte, darauf drei Plattenstücke (links, Mitte, rechts) 3 mm dick.
# Gemalte Stützen nur unter dem linken Arm (Unterseite z = 12, x 0–15).
links = quader(0, 0, 12, 15, 10, 15)
stuetzen = {i: '4' for i in dreiecke_mit(links, lambda e: e[2] == 12)}
assert len(stuetzen) == 2, stuetzen


def t_stueck(datei, links_gemalt=None, einst=None):
    schreibe_pp4(os.path.join(ziel, datei),
                 [dict(name=datei[:-4], filament=1, einst=einst or {},
                       teile=[dict(netz=quader(15, 0, 0, 25, 10, 12)), dict(netz=links, stuetzen=links_gemalt or {}),
                              dict(netz=quader(15, 0, 12, 25, 10, 15)), dict(netz=quader(25, 0, 12, 40, 10, 15))])])


t_stueck('gemalt_stuetze.3mf', stuetzen)
t_stueck('stuetze_pp4.3mf')                                        # Gegenprobe ohne Bemalung
t_stueck('gemalt_sperre.3mf', {i: '8' for i in stuetzen})          # linker Arm: Stützen gesperrt
t_stueck('stuetze_objekt.3mf', stuetzen, {'support_filament': 2, 'support_interface_filament': 2})  # Stützfilament am Objekt

# Quader 20 mm mit Streifen y 8–12 auf der Seite +X: gemalte Naht (erzwingen). Umriss gegen den Uhrzeigersinn,
# Kante 2 ist der Streifen (20,8)–(20,12) -> Dreiecke 4 und 5.
n = prisma([(0, 0), (20, 0), (20, 8), (20, 12), (20, 20), (0, 20)], 0, 20)
naht = {i: '4' for i in dreiecke_mit(n, lambda e: e[0] == 20 and 8 <= e[1] <= 12)}
assert sorted(naht) == [4, 5], naht
schreibe_pp4(os.path.join(ziel, 'gemalt_naht.3mf'), [dict(name='gemalt_naht', filament=1, teile=[dict(netz=n, naht=naht)])])
schreibe_pp4(os.path.join(ziel, 'naht_ohne.3mf'), [dict(name='naht_ohne', filament=1, teile=[dict(netz=n)])])

# Ein Objekt (Filament 1) aus Teil A (erbt Filament 1) und Teil B (Filament 2), 5 mm Abstand; Modifier ohne Filament in B.
schreibe_pp4(os.path.join(ziel, 'modifier.3mf'),
             [dict(name='modifier', filament=1,
                   teile=[dict(netz=quader(0, 0, 0, 15, 15, 10)), dict(netz=quader(20, 0, 0, 35, 15, 10), filament=2),
                          dict(netz=quader(22, 2, 2, 33, 13, 8), art='modifier_part', einst={'sparse_infill_density': '50%'})])])

# Würfel 20 mm mit Ereignissen in der Datei (Platte 1 bzw. Platte 2)
liste = [dict(z=4.0, typ=1), dict(z=10.0, typ=2, filament=2)]
for name, nr in (('ereignis.3mf', 1), ('ereignis_p2.3mf', 2)):
    schreibe_pp4(os.path.join(ziel, name), [dict(name='ereignis', filament=1, teile=[dict(netz=quader(0, 0, 0, 20, 20, 20))])],
                 ereignisse=(nr, liste))
# ---------- pp5: T-Stück als STL (zwei geschlossene Quader, die sich bei z = 12 berühren) ----------
with open(os.path.join(ziel, 'stuetze.stl'), 'wb') as d:
    teile = [quader(15, 0, 0, 25, 10, 12), quader(0, 0, 12, 40, 10, 15)]
    d.write(b'printpi Testmodell T-Stueck'.ljust(80, b'\0') + struct.pack('<I', sum(len(t[1]) for t in teile)))
    for ecken, drei in teile:
        for a, b, c in drei:
            d.write(struct.pack('<3f', 0, 0, 0))
            for i in (a, b, c):
                d.write(struct.pack('<3f', *ecken[i]))
            d.write(b'\0\0')
print('Modelle in', ziel)
