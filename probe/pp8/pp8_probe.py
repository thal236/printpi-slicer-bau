#!/usr/bin/env python3
"""pp8-Probe: Filamentwechsel je Schicht an Druckern mit mehreren Düsen, gemischte Düsengrößen an H3C/P3C/H2D,
mehrere Ereignisse.

Slict die Fälle mit dem neuen Programm und prüft G-Code, slice_info.config und Bericht inhaltlich (kein
Dateivergleich). Alles Wichtige steht im Job-Log. Am Drucker ist damit nichts geprüft.

Aufruf: python3 -I probe/pp8/pp8_probe.py <printpi-slicer> <Ergebnisordner> [<resources mit Bambus Original-Regelsatz>]
Ergebnis: <Ergebnisordner>/pp8.md, pp8.json, je Fall Log, Bericht, Plan. Exit 1, wenn ein Fall FALSCH ist.
"""
import importlib.util
import json
import re
import subprocess
import sys
import zipfile
from collections import Counter
from pathlib import Path

HIER = Path(__file__).resolve().parent
SKRIPTE = HIER.parent.parent / "skripte"


def modul(name, pfad):
    spec = importlib.util.spec_from_file_location(name, pfad)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


mach = modul("mach", HIER.parent / "pp7" / "mach.py")
probe = modul("probe", SKRIPTE / "probe.py")

NEU, ZIEL = sys.argv[1], Path(sys.argv[2])
RES_ORIGINAL = sys.argv[3] if len(sys.argv) > 3 and Path(sys.argv[3]).is_dir() else ""
ZIEL.mkdir(parents=True, exist_ok=True)
D = mach.alle(ZIEL / "dateien")
PROFILE = str(Path(NEU).resolve().parent / "resources" / "profiles" / "BBL")
EPS = 1e-3

# Modell -> (Druckerprofil 0,4, Prozess, Filament 0,4, Kürzel im Filamentnamen)
MODELLE = {
    "X1C": ("Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C", "X1C"),
    "H2C": ("Bambu Lab H2C 0.4 nozzle", "0.20mm Standard @BBL H2C", "Bambu PLA Basic @BBL H2C", "H2C"),
    "H2D": ("Bambu Lab H2D 0.4 nozzle", "0.20mm Standard @BBL H2D", "Bambu PLA Basic @BBL H2D", "H2D"),
    "H2DP": ("Bambu Lab H2D Pro 0.4 nozzle", "0.20mm Standard @BBL H2DP", "Bambu PLA Basic @BBL H2DP", "H2DP"),
    "X2D": ("Bambu Lab X2D 0.4 nozzle", "0.20mm Standard @BBL X2D", "Bambu PLA Basic @BBL X2D 0.4 nozzle", "X2D"),
    "H3C": ("Bambu Lab H3C 0.4 nozzle", "0.20mm Standard @BBL H3C", "Bambu PLA Basic @BBL H3C", "H3C"),
    "P3C": ("Bambu Lab P3C 0.4 nozzle", "0.20mm Standard @BBL P3C", "Bambu PLA Basic @BBL P3C", "P3C"),
}
ZWEI_EXTRUDER = ("H2C", "H2D", "H2DP", "X2D")


def filament(m, d=0.4):
    return MODELLE[m][2] if abs(d - 0.4) < EPS else f"Bambu PLA Basic @BBL {MODELLE[m][3]} {d:g} nozzle"


def duese(m, platz, d=0.4, typ=None):
    e = {"platz": platz, "durchmesser": d}
    if m in ZWEI_EXTRUDER:
        e["seite"] = "links" if platz == 0 else "rechts"
    if typ:
        e["typ"] = typ
    return e


def plan(m, plaetze, filamente=None, modus="je_filament", groessen=None, **zusatz):
    p = {"modus": modus, "duesen": [duese(m, x, (groessen or {}).get(x, 0.4)) for x in plaetze]}
    if filamente is not None:
        p["filamente"] = filamente
    p.update(zusatz)
    return p


def quader_stl(pfad, x0, y0, z0, b, t, h):
    p = [(x0 + dx, y0 + dy, z0 + dz) for dx in (0, b) for dy in (0, t) for dz in (0, h)]
    zeilen = ["solid q"]
    for a, c, e in mach.DREIECKE:
        zeilen += ["facet normal 0 0 0", " outer loop"] + [f"  vertex {p[i][0]} {p[i][1]} {p[i][2]}" for i in (a, c, e)] + [" endloop", "endfacet"]
    Path(pfad).write_text("\n".join(zeilen + ["endsolid q"]) + "\n", encoding="utf-8")
    return str(pfad)


# Eigene Modelle: zwei/drei Quader (je eigenes Filament, ohne Platte -> werden angeordnet), Sockel + feiner Aufsatz
mach.schreibe(D / "zwei_farben.3mf", [(20, 20, 6, 60, 118, 1), (20, 20, 6, 120, 118, 2)])
mach.schreibe(D / "drei_farben.3mf", [(20, 20, 6, 60, 118, 1), (20, 20, 6, 120, 118, 2), (20, 20, 6, 180, 118, 3)])
SOCKEL = quader_stl(D / "sockel.stl", 0, 0, 0, 30, 30, 10)
AUFSATZ = quader_stl(D / "aufsatz.stl", 10, 10, 10, 10, 10, 4)


def ereignisse(name, liste):
    p = D / f"{name}.json"
    mach.ereignis_json(p, liste, modus="MultiAsSingle" if any(e[1] == "ToolChange" for e in liste) else None)
    return ("--ereignisse", str(p))


