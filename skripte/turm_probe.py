#!/usr/bin/env python3
"""Turm-Probe (T94 printpi, E61): Lässt sich ein Modell mehrfarbig OHNE Reinigungsturm slicen (komplett in den
Schacht spülen)? Je Drucker zwei Filamente, je Lauf Turm an (Bezug) und Turm aus, dazu Varianten (Spülen ins Infill,
Spülmengen-Faktor, kleiner Turm hinten). Selbst erzeugte Testmodelle (Quader), keine Fremdlizenz.

Aufruf: python3 -I skripte/turm_probe.py <printpi-slicer> <Profilordner BBL> <Ergebnisordner>
Ergebnis: <Ergebnisordner>/turm.md (Tabelle) und turm.json. Bricht nie ab (die Probe soll berichten).

Ausgewertet aus dem G-Code der .gcode.3mf: Exitcode, Werkzeugwechsel (M620 S<n>A, n < 255), Turm-Abschnitte
(„; FEATURE: Prime tower“/„Wipe tower“), Filament in mm laut Log, Warnungen aus dem Log.
"""
import json
import os
import re
import subprocess
import sys
import zipfile

DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))  # Ecke i = 4·x + 2·y + z

# Drucker: Kürzel -> (Maschine, Prozess, Filament, Düsenplan oder None)
H2C_PLAN_ZWEI = {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4},
                                                     {"seite": "rechts", "platz": 1, "durchmesser": 0.4}],
                 "filamente": [0, 1]}
H2C_PLAN_EINE = {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4}],
                 "filamente": [0, 0]}
DRUCKER = {
    "X1C": ("Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C", None),
    "P1S": ("Bambu Lab P1S 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C", None),
    "A1": ("Bambu Lab A1 0.4 nozzle", "0.20mm Standard @BBL A1", "Bambu PLA Basic @BBL A1", None),
    "X1C_ein_filament": ("Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C",
                         "ein"),
    "H2D": ("Bambu Lab H2D 0.4 nozzle", "0.20mm Standard @BBL H2D", "Bambu PLA Basic @BBL H2D", None),
    "H2D_plan": ("Bambu Lab H2D 0.4 nozzle", "0.20mm Standard @BBL H2D", "Bambu PLA Basic @BBL H2D",
                 {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4},
                                                     {"seite": "rechts", "platz": 1, "durchmesser": 0.4}],
                  "filamente": [0, 1]}),
    "H2C_zwei_duesen": ("Bambu Lab H2C 0.4 nozzle", "0.20mm Standard @BBL H2C", "Bambu PLA Basic @BBL H2C",
                        H2C_PLAN_ZWEI),
    "H2C_eine_duese": ("Bambu Lab H2C 0.4 nozzle", "0.20mm Standard @BBL H2C", "Bambu PLA Basic @BBL H2C",
                       H2C_PLAN_EINE),
}
# Läufe: Name -> Prozess-Abweichungen
LAEUFE = {
    "turm_an": {},
    "turm_aus": {"enable_prime_tower": "0"},
    "turm_aus_infill": {"enable_prime_tower": "0", "flush_into_infill": "1", "flush_into_support": "1"},
    "turm_aus_faktor05": {"enable_prime_tower": "0", "flush_multiplier": "0.5"},
    "turm_klein_infill": {"enable_prime_tower": "1", "prime_tower_width": "20", "flush_into_infill": "1"},
}
MODELLE = {  # Name -> Liste (Breite, Tiefe, Höhe, x, y, Filament)
    "zwei_objekte": [(30, 30, 10, 60, 90, 1), (30, 30, 10, 120, 90, 2)],
    "streifen": [(40, 20, 6, 90, 80, 1), (40, 20, 6, 90, 102, 2)],
    # Spülen ins Infill als Objekt-Einstellung (in Bambu eine Objekt-, keine Prozessprofil-Einstellung)
    "zwei_objekte_infill": [(30, 30, 10, 60, 90, 1), (30, 30, 10, 120, 90, 2)],
}
OBJEKT_WERTE = {"zwei_objekte_infill": {"flush_into_infill": "1", "flush_into_support": "1"}}


def quader_netz(b, t, h):
    punkte = [(x, y, z) for x in (0, b) for y in (0, t) for z in (0, h)]
    v = "".join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for x, y, z in punkte)
    tr = "".join(f'<triangle v1="{a}" v2="{c}" v3="{e}"/>' for a, c, e in DREIECKE)
    return f"<mesh><vertices>{v}</vertices><triangles>{tr}</triangles></mesh>"


def modell_3mf(ziel, teile, objekt_werte=None):
    """Je Quader ein Objekt mit Filament in model_settings.config (wie Bambu Studio), Lage über das <item>."""
    res, items, einst = [], [], []
    for i, (b, t, h, x, y, fil) in enumerate(teile, start=1):
        res.append(f'<object id="{i}" type="model">{quader_netz(b, t, h)}</object>')
        items.append(f'<item objectid="{i}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0" printable="1"/>')
        zusatz = "".join(f'    <metadata key="{k}" value="{w}"/>\n' for k, w in (objekt_werte or {}).items())
        einst.append(f'  <object id="{i}">\n    <metadata key="name" value="teil_{i}"/>\n'
                     f'    <metadata key="extruder" value="{fil}"/>\n{zusatz}  </object>\n')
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


