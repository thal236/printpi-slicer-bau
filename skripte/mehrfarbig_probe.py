#!/usr/bin/env python3
"""Mehrfarbig-Probe Ein-Extruder (X1C, P1S, A1) mit Gegenprobe H2C/H2D.

Hintergrund: Turm-Probe 16.12.2026 (Lauf 49883908112) – zwei Filamente brechen bei X1C/P1S/A1 mit Exit 7 ab
(„grouping result does not cover filament …“), H2D stürzt ab (Signal 11). Diese Probe gibt die VOLLE Fehlermeldung
und die Gruppierungs-Zeilen aus Bambus Log auf stdout aus (Job-Log reicht zum Auswerten), bei Absturz einen
Stack-Trace (gdb, falls vorhanden).

Aufruf: python3 -I skripte/mehrfarbig_probe.py <printpi-slicer> <Profilordner BBL> <Ergebnisordner> [Kürzel …]
Ergebnis: <Ergebnisordner>/mehrfarbig.md und mehrfarbig.json. Bricht nie ab.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile

DREIECKE = ((0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3), (0, 4, 5), (0, 5, 1),
            (2, 3, 7), (2, 7, 6), (0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5))  # Ecke i = 4·x + 2·y + z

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



PLAN_ZWEI = {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4},
                                                {"seite": "rechts", "platz": 1, "durchmesser": 0.4}],
             "filamente": [0, 1]}
# Kürzel -> (Maschine, Prozess, Filament, Plan)
DRUCKER = {
    "X1C": ("Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C", None),
    "P1S": ("Bambu Lab P1S 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C", None),
    "A1": ("Bambu Lab A1 0.4 nozzle", "0.20mm Standard @BBL A1", "Bambu PLA Basic @BBL A1", None),
    "H2C": ("Bambu Lab H2C 0.4 nozzle", "0.20mm Standard @BBL H2C", "Bambu PLA Basic @BBL H2C", PLAN_ZWEI),
    "H2D": ("Bambu Lab H2D 0.4 nozzle", "0.20mm Standard @BBL H2D", "Bambu PLA Basic @BBL H2D", None),
    "H2D_plan": ("Bambu Lab H2D 0.4 nozzle", "0.20mm Standard @BBL H2D", "Bambu PLA Basic @BBL H2D", PLAN_ZWEI),
}
# H3C/P3C (Werkzeugwechsler, im Profil 1 Extruder mit Düsenlager 9 bzw. 7): ohne Plan, Plan eine Düse, Plan zwei Düsen
PLAN_EINE = {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4}], "filamente": [0, 0]}
for _m in ("H3C", "P3C"):
    _p = (f"Bambu Lab {_m} 0.4 nozzle", f"0.20mm Standard @BBL {_m}", f"Bambu PLA Basic @BBL {_m}")
    DRUCKER[_m] = (*_p, None)
    DRUCKER[f"{_m}_plan_eine"] = (*_p, PLAN_EINE)
    DRUCKER[f"{_m}_plan_zwei"] = (*_p, PLAN_ZWEI)
MODELLE = {
    "einfarbig": ([(30, 30, 10, 90, 90, 1)], 1),
    "zwei_objekte": ([(30, 30, 10, 60, 90, 1), (30, 30, 10, 120, 90, 2)], 2),
    "zwei_objekte_turm_aus": ([(30, 30, 10, 60, 90, 1), (30, 30, 10, 120, 90, 2)], 2),
}
LOG_MUSTER = re.compile(r"(?i)grouping|filament_map|filament_volume_map|nozzle_map|group|FEHLER|error|exception|"
                        r"Signal|Segmentation|abort|Hinweis|Warnung|extruder_count|master_extruder")


def auswerten(gcode_text):
    wechsel = turm = 0
    for z in gcode_text.splitlines():
        m = re.match(r"M620 S(\d+)A", z)
        if m and int(m.group(1)) < 255:
            wechsel += 1
        elif z.startswith("; FEATURE:") and "tower" in z.lower():
            turm += 1
    return {"werkzeugwechsel": wechsel, "turm_abschnitte": turm}


def slice_info(aus):
    try:
        with zipfile.ZipFile(aus) as z:
            if "Metadata/slice_info.config" in z.namelist():
                t = z.read("Metadata/slice_info.config").decode("utf-8", "replace")
                return " ".join(re.findall(r'<filament [^>]*>', t))[:600]
    except Exception as e:  # noqa: BLE001
        return f"slice_info nicht lesbar: {e}"
    return ""


def main():
    binr, profile, ziel = sys.argv[1:4]
    nur = set(sys.argv[4:])
    os.makedirs(ziel, exist_ok=True)
    ziel = os.path.abspath(ziel)
    gdb = shutil.which("gdb")
    modelle = {}
    for name, (teile, _) in MODELLE.items():
        modelle[name] = os.path.join(ziel, f"{name}.3mf")
        modell_3mf(modelle[name], teile)
    ergebnisse = []
    for kurz, (ma, pr, fi, plan) in DRUCKER.items():
        if nur and kurz not in nur:
            continue
        d = os.path.join(ziel, kurz)
        os.makedirs(d, exist_ok=True)
        plan_datei = None
        if plan:
            plan_datei = os.path.join(d, "plan.json")
            json.dump(plan, open(plan_datei, "w", encoding="utf-8"))
        for mname, mpfad in modelle.items():
            n_fil = MODELLE[mname][1]
            if plan and n_fil == 1:
                continue
            prozess = pr
            if mname.endswith("turm_aus"):
                pd = os.path.join(d, "prozess_turm_aus.json")
                r = subprocess.run([sys.executable, "-I", "skripte/profil_flach.py", profile, "process", pr, pd],
                                   capture_output=True, text=True, check=False)
                if r.returncode != 0:
                    print(f"== {kurz} {mname}: Profil flach fehlgeschlagen {r.stderr[-200:]}")
                    continue
                p = json.load(open(pd, encoding="utf-8"))
                p["enable_prime_tower"] = "0"
                json.dump(p, open(pd, "w", encoding="utf-8"), indent=1)
                prozess = pd
            aus = os.path.join(d, f"{mname}.gcode.3mf")
            log = os.path.join(d, f"{mname}.log")
            args = [binr, "--profile-dir", profile, "--machine", ma, "--process", prozess, "--log", "4"]
            for _ in range(n_fil):
                args += ["--filament", fi]
            args += ["--out", aus]
            if plan_datei:
                args += ["--duesen", plan_datei]
            args.append(mpfad)
            with open(log, "w", encoding="utf-8") as fh:
                try:
                    rc = subprocess.run(args, stdout=fh, stderr=subprocess.STDOUT, timeout=900, check=False).returncode
                except subprocess.TimeoutExpired:
                    rc = "Zeit"
            text = open(log, encoding="utf-8", errors="replace").read()
            erg = {"drucker": kurz, "modell": mname, "filamente": n_fil, "exit": rc,
                   "fehler": [z for z in text.splitlines() if z.startswith("FEHLER")]}
            if rc == 0 and os.path.exists(aus):
                with zipfile.ZipFile(aus) as z:
                    g = sorted(n for n in z.namelist() if n.endswith(".gcode"))
                    if g:
                        erg.update(auswerten(z.read(g[0]).decode("utf-8", "replace")))
                erg["slice_info"] = slice_info(aus)
            print(f"\n== {kurz} {mname} ({n_fil} Filament): Exit {rc}, Wechsel {erg.get('werkzeugwechsel', '-')}, "
                  f"Turm {erg.get('turm_abschnitte', '-')}", flush=True)
            print("   Aufruf: " + " ".join(f'"{a}"' if " " in a else a for a in args[1:]))
            treffer = [z for z in text.splitlines() if LOG_MUSTER.search(z)]
            for z in treffer[-40:]:
                print("   | " + z[:400])
            if erg.get("slice_info"):
                print("   slice_info: " + erg["slice_info"])
            if isinstance(rc, int) and rc < 0 and gdb:
                bt = subprocess.run([gdb, "-batch", "-ex", "run", "-ex", "bt 40", "--args"] + args,
                                    capture_output=True, text=True, timeout=1200, check=False)
                spur = [z for z in bt.stdout.splitlines() if z.startswith("#") or "signal" in z.lower()]
                erg["backtrace"] = spur[:45]
                print("   gdb:")
                for z in spur[:45]:
                    print("   # " + z[:300])
            ergebnisse.append(erg)
    zeilen = ["| Drucker | Modell | Filamente | Exit | Wechsel | Turm | Fehler |", "|---|---|---|---|---|---|---|"]
    for e in ergebnisse:
        zeilen.append(f"| {e['drucker']} | {e['modell']} | {e['filamente']} | {e['exit']} | "
                      f"{e.get('werkzeugwechsel', '-')} | {e.get('turm_abschnitte', '-')} | "
                      f"{' '.join(e['fehler']).replace('|', '/')[:300] or '–'} |")
    open(os.path.join(ziel, "mehrfarbig.md"), "w", encoding="utf-8").write("\n".join(zeilen) + "\n")
    json.dump(ergebnisse, open(os.path.join(ziel, "mehrfarbig.json"), "w", encoding="utf-8"), indent=1,
              ensure_ascii=False)
    print("\n".join(zeilen))


if __name__ == "__main__":
    main()