def gcode_daten(zeilen):
    """Je Schicht: z, Pausen, eigener Text, Filamentwechsel (M620 S<n>A) mit Zeilennummer; dazu Turm und Spülen."""
    schichten, vor = [], []
    for i, z in enumerate(zeilen):
        if z.startswith("; CHANGE_LAYER"):
            schichten.append({"z": None, "pause": [], "eigen": [], "wechsel": [], "wechsel_zeile": []})
        elif z.startswith("; Z_HEIGHT:") and schichten and schichten[-1]["z"] is None:
            schichten[-1]["z"] = float(z.split(":", 1)[1])
        elif z.startswith("; PAUSE_PRINTING") and schichten:
            schichten[-1]["pause"].append(i)
        elif z.startswith("; CUSTOM_GCODE") and schichten:
            schichten[-1]["eigen"].append(i)
        elif z.startswith("M620 S"):
            m = re.match(r"M620 S(\d+)A", z)
            if m and int(m.group(1)) < 255:
                if schichten:
                    schichten[-1]["wechsel"].append(int(m.group(1)) + 1)
                    schichten[-1]["wechsel_zeile"].append(i)
                else:
                    vor.append(int(m.group(1)) + 1)
    return schichten, vor


def hoehen_je_werkzeug(text):
    """Schichthöhen beim Extrudieren je Werkzeug (T<n> = Filament n+1), wie skripte/t86_mehr_auswerten.py: Brücken
    (melden die Fadendicke), Turm und Stützen (folgen der Schichtung aller Objekte) zählen nicht."""
    werkzeug = schicht = merkmal = None
    nr = spuelen = 0
    hoehen, erste, merkmale = {}, {}, Counter()
    for zeile in text.splitlines():
        if zeile.startswith(";"):
            if zeile.startswith("; LAYER_HEIGHT: "):
                schicht = zeile.split(":", 1)[1].strip()
                nr += 1
            elif zeile.startswith("; FEATURE: "):
                merkmal = zeile.split(":", 1)[1].strip()
                merkmale[merkmal] += 1
            elif zeile.startswith("; FLUSH_START"):
                spuelen += 1
            continue
        befehl = zeile.split(";", 1)[0].strip()
        m = re.match(r"^T(\d+)(?:\s+H(-?\d+))?$", befehl)
        if m:
            if int(m.group(1)) < 255:
                werkzeug = int(m.group(1))
            continue
        if werkzeug is None or not schicht or not befehl.startswith(("G1 ", "G2 ", "G3 ")):
            continue
        me = re.search(r"\bE(-?[0-9.]+)", befehl)
        if not me or float(me.group(1)) <= 0 or not ("X" in befehl or "Y" in befehl):
            continue
        if merkmal and (merkmal == "Bridge" or merkmal == "Prime tower" or merkmal.startswith("Support")):
            continue
        hoehen.setdefault(werkzeug, Counter())[schicht] += 1
        if nr == 1:
            erste.setdefault(werkzeug, Counter())[schicht] += 1
    return {"schichten": hoehen, "erste": erste, "merkmale": merkmale, "spuelen": spuelen}


def slice_info(aus):
    erg = {"filamente": {}, "duesen": {}, "werte": {}}
    with zipfile.ZipFile(aus) as z:
        if "Metadata/slice_info.config" not in z.namelist():
            return erg
        t = z.read("Metadata/slice_info.config").decode("utf-8", "replace")
    for f in re.findall(r"<filament [^>]*>", t):
        a = dict(re.findall(r'(\w+)="([^"]*)"', f))
        erg["filamente"][int(a.get("id", 0))] = a
    for f in re.findall(r"<nozzle [^>]*>", t):
        a = dict(re.findall(r'(\w+)="([^"]*)"', f))
        erg["duesen"][int(a.get("id", -1))] = a
    for k, w in re.findall(r'<metadata key="(\w+)" value="([^"]*)"', t):
        erg["werte"][k] = w
    return erg


