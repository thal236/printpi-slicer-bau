#!/usr/bin/env python3
"""pp6-Probe Werkzeugwechsler (H3C, P3C) mit Gegenprobe (X1C, H2C, H2D) gegen das Release pp5.

Slict je Fall mit dem neuen Programm und mit pp5 und schreibt alles Wichtige ins Job-Log (Artefakte sind von außen
nicht immer lesbar): Exit, Fehlerzeile, Filament/Druckzeit, Werkzeugwechsel (M620 S<n>A), Zuordnung Filament ->
Werkzeug aus dem G-Code (M620.6 I<Filament> H<Werkzeug>) und aus slice_info.config, T-Befehle, Log-Zeile T65535.

Aufruf: python3 -I probe/pp6/werkzeug_probe.py <neu printpi-slicer> <alt printpi-slicer> <Ergebnisordner>
Ergebnis: <Ergebnisordner>/werkzeug.md, werkzeug.json. Exit 1, wenn ein Fall nicht wie erwartet ausgeht.
"""
import json
import os
import re
import subprocess
import sys
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "skripte"))
from mehrfarbig_probe import modell_3mf  # noqa: E402  (Quader je Filament, wie Bambu Studio)

MODELLE = {  # Name -> Quader (b, t, h, x, y, Filament)
    "ein": [(30, 30, 10, 90, 90, 1)],
    "zwei": [(30, 30, 10, 60, 90, 1), (30, 30, 10, 120, 90, 2)],
    "vier": [(25, 25, 10, 60, 60, 1), (25, 25, 10, 120, 60, 2), (25, 25, 10, 60, 120, 3), (25, 25, 10, 120, 120, 4)],
}


def drucker(m):
    return [f"Bambu Lab {m} 0.4 nozzle", f"0.20mm Standard @BBL {m}", f"Bambu PLA Basic @BBL {m}"]


def ww(plaetze, filamente=None, modus="je_filament", **zusatz):
    p = {"modus": modus, "duesen": [{"platz": x, "durchmesser": 0.4} for x in plaetze]}
    if filamente is not None:
        p["filamente"] = filamente
    p.update(zusatz)
    return p


H2C_PLAN = {"modus": "je_filament", "duesen": [{"seite": "links", "platz": 0, "durchmesser": 0.4},
                                               {"seite": "rechts", "platz": 1, "durchmesser": 0.4}], "filamente": [0, 1]}

# Fall: (Name, Drucker, Modell, Plan, Turm aus, erwarteter Exit neu, erwarteter Exit alt (None = egal), Vergleich alt/neu)
FAELLE = []
for M in ("H3C", "P3C"):
    FAELLE += [
        (f"{M}_ein", M, "ein", None, False, 0, 0, True),
        (f"{M}_zwei_ohne_plan", M, "zwei", None, False, 0, 9, False),
        (f"{M}_zwei_ohne_plan_turm_aus", M, "zwei", None, True, 0, 9, False),
        (f"{M}_vier_ohne_plan", M, "vier", None, False, 0, 9, False),
        (f"{M}_zwei_plan", M, "zwei", ww([0, 1], [0, 1]), False, 0, 2, False),
        (f"{M}_zwei_plan_turm_aus", M, "zwei", ww([0, 1], [0, 1]), True, 0, 2, False),
        (f"{M}_vier_plan", M, "vier", ww([0, 1, 2, 3]), False, 0, 2, False),
        (f"{M}_vier_plan_luecken", M, "vier", ww([1, 3, 4, 6], [6, 4, 3, 1]), False, 0, 2, False),
        (f"{M}_vier_ams_geteilt", M, "vier", ww([0, 2], [0, 0, 0, 2]), False, 0, 2, False),
        (f"{M}_vier_auto", M, "vier", ww([0, 1, 2, 3], modus="auto_spuelen"), False, 0, 2, False),
        # Fehlerfälle (Exit 6): zwei Filamente auf einem Werkzeug ohne AMS, Platz außerhalb, rechte Seite
        (f"{M}_F_geteilt_ohne_ams", M, "zwei", ww([1], [1, 1]), False, 6, 2, False),
        (f"{M}_F_platz_gross", M, "zwei", ww([0, 9]), False, 6, 2, False),
        (f"{M}_F_rechts", M, "zwei", H2C_PLAN, False, 6, 6, False),
        # Mehrdurchmesser am Werkzeugwechsler: bis pp7 Exit 6, seit pp8 freigegeben (docs/PP8.md, Probe probe/pp8)
        (f"{M}_mehrdurchmesser_seit_pp8", M, "zwei", ww([0, 1], [0, 1], modus="mehrdurchmesser"), False, 0, 2, False),
    ]
