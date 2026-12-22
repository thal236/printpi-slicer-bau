#!/usr/bin/env python3
"""Spül-Probe (printpi: Optionen „Spülen ins Infill/Objekt/Stützen“, „Spülmengen-Faktor“, „Turm nach hinten“).

Je Option: als Objektwert (model_settings.config), als Projektwert in der 3MF (project_settings.config, mit
--projekt-aus-3mf) und als Wert in der --process-Datei. Jeder Fall läuft mit dem alten Programm (Release) und dem
neuen (gebauter Zweig), damit der Unterschied belegt ist. Selbst erzeugte Testmodelle (Quader), keine Fremdlizenz.

Aufruf: python3 -I skripte/spuel_probe.py <neu: printpi-slicer> <Profilordner BBL> <Ergebnisordner> [<alt: printpi-slicer>]
Ergebnis: <Ergebnisordner>/spuel.md (Tabelle) und spuel.json. Bricht nie ab (die Probe soll berichten).

Gemessen aus Log und G-Code der .gcode.3mf: Exitcode, Filament mm (Log „Filament: … mm“), Werkzeugwechsel
(M620 S<n>A, n < 255), Turm-Abschnitte („; FEATURE: Prime tower“), Filament im Turm (Summe E > 0 dort), Filament im
Schacht (E zwischen „; FLUSH_START“ und „; FLUSH_END“), Turm-Lage (kleinste/größte X/Y der Turm-Extrusion).
"""
import json
import os
import re
import subprocess
import sys
import zipfile

DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))  # Ecke i = 4·x + 2·y + z

H2C = ("Bambu Lab H2C 0.4 nozzle", "0.20mm Standard @BBL H2C", "Bambu PLA Basic @BBL H2C")
X1C = ("Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C")
# Drucker: Kürzel -> (Profile, Anzahl Filamente, Düsenplan oder None)
DRUCKER = {
    "H2C_eine_duese": (H2C, 2, {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4}],
                                "filamente": [0, 0]}),
    "H2C_zwei_duesen": (H2C, 2, {"modus": "je_filament",
                                 "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4},
                                            {"seite": "rechts", "platz": 1, "durchmesser": 0.4}],
                                 "filamente": [0, 1]}),
    "X1C_ein_filament": (X1C, 1, None),
    "X1C_zwei_filamente": (X1C, 2, None),
}
# H3C/P3C (Werkzeugwechsler): beide Filamente auf einer Düse (Plan) und ohne Plan
for _m in ("H3C", "P3C"):
    _p = (f"Bambu Lab {_m} 0.4 nozzle", f"0.20mm Standard @BBL {_m}", f"Bambu PLA Basic @BBL {_m}")
    DRUCKER[f"{_m}_eine_duese"] = (_p, 2, {"modus": "je_filament",
                                           "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4}],
                                           "filamente": [0, 0]})
    DRUCKER[f"{_m}_ohne_plan"] = (_p, 2, None)
# Nur bestimmte Drucker (Umgebung NUR="H3C_eine_duese P3C_eine_duese"), sonst alle
if os.environ.get("NUR"):
    DRUCKER = {k: v for k, v in DRUCKER.items() if k in os.environ["NUR"].split()}


def quader(b, t, h, x=0, y=0, z=0):
    return [(x + px, y + py, z + pz) for px in (0, b) for py in (0, t) for pz in (0, h)]