def flach(profile, typ, name, aus):
    r = subprocess.run([sys.executable, "-I", "skripte/profil_flach.py", profile, typ, name, aus],
                       capture_output=True, text=True, check=False)
    return r.returncode == 0, (r.stdout + r.stderr)[-300:]


def auswerten(gcode_text):
    wechsel = turm = 0
    for z in gcode_text.splitlines():
        m = re.match(r"M620 S(\d+)A", z)
        if m and int(m.group(1)) < 255:
            wechsel += 1
        elif z.startswith("; FEATURE:") and ("tower" in z.lower()):
            turm += 1
    return {"werkzeugwechsel": wechsel, "turm_abschnitte": turm}


def main():
    binr, profile, ziel = sys.argv[1:4]
    os.makedirs(ziel, exist_ok=True)
    ziel = os.path.abspath(ziel)
    modelle = {}
    for name, teile in MODELLE.items():
        modelle[name] = os.path.join(ziel, f"{name}.3mf")
        modell_3mf(modelle[name], teile, OBJEKT_WERTE.get(name))
    ergebnisse = []
    for kurz, (ma, pr, fi, plan) in DRUCKER.items():
        d = os.path.join(ziel, kurz)
        os.makedirs(d, exist_ok=True)
        ok1, t1 = flach(profile, "process", pr, os.path.join(d, "prozess.json"))
        if not ok1:
            ergebnisse.append({"drucker": kurz, "lauf": "-", "modell": "-", "exit": "Profil", "log": t1})
            continue
        grund = json.load(open(os.path.join(d, "prozess.json"), encoding="utf-8"))
        plan_datei = None
        if isinstance(plan, dict):
            plan_datei = os.path.join(d, "plan.json")
            json.dump(plan, open(plan_datei, "w", encoding="utf-8"))
        for lauf, abw in LAEUFE.items():
            fehlend = [k for k in abw if k not in grund]
            neu = dict(grund)
            for k, w in abw.items():
                neu[k] = [w] * len(grund[k]) if isinstance(grund.get(k), list) else w
            pd = os.path.join(d, f"{lauf}.prozess.json")
            json.dump(neu, open(pd, "w", encoding="utf-8"), indent=1)
            for mname, mpfad in modelle.items():
                aus = os.path.join(d, f"{lauf}_{mname}.gcode.3mf")
                log = os.path.join(d, f"{lauf}_{mname}.log")
                args = [binr, "--profile-dir", profile, "--machine", ma, "--process", pd, "--filament", fi]
                args += [] if plan == "ein" else ["--filament", fi]
                args += ["--out", aus]
                if plan_datei:
                    args += ["--duesen", plan_datei]
                args.append(mpfad)
                with open(log, "w", encoding="utf-8") as fh:
                    try:
                        rc = subprocess.run(args, stdout=fh, stderr=subprocess.STDOUT, timeout=900,
                                            check=False).returncode
                    except subprocess.TimeoutExpired:
                        rc = "Zeit"
                text = open(log, encoding="utf-8", errors="replace").read()
                fil = re.search(r"Filament: (\d+(?:\.\d+)?) mm", text)
                erg = {"drucker": kurz, "lauf": lauf, "modell": mname, "exit": rc, "abweichung": abw,
                       "nicht_im_profil": fehlend, "filament_mm": float(fil.group(1)) if fil else None,
                       "warnungen": [z.strip()[:200] for z in text.splitlines()
                                     if re.search(r"(?i)warn|hinweis|prime tower|wipe tower|turm", z)][:6],
                       "log": " ".join(z for z in text.strip().splitlines() if "Hinweis" not in z)[-260:]}
                if rc == 0 and os.path.exists(aus):
                    with zipfile.ZipFile(aus) as z:
                        g = sorted(n for n in z.namelist() if n.endswith(".gcode"))
                        if g:
                            erg.update(auswerten(z.read(g[0]).decode("utf-8", "replace")))
                ergebnisse.append(erg)
                print(f"== {kurz} {lauf} {mname}: Exit {rc} {erg.get('werkzeugwechsel', '-')} Wechsel, "
                      f"{erg.get('turm_abschnitte', '-')} Turm", flush=True)
    zeilen = ["| Drucker | Lauf | Modell | Exit | Wechsel | Turm-Abschnitte | Filament mm | nicht im Profil | "
              "Warnungen / Log |", "|" + "---|" * 9]
    for e in ergebnisse:
        w = e.get("log", "") if e["exit"] != 0 else "; ".join(e.get("warnungen") or [])
        zeilen.append(f"| {e['drucker']} | {e['lauf']} | {e['modell']} | {e['exit']} | {e.get('werkzeugwechsel', '-')} | "
                      f"{e.get('turm_abschnitte', '-')} | {e.get('filament_mm') or '-'} | "
                      f"{', '.join(e.get('nicht_im_profil') or []) or '–'} | {w.replace('|', '/')[:220]} |")
    open(os.path.join(ziel, "turm.md"), "w", encoding="utf-8").write("\n".join(zeilen) + "\n")
    json.dump(ergebnisse, open(os.path.join(ziel, "turm.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    print("\n".join(zeilen))


if __name__ == "__main__":
    main()