def lauf(name, m, modell=None, filamente=None, plan_=None, args=(), res=None, prozess=None):
    """Ein Lauf. filamente: Liste von Profilnamen (Vorgabe: zwei mal 0,4)."""
    o = ZIEL / "neu"
    o.mkdir(parents=True, exist_ok=True)
    aus, log, ber = o / f"{name}.gcode.3mf", o / f"{name}.log", o / f"{name}.bericht.json"
    for alt in (aus, ber):
        alt.unlink(missing_ok=True)
    cmd = [NEU, "--profile-dir", PROFILE]
    if res:
        cmd += ["--resources", res]
    cmd += ["--machine", MODELLE[m][0], "--process", prozess or MODELLE[m][1]]
    for f in filamente if filamente is not None else [filament(m), filament(m)]:
        cmd += ["--filament", f]
    if plan_ is not None:
        pd = o / f"{name}.plan.json"
        pd.write_text(json.dumps(plan_, indent=1) + "\n", encoding="utf-8")
        cmd += ["--duesen", str(pd)]
    cmd += ["--out", str(aus), "--bericht", str(ber), *args]
    if modell is not None:
        cmd.append(str(modell))
    with log.open("w", encoding="utf-8") as fh:
        try:
            rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT, timeout=900, check=False).returncode
        except subprocess.TimeoutExpired:
            rc = 124
    text = log.read_text(encoding="utf-8", errors="replace")
    e = {"exit": rc, "log": text, "aus": aus.exists(), "bericht": {}, "fehler": "", "schichten": [], "vor": []}
    mm_ = re.search(r"^FEHLER: (.*)$", text, re.M)
    if mm_:
        e["fehler"] = mm_.group(1)
    elif rc != 0:
        e["fehler"] = " / ".join(text.strip().splitlines()[-3:])
    mm_ = re.search(r"^Feinbereich: (\{.*\})$", text, re.M)
    if mm_:
        e["fein"] = json.loads(mm_.group(1))
    e["turm_zeile"] = bool(re.search(r"^Turm: ", text, re.M))
    mm_ = re.search(r"^Filament: ([0-9.]+) mm", text, re.M)
    e["filament_mm"] = float(mm_.group(1)) if mm_ else None
    if ber.exists():
        try:
            e["bericht"] = json.loads(ber.read_text(encoding="utf-8"))
        except ValueError as x:
            e["fehler"] += f" [Bericht nicht lesbar: {x}]"
    if rc == 0 and aus.exists():
        with zipfile.ZipFile(aus) as z:
            g = sorted(n for n in z.namelist() if n.endswith(".gcode"))
            roh = z.read(g[0]).decode("utf-8", "replace") if g else ""
        zeilen = roh.splitlines()
        e["schichten"], e["vor"] = gcode_daten(zeilen)
        a = hoehen_je_werkzeug(roh)
        e["hoehen"] = {t: dict(c) for t, c in a["schichten"].items()}     # Werkzeug (T = Filament-1) -> Schichthöhen
        e["erste"] = {t: dict(c) for t, c in a["erste"].items()}
        e["spuelen"] = a["spuelen"]
        e["turm"] = sum(n for k, n in a["merkmale"].items() if "tower" in k.lower())
        e["info"] = slice_info(aus)
        # Einstellungen, mit denen geslict wurde (Kommentarblock am Ende des G-Codes)
        e["cfg"] = {k: w.strip() for k, w in re.findall(r"^; (initial_layer_line_width|initial_layer_infill_line_width|layer_height) = (.*)$", roh, re.M)}
    print(f"-- {name}: Exit {rc} {e['fehler'][:300]}", flush=True)
    for z in text.splitlines():
        if re.match(r"(Hinweis|Warnung|Ereignis|Düsenplan|  Filament|  Platz|  Werte|Feinbereich|Mehrdurchmesser|  erwartet|  Schichtraster)", z):
            print("     " + z[:260], flush=True)
    return e


ZEILEN, ERGEBNISSE = [], []


def fall(name, erwartung, ok, ist):
    urteil = "ok" if ok is True else ("OFFEN" if ok is None else "FALSCH")
    ist = str(ist).replace("|", "/").replace("\n", " ")
    ZEILEN.append(f"| {name} | {erwartung} | {ist} | {urteil} |")
    ERGEBNISSE.append({"fall": name, "erwartung": erwartung, "ist": ist, "urteil": urteil})
    print(f"== {name}: {urteil} – [{erwartung}] {ist}", flush=True)


def grund(e):
    return e["bericht"].get("fehler_grund", "")


def abbruch(name, e, code, wort, erwartung):
    ok = e["exit"] == code and (wort is None or grund(e) == wort) and not e["aus"]
    fall(name, erwartung, ok, f"Exit {e['exit']}, Grund „{grund(e)}“, Zieldatei {'da' if e['aus'] else 'keine'}: {e['fehler'][:220]}")


def wechsel_in_schichten(e):
    return [(s["z"], f) for s in e["schichten"] for f in s["wechsel"]]


def erste_schicht_ab(e, z):
    for s in e["schichten"]:
        if s["z"] is not None and s["z"] > z - 1e-6:
            return s["z"]
    return None


def duesen_text(e):
    info = e.get("info", {})
    teile = []
    for fid, a in sorted(info.get("filamente", {}).items()):
        teile.append(f"F{fid}→Düse {a.get('group_id', '?')}" + (f" ({a.get('nozzle_diameter')} mm)" if a.get("nozzle_diameter") else ""))
    return ", ".join(teile) + f"; filament_maps „{info.get('werte', {}).get('filament_maps', '')}“"


