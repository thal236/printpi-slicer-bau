#!/usr/bin/env python3
"""Testmodelle als Bambu-3MF (BambuStudio:3mfVersion, damit Metadata/model_settings.config gelesen wird).

Aufruf: mehrfarbig_3mf.py <ziel.3mf> [anzahl=4]        Würfel 15 mm nebeneinander, Würfel n = Objekt mit Filament n
        mehrfarbig_3mf.py <ziel.3mf> tuerme [anzahl=2]  Objekte aus Block 15 x 15 x 10 (Teil 1) und Deckplatte 1,2 mm
                                                        oben (Teil 2); Filament je Teil legt der Düsenplan fest
Als Modul: schreibe(ziel, objekte), objekte = Liste von Objekten, Objekt = Liste von Teilen (x0, y0, z0, x1, y1, z1,
filament). Je Teil ein Netz-Objekt, zusammengefasst über <components> (wie Bambu Studio).
Selbst erzeugt, keine Fremdlizenz.
"""
import sys
import zipfile

DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))  # Ecke i = 4·x + 2·y + z


def schreibe(ziel, objekte):
    # Wie Bambu Studio selbst: je Teil ein Netz-Objekt, das Objekt fasst sie als <components> zusammen; in
    # model_settings.config verweist <part id> auf das Netz-Objekt (bbs_3mf.cpp _generate_volumes_new).
    res, items, einst = [], [], []
    naechste = 1
    for n, teile in enumerate(objekte, start=1):
        comps, parts = [], []
        for k, (x0, y0, z0, x1, y1, z1, fil) in enumerate(teile, start=1):
            punkte = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
            v = ''.join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in punkte)
            t = ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in DREIECKE)
            res.append(f'<object id="{naechste}" type="model"><mesh><vertices>{v}</vertices><triangles>{t}</triangles>'
                       '</mesh></object>')
            comps.append(f'<component objectid="{naechste}" transform="1 0 0 0 1 0 0 0 1 0 0 0"/>')
            parts.append(f'    <part id="{naechste}" subtype="normal_part">\n'
                         f'      <metadata key="name" value="teil_{k}"/>\n'
                         f'      <metadata key="extruder" value="{fil}"/>\n    </part>\n')
            naechste += 1
        oid = naechste
        naechste += 1
        res.append(f'<object id="{oid}" type="model"><components>{"".join(comps)}</components></object>')
        items.append(f'<item objectid="{oid}" transform="1 0 0 0 1 0 0 0 1 {100 + (n - 1) * 25} 100 0" printable="1"/>')
        einst.append(f'  <object id="{oid}">\n    <metadata key="name" value="objekt_{n}"/>\n'
                     f'    <metadata key="extruder" value="{teile[0][6]}"/>\n' + ''.join(parts) + '  </object>\n')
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


def tuerme(anzahl):
    return [[(0, 0, 0, 15, 15, 10, 1), (0, 0, 10, 15, 15, 11.2, 2)] for _ in range(anzahl)]


if __name__ == '__main__':
    ziel = sys.argv[1]
    if len(sys.argv) > 2 and sys.argv[2] == 'tuerme':
        anzahl = int(sys.argv[3]) if len(sys.argv) > 3 else 2
        schreibe(ziel, tuerme(anzahl))
    else:
        anzahl = int(sys.argv[2]) if len(sys.argv) > 2 else 4
        schreibe(ziel, [[(0, 0, 0, 15, 15, 15, i)] for i in range(1, anzahl + 1)])
    print('geschrieben:', ziel, anzahl)