# Modelle: Name -> Liste Objekte (Liste Quader (b, t, h, x, y, z) im Objekt, Lage x, y, Filament)
SAEULE_PLATTE = [(8, 8, 10, 11, 11, 0), (30, 30, 2, 0, 0, 10)]  # Pilz: Säule + überhängende Platte -> Stützen
MODELLE = {
    "zwei": [([(30, 30, 10, 0, 0, 0)], 60, 90, 1), ([(30, 30, 10, 0, 0, 0)], 120, 90, 2)],
    "pilz": [(SAEULE_PLATTE, 60, 90, 1), (SAEULE_PLATTE, 120, 90, 2)],
    # dazu ein Spülobjekt (Opferteil, Filament 1): nur dieses bekommt flush_into_objects
    "zwei_opfer": [([(30, 30, 10, 0, 0, 0)], 60, 90, 1), ([(30, 30, 10, 0, 0, 0)], 120, 90, 2),
                   ([(20, 20, 10, 0, 0, 0)], 90, 140, 1)],
}


def modell_3mf(ziel, objekte, objekt_werte=None, projekt=None):
    """Je Objekt Filament in model_settings.config (wie Bambu Studio), Lage über das <item>. projekt: Werte für
    Metadata/project_settings.config (JSON wie Bambu, Vektoren als Liste von Texten). objekt_werte: ein dict für alle
    Objekte oder eine Liste (je Objekt ein dict)."""
    res, items, einst = [], [], []
    for i, (teile, x, y, fil) in enumerate(objekte, start=1):
        v, tr = [], []
        for q in teile:
            basis = len(v)
            v += quader(*q)
            tr += [(a + basis, c + basis, e + basis) for a, c, e in DREIECKE]
        vs = "".join(f'<vertex x="{a}" y="{b}" z="{c}"/>' for a, b, c in v)
        ts = "".join(f'<triangle v1="{a}" v2="{c}" v3="{e}"/>' for a, c, e in tr)
        res.append(f'<object id="{i}" type="model"><mesh><vertices>{vs}</vertices><triangles>{ts}</triangles>'
                   f'</mesh></object>')
        items.append(f'<item objectid="{i}" transform="1 0 0 0 1 0 0 0 1 {x} {y} 0" printable="1"/>')
        ow = objekt_werte[i - 1] if isinstance(objekt_werte, list) else (objekt_werte or {})
        zusatz = "".join(f'    <metadata key="{k}" value="{w}"/>\n' for k, w in ow.items())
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
        if projekt:
            z.writestr("Metadata/project_settings.config",
                       json.dumps(dict({"name": "project_settings"}, **projekt), indent=1))


def flach(profile, typ, name, aus):
    r = subprocess.run([sys.executable, "-I", "skripte/profil_flach.py", profile, typ, name, aus],
                       capture_output=True, text=True, check=False)
    return r.returncode == 0, (r.stdout + r.stderr)[-300:]


def auswerten(text, debug=None):
    """Schacht = Extrusion im Werkzeugwechsel (zwischen M620 S<n>A und M621 S<n>A, dort spült Bambu in den Schacht).
    Turm-Lage aus Extrusion mit Rolle Turm innerhalb „; WIPE_TOWER_START“ … „; WIPE_TOWER_END“ (falls vorhanden)."""
    wechsel = turm = 0
    turm_e = schacht_e = 0.0
    xs, ys = [], []
    x = y = None
    im_turm = im_spuelen = False
    zeilen = text.splitlines()
    mit_marken = any(z.startswith("; WIPE_TOWER_START") for z in zeilen)
    im_block = not mit_marken
    marken = {}
    for z in zeilen:
        if debug is not None and z.startswith(";"):
            w = z[1:].strip().split(" ")[0].split(":")[0][:30]
            marken[w] = marken.get(w, 0) + 1
        if z.startswith("; WIPE_TOWER_START"):
            im_block = True
        elif z.startswith("; WIPE_TOWER_END"):
            im_block = False
        if z.startswith("; FEATURE:"):
            im_turm = "tower" in z.lower()
            turm += im_turm
            continue
        m = re.match(r"M62([01]) S(\d+)A", z)
        if m and int(m.group(2)) < 255:
            if m.group(1) == "0":
                wechsel += 1
                im_spuelen = True
            else:
                im_spuelen = False
            continue
        if not (z.startswith("G1 ") or z.startswith("G0 ") or z.startswith("G2 ") or z.startswith("G3 ")):
            continue
        teile = dict((t[0], t[1:]) for t in z.split(";")[0].split()[1:] if t and t[0] in "XYE")
        try:
            x = float(teile["X"]) if "X" in teile else x
            y = float(teile["Y"]) if "Y" in teile else y
            e = float(teile.get("E", 0))
        except ValueError:
            continue
        if e > 0:
            if im_spuelen:
                schacht_e += e
            elif im_turm and im_block and x is not None and y is not None:
                turm_e += e
                xs.append(x)
                ys.append(y)
    lage = [round(min(xs), 1), round(max(xs), 1), round(min(ys), 1), round(max(ys), 1)] if xs else None
    if debug is not None:
        with open(debug, "w", encoding="utf-8") as fh:
            fh.write(f"Marken WIPE_TOWER: {mit_marken}\n")
            for w, n in sorted(marken.items(), key=lambda t: -t[1])[:40]:
                fh.write(f"{n:6d} ;{w}\n")
            for i, z in enumerate(zeilen):
                if z.startswith("; FEATURE:") and "tower" in z.lower():
                    fh.write("\n".join(zeilen[max(0, i - 15):i + 40]) + "\n")
                    break
    return {"werkzeugwechsel": wechsel, "turm_abschnitte": turm, "turm_mm": round(turm_e, 1),
            "schacht_mm": round(schacht_e, 1), "turm_lage": lage}