def pruefe_wechsel(name, m, e, soll, basis=None, plan_=None, erwartung=""):
    """soll: [(z_ereignis, Filament)] in Reihenfolge. Prüft: Wechsel genau in der ersten Schicht ab z, kein weiterer
    Wechsel in den Schichten, Bericht (Stand, z_ist, Düse), slice_info (group_id = Düse im Bericht, filament_maps passt,
    mit Plan: geplanter Platz)."""
    if e["exit"] != 0 or not e["schichten"]:
        fall(name, erwartung, False, f"Exit {e['exit']}: {e['fehler'][:260]}")
        return
    fehler = []
    ist = wechsel_in_schichten(e)
    soll_s = [(erste_schicht_ab(e, z), f) for z, f in soll]
    if len(ist) != len(soll_s) or any(a[1] != b_[1] or b_[0] is None or abs(a[0] - b_[0]) > EPS for a, b_ in zip(ist, soll_s)):
        fehler.append(f"Wechsel in Schichten {ist}, erwartet {soll_s}")
    if basis is not None and basis.get("exit") == 0 and e["vor"] != basis["vor"]:
        fehler.append(f"Wechsel vor dem Druck {e['vor']}, ohne Ereignis {basis['vor']}")
    ber = e["bericht"]
    tc = [x for x in ber.get("ereignisse", []) if x.get("typ") == "ToolChange"]
    if len(tc) != len(soll) or any(x.get("stand") != "angewandt" for x in tc):
        fehler.append(f"Bericht Ereignisse {tc}")
    info = e.get("info", {})
    fmaps = info.get("werte", {}).get("filament_maps", "").split()
    je_fil = {d.get("filament"): d for d in ber.get("duesen_je_filament", [])}
    for x, (_z, f), (zs, _f) in zip(tc, soll, soll_s):
        if zs is not None and abs(x.get("z_ist", -1) - zs) > EPS:
            fehler.append(f"z_ist {x.get('z_ist')} statt {zs}")
        if m == "X1C":
            continue
        d = x.get("duese") or {}
        a = info.get("filamente", {}).get(f, {})
        if str(d.get("platz")) != str(a.get("group_id")):
            fehler.append(f"F{f}: Bericht Düse {d.get('platz')}, slice_info group_id {a.get('group_id')}")
        if m in ZWEI_EXTRUDER and (len(fmaps) < f or str(d.get("extruder")) != fmaps[f - 1]):
            fehler.append(f"F{f}: Extruder {d.get('extruder')} laut Düse, filament_maps {fmaps}")
    if plan_ is not None and plan_.get("filamente"):
        druckt = {1} | {f for _z, f in soll}
        for f, platz in enumerate(plan_["filamente"], start=1):
            a = info.get("filamente", {}).get(f)
            if f not in druckt:
                # Filament geladen, druckt aber nicht: steht nicht in slice_info und nicht in der Düsenliste des Berichts
                if a is not None or f in je_fil:
                    fehler.append(f"F{f} druckt nicht, steht aber in slice_info/Bericht")
                continue
            if a is None:
                fehler.append(f"F{f} fehlt in slice_info")
            elif str(a.get("group_id")) != str(platz):
                fehler.append(f"F{f}: group_id {a.get('group_id')}, Plan Platz {platz}")
    folge = [(x.get("z"), x.get("filament")) for x in ber.get("filament_folge", [])]
    fall(name, erwartung, not fehler,
         ("; ".join(fehler) + " – " if fehler else "") +
         f"Wechsel {ist}, davor {e['vor']}, Folge {folge}, {duesen_text(e)}, Düse je Filament laut Bericht "
         f"{[(k, v.get('platz'), v.get('extruder')) for k, v in sorted(je_fil.items())]}, Turm-Abschnitte {e.get('turm')}, "
         f"Filament {e.get('filament_mm')} mm")


# ---- Fähigkeit -------------------------------------------------------------------------------------------------
v = subprocess.run([NEU, "--version"], capture_output=True, text=True, check=False).stdout
fall("V", "Merktexte printpi-studio-v2 und printpi-duesen-wechsel-v1, Version …-pp8",
     "printpi-studio-v2" in v and "printpi-duesen-wechsel-v1" in v and "-pp8" in v, v.strip().replace("\n", " / ")[:240])

W10 = ereignisse("w10", [(10.0, "ToolChange", 2, "")])
WUERFEL = D / "wuerfel.3mf"

# ---- Teil 1: Filamentwechsel ab 10,0 mm je Modell, ohne und mit Düsenplan --------------------------------------
PLAENE = {
    "H2C": [("plan", plan("H2C", [0, 1], [0, 1])), ("plan_r", plan("H2C", [0, 1, 2], [2, 0])), ("plan_eine", plan("H2C", [0], [0, 0]))],
    "H2D": [("plan", plan("H2D", [0, 1], [0, 1])), ("plan_r", plan("H2D", [0, 1], [1, 0])), ("plan_eine", plan("H2D", [0, 1], [1, 1]))],
    "H2DP": [("plan", plan("H2DP", [0, 1], [0, 1])), ("plan_r", plan("H2DP", [0, 1], [1, 0]))],
    "X2D": [("plan", plan("X2D", [0, 1], [0, 1])), ("plan_r", plan("X2D", [0, 1], [1, 0]))],
    "H3C": [("plan", plan("H3C", [0, 2], [0, 2])), ("plan_r", plan("H3C", [3, 5], [5, 3])), ("plan_eine", plan("H3C", [0], [0, 0]))],
    "P3C": [("plan", plan("P3C", [0, 2], [0, 2])), ("plan_r", plan("P3C", [3, 5], [5, 3])), ("plan_eine", plan("P3C", [0], [0, 0]))],
}
for M in ("X1C", "H2C", "H2D", "H2DP", "X2D", "H3C", "P3C"):
    basis = lauf(f"W_{M}_basis", M, WUERFEL, filamente=[filament(M)])
    if M == "H2C":
        e = lauf(f"W_{M}_ohne", M, WUERFEL, args=W10)
        abbruch(f"W_{M}_ohne", e, 9, None, "H2C mit zwei Filamenten ohne Düsenplan bleibt Exit 9")
    else:
        e = lauf(f"W_{M}_ohne", M, WUERFEL, args=W10)
        pruefe_wechsel(f"W_{M}_ohne", M, e, [(10.0, 2)], basis, None, f"{M} ohne Plan: Wechsel auf Filament 2 genau in Schicht 10,0 mm, kein weiterer")
    laenge = {}
    for pname, p in PLAENE.get(M, []):
        e = lauf(f"W_{M}_{pname}", M, WUERFEL, plan_=p, args=W10)
        laenge[pname] = e.get("filament_mm")
        pruefe_wechsel(f"W_{M}_{pname}", M, e, [(10.0, 2)], basis, p,
                       f"{M} mit Plan {p['filamente']}: Wechsel in Schicht 10,0 mm, Filament 2 auf Platz {p['filamente'][1]}")
    # Spülen: teilen sich beide Filamente eine Düse, wird beim Wechsel gespült (mehr Filament); an eigener Düse nicht.
    if laenge.get("plan") and laenge.get("plan_eine"):
        mehr = laenge["plan_eine"] - laenge["plan"]
        fall(f"W_{M}_spuelen", f"{M}: beide Filamente auf einer Düse brauchen mehr Filament (Spülen) als je eigene Düse",
             mehr > 20.0, f"eine Düse {laenge['plan_eine']} mm, eigene Düsen {laenge['plan']} mm, Unterschied {mehr:.1f} mm, "
                          f"ohne Ereignis mit einem Filament {basis.get('filament_mm')} mm")

