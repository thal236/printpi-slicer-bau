#!/usr/bin/env python3
"""Testmodell für den pp3-Vergleich „H2C mehrfarbig ohne --duesen“ (Rückfall-Pfad von Patch 0002).

Aufruf: mehrfarbig_3mf.py <ziel.3mf> [anzahl=4]

Bambu-3MF (BambuStudio:3mfVersion, damit Metadata/model_settings.config gelesen wird) mit <anzahl> Würfeln
15 mm nebeneinander, Würfel n als eigenes Objekt mit Filament n (Objekt-Metadaten "extruder"). Selbst erzeugt,
keine Fremdlizenz.
"""
import sys
import zipfile

ziel = sys.argv[1]
anzahl = int(sys.argv[2]) if len(sys.argv) > 2 else 4
A = 15.0
ECKEN = [(x, y, z) for x in (0, A) for y in (0, A) for z in (0, A)]  # Ecke i = 4·x + 2·y + z
DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))

punkte = ''.join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in ECKEN)
tri = ''.join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in DREIECKE)
objekte = ''.join(f'<object id="{i}" type="model"><mesh><vertices>{punkte}</vertices><triangles>{tri}</triangles>'
                  '</mesh></object>' for i in range(1, anzahl + 1))
items = ''.join(f'<item objectid="{i}" transform="1 0 0 0 1 0 0 0 1 {100 + (i - 1) * 25} 100 0" printable="1"/>'
                for i in range(1, anzahl + 1))
modell = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" '
          'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
          'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021">\n'
          ' <metadata name="Application">BambuStudio-02.09.02.65</metadata>\n'
          ' <metadata name="BambuStudio:3mfVersion">1</metadata>\n'
          f' <resources>{objekte}</resources>\n <build>{items}</build>\n</model>\n')
einstellungen = ('<?xml version="1.0" encoding="UTF-8"?>\n<config>\n'
                 + ''.join(f'  <object id="{i}">\n    <metadata key="name" value="wuerfel_{i}"/>\n'
                           f'    <metadata key="extruder" value="{i}"/>\n  </object>\n' for i in range(1, anzahl + 1))
                 + '</config>\n')
with zipfile.ZipFile(ziel, 'w', zipfile.ZIP_DEFLATED) as z:
    z.writestr('[Content_Types].xml', '<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.'
               'openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/'
               'vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/'
               'vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
    z.writestr('_rels/.rels', '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.'
               'openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel-1" '
               'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    z.writestr('3D/3dmodel.model', modell)
    z.writestr('Metadata/model_settings.config', einstellungen)
print('geschrieben:', ziel, anzahl, 'Würfel')