def slicen(binr, profile, profile_drucker, prozess, nfil, plan_datei, modell, aus, log, flag, debug=None):
    ma, _, fi = profile_drucker
    args = [binr, "--profile-dir", profile, "--machine", ma, "--process", prozess]
    for _ in range(nfil):
        args += ["--filament", fi]
    args += ["--out", aus, "--ohne-vorschau"]
    if plan_datei:
        args += ["--duesen", plan_datei]
    if flag:
        args.append("--projekt-aus-3mf")
    args.append(modell)
    with open(log, "w", encoding="utf-8") as fh:
        try:
            rc = subprocess.run(args, stdout=fh, stderr=subprocess.STDOUT, timeout=900, check=False).returncode
        except subprocess.TimeoutExpired:
            rc = "Zeit"
    text = open(log, encoding="utf-8", errors="replace").read()
    fil = re.search(r"Filament: (\d+(?:\.\d+)?) mm", text)
    tf = re.search(r"^Turm: (\S+) (\S+) (\S+) (\S+)$", text, re.M)
    erg = {"exit": rc, "filament_mm": float(fil.group(1)) if fil else None,
           "hinweise": [z.strip()[:220] for z in text.splitlines()
                        if re.search(r"(?i)projektwert|ungültige|warnung|FEHLER|hinweis: (--projekt|turm)", z)][:6],
           "turm_flaeche": [float(v) for v in tf.groups()] if tf else None}
    if rc == 0 and os.path.exists(aus):
        with zipfile.ZipFile(aus) as z:
            g = sorted(n for n in z.namelist() if n.endswith(".gcode"))
            if g:
                erg.update(auswerten(z.read(g[0]).decode("utf-8", "replace"), debug))
    return erg


