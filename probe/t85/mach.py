"""Probefälle für printpi T85 „Modell anpassen“ erzeugen (läuft lokal mit dem printpi-Quelltext, nicht in Actions).

Aufruf: python3 probe/t85/mach.py <printpi-Ordner (mcp-bambu bzw. Worktree)> probe/t85
Schreibt die Modelle, einstellungen.json (Läufe mit Prozess-Abweichungen und Erwartung) und erwartet.json
(Lage je Objekt aus Platte 1, Mitte in mm) für skripte/probe.py.
"""
import json
import re
import struct
import sys
import zipfile
from pathlib import Path

W = Path(sys.argv[1]).resolve()
sys.path[:0] = [str(W / "backend")]
from bambu_web import modell_anpassen as ma  # noqa: E402
from bambu_web import modell_anpassen_lauf as lauf  # noqa: E402

object.__setattr__(lauf.settings, "modell_anpassen_grenze", "aus")
aus = Path(sys.argv[2])
aus.mkdir(parents=True, exist_ok=True)

# Ecke i = 4·x + 2·y + z (x, y, z ∈ {0, 1}); Dreiecke mit Normalen nach außen
DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))


def ecken(lo, hi):
    return [(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]


def quader(lo, hi):
    p = ecken(lo, hi)
    return [(p[a], p[b], p[c]) for a, b, c in DREIECKE]


def stl(pfad: Path, dreiecke):
    daten = bytearray(b"printpi probe".ljust(80, b" ")) + struct.pack("<I", len(dreiecke))
    for d in dreiecke:
        daten += struct.pack("<3f", 0, 0, 0)
        for punkt in d:
            daten += struct.pack("<3f", *punkt)
        daten += b"\0\0"
    pfad.write_bytes(bytes(daten))


# Würfel 20 mm und T-Form: Säule 10 × 10 × 20, Balken 50 × 10 × 4 oben (Arme je 20 mm frei = Überhang)
stl(aus / "wuerfel.stl", quader((0, 0, 0), (20, 20, 20)))
stl(aus / "t_form.stl", quader((20, 0, 0), (30, 10, 20.5)) + quader((0, 0, 20), (50, 10, 24)))


def dreimf_ohne_platte(pfad: Path, anzahl: int):
    """Schlichte 3MF (nur Kernformat, keine Bambu-Daten): anzahl Würfel 20 mm, alle an derselben Stelle."""
    punkte = "".join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in ecken((0, 0, 0), (20, 20, 20)))
    tri = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in DREIECKE)
    objekte = "".join(f'<object id="{i}" type="model"><mesh><vertices>{punkte}</vertices><triangles>{tri}'
                      "</triangles></mesh></object>" for i in range(1, anzahl + 1))
    items = "".join(f'<item objectid="{i}"/>' for i in range(1, anzahl + 1))
    with zipfile.ZipFile(pfad, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/'
                   'vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/'
                   'vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr("_rels/.rels", '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.'
                   'openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" '
                   'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
        z.writestr("3D/3dmodel.model", '<?xml version="1.0" encoding="UTF-8"?><model unit="millimeter" xml:lang="en-US" '
                   'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">'
                   f"<resources>{objekte}</resources><build>{items}</build></model>")


dreimf_ohne_platte(aus / "g_drei_ohne_platte.3mf", 3)

# Quader unter dem rechten Arm (lokal: Mitte des Objekts XY = 0, Arm rechts x 5…25), schneidet die Unterseite z = 20
ARM_RECHTS = {"objekt": 1, "x": 15, "y": 0, "z": 20, "groesse": {"x": 20, "y": 12, "z": 4}}
faelle = {
    "w_wuerfel": ("wuerfel.stl", {"drucker": "X1"}),
    "b_erhaben_gedreht": ("wuerfel.stl", {"drehen": {"z": 30}, "skalieren": 1.5, "drucker": "X1",
                                          "beschriftung": {"text": "AB", "hoehe": 7, "tiefe": 1, "art": "erhaben",
                                                           "seite": "oben"}}),
    "c_stuetzen_wuerfel": ("wuerfel.stl", {"drucker": "X1", "stuetzen": [
        {"art": "sperre", "objekt": 1, "x": 0, "y": 0, "z": 3, "groesse": {"x": 6, "y": 6, "z": 6}},
        {"art": "zwang", "objekt": 1, "x": 6, "y": 6, "z": 10, "groesse": {"x": 4, "y": 4, "z": 4}}]}),
    "d_zwang": ("t_form.stl", {"drucker": "X1", "stuetzen": [dict(ARM_RECHTS, art="zwang")]}),  # Standard nur_hier
    "d_zwang_zusaetzlich": ("t_form.stl", {"drucker": "X1", "stuetzen": [
        dict(ARM_RECHTS, art="zwang", modus="zusaetzlich")]}),
    "e_sperre": ("t_form.stl", {"drucker": "X1", "stuetzen": [dict(ARM_RECHTS, art="sperre")]}),
    "f_kopien_platte": ("wuerfel.stl", {"anzahl": 3, "drucker": "X1", "beschriftung": {
        "text": "{nr}", "hoehe": 6, "tiefe": 1.5, "art": "vertieft", "seite": "oben", "start": 1}}),
}
erwartet = {}
for n, (quelle, anw) in faelle.items():
    ziel = aus / f"{n}.3mf"
    info = ma.anpassen(aus / quelle, quelle, anw, ziel)
    with zipfile.ZipFile(ziel) as z:
        haupt = z.read("3D/3dmodel.model").decode()
    lagen = re.findall(r'<item [^>]*transform="1 0 0 0 1 0 0 0 1 ([-\d.]+) ([-\d.]+) 0"', haupt)
    erwartet[ziel.name] = [[round(float(x), 2), round(float(y), 2)] for x, y in lagen]
    print(n, "ok", len(lagen), "Objekt(e)", json.dumps(info.get("warnungen", []), ensure_ascii=False)[:160])
(aus / "erwartet.json").write_text(json.dumps(erwartet, indent=1) + "\n")

AN = {"enable_support": "1"}
laeufe = [
    {"name": "wuerfel_stl", "datei": "wuerfel.stl", "erwartung": "Bezug: Würfel 20 mm, 0 Stützen"},
    {"name": "w_wuerfel", "datei": "w_wuerfel.3mf", "erwartung": "wie wuerfel_stl (Filament ±1 %), Lage aus Platte 1"},
    {"name": "b_erhaben_gedreht", "datei": "b_erhaben_gedreht.3mf", "erwartung": "ok, 30 mm hoch + Schrift"},
    {"name": "c_stuetzen_wuerfel", "datei": "c_stuetzen_wuerfel.3mf",
     "erwartung": "Quader im Würfel ohne Überhang: 0 Stützen, Filament wie w_wuerfel (Quader nicht gedruckt)"},
    {"name": "t_aus", "datei": "t_form.stl", "erwartung": "T-Form, Stützen aus: 0 Stützen"},
    {"name": "t_an", "datei": "t_form.stl", "prozess": AN, "erwartung": "Stützen an: Stützen unter beiden Armen"},
    {"name": "d_zwang_nur_hier", "datei": "d_zwang.3mf",
     "erwartung": "Profil Stützen aus, Zwang rechts „nur hier“ (T85: enable_support + tree(manual)): nur rechter Arm"},
    {"name": "d_zwang_zusaetzlich", "datei": "d_zwang_zusaetzlich.3mf",
     "erwartung": "Zwang rechts „zusätzlich“ (Art aus Profil tree(auto)): beide Arme, etwa wie t_an"},
    {"name": "e_sperre_an", "datei": "e_sperre.3mf", "prozess": AN,
     "erwartung": "Stützen an, Sperre rechts: weniger als t_an (nur linker Arm)"},
    {"name": "f_kopien_platte", "datei": "f_kopien_platte.3mf",
     "erwartung": "3 Objekte, Lage wie in der Datei (kein Neu-Anordnen)"},
    {"name": "g_drei_ohne_platte", "datei": "g_drei_ohne_platte.3mf",
     "erwartung": "3 Würfel ohne Platte, alle an derselben Stelle: Slicer ordnet an, 3 Objekte, Exit 0"},
]
(aus / "einstellungen.json").write_text(json.dumps({"laeufe": laeufe}, indent=1, ensure_ascii=False) + "\n")