# Fehlerfälle zu Teil 1
e = lauf("F_dynamisch", "H2C", WUERFEL, plan_=plan("H2C", [0, 1, 2], None, modus="auto_spuelen", filamentweiche=True), args=W10)
abbruch("F_dynamisch", e, 6, "dynamische_zuordnung", "H2C Filamentweiche + auto_spuelen + Wechsel: Exit 6 dynamische_zuordnung")
e = lauf("F_gemischt_H2C", "H2C", WUERFEL, filamente=[filament("H2C"), filament("H2C", 0.6)],
         plan_=plan("H2C", [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6}), args=W10)
abbruch("F_gemischt_H2C", e, 6, "gemischte_duesen", "H2C mehrdurchmesser + Wechsel: Exit 6 gemischte_duesen")
e = lauf("F_gemischt_H3C", "H3C", WUERFEL, filamente=[filament("H3C"), filament("H3C", 0.6)],
         plan_=plan("H3C", [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6}), args=W10)
abbruch("F_gemischt_H3C", e, 6, "gemischte_duesen", "H3C mehrdurchmesser + Wechsel: Exit 6 gemischte_duesen")
e = lauf("F_gleiches_filament", "H3C", WUERFEL, args=ereignisse("w10_f1", [(10.0, "ToolChange", 1, "")]))
abbruch("F_gleiches_filament", e, 6, "gleiches_filament", "Wechsel auf das Filament, das schon druckt: Exit 6 gleiches_filament")
e = lauf("F_zwei_wechsel_eine_schicht", "H3C", WUERFEL, filamente=[filament("H3C")] * 3,
         args=ereignisse("w_gleich", [(10.05, "ToolChange", 2, ""), (10.1, "ToolChange", 3, "")]))
abbruch("F_zwei_wechsel_eine_schicht", e, 6, "gleiche_schicht", "zwei Wechsel in derselben Schicht (10,05 und 10,1 mm): Exit 6 gleiche_schicht")
e = lauf("F_zwei_pausen_eine_schicht", "X1C", WUERFEL, filamente=[filament("X1C")],
         args=ereignisse("p_gleich", [(5.0, "PausePrint", 1, ""), (5.05, "PausePrint", 1, "")]))
abbruch("F_zwei_pausen_eine_schicht", e, 6, "gleiche_schicht", "zwei Pausen in derselben Schicht: Exit 6 gleiche_schicht")