def faelle(bett, turm):
    """Fälle: (Name, Option, Weg, Modell, Prozess-Abweichungen, Objektwerte, Projektwerte 3MF, --projekt-aus-3mf).
    bett = (min_x, max_x, min_y, max_y); turm = (Breite, Tiefe) aus dem Bezugslauf (Turm-Lage)."""
    bx0, bx1, by0, by1 = bett
    tx0, tx1, ty0, ty1, wx, wy = turm  # Turm-Fläche im Bezugslauf und die Position dort (wipe_tower_x/y)
    tb, tt = tx1 - tx0, ty1 - ty0
    rand = 5.0
    # Position so wählen, dass die Fläche (mit Rand und Versatz zur gesetzten Ecke) rand mm vor der Bettkante endet
    hx, hy = round(wx, 1), round(by1 - rand - (ty1 - wy), 1)  # hinten links (x wie Standard)
    rx, ry = round(bx1 - rand - (tx1 - wx), 1), hy  # hinten rechts
    aus = {"enable_prime_tower": "0"}
    return [
        ("B_an", "Bezug", "–", "zwei", {}, {}, None, False),
        ("B_aus", "Bezug", "–", "zwei", aus, {}, None, False),
        # Spülen ins Infill / Objekt / Stützen
        ("I_prozess", "Spülen ins Infill", "Prozessdatei", "zwei", {"flush_into_infill": "1"}, {}, None, False),
        ("I_objekt", "Spülen ins Infill", "Objektwert", "zwei", {}, {"flush_into_infill": "1"}, None, False),
        ("I_aus_prozess", "Spülen ins Infill", "Prozessdatei, Turm aus", "zwei",
         dict(aus, flush_into_infill="1"), {}, None, False),
        ("I_aus_objekt", "Spülen ins Infill", "Objektwert, Turm aus", "zwei", aus, {"flush_into_infill": "1"},
         None, False),
        ("O_prozess", "Spülen ins Objekt", "Prozessdatei (alle Teile!)", "zwei", {"flush_into_objects": "1"}, {},
         None, False),
        ("O_bezug", "Spülen ins Objekt", "Bezug mit Spülobjekt, ohne Wert", "zwei_opfer", {}, {}, None, False),
        ("O_opfer", "Spülen ins Objekt", "Objektwert nur am Spülobjekt", "zwei_opfer", {},
         [{}, {}, {"flush_into_objects": "1"}], None, False),
        ("S_bezug", "Spülen in Stützen", "Bezug Stützen an (Standard flush_into_support=1)", "pilz",
         {"enable_support": "1"}, {}, None, False),
        ("S_prozess0", "Spülen in Stützen", "Prozessdatei = 0", "pilz",
         {"enable_support": "1", "flush_into_support": "0"}, {}, None, False),
        ("S_objekt0", "Spülen in Stützen", "Objektwert = 0", "pilz", {"enable_support": "1"},
         {"flush_into_support": "0"}, None, False),
        # Spülmengen-Faktor
        ("F05_prozess", "Spülmengen-Faktor", "Prozessdatei 0.5", "zwei", {"flush_multiplier": ["0.5"]}, {}, None,
         False),
        ("F15_prozess", "Spülmengen-Faktor", "Prozessdatei 1.5", "zwei", {"flush_multiplier": ["1.5"]}, {}, None,
         False),
        ("F05_aus_prozess", "Spülmengen-Faktor", "Prozessdatei 0.5, Turm aus", "zwei",
         dict(aus, flush_multiplier=["0.5"]), {}, None, False),
        ("F05_3mf", "Spülmengen-Faktor", "3MF 0.5 + --projekt-aus-3mf", "zwei", {}, {},
         {"flush_multiplier": ["0.5", "0.5"]}, True),
        ("F05_3mf_ohne", "Spülmengen-Faktor", "3MF 0.5 ohne Schalter", "zwei", {}, {},
         {"flush_multiplier": ["0.5", "0.5"]}, False),
        ("F_falsch", "Spülmengen-Faktor", "Prozessdatei 5 (ungültig)", "zwei", {"flush_multiplier": ["5"]}, {},
         None, False),
        # Turm-Position
        ("T_hinten_links", "Turm nach hinten", f"Prozessdatei x={hx} y={hy}", "zwei",
         {"wipe_tower_x": [str(hx)], "wipe_tower_y": [str(hy)]}, {}, None, False),
        ("T_hinten_rechts", "Turm nach hinten", f"Prozessdatei x={rx} y={ry}", "zwei",
         {"wipe_tower_x": [str(rx)], "wipe_tower_y": [str(ry)]}, {}, None, False),
        ("T_3mf", "Turm nach hinten", f"3MF x={rx} y={ry} + --projekt-aus-3mf", "zwei", {}, {},
         {"wipe_tower_x": [str(rx)], "wipe_tower_y": [str(ry)]}, True),
        ("T_3mf_ohne", "Turm nach hinten", "3MF ohne Schalter", "zwei", {}, {},
         {"wipe_tower_x": [str(rx)], "wipe_tower_y": [str(ry)]}, False),
        ("T_3mf_vor", "Turm nach hinten", "3MF rechts + Prozessdatei links (Prozessdatei geht vor)", "zwei",
         {"wipe_tower_x": [str(hx)], "wipe_tower_y": [str(hy)]}, {},
         {"wipe_tower_x": [str(rx)], "wipe_tower_y": [str(ry)]}, True),
        ("T_aussen", "Turm nach hinten", "Prozessdatei y=bett+50 (ungültig)", "zwei",
         {"wipe_tower_x": [str(hx)], "wipe_tower_y": [str(round(by1 + 50, 1))]}, {}, None, False),
        ("T_mitte", "Turm nach hinten", "Prozessdatei Bettmitte (auf den Objekten, ungültig)", "zwei",
         {"wipe_tower_x": [str(round((bx0 + bx1) / 2 - tb / 2, 1))],
          "wipe_tower_y": [str(round((by0 + by1) / 2 - tt / 2, 1))]}, {}, None, False),
    ]