# Gegenprobe: muss wie pp5 ausgehen
FAELLE += [
    ("X1C_ein", "X1C", "ein", None, False, 0, 0, True),
    ("X1C_zwei", "X1C", "zwei", None, False, 0, 0, True),
    ("X1C_vier", "X1C", "vier", None, False, 0, 0, True),
    ("H2C_ein", "H2C", "ein", None, False, 0, 0, True),
    ("H2C_zwei_plan", "H2C", "zwei", H2C_PLAN, False, 0, 0, True),
    ("H2C_zwei_ohne_plan", "H2C", "zwei", None, False, 9, 9, True),
    ("H2D_zwei", "H2D", "zwei", None, False, 0, 0, True),
    # Düsenplan am H2D: bis pp7 Exit 6 (Plan nur für den H2C), seit pp8 erlaubt (links/rechts je eine Düse)
    ("H2D_plan_seit_pp8", "H2D", "zwei", H2C_PLAN, False, 0, 6, False),
]
X1C = ["Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C"]


def gcode_auswerten(aus):
    erg = {}
    with zipfile.ZipFile(aus) as z:
        namen = z.namelist()
        g = sorted(n for n in namen if n.endswith(".gcode"))
        if g:
            text = z.read(g[0]).decode("utf-8", "replace")
            wechsel, t_befehle, zuordnung = 0, {}, {}
            for zeile in text.splitlines():
                zeile = zeile.split(";")[0].strip()
                m = re.match(r"M620 S(\d+)A", zeile)
                if m and int(m.group(1)) < 255:
                    wechsel += 1
                m = re.match(r"T(\d+)$", zeile)
                if m:
                    t_befehle[m.group(1)] = t_befehle.get(m.group(1), 0) + 1
                m = re.match(r"M620\.6 I(\d+) H(-?\d+)", zeile)
                if m:
                    zuordnung.setdefault(int(m.group(1)) + 1, set()).add(int(m.group(2)))
            erg["wechsel"] = wechsel
            erg["t_befehle"] = t_befehle
            erg["werkzeug_je_filament_gcode"] = {k: sorted(v) for k, v in sorted(zuordnung.items())}
            erg["turm"] = sum(1 for z_ in text.splitlines() if z_.startswith("; FEATURE:") and "tower" in z_.lower())
        if "Metadata/slice_info.config" in namen:
            t = z.read("Metadata/slice_info.config").decode("utf-8", "replace")
            fil = []
            for f in re.findall(r"<filament [^>]*>", t):
                a = dict(re.findall(r'(\w+)="([^"]*)"', f))
                fil.append({k: a.get(k) for k in ("id", "group_id", "nozzle_diameter", "used_g", "volume_type") if k in a})
            erg["slice_info_filamente"] = fil
            m = re.search(r'key="filament_maps" value="([^"]*)"', t)
            if m:
                erg["filament_maps"] = m.group(1)
    return erg


def slicen(binr, ziel, name, m, modell, plan, turm_aus):
    profile = os.path.join(os.path.dirname(binr), "resources", "profiles", "BBL")
    os.makedirs(ziel, exist_ok=True)
    ma, pr, fi = X1C if m == "X1C" else drucker(m)
    prozess = pr
    if turm_aus:
        pd = os.path.join(ziel, f"{name}_prozess.json")
        r = subprocess.run([sys.executable, "-I", "skripte/profil_flach.py", profile, "process", pr, pd], check=False,
                           capture_output=True, text=True)
        if r.returncode != 0:
            return {"exit": "Profil", "fehler": [f"FEHLER profil_flach: {r.stderr[-200:]}"], "hinweise": [], "t65535": False}
        p = json.load(open(pd, encoding="utf-8"))
        p["enable_prime_tower"] = "0"
        json.dump(p, open(pd, "w", encoding="utf-8"), indent=1)
        prozess = pd
    n = len({t[5] for t in MODELLE[modell]})
    aus = os.path.join(ziel, f"{name}.gcode.3mf")
    args = [binr, "--profile-dir", profile, "--machine", ma, "--process", prozess, "--log", "3"]
    args += sum((["--filament", fi] for _ in range(n)), [])
    args += ["--out", aus]
    if plan is not None:
        pd = os.path.join(ziel, f"{name}_plan.json")
        json.dump(plan, open(pd, "w", encoding="utf-8"))
        args += ["--duesen", pd]
    args.append(os.path.join(os.path.dirname(ziel), f"{modell}.3mf"))
    try:
        r = subprocess.run(args, capture_output=True, text=True, timeout=900, check=False)
        rc, out, err = r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired:
        rc, out, err = "Zeit", "", ""
    open(os.path.join(ziel, f"{name}.log"), "w", encoding="utf-8").write(out + "\n--- stderr ---\n" + err)
    erg = {"exit": rc, "fehler": [z for z in err.splitlines() if z.startswith("FEHLER")],
           "hinweise": [z for z in err.splitlines() if z.startswith(("Hinweis", "Warnung", "Düsenplan", "  "))][:30],
           "t65535": "T65535" in err}
    if rc != 0:
        # volle Meldung (z. B. Bambus Platzhalter-Parser: mehrere Zeilen mit „^“), ohne Fortschrittszeilen
        erg["stderr_ende"] = [z for z in err.splitlines() if not re.match(r"^\d+% ", z)][-25:]
    m_f = re.search(r"Filament: ([\d.]+) mm, ([\d.]+) g", out)
    m_z = re.search(r"Druckzeit: (\d+) s", out)
    if m_f:
        erg["filament_mm"], erg["filament_g"] = float(m_f.group(1)), float(m_f.group(2))
    if m_z:
        erg["zeit_s"] = int(m_z.group(1))
    if rc == 0 and os.path.exists(aus):
        erg.update(gcode_auswerten(aus))
    return erg