# ---- Teil 3: mehrere Ereignisse, Pause + Wechsel in einer Schicht, Höhenbereich, variable Schichthöhe -----------
T3 = {"X1C": None, "H3C": plan("H3C", [0, 1, 2], [0, 1, 2]), "H2D": None, "H2C": plan("H2C", [0, 1, 2], [0, 1, 2])}
for M, p in T3.items():
    drei = [filament(M)] * 3
    # M1: Pause 4, Wechsel 2 ab 8, eigener Text 12, zurück auf 1 ab 14, Filament 3 ab 16
    e = lauf(f"M1_{M}", M, WUERFEL, filamente=drei, plan_=p,
             args=ereignisse("m1", [(4.0, "PausePrint", 1, ""), (8.0, "ToolChange", 2, ""), (12.0, "Custom", 1, "M117 PP8"),
                                    (14.0, "ToolChange", 1, ""), (16.0, "ToolChange", 3, "")]))
    if e["exit"] == 0 and e["schichten"]:
        pausen = [s["z"] for s in e["schichten"] if s["pause"]]
        eigen = [s["z"] for s in e["schichten"] if s["eigen"]]
        ok_m = len(pausen) == 1 and abs(pausen[0] - 4.0) < EPS and len(eigen) == 1 and abs(eigen[0] - 12.0) < EPS
        if not ok_m:
            fall(f"M1_{M}_marken", "Pause bei 4,0 und eigener Text bei 12,0 mm je einmal", False, f"Pausen {pausen}, eigener Text {eigen}")
    pruefe_wechsel(f"M1_{M}", M, e, [(8.0, 2), (14.0, 1), (16.0, 3)], None, p,
                   f"{M}: fünf Ereignisse (Pause 4, Wechsel→2 ab 8, Text 12, Wechsel→1 ab 14, Wechsel→3 ab 16)")
    # M2: Pause und Wechsel in derselben Schicht
    e = lauf(f"M2_{M}", M, WUERFEL, filamente=drei, plan_=p,
             args=ereignisse("m2", [(10.0, "PausePrint", 1, ""), (10.0, "ToolChange", 2, "")]))
    if e["exit"] == 0 and e["schichten"]:
        s10 = [s for s in e["schichten"] if s["z"] is not None and abs(s["z"] - 10.0) < EPS]
        reihenfolge = "?"
        if s10 and s10[0]["pause"] and s10[0]["wechsel_zeile"]:
            reihenfolge = "Pause vor Wechsel" if s10[0]["pause"][0] < s10[0]["wechsel_zeile"][0] else "Wechsel vor Pause"
        if not (s10 and len(s10[0]["pause"]) == 1):
            fall(f"M2_{M}_pause", "Pause in Schicht 10,0 mm", False, f"Schicht 10,0: {s10[:1]}")
        pruefe_wechsel(f"M2_{M}", M, e, [(10.0, 2)], None, p, f"{M}: Pause und Wechsel in Schicht 10,0 mm, beide im Ergebnis ({reihenfolge})")
    else:
        fall(f"M2_{M}", f"{M}: Pause und Wechsel in derselben Schicht", False, f"Exit {e['exit']}: {e['fehler'][:260]}")
    # M3: Wechsel in einem Höhenbereich (10–20 mm mit 0,10 mm), Ereignis bei 15,05 -> erste Schicht ab 15,05 = 15,1
    e = lauf(f"M3_{M}", M, D / "bereich.3mf", filamente=drei, plan_=p, args=ereignisse("m3", [(15.05, "ToolChange", 2, "")]))
    zs = erste_schicht_ab(e, 15.05) if e["schichten"] else None
    pruefe_wechsel(f"M3_{M}", M, e, [(15.05, 2)], None, p,
                   f"{M}: Wechsel im Höhenbereich 10–20 mm (0,10 mm), Ereignis 15,05 → Schicht {zs} (erwartet 15,1), {len(e['schichten'])} Schichten")
    if e["exit"] == 0 and (zs is None or abs(zs - 15.1) > EPS or len(e["schichten"]) != 250):
        fall(f"M3_{M}_schicht", "Schicht 15,1 mm, 250 Schichten", False, f"Schicht {zs}, {len(e['schichten'])} Schichten")
    # M4: Wechsel mit variabler Schichthöhe (Profil 0,2 → 0,08 → 0,28), Ereignis bei 10,0
    e = lauf(f"M4_{M}", M, D / "profil.3mf", filamente=drei, plan_=p, args=ereignisse("m4", [(10.0, "ToolChange", 2, "")]))
    zs = erste_schicht_ab(e, 10.0) if e["schichten"] else None
    pruefe_wechsel(f"M4_{M}", M, e, [(10.0, 2)], None, p,
                   f"{M}: Wechsel mit Schichthöhen-Profil, Ereignis 10,0 → Schicht {zs}, {len(e['schichten'])} Schichten")

# ---- Teil 2: gemischte Düsengrößen --------------------------------------------------------------------------------


def haeufigste(e, werkzeug):
    c = Counter(e.get("hoehen", {}).get(werkzeug, {}))
    for h, n in e.get("erste", {}).get(werkzeug, {}).items():
        c[h] -= n
    c = +c
    return float(c.most_common(1)[0][0]) if c else None


def pruefe_mix(name, m, e, groessen, erwartet, erwartung, p):
    """groessen: Düsengröße je Filament; erwartet: häufigste Schichthöhe je Filament (None = nicht prüfen)."""
    if e["exit"] != 0:
        fall(name, erwartung, False, f"Exit {e['exit']}: {e['fehler'][:300]}")
        return
    fehler = []
    info = e["info"]
    if info["werte"].get("multi_nozzle_diameter_mode") not in ("1", "true"):
        fehler.append(f"multi_nozzle_diameter_mode = {info['werte'].get('multi_nozzle_diameter_mode')}")
    hoehen, benutzt = [], set()
    for f, d in enumerate(groessen, start=1):
        a = info["filamente"].get(f, {})
        gid = a.get("group_id")
        nd = info["duesen"].get(int(gid), {}) if gid not in (None, "") else {}
        dn = nd.get("nozzle_diameter") or nd.get("diameter") or a.get("nozzle_diameter")
        if dn is None or abs(float(dn) - d) > EPS:
            fehler.append(f"F{f}: Düse {gid} mit {dn} mm, Plan {d}")
        if gid in benutzt:
            fehler.append(f"Düse {gid} doppelt")
        benutzt.add(gid)
        if str(gid) not in [str(x["platz"]) for x in p["duesen"]]:
            fehler.append(f"F{f}: Düse {gid} steht nicht im Plan")
        h = haeufigste(e, f - 1)
        hoehen.append(h)
        if erwartet[f - 1] is not None and (h is None or abs(h - erwartet[f - 1]) > EPS):
            fehler.append(f"F{f}: häufigste Schichthöhe {h}, erwartet {erwartet[f - 1]}")
        for hs in e.get("hoehen", {}).get(f - 1, {}):
            if float(hs) < 0.2 * d - 1e-4 or float(hs) > 0.7 * d + 1e-4:
                if e.get("erste", {}).get(f - 1, {}).get(hs, 0) < e["hoehen"][f - 1][hs]:
                    fehler.append(f"F{f}: Schichthöhe {hs} außerhalb 0,2–0,7 × {d}")
    breiten = [e.get("cfg", {}).get(k) for k in ("initial_layer_line_width", "initial_layer_infill_line_width")]
    if m in ("H3C", "P3C") and breiten != ["0.42", "0.42"]:
        fehler.append(f"Linienbreiten der ersten Schicht {breiten}, Bambu Studio setzt am Werkzeugwechsler 0,42 / 0,42")
    fall(name, erwartung, not fehler,
         ("; ".join(fehler) + " – " if fehler else "") + f"Erstschicht-Linienbreiten {breiten}, " +
         f"Schichthöhe je Filament {hoehen} bei Düsen {groessen}, alle Höhen {e.get('hoehen')}, {duesen_text(e)}, "
         f"Düsen laut slice_info {[(k, v.get('nozzle_diameter') or v.get('diameter')) for k, v in sorted(info['duesen'].items())]}, "
         f"Turm-Abschnitte {e.get('turm')}, Feinbereich {e.get('fein')}")


