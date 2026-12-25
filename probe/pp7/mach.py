#!/usr/bin/env python3
"""Probe-Dateien für pp7 erzeugen: Bambu-3MF mit Höhenbereich, Schichthöhen-Profil, Ereignissen je Schicht, Platten.

Aufruf: python3 -I probe/pp7/mach.py <Zielordner>      schreibt alle Dateien der pp7-Probe (siehe DATEIEN)
Als Modul: schreibe(ziel, objekte, platten=…, bereiche=…, profile=…, ereignisse=…).
Selbst erzeugt (Quader), keine Fremdlizenz. Echte, in Bambu Studio gespeicherte Dateien ersetzt das nicht.

Formate wie der 3MF-Leser von Bambu Studio sie liest (bbs_3mf.cpp):
- Metadata/layer_config_ranges.xml: <objects><object id="N"><range min_z max_z><option opt_key="…">Wert</option>
- Metadata/layer_heights_profile.txt: object_id=N|z;h;z;h;…   (N = laufende Nummer des Objekts in der Datei, ab 1)
- Metadata/custom_gcode_per_layer.xml: je Platte <layer top_z type extruder color extra gcode/> und <mode value/>;
  type 0 ColorChange, 1 PausePrint, 2 ToolChange, 3 Template, 4 Custom
- Metadata/model_settings.config: <plate> mit plater_id, Einstellungen (print_sequence …) und <model_instance>
"""
import json
import sys
import zipfile
from pathlib import Path
from xml.sax.saxutils import quoteattr

DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))  # Ecke i = 4·x + 2·y + z
TYP = {"ColorChange": 0, "PausePrint": 1, "ToolChange": 2, "Template": 3, "Custom": 4}
PLATTEN_ABSTAND = 1.2      # Platte n liegt um Breite·1,2 versetzt (Bambu Studio, PartPlate.cpp)
BETT = 256.0               # X1C


def netz(b, t, h):
    punkte = [(x, y, z) for x in (0, b) for y in (0, t) for z in (0, h)]
    v = "".join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in punkte)
    tr = "".join(f'<triangle v1="{a}" v2="{c}" v3="{e}"/>' for a, c, e in DREIECKE)
    return f"<mesh><vertices>{v}</vertices><triangles>{tr}</triangles></mesh>"