def gleich(a, b):
    """Inhaltlich gleich wie bei pp5 (Bambu slict mehrfarbig nicht immer deterministisch): Exit, Wechsel, Filament
    ±0,5 %, Druckzeit ±1 %."""
    if a["exit"] != b["exit"]:
        return False
    if a["exit"] != 0:
        return True
    if a.get("wechsel") != b.get("wechsel"):
        return False
    fa, fb = a.get("filament_mm", 0), b.get("filament_mm", 0)
    za, zb = a.get("zeit_s", 0), b.get("zeit_s", 0)
    return abs(fa - fb) <= 0.005 * max(fa, fb, 1) and abs(za - zb) <= 0.01 * max(za, zb, 1)


def main():
    neu, alt, ziel = sys.argv[1:4]
    nur = set(sys.argv[4:])
    ziel = os.path.abspath(ziel)
    os.makedirs(ziel, exist_ok=True)
    for name, teile in MODELLE.items():
        modell_3mf(os.path.join(ziel, f"{name}.3mf"), teile)
    zeilen = ["| Fall | Exit neu (soll) | Exit pp5 | Wechsel | Werkzeug je Filament (G-Code H) | group_id (slice_info) | "
              "Filament mm | Zeit s | wie pp5 | Bemerkung |", "|---|---|---|---|---|---|---|---|---|---|"]
    alle, fehlschlag = [], False
    for name, m, modell, plan, turm_aus, soll_neu, soll_alt, vergleich in FAELLE:
        if nur and name not in nur:
            continue
        e_neu = slicen(neu, os.path.join(ziel, "neu"), name, m, modell, plan, turm_aus)
        e_alt = slicen(alt, os.path.join(ziel, "alt"), name, m, modell, plan, turm_aus)
        ok = e_neu["exit"] == soll_neu and (soll_alt is None or e_alt["exit"] == soll_alt)
        wie = gleich(e_neu, e_alt)
        if vergleich and not wie:
            ok = False
        fehlschlag |= not ok
        gid = ",".join(f"{f.get('id')}:{f.get('group_id')}" for f in e_neu.get("slice_info_filamente", []))
        bem = []
        if not ok:
            bem.append("**ABWEICHUNG**")
        if e_neu.get("t65535"):
            bem.append("Log T65535 (Bambus End-G-Code)")
        if e_neu["fehler"]:
            bem.append(e_neu["fehler"][0].replace("|", "/")[:160])
        zeilen.append(f"| {name} | {e_neu['exit']} ({soll_neu}) | {e_alt['exit']} | {e_neu.get('wechsel', '-')} | "
                      f"{e_neu.get('werkzeug_je_filament_gcode', '-')} | {gid or '-'} | {e_neu.get('filament_mm', '-')} | "
                      f"{e_neu.get('zeit_s', '-')} | {('ja' if wie else 'nein') if vergleich else '–'} | {' '.join(bem) or '–'} |")
        print(f"\n== {name}: neu Exit {e_neu['exit']} (soll {soll_neu}), pp5 Exit {e_alt['exit']}, ok={ok}", flush=True)
        for z in e_neu.get("stderr_ende", []):
            print("   ! " + z[:400])
        print("   neu: " + json.dumps({k: v for k, v in e_neu.items() if k not in ("hinweise", "stderr_ende")}, ensure_ascii=False, default=str))
        for h in e_neu["hinweise"]:
            print("   | " + h[:300])
        print("   pp5: " + json.dumps({k: e_alt.get(k) for k in ("exit", "fehler", "wechsel", "filament_mm", "zeit_s",
                                                                    "werkzeug_je_filament_gcode", "t65535")},
                                     ensure_ascii=False, default=str))
        alle.append({"fall": name, "ok": ok, "neu": e_neu, "alt": e_alt})
    text = "\n".join(zeilen) + "\n"
    open(os.path.join(ziel, "werkzeug.md"), "w", encoding="utf-8").write(text)
    json.dump(alle, open(os.path.join(ziel, "werkzeug.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False,
              default=str)
    print("\n" + text)
    sys.exit(1 if fehlschlag else 0)


if __name__ == "__main__":
    main()