def mix_faelle(M, zusatz="", res=None):
    f4, f6, f2 = filament(M), filament(M, 0.6), filament(M, 0.2)
    # zwei Größen 0,4 + 0,6
    p = plan(M, [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6})
    e = lauf(f"D_{M}_mix{zusatz}", M, D / "zwei_farben.3mf", filamente=[f4, f6], plan_=p, res=res)
    pruefe_mix(f"D_{M}_mix{zusatz}", M, e, [0.4, 0.6], [0.2, 0.3], f"{M} 0,4 + 0,6: je Düse eigene Schichthöhe (0,2 / 0,3 mm)", p)
    if zusatz:
        return
    # feine Düse links/auf Platz 0 nicht möglich (0,4-Variante als Hauptdüse bleibt), darum 0,2 auf Platz 1
    p = plan(M, [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.2})
    e = lauf(f"D_{M}_mix02", M, D / "zwei_farben.3mf", filamente=[f4, f2], plan_=p)
    pruefe_mix(f"D_{M}_mix02", M, e, [0.4, 0.2], [0.2, 0.1], f"{M} 0,4 + 0,2: 0,2 / 0,1 mm", p)
    # Feinbereich auto: Sockel (0,4) mit feinem Aufsatz (0,2) als ein Objekt aus Teilen
    p = plan(M, [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.2}, feinbereich="auto",
             teile=[{"datei": SOCKEL, "filament": 1}, {"datei": AUFSATZ, "filament": 2}])
    e = lauf(f"D_{M}_fein", M, None, filamente=[f4, f2], plan_=p)
    fein = e.get("fein") or {}
    if e["exit"] == 0:
        ber = (fein.get("bereiche") or [{}])[0]
        ok = bool(fein.get("aktiv")) and abs(ber.get("von", -1) - 10.0) < 0.05 and abs(ber.get("bis", -1) - 14.0) < 0.05
        if not ok:
            fall(f"D_{M}_fein_bereich", "Feinbereich aktiv, Z 10–14 mm", False, f"{fein}")
    pruefe_mix(f"D_{M}_fein", M, e, [0.4, 0.2], [None, None], f"{M} Feinbereich auto (Sockel 0,4, Aufsatz 0,2 bei Z 10–14 mm)", p)
    # Feinbereich als Zahl
    p = dict(p, feinbereich=0.08)
    e = lauf(f"D_{M}_fein008", M, None, filamente=[f4, f2], plan_=p)
    pruefe_mix(f"D_{M}_fein008", M, e, [0.4, 0.2], [None, None], f"{M} Feinbereich 0,08 mm im Z-Bereich des Aufsatzes", p)
    # eigene Schichthöhe im Plan
    p = plan(M, [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6}, schichthoehe=0.24)
    e = lauf(f"D_{M}_h024", M, D / "zwei_farben.3mf", filamente=[f4, f6], plan_=p)
    pruefe_mix(f"D_{M}_h024", M, e, [0.4, 0.6], [0.24, 0.36], f"{M} 0,4 + 0,6 mit \"schichthoehe\": 0,24 → 0,24 / 0,36 mm", p)
    # falsches Filamentprofil (0,4-Profil auf 0,6-Düse)
    e = lauf(f"D_{M}_profil", M, D / "zwei_farben.3mf", filamente=[f4, f4], plan_=plan(M, [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6}))
    abbruch(f"D_{M}_profil", e, 6, None, f"{M}: 0,4-Filamentprofil auf 0,6-Düse: Exit 6")


for M in ("H3C", "P3C"):
    mix_faelle(M)
    f4, f6, f2 = filament(M), filament(M, 0.6), filament(M, 0.2)
    # drei Größen, Plätze mit Lücke
    p = plan(M, [0, 2, 5], [0, 2, 5], modus="mehrdurchmesser", groessen={2: 0.6, 5: 0.2})
    e = lauf(f"D_{M}_mix3", M, D / "drei_farben.3mf", filamente=[f4, f6, f2], plan_=p)
    pruefe_mix(f"D_{M}_mix3", M, e, [0.4, 0.6, 0.2], [0.2, 0.3, 0.1], f"{M} 0,4 + 0,6 + 0,2 auf Platz 0/2/5: 0,2 / 0,3 / 0,1 mm", p)
    # zwei gleich große Werkzeuge in umgekehrter Reihenfolge: Bambu darf sie tauschen (Hinweis), Größe muss stimmen
    p = plan(M, [1, 3, 4], [3, 1, 4], modus="mehrdurchmesser", groessen={4: 0.6})
    e = lauf(f"D_{M}_tausch", M, D / "drei_farben.3mf", filamente=[f4, f4, f6], plan_=p)
    ist = [e["info"]["filamente"].get(f, {}).get("group_id") for f in (1, 2, 3)] if e["exit"] == 0 else []
    pruefe_mix(f"D_{M}_tausch", M, e, [0.4, 0.4, 0.6], [0.2, 0.2, 0.3],
               f"{M} Plan [3, 1, 4] mit 0,4/0,4/0,6: Düsen aus dem Plan, richtige Größe (Bambu wählte {ist})", p)
    # zwei Filamente auf einem Werkzeug im Mehrdurchmesser-Modus
    e = lauf(f"D_{M}_geteilt", M, D / "drei_farben.3mf", filamente=[f4, f4, f6],
             plan_=plan(M, [0, 1], [0, 0, 1], modus="mehrdurchmesser", groessen={1: 0.6}))
    abbruch(f"D_{M}_geteilt", e, 6, None, f"{M} mehrdurchmesser, zwei Filamente auf einem Werkzeug: Exit 6")
    # gleiche Größe bleibt wie pp6 (Plan je_filament)
    p = plan(M, [0, 1], [0, 1])
    e = lauf(f"D_{M}_gleich", M, D / "zwei_farben.3mf", plan_=p)
    ok = e["exit"] == 0 and [e["info"]["filamente"].get(f, {}).get("group_id") for f in (1, 2)] == ["0", "1"]
    fall(f"D_{M}_gleich", f"{M} gleiche Größe mit Plan [0, 1]", ok, f"Exit {e['exit']}, {duesen_text(e) if e['exit'] == 0 else e['fehler'][:200]}")