def main():
    neu, profile, ziel = sys.argv[1:4]
    alt = sys.argv[4] if len(sys.argv) > 4 else None
    programme = {"neu": neu, **({"alt": alt} if alt else {})}
    os.makedirs(ziel, exist_ok=True)
    ziel = os.path.abspath(ziel)
    ergebnisse = []
    for kurz, (prof, nfil, plan) in DRUCKER.items():
        d = os.path.join(ziel, kurz)
        os.makedirs(d, exist_ok=True)
        ok1, t1 = flach(profile, "process", prof[1], os.path.join(d, "prozess.json"))
        ok2, t2 = flach(profile, "machine", prof[0], os.path.join(d, "maschine.json"))
        if not (ok1 and ok2):
            ergebnisse.append({"drucker": kurz, "fall": "-", "programm": "-", "exit": "Profil", "hinweise": [t1 + t2]})
            continue
        grund = json.load(open(os.path.join(d, "prozess.json"), encoding="utf-8"))
        maschine = json.load(open(os.path.join(d, "maschine.json"), encoding="utf-8"))
        pts = [tuple(float(v) for v in p.split("x")) for p in maschine.get("printable_area", ["0x0", "256x256"])]
        bett = (min(p[0] for p in pts), max(p[0] for p in pts), min(p[1] for p in pts), max(p[1] for p in pts))
        plan_datei = None
        if plan:
            plan_datei = os.path.join(d, "plan.json")
            json.dump(plan, open(plan_datei, "w", encoding="utf-8"))
        wx0 = float(str(grund.get("wipe_tower_x", ["15"])[0] if isinstance(grund.get("wipe_tower_x"), list)
                        else grund.get("wipe_tower_x", 15)))
        wy0 = float(str(grund.get("wipe_tower_y", ["220"])[0] if isinstance(grund.get("wipe_tower_y"), list)
                        else grund.get("wipe_tower_y", 220)))
        turm = (wx0, wx0 + 60, wy0, wy0 + 30, wx0, wy0)  # bis zur Messung im Bezugslauf
        liste = faelle(bett, turm)
        i = 0
        while i < len(liste):
            name, option, weg, mname, abw, ow, pw, flag = liste[i]
            neu_p = dict(grund)
            for k, w in abw.items():
                neu_p[k] = w if isinstance(w, list) else ([w] * len(grund[k]) if isinstance(grund.get(k), list) else w)
            pd = os.path.join(d, f"{name}.prozess.json")
            json.dump(neu_p, open(pd, "w", encoding="utf-8"), indent=1)
            mpfad = os.path.join(d, f"{name}.3mf")
            modell_3mf(mpfad, MODELLE[mname], ow, pw)
            for pn, pbin in programme.items():
                if pn == "alt" and flag:
                    continue  # altes Programm kennt --projekt-aus-3mf nicht
                aus = os.path.join(d, f"{name}.{pn}.gcode.3mf")
                dbg = os.path.join(d, f"{name}.{pn}.gcode-auszug.txt") if name == "B_an" else None
                erg = slicen(pbin, profile, prof, pd, nfil, plan_datei, mpfad, aus,
                             os.path.join(d, f"{name}.{pn}.log"), flag, dbg)
                if dbg and os.path.exists(dbg) and kurz == "H2C_eine_duese" and pn == "neu":
                    print(open(dbg, encoding="utf-8").read()[:6000], flush=True)
                erg.update({"drucker": kurz, "fall": name, "option": option, "weg": weg, "programm": pn,
                            "bett": bett})
                ergebnisse.append(erg)
                print(f"== {kurz} {name} ({pn}): Exit {erg['exit']}, {erg.get('filament_mm')} mm, "
                      f"{erg.get('werkzeugwechsel', '-')} Wechsel, Fläche {erg.get('turm_flaeche')}, "
                      f"Turm {erg.get('turm_abschnitte', '-')} / {erg.get('turm_mm', '-')} mm, "
                      f"Schacht {erg.get('schacht_mm', '-')} mm, Lage {erg.get('turm_lage')}", flush=True)
                if name == "B_an" and pn == "neu" and erg.get("turm_flaeche"):
                    turm = tuple(erg["turm_flaeche"]) + (wx0, wy0)
                    liste = liste[:i + 1] + faelle(bett, turm)[i + 1:]
            i += 1
    kopf = ["| Drucker | Fall | Option | Weg | Programm | Exit | Filament mm | Wechsel | Turm-Abschnitte | Turm mm | "
            "Schacht mm | Turm-Extrusion X / Y | Turm-Fläche (Programm) X / Y | Hinweise |", "|" + "---|" * 14]
    zeilen = list(kopf)
    for e in ergebnisse:
        lage = e.get("turm_lage")
        lage_t = f"{lage[0]}–{lage[1]} / {lage[2]}–{lage[3]}" if lage else "–"
        tf = e.get("turm_flaeche")
        tf_t = f"{tf[0]}–{tf[1]} / {tf[2]}–{tf[3]}" if tf else "–"
        zeilen.append(f"| {e['drucker']} | {e['fall']} | {e.get('option', '')} | {e.get('weg', '')} | "
                      f"{e['programm']} | {e['exit']} | {e.get('filament_mm') or '-'} | "
                      f"{e.get('werkzeugwechsel', '-')} | {e.get('turm_abschnitte', '-')} | {e.get('turm_mm', '-')} | "
                      f"{e.get('schacht_mm', '-')} | {lage_t} | {tf_t} | "
                      f"{'; '.join(e.get('hinweise') or []).replace('|', '/')[:300]} |")
    betten = sorted({(e['drucker'], tuple(e['bett'])) for e in ergebnisse if 'bett' in e})
    zeilen.append("")
    zeilen += [f"Bett {k}: X {b[0]}–{b[1]}, Y {b[2]}–{b[3]}" for k, b in betten]
    open(os.path.join(ziel, "spuel.md"), "w", encoding="utf-8").write("\n".join(zeilen) + "\n")
    json.dump(ergebnisse, open(os.path.join(ziel, "spuel.json"), "w", encoding="utf-8"), indent=1,
              ensure_ascii=False)
    print("\n".join(zeilen))


if __name__ == "__main__":
    main()