def schreibe(ziel, objekte, platten=None, bereiche=None, profile=None, ereignisse=None, modus="SingleExtruder"):
    """objekte: [(b, t, h, x, y, filament)], Objekt n = laufende Nummer n (ab 1); x/y = Ecke vorn links auf dem Bett.
    platten: [{"objekte": [n, …], "werte": {"print_sequence": "by object", …}}] (Platte 1, 2, …)
    bereiche: {n: [(z_von, z_bis, {Schlüssel: Wert})]}, profile: {n: [z, h, z, h, …]}
    ereignisse: {Platte: [(z, Typ, Filament, Text)]}
    """
    res, items, einst = [], [], []
    for i, (b, t, h, x, y, fil) in enumerate(objekte, start=1):
        res.append(f'<object id="{i}" type="model">{netz(b, t, h)}</object>')
        items.append(f'<item objectid="{i}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0" printable="1"/>')
        einst.append(f'  <object id="{i}">\n    <metadata key="name" value="teil_{i}"/>\n'
                     f'    <metadata key="extruder" value="{fil}"/>\n  </object>\n')
    for p, platte in enumerate(platten or [], start=1):
        werte = "".join(f'    <metadata key="{k}" value={quoteattr(str(w))}/>\n' for k, w in platte.get("werte", {}).items())
        inst = "".join(f'    <model_instance>\n      <metadata key="object_id" value="{n}"/>\n'
                       f'      <metadata key="instance_id" value="0"/>\n'
                       f'      <metadata key="identify_id" value="{100 + n}"/>\n    </model_instance>\n'
                       for n in platte["objekte"])
        einst.append(f'  <plate>\n    <metadata key="plater_id" value="{p}"/>\n    <metadata key="plater_name" value=""/>\n'
                     f'    <metadata key="locked" value="false"/>\n{werte}{inst}  </plate>\n')
    modell = ('<?xml version="1.0" encoding="UTF-8"?>\n<model unit="millimeter" xml:lang="en-US" '
              'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" '
              'xmlns:BambuStudio="http://schemas.bambulab.com/package/2021">\n'
              ' <metadata name="Application">BambuStudio-02.09.02.65</metadata>\n'
              ' <metadata name="BambuStudio:3mfVersion">1</metadata>\n'
              f' <resources>{"".join(res)}</resources>\n <build>{"".join(items)}</build>\n</model>\n')
    with zipfile.ZipFile(ziel, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0" encoding="UTF-8"?>\n<Types xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/'
                   'vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/'
                   'vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr("_rels/.rels", '<?xml version="1.0" encoding="UTF-8"?>\n<Relationships xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel-1" '
                   'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
        z.writestr("3D/3dmodel.model", modell)
        z.writestr("Metadata/model_settings.config",
                   '<?xml version="1.0" encoding="UTF-8"?>\n<config>\n' + "".join(einst) + "</config>\n")
        if bereiche:
            t = '<?xml version="1.0" encoding="utf-8"?>\n<objects>\n'
            for n, liste in sorted(bereiche.items()):
                t += f' <object id="{n}">\n'
                for von, bis, werte in liste:
                    t += f'  <range min_z="{von}" max_z="{bis}">\n'
                    t += "".join(f'   <option opt_key="{k}">{w}</option>\n' for k, w in werte.items())
                    t += "  </range>\n"
                t += " </object>\n"
            z.writestr("Metadata/layer_config_ranges.xml", t + "</objects>\n")
        if profile:
            z.writestr("Metadata/layer_heights_profile.txt",
                       "".join(f"object_id={n}|" + ";".join(str(w) for w in werte) + "\n" for n, werte in sorted(profile.items())))
        if ereignisse:
            t = '<?xml version="1.0" encoding="utf-8"?>\n<custom_gcodes_per_layer>\n'
            for p, liste in sorted(ereignisse.items()):
                t += f'<plate>\n<plate_info id="{p}"/>\n'
                for hoehe, typ, fil, text in liste:
                    t += f'<layer top_z="{hoehe}" type="{TYP[typ]}" extruder="{fil}" color="" extra={quoteattr(text)} gcode=""/>\n'
                t += f'<mode value="{modus}"/>\n</plate>\n'
            z.writestr("Metadata/custom_gcode_per_layer.xml", t + "</custom_gcodes_per_layer>\n")


def ereignis_json(ziel, liste, modus=None):
    """Ereignisse für --ereignisse (Format von Bambu Studio). liste: [(z, Typ, Filament, Text)]."""
    daten = {"gcodes": [{"type": typ, "print_z": hoehe, "extruder": fil, "color": "", "extra": text}
                        for hoehe, typ, fil, text in liste]}
    if modus:
        daten["mode"] = modus
    Path(ziel).write_text(json.dumps(daten, indent=1) + "\n", encoding="utf-8")


# Schichthöhen-Profil für einen 20 mm hohen Würfel: 0,2 → 0,08 → 0,28 (Paare Höhe z; Schichthöhe)
PROFIL = [0, 0.2, 0.2, 0.2, 5, 0.2, 8, 0.08, 12, 0.08, 15, 0.28, 20, 0.28]
WUERFEL = (20, 20, 20, 118, 118, 1)
P2X = BETT * PLATTEN_ABSTAND        # Ursprung von Platte 2 (zwei Platten = zwei Spalten)


def alle(ordner):
    o = Path(ordner)
    o.mkdir(parents=True, exist_ok=True)
    schreibe(o / "wuerfel.3mf", [WUERFEL])
    schreibe(o / "bereich.3mf", [(20, 20, 40, 118, 118, 1)], bereiche={1: [(10, 20, {"layer_height": "0.1"})]})
    schreibe(o / "profil.3mf", [WUERFEL], profile={1: PROFIL})
    schreibe(o / "profil_platte.3mf", [WUERFEL], profile={1: PROFIL}, platten=[{"objekte": [1]}])
    schreibe(o / "pause_in_datei.3mf", [WUERFEL], ereignisse={1: [(5.0, "PausePrint", 1, "")]})
    schreibe(o / "zwei.3mf", [(20, 20, 20, 50, 118, 1), (20, 20, 20, 190, 118, 1)])
    schreibe(o / "nacheinander.3mf", [(20, 20, 20, 50, 118, 1), (20, 20, 20, 190, 118, 1)],
             platten=[{"objekte": [1, 2], "werte": {"print_sequence": "by object"}}])
    schreibe(o / "plattentyp.3mf", [WUERFEL], platten=[{"objekte": [1], "werte": {"bed_type": "Textured PEI Plate"}}])
    # Zwei Platten: Platte 1 Würfel 20 mm, Platte 2 Quader 10 mm hoch; Ereignisse in der Datei: 1 auf Platte 1, 2 auf Platte 2
    schreibe(o / "platten.3mf", [(20, 20, 20, 100, 100, 1), (30, 30, 10, P2X + 113, 113, 1)],
             platten=[{"objekte": [1]}, {"objekte": [2]}],
             ereignisse={1: [(4.0, "PausePrint", 1, "")], 2: [(3.0, "PausePrint", 1, ""), (6.0, "PausePrint", 1, "")]})
    # Zwei Platten mit je zwei Würfeln (Filament 1 und 2) für die Turm-Lage je Platte
    schreibe(o / "platten_turm.3mf",
             [(20, 20, 10, 60, 150, 1), (20, 20, 10, 120, 150, 2), (20, 20, 10, P2X + 60, 150, 1), (20, 20, 10, P2X + 120, 150, 2)],
             platten=[{"objekte": [1, 2]}, {"objekte": [3, 4]}])
    ereignis_json(o / "pause5.json", [(5.0, "PausePrint", 1, "")])
    ereignis_json(o / "pause25.json", [(25.0, "PausePrint", 1, "")])
    ereignis_json(o / "eigen8.json", [(8.0, "Custom", 1, "M117 PP7")])
    ereignis_json(o / "wechsel10.json", [(10.0, "ToolChange", 2, "")], modus="MultiAsSingle")
    ereignis_json(o / "wechsel10_f3.json", [(10.0, "ToolChange", 3, "")], modus="MultiAsSingle")
    ereignis_json(o / "leer.json", [])
    (o / "kaputt.json").write_text('{"gcodes": [{"type": "PausePrint"', encoding="utf-8")
    return o


if __name__ == "__main__":
    print("geschrieben:", sorted(p.name for p in alle(sys.argv[1]).iterdir()))