# Eigenes Prozessprofil ("from": "User"), das initial_layer_line_width selbst nennt: der Wert bleibt, Warnung im Bericht;
# der nicht genannte Schlüssel wird 0,42.
eigen = ZIEL / "eigen.prozess.json"
eigen.write_text(json.dumps({"type": "process", "name": "pp8 eigen", "from": "User", "inherits": MODELLE["H3C"][1],
                             "initial_layer_line_width": "0.45"}, indent=1), encoding="utf-8")
e = lauf("D_H3C_eigenes_profil", "H3C", D / "zwei_farben.3mf", filamente=[filament("H3C"), filament("H3C", 0.6)],
         plan_=plan("H3C", [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6}), prozess=str(eigen))
br = [e.get("cfg", {}).get(k) for k in ("initial_layer_line_width", "initial_layer_infill_line_width")]
warn = [w for w in e["bericht"].get("warnungen", []) if "initial_layer_line_width" in w]
fall("D_H3C_eigenes_profil", "eigenes Prozessprofil mit initial_layer_line_width 0,45: bleibt 0,45 mit Warnung, die andere Breite 0,42",
     e["exit"] == 0 and br == ["0.45", "0.42"] and len(warn) == 1, f"Exit {e['exit']}, Breiten {br}, Warnungen {warn} {e['fehler'][:200]}")

for M in ("H2D", "H2DP"):
    mix_faelle(M)
    if RES_ORIGINAL:
        mix_faelle(M, "_originalregeln", RES_ORIGINAL)
e = lauf("D_X2D_mix", "X2D", D / "zwei_farben.3mf", filamente=[filament("X2D"), filament("X2D", 0.6)],
         plan_=plan("X2D", [0, 1], [0, 1], modus="mehrdurchmesser", groessen={1: 0.6}))
abbruch("D_X2D_mix", e, 6, None, "X2D mehrdurchmesser: Exit 6 (Bambu hat keinen Regelsatz für das Modell)")
for M in ("H2D", "H2DP", "X2D"):
    for pname, fil in (("gleich", [0, 1]), ("gleich_r", [1, 0])):
        p = plan(M, [0, 1], fil)
        e = lauf(f"D_{M}_{pname}", M, D / "zwei_farben.3mf", plan_=p)
        ok = e["exit"] == 0 and [e["info"]["filamente"].get(f, {}).get("group_id") for f in (1, 2)] == [str(x) for x in fil]
        ok = ok and e["info"]["werte"].get("filament_maps", "").split() == [str(x + 1) for x in fil]
        fall(f"D_{M}_{pname}", f"{M} gleiche Größe, feste Seite je Filament {fil}", ok,
             f"Exit {e['exit']}, {duesen_text(e) if e['exit'] == 0 else e['fehler'][:200]}")
e = lauf("D_H2D_auto", "H2D", D / "zwei_farben.3mf", plan_=plan("H2D", [0, 1], None, modus="auto_spuelen"))
abbruch("D_H2D_auto", e, 6, None, "H2D Plan mit auto_spuelen: Exit 6 (ohne --duesen slicen)")

# ---- Ausgabe -----------------------------------------------------------------------------------------------------
falsch = sum(1 for x in ERGEBNISSE if x["urteil"] == "FALSCH")
offen = sum(1 for x in ERGEBNISSE if x["urteil"] == "OFFEN")
kopf = ["# pp8-Probe: Filamentwechsel je Schicht an Mehrdüsen-Druckern, gemischte Düsengrößen", "",
        f"{len(ERGEBNISSE)} Fälle, {falsch} falsch, {offen} offen. Nur geslict, nichts am Drucker geprüft.", "",
        "| Fall | Erwartung | Ist | Urteil |", "|---|---|---|---|"]
(ZIEL / "pp8.md").write_text("\n".join(kopf + ZEILEN) + "\n", encoding="utf-8")
(ZIEL / "pp8.json").write_text(json.dumps(ERGEBNISSE, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
for g in (ZIEL / "neu").glob("*.gcode.3mf"):
    g.unlink()
print(f"pp8-Probe: {len(ERGEBNISSE)} Fälle, {falsch} falsch, {offen} offen")
sys.exit(1 if falsch else 0)
