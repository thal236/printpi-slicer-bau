#!/usr/bin/env python3
"""pp7-Probe: Studio-Daten am Modell (Höhenbereich, Schichthöhen-Profil, Ereignisse je Schicht, Platten).

Slict die Abnahmefälle mit dem neuen Programm, prüft G-Code und Bericht inhaltlich (Schichtzahl, Marken, Höhen;
kein Dateivergleich) und vergleicht ohne neue Argumente mit dem Release pp6 (A0, skripte/pp3_vergleich.py).
Alles Wichtige steht im Job-Log. Am Drucker ist damit nichts geprüft.

Aufruf: python3 -I probe/pp7/pp7_probe.py <neu printpi-slicer> <pp6 printpi-slicer> <Ergebnisordner> [<voll bambu-studio>]
Ergebnis: <Ergebnisordner>/pp7.md, pp7.json, je Fall Log, Bericht und G-Code. Exit 1, wenn ein Fall FALSCH ist.
Mit <voll> (unverändertes Bambu Studio): Fall P1 zusätzlich gegen dessen Schichthöhen (±0,001 mm).
"""
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

HIER = Path(__file__).resolve().parent
SKRIPTE = HIER.parent.parent / "skripte"


def modul(name, pfad):
    spec = importlib.util.spec_from_file_location(name, pfad)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


mach = modul("mach", HIER / "mach.py")
probe = modul("probe", SKRIPTE / "probe.py")

NEU, ALT, ZIEL = sys.argv[1], sys.argv[2], Path(sys.argv[3])
VOLL = sys.argv[4] if len(sys.argv) > 4 else ""
ZIEL.mkdir(parents=True, exist_ok=True)
D = mach.alle(ZIEL / "dateien")
T85 = HIER.parent / "t85"

X04 = ("Bambu Lab X1 Carbon 0.4 nozzle", "0.20mm Standard @BBL X1C", "Bambu PLA Basic @BBL X1C")
X02 = ("Bambu Lab X1 Carbon 0.2 nozzle", "0.10mm Standard @BBL X1C 0.2 nozzle", "Bambu PLA Basic @BBL X1C 0.2 nozzle")
X08 = ("Bambu Lab X1 Carbon 0.8 nozzle", "0.40mm Standard @BBL X1C 0.8 nozzle", "Bambu PLA Basic @BBL X1C 0.8 nozzle")
EPS = 1e-3


def profile_von(binr):
    return str(Path(binr).resolve().parent / "resources" / "profiles" / "BBL")


def prozess_datei(name, grund, werte):
    """Prozessprofil mit Abweichungen: kleine Datei, die vom Bambu-Profil erbt (nur die Abweichungen stehen darin)."""
    p = ZIEL / f"{name}.prozess.json"
    p.write_text(json.dumps(dict({"type": "process", "name": f"pp7 {name}", "from": "User", "inherits": grund}, **werte),
                            indent=1), encoding="utf-8")
    return str(p)


def slice_(binr, ordner, name, modell, drucker=X04, filamente=1, prozess=None, args=(), bericht=True):
    """Ein Lauf. Rückgabe: dict mit exit, log, Schichtdaten (wenn G-Code da), Bericht (wenn geschrieben)."""
    ordner.mkdir(parents=True, exist_ok=True)
    aus, log, ber = ordner / f"{name}.gcode.3mf", ordner / f"{name}.log", ordner / f"{name}.bericht.json"
    for alt in (aus, ber):
        alt.unlink(missing_ok=True)
    cmd = [binr, "--profile-dir", profile_von(binr), "--machine", drucker[0], "--process", prozess or drucker[1]]
    for _ in range(filamente):
        cmd += ["--filament", drucker[2]]
    cmd += ["--out", str(aus), *args]
    if bericht:
        cmd += ["--bericht", str(ber)]
    cmd.append(str(modell))
    with log.open("w", encoding="utf-8") as fh:
        try:
            rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT, timeout=900, check=False).returncode
        except subprocess.TimeoutExpired:
            rc = 124
    (ordner / f"{name}.exit").write_text(f"{rc}\n", encoding="utf-8")
    text = log.read_text(encoding="utf-8", errors="replace")
    erg = {"exit": rc, "log": text, "aus": aus.exists(), "bericht": None, "fehler": ""}
    m = re.search(r"^FEHLER: (.*)$", text, re.M)
    if m:
        erg["fehler"] = m.group(1)
    m = re.search(r"^Turm: (\S+) (\S+) (\S+) (\S+)", text, re.M)
    if m:
        erg["turm"] = [float(x) for x in m.groups()]
    if ber.exists():
        try:
            erg["bericht"] = json.loads(ber.read_text(encoding="utf-8"))
        except ValueError as e:
            erg["fehler"] += f" [Bericht nicht lesbar: {e}]"
    if rc == 0 and aus.exists():
        with zipfile.ZipFile(aus) as z:
            g = sorted(n for n in z.namelist() if n.endswith(".gcode"))
            if g:
                roh = z.read(g[0])
                (ordner / f"{name}.gcode").write_bytes(roh)
                zeilen = roh.decode("utf-8", "replace").splitlines()
                erg.update(probe.schicht_daten(zeilen))
                erg["zeilen"] = zeilen
                erg.update({k: v for k, v in probe.auswerten(ordner / f"{name}.gcode").items() if k in ("objekte", "mitten")})
    return erg


def hoehen(e):
    zs = [s["z"] for s in e["schichten"]]
    return zs, [round(b - a, 5) for a, b in zip([0.0] + zs[:-1], zs)]


def b(e):
    return e.get("bericht") or {}


def grund(e):
    return b(e).get("fehler_grund", "")


ZEILEN, ERGEBNISSE = [], []


def fall(name, erwartung, ok, ist):
    urteil = "ok" if ok is True else ("OFFEN" if ok is None else "FALSCH")
    ZEILEN.append(f"| {name} | {erwartung} | {ist} | {urteil} |")
    ERGEBNISSE.append({"fall": name, "erwartung": erwartung, "ist": ist, "urteil": urteil})
    print(f"== {name}: {urteil} – {ist}", flush=True)


def abbruch(name, e, code, wort, erwartung):
    """Fehlerfall: Exitcode, Grund im Bericht, keine Zieldatei."""
    ok = e["exit"] == code and (not wort or grund(e) == wort) and not e["aus"] and b(e).get("exit") == code
    fall(name, erwartung, ok, f"Exit {e['exit']}, Grund „{grund(e)}“, Zieldatei {'da' if e['aus'] else 'keine'}, "
                              f"Bericht exit {b(e).get('exit')}: {e['fehler'][:150]}")


N = ZIEL / "neu"

# ---- Fähigkeit -------------------------------------------------------------------------------------------------
v = subprocess.run([NEU, "--version"], capture_output=True, text=True, check=False).stdout
fall("V", "Merktext printpi-studio-v1, Version …-pp7", "printpi-studio-v1" in v and "-pp7" in v, v.strip().replace("\n", " / ")[:200])

# ---- B: Höhenbereich -------------------------------------------------------------------------------------------
e = slice_(NEU, N, "B1", D / "bereich.3mf")
if e["exit"] == 0 and e.get("schichten"):
    zs, hs = hoehen(e)
    innen = [h for z, h in zip(zs, hs) if 10 + EPS < z <= 20 + EPS]
    aussen = [h for z, h in zip(zs, hs) if not 10 + EPS < z <= 20 + EPS]
    ber = (b(e).get("objekte") or [{}])[0].get("bereiche") or [{}]
    ok = (len(zs) == 250 and all(abs(h - 0.1) < EPS for h in innen) and all(abs(h - 0.2) < EPS for h in aussen)
          and ber[0].get("stand") == "angewandt" and ber[0].get("werte", {}).get("layer_height") == "0.1")
    fall("B1", "250 Schichten (1 + 49 + 100 + 100), 0,10 nur zwischen 10 und 20 mm, Bericht angewandt", ok,
         f"{len(zs)} Schichten, innen {len(innen)}× {sorted(set(innen))}, außen {len(aussen)}× {sorted(set(aussen))}, "
         f"Bericht {ber[0].get('stand')} {ber[0].get('werte')}")
else:
    fall("B1", "250 Schichten", False, f"Exit {e['exit']}: {e['fehler'][:200]}")
e = slice_(NEU, N, "B2", D / "bereich.3mf", drucker=X08)
ber = (b(e).get("objekte") or [{}])[0].get("bereiche") or [{}]
abbruch("B2", e, 6, "ausserhalb_duese", f"Düse 0,8: Exit 6, Bericht nennt die Grenze (hier {ber[0].get('grenzen_mm')})")
if ber[0].get("grenzen_mm") != [0.16, 0.56]:
    fall("B2_grenze", "Bericht: grenzen_mm [0.16, 0.56]", False, str(ber[0]))

# ---- P: Schichthöhen-Profil ------------------------------------------------------------------------------------
p1 = slice_(NEU, N, "P1", D / "profil.3mf")
if p1["exit"] == 0 and p1.get("schichten"):
    zs, hs = hoehen(p1)
    sp = (b(p1).get("objekte") or [{}])[0].get("schichtprofil", {})
    mitte = [h for z, h in zip(zs, hs) if 9 < z < 11.5]
    oben = [h for z, h in zip(zs, hs) if z > 17]
    unten = [h for z, h in zip(zs, hs) if z < 4.5]
    ok = (all(0.08 - EPS <= h <= 0.28 + EPS for h in hs) and all(abs(h - 0.08) < 0.005 for h in mitte)
          and all(abs(h - 0.28) < 0.02 for h in oben[:-1]) and all(abs(h - 0.2) < 0.005 for h in unten)
          and abs(zs[-1] - 20) < 0.28 and sp.get("stand") == "angewandt" and sp.get("schichten") == len(zs))
    fall("P1", "Schichthöhen folgen dem Profil 0,2 → 0,08 → 0,28", ok,
         f"{len(zs)} Schichten, unten {sorted(set(unten))[:3]}, Mitte {sorted(set(mitte))[:3]}, oben {sorted(set(oben))[-3:]}, "
         f"letzte Höhe {zs[-1]}, Bericht {sp}")
else:
    fall("P1", "Schichthöhen folgen dem Profil", False, f"Exit {p1['exit']}: {p1['fehler'][:200]}")
e = slice_(NEU, N, "P2", D / "profil.3mf", drucker=X02)
sp = (b(e).get("objekte") or [{}])[0].get("schichtprofil", {})
abbruch("P2", e, 6, "ausserhalb_duese", f"Düse 0,2, streng: Exit 6 ausserhalb_duese, keine Zieldatei (Bericht {sp})")
e = slice_(NEU, N, "P3", D / "profil.3mf", drucker=X02, args=("--schichtprofil", "verwerfen"))
if e["exit"] == 0 and e.get("schichten"):
    zs, hs = hoehen(e)
    sp = (b(e).get("objekte") or [{}])[0].get("schichtprofil", {})
    ok = (len(set(round(h, 3) for h in hs[1:])) == 1 and sp.get("stand") == "verworfen" and sp.get("grund") == "ausserhalb_duese"
          and len(b(e).get("warnungen", [])) > 0)
    fall("P3", "verwerfen: Exit 0, gleichmäßige Schichten, Bericht verworfen + Warnung", ok,
         f"{len(zs)} Schichten, Höhen {sorted(set(round(h, 3) for h in hs))}, Bericht {sp.get('stand')}/{sp.get('grund')}, "
         f"Warnungen {b(e).get('warnungen')}")
else:
    fall("P3", "verwerfen: Exit 0", False, f"Exit {e['exit']}: {e['fehler'][:200]}")
e = slice_(NEU, N, "P4", D / "profil.3mf", prozess=prozess_datei("P4", X04[1], {"initial_layer_print_height": "0.25"}))
abbruch("P4", e, 6, "erste_schicht", "andere erste Schichthöhe (0,25): Exit 6 erste_schicht")

# ---- E: Ereignisse je Schicht ----------------------------------------------------------------------------------
def pausen(e):
    return [(s["z"], s["pause"]) for s in e.get("schichten", []) if s["pause"]]


def eigene(e):
    return [(s["z"], s["eigen"]) for s in e.get("schichten", []) if s["eigen"]]


# Pausen-G-Code des Zieldruckers aus dem CONFIG_BLOCK des G-Codes (machine_pause_gcode)
def pausen_gcode(e):
    for z in e.get("zeilen", []):
        if z.startswith("; machine_pause_gcode = "):
            return z.split(" = ", 1)[1].strip()
    return None


e = slice_(NEU, N, "E1", D / "wuerfel.3mf", args=("--ereignisse", str(D / "pause5.json")))
ev = (b(e).get("ereignisse") or [{}])[0]
ps = pausen(e)
ok = (e["exit"] == 0 and len(ps) == 1 and abs(ps[0][0] - 5.0) < EPS and ps[0][1] == [pausen_gcode(e)] and pausen_gcode(e)
      and ev.get("stand") == "angewandt" and abs(ev.get("z_ist", 0) - 5.0) < EPS and not eigene(e))
fall("E1", "genau eine Pause mit dem Pausen-G-Code des Zieldruckers nach dem Schichtwechsel bei ≈ 5,0 mm; z_ist im Bericht", ok,
     f"Exit {e['exit']}, Pausen {ps}, Pausen-G-Code Ziel „{pausen_gcode(e)}“, Bericht {ev} {e['fehler'][:120]}")
e1 = e
e = slice_(NEU, N, "E2", D / "pause_in_datei.3mf")
ok = e["exit"] == 0 and not pausen(e) and b(e).get("nicht_benutzt", {}).get("ereignisse_in_datei") == 1 and not b(e).get("ereignisse")
fall("E2", "Pause nur in der 3MF: keine Pause, Bericht ereignisse_in_datei 1", ok,
     f"Exit {e['exit']}, Pausen {pausen(e)}, nicht_benutzt {b(e).get('nicht_benutzt')}")
e = slice_(NEU, N, "E2b", D / "pause_in_datei.3mf", args=("--ereignisse", str(D / "leer.json")))
ok = e["exit"] == 0 and not pausen(e) and b(e).get("nicht_benutzt", {}).get("ereignisse_in_datei") == 1
fall("E2b", "Pause in der 3MF, --ereignisse mit leerer Liste: keine Pause", ok, f"Exit {e['exit']}, Pausen {pausen(e)}")
e = slice_(NEU, N, "E3", D / "wuerfel.3mf", prozess="0.28mm Extra Draft @BBL X1C", args=("--ereignisse", str(D / "pause5.json")))
ev = (b(e).get("ereignisse") or [{}])[0]
ps = pausen(e)
if e["exit"] == 0 and len(ps) == 1:
    zs, _ = hoehen(e)
    naechste = min(zs, key=lambda z: (abs(z - 5.0), -z))
    ok = abs(ps[0][0] - naechste) < EPS and abs(ps[0][0] - 5.0) <= 0.14 + EPS and abs(ev.get("z_ist", 0) - ps[0][0]) < EPS
    fall("E3", "Schichthöhe 0,28: nächstliegende Schicht, Abweichung höchstens 0,14 mm", ok,
         f"Pause bei {ps[0][0]}, nächstliegende Schicht {naechste}, Bericht {ev}")
else:
    fall("E3", "Schichthöhe 0,28: eine Pause", False, f"Exit {e['exit']}, Pausen {ps}: {e['fehler'][:200]}")
e = slice_(NEU, N, "E4", D / "wuerfel.3mf", args=("--ereignisse", str(D / "eigen8.json")))
ev = (b(e).get("ereignisse") or [{}])[0]
eg = eigene(e)
anzahl = sum(1 for z in e.get("zeilen", []) if z.strip() == "M117 PP7")
ok = (e["exit"] == 0 and len(eg) == 1 and abs(eg[0][0] - 8.0) < EPS and eg[0][1] == ["M117 PP7"] and anzahl == 1
      and ev.get("stand") == "angewandt" and not pausen(e))
fall("E4", "eigener Text M117 PP7 genau einmal nach dem Schichtwechsel ≈ 8,0 mm", ok,
     f"Exit {e['exit']}, Marken {eg}, Zeilen „M117 PP7“: {anzahl}, Bericht {ev} {e['fehler'][:120]}")
e = slice_(NEU, N, "E5", D / "wuerfel.3mf", filamente=2, args=("--ereignisse", str(D / "wechsel10.json")))
ev = (b(e).get("ereignisse") or [{}])[0]
if e["exit"] == 0 and e.get("schichten"):
    w = [(s["z"], s["wechsel"]) for s in e["schichten"] if s["wechsel"]]
    ok = (e["vor"] == [0] and len(w) == 1 and w[0][1] == [1] and abs(w[0][0] - 10.0) < EPS and ev.get("stand") == "angewandt"
          and abs(ev.get("z_ist", 0) - 10.0) < EPS)
    fall("E5", "zwei Filamente, Wechsel auf 2 bei 10,0 mm: darunter nur Filament 1, darüber nur 2, ein Wechsel", ok,
         f"Wechsel vor dem Druck {e['vor']}, in Schichten {w}, Bericht {ev}")
else:
    fall("E5", "Filamentwechsel bei 10,0 mm", False, f"Exit {e['exit']}: {e['fehler'][:200]}")
e = slice_(NEU, N, "E6", D / "wuerfel.3mf", args=("--ereignisse", str(D / "wechsel10.json")))
abbruch("E6", e, 6, "nur_ein_filament", "Filamentwechsel mit einem Filament: Exit 6 nur_ein_filament")
e = slice_(NEU, N, "E6b", D / "wuerfel.3mf", filamente=2, args=("--ereignisse", str(D / "wechsel10_f3.json")))
abbruch("E6b", e, 6, "filament_fehlt", "Wechsel auf Filament 3 bei zwei Filamenten: Exit 6 filament_fehlt")
e = slice_(NEU, N, "E7", D / "wuerfel.3mf", args=("--ereignisse", str(D / "pause25.json")))
abbruch("E7", e, 6, "ueber_objekt", "Pause bei 25 mm am 20-mm-Würfel: Exit 6 ueber_objekt")
e = slice_(NEU, N, "E8", D / "nacheinander.3mf", args=("--platte-aus-3mf", "--ereignisse", str(D / "pause5.json")))
abbruch("E8", e, 6, "nach_objekt", "Pause bei „nacheinander drucken“: Exit 6 nach_objekt")
e = slice_(NEU, N, "E9", D / "wuerfel.3mf", args=("--ereignisse", str(D / "kaputt.json")))
abbruch("E9", e, 2, "", "kaputte Ereignis-Datei: Exit 2")
e = slice_(NEU, N, "E10", D / "wuerfel.3mf", args=("--schichtprofil", "klemmen"))
abbruch("E10", e, 2, "", "--schichtprofil klemmen gibt es nicht: Exit 2")

# ---- L: Platten ------------------------------------------------------------------------------------------------
def monoton(e):
    zs, _ = hoehen(e)
    return all(b2 >= a - 1e-6 for a, b2 in zip(zs, zs[1:])), len(zs)


def einstellung(e, k):
    for x in b(e).get("platte", {}).get("einstellungen", []):
        if x.get("schluessel") == k:
            return x
    return {}


e = slice_(NEU, N, "L1", D / "nacheinander.3mf", args=("--platte-aus-3mf",))
if e["exit"] == 0 and e.get("schichten"):
    mono, n = monoton(e)
    es = einstellung(e, "print_sequence")
    fall("L1", "Platte 1 „nacheinander“ mit --platte-aus-3mf: Objekt für Objekt", (not mono) and n == 200 and es.get("stand") == "angewandt",
         f"{n} Schichtwechsel, Höhen {'steigen nur' if mono else 'beginnen neu (Objekt für Objekt)'}, Bericht {es}")
else:
    fall("L1", "Objekt für Objekt", False, f"Exit {e['exit']}: {e['fehler'][:200]}")
e = slice_(NEU, N, "L1o", D / "nacheinander.3mf")
if e["exit"] == 0 and e.get("schichten"):
    mono, n = monoton(e)
    es = einstellung(e, "print_sequence")
    fall("L1o", "ohne Schalter: Schicht für Schicht, Bericht verworfen (ohne_schalter)",
         mono and n == 100 and es.get("stand") == "verworfen" and es.get("grund") == "ohne_schalter",
         f"{n} Schichtwechsel, Höhen {'steigen nur' if mono else 'beginnen neu'}, Bericht {es}")
else:
    fall("L1o", "Schicht für Schicht", False, f"Exit {e['exit']}: {e['fehler'][:200]}")
e = slice_(NEU, N, "L1p", D / "nacheinander.3mf", args=("--platte-aus-3mf",),
           prozess=prozess_datei("L1p", X04[1], {"print_sequence": "by layer"}))
if e["exit"] == 0 and e.get("schichten"):
    mono, n = monoton(e)
    es = einstellung(e, "print_sequence")
    fall("L1p", "Schalter, aber print_sequence steht in der Prozessdatei: Prozessdatei geht vor",
         mono and n == 100 and es.get("grund") == "prozessdatei_geht_vor", f"{n} Schichtwechsel, Bericht {es}")
else:
    fall("L1p", "Prozessdatei geht vor", False, f"Exit {e['exit']}: {e['fehler'][:200]}")


def konfig(e, k):
    """Wert aus dem CONFIG_BLOCK des G-Codes (womit wirklich geslict wurde)."""
    for z in e.get("zeilen", []):
        if z.startswith(f"; {k} = "):
            return z.split(" = ", 1)[1].strip()
    return None


# Plattentyp der Platte (curr_bed_type) mit und ohne Schalter
l3, l3o = slice_(NEU, N, "L3", D / "plattentyp.3mf", args=("--platte-aus-3mf",)), slice_(NEU, N, "L3o", D / "plattentyp.3mf")
es, eso = einstellung(l3, "curr_bed_type"), einstellung(l3o, "curr_bed_type")
fall("L3", "Plattentyp der Platte (Textured PEI Plate): mit Schalter im G-Code, ohne Schalter nicht und Bericht verworfen",
     l3["exit"] == 0 and l3o["exit"] == 0 and konfig(l3, "curr_bed_type") == "Textured PEI Plate"
     and konfig(l3o, "curr_bed_type") not in (None, "Textured PEI Plate") and es.get("stand") == "angewandt"
     and eso.get("stand") == "verworfen" and eso.get("grund") == "ohne_schalter",
     f"Exit {l3['exit']}/{l3o['exit']}, curr_bed_type mit „{konfig(l3, 'curr_bed_type')}“, ohne „{konfig(l3o, 'curr_bed_type')}“, "
     f"Bericht mit {es}, ohne {eso} {l3['fehler'][:100]}")
# Plattentyp in der Prozessdatei: ohne Schalter wie bisher als unbekannter Schlüssel entfernt (im Bericht genannt), mit Schalter gilt er
pt = prozess_datei("S", X04[1], {"curr_bed_type": "Textured PEI Plate"})
s1, s2 = slice_(NEU, N, "S1", D / "wuerfel.3mf", prozess=pt), slice_(NEU, N, "S2", D / "wuerfel.3mf", prozess=pt, args=("--platte-aus-3mf",))
weg = b(s1).get("profil_schluessel_entfernt", {}).get("prozess", [])
fall("S", "curr_bed_type in der Prozessdatei: ohne Schalter entfernt und im Bericht genannt, mit --platte-aus-3mf angewandt",
     s1["exit"] == 0 and s2["exit"] == 0 and "curr_bed_type" in weg and konfig(s1, "curr_bed_type") != "Textured PEI Plate"
     and konfig(s2, "curr_bed_type") == "Textured PEI Plate",
     f"Exit {s1['exit']}/{s2['exit']}, entfernt {weg}, curr_bed_type ohne „{konfig(s1, 'curr_bed_type')}“, mit „{konfig(s2, 'curr_bed_type')}“")

e = slice_(NEU, N, "L2", D / "platten.3mf", args=("--platte", "2", "--ereignisse", str(D / "pause5.json")))
if e["exit"] == 0 and e.get("schichten"):
    zs, _ = hoehen(e)
    nb, pl, ps = b(e).get("nicht_benutzt", {}), b(e).get("platte", {}), pausen(e)
    mitte = (e.get("mitten") or [[0, 0]])[0]
    ok = (len(zs) == 50 and e.get("objekte") == 1 and pl.get("geslict") == 2 and pl.get("in_datei") == 2
          and nb.get("ereignisse_in_datei") == 2 and nb.get("andere_platten_ereignisse") == 1 and len(ps) == 1
          and abs(ps[0][0] - 5.0) < EPS and abs(mitte[0] - 128) < 3 and abs(mitte[1] - 128) < 3
          and [o.get("nr") for o in b(e).get("objekte", [])] == [2])
    fall("L2", "--platte 2: nur das Objekt von Platte 2 (10 mm, 50 Schichten) in Bettmitte, Ereignis über --ereignisse", ok,
         f"{len(zs)} Schichten, {e.get('objekte')} Objekt(e) Mitte {mitte}, Pausen {ps}, Bericht Platte {pl.get('geslict')}/"
         f"{pl.get('in_datei')}, Objekt-Nr. {[o.get('nr') for o in b(e).get('objekte', [])]}, nicht_benutzt {nb}")
else:
    fall("L2", "--platte 2", False, f"Exit {e['exit']}: {e['fehler'][:200]}")
for name, args, soll in (("L2a", ("--platte", "1"), 100), ("L2b", (), 100)):
    e = slice_(NEU, N, name, D / "platten.3mf", args=args)
    n = len(e.get("schichten", []))
    fall(name, f"{' '.join(args) or 'ohne --platte'}: nur Platte 1 (20 mm, {soll} Schichten, 1 Objekt)",
         e["exit"] == 0 and n == soll and e.get("objekte") == 1, f"Exit {e['exit']}, {n} Schichten, {e.get('objekte')} Objekt(e) {e['fehler'][:120]}")
e = slice_(NEU, N, "L2x", D / "platten.3mf", args=("--platte", "3"))
abbruch("L2x", e, 2, "", "--platte 3 bei zwei Platten: Exit 2")
# Turm-Lage je Platte: wipe_tower_x/y sind Listen je Platte (hier aus der Prozessdatei)
turm_pr = prozess_datei("L2T", X04[1], {"wipe_tower_x": ["15", "200"], "wipe_tower_y": ["200", "25"]})
t1 = slice_(NEU, N, "L2T1", D / "platten_turm.3mf", filamente=2, prozess=turm_pr, args=("--platte", "1"))
t2 = slice_(NEU, N, "L2T2", D / "platten_turm.3mf", filamente=2, prozess=turm_pr, args=("--platte", "2"))
if t1["exit"] == 0 and t2["exit"] == 0 and t1.get("turm") and t2.get("turm"):
    dx, dy = t2["turm"][0] - t1["turm"][0], t2["turm"][2] - t1["turm"][2]
    fall("L2T", "Turm-Lage der Platte: Platte 2 um +185 / −175 mm gegenüber Platte 1 (15/200 → 200/25)",
         abs(dx - 185) < 1 and abs(dy + 175) < 1 and t1.get("objekte") == 2 and t2.get("objekte") == 2,
         f"Turm Platte 1 {t1['turm']}, Platte 2 {t2['turm']}, Unterschied {dx:.1f}/{dy:.1f}, Objekte {t1.get('objekte')}/{t2.get('objekte')}")
else:
    fall("L2T", "Turm-Lage der Platte", False, f"Exit {t1['exit']}/{t2['exit']}: {t1['fehler'][:120]} / {t2['fehler'][:120]}")

# ---- Bericht-Form ----------------------------------------------------------------------------------------------
ber = b(e1)
pflicht = ("version", "slicer", "exit", "drucker", "duese_mm", "schicht_min_max_mm", "platte", "objekte", "ereignisse",
           "nicht_benutzt", "profil_schluessel_entfernt", "warnungen")
o1 = (ber.get("objekte") or [{}])[0]
ok = (all(k in ber for k in pflicht) and ber.get("version") == 1 and ber.get("exit") == 0 and ber.get("duese_mm") == [0.4]
      and ber.get("schicht_min_max_mm") == [0.08, 0.28] and o1.get("nr") == 1 and abs(o1.get("hoehe_mm", 0) - 20) < EPS
      and set(o1.get("bemalung", {})) == {"farbe", "stuetzen", "naht", "fuzzy"} and "haftpunkte" in o1)
fall("R", "Bericht hat alle Felder (Version 1, Düse, Grenzen, Objekt mit Nummer, Höhe, Bemalung, Haftpunkten)", ok,
     json.dumps({k: ber.get(k) for k in ("version", "slicer", "exit", "drucker", "duese_mm", "schicht_min_max_mm")}, ensure_ascii=False)
     + f", Objekt {json.dumps(o1, ensure_ascii=False)[:300]}")

# ---- P1 gegen voll (unverändertes Bambu Studio) -----------------------------------------------------------------
def voll_slice(name, modell, vz, flach):
    """Unverändertes Bambu Studio (Kommandozeile). Rückgabe: (Exit, Schichthöhen oder None, Log-Ende)."""
    log = vz / f"{name}.log"
    # Bibliotheken aus den selbst gebauten Abhängigkeiten (PP7_VOLL_LD), nur für dieses Programm
    umgebung = dict(os.environ)
    if os.environ.get("PP7_VOLL_LD"):
        umgebung["LD_LIBRARY_PATH"] = os.environ["PP7_VOLL_LD"]
    cmd = [VOLL, "--debug", "2", "--slice", "0", "--load-settings", f"{flach[0]};{flach[1]}", "--load-filaments", flach[2],
           "--outputdir", str(vz), "--export-3mf", f"{name}.gcode.3mf", str(modell)]
    with log.open("w", encoding="utf-8") as fh:
        try:
            rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT, timeout=900, check=False, env=umgebung).returncode
        except (subprocess.TimeoutExpired, OSError) as ex:
            rc = f"nicht gestartet ({ex})"
    ende = " / ".join(log.read_text(encoding="utf-8", errors="replace").strip().splitlines()[-6:])[-700:]
    if isinstance(rc, int) and rc < 0 and shutil.which("gdb"):
        bt = subprocess.run(["gdb", "-batch", "-ex", "run", "-ex", "bt 12", "--args", *cmd], capture_output=True, text=True,
                            timeout=900, check=False, env=umgebung).stdout
        print(f"voll {name}: Absturz, Stack:\n" + "\n".join(bt.strip().splitlines()[-16:]), flush=True)
    aus = vz / f"{name}.gcode.3mf"
    vs = None
    if rc == 0 and aus.exists():
        with zipfile.ZipFile(aus) as z:
            g = sorted(n for n in z.namelist() if n.endswith(".gcode"))
            if g:
                vs = [x["z"] for x in probe.schicht_daten(z.read(g[0]).decode("utf-8", "replace").splitlines())["schichten"]]
    print(f"voll {name}: Exit {rc}, {len(vs) if vs is not None else '-'} Schichten; Log-Ende: {ende}", flush=True)
    return rc, vs, ende


if VOLL and p1["exit"] == 0:
    vz = ZIEL / "voll"
    vz.mkdir(exist_ok=True)
    flach = []
    vp = str(Path(VOLL).resolve().parent / "resources" / "profiles" / "BBL")
    for typ, name in zip(("machine", "process", "filament"), X04):
        f = vz / f"{typ}.json"
        subprocess.run([sys.executable, "-I", str(SKRIPTE / "profil_flach.py"), vp, typ, name + ".json", str(f)], check=False)
        flach.append(str(f))
    voll_slice("wuerfel_stl", T85 / "wuerfel.stl", vz, flach)      # läuft das Programm überhaupt?
    zs, _ = hoehen(p1)
    ist, ok = [], None
    for name in ("profil", "profil_platte"):
        rc, vs, ende = voll_slice(name, D / f"{name}.3mf", vz, flach)
        if vs:
            abw = max((abs(a - c) for a, c in zip(zs, vs)), default=9.0) if len(zs) == len(vs) else None
            ist.append(f"{name}.3mf: schlank {len(zs)} Schichten, voll {len(vs)}, größte Abweichung {abw}")
            ok = (ok is not False) and abw is not None and abw <= 0.001
        else:
            ist.append(f"{name}.3mf: voll slict nicht (Exit {rc}): {ende[-200:]}")
    # Bambu Studio stürzt an den selbst erzeugten Dateien ab (Lauf 51851456252). Darum zusätzlich eine von Bambu Studio
    # selbst geschriebene Projektdatei: das Ergebnis des Würfel-Laufs ohne G-Code, dazu nur das Schichthöhen-Profil.
    basis, projekt = vz / "wuerfel_stl.gcode.3mf", ZIEL / "dateien" / "studio_profil.3mf"
    if basis.exists():
        with zipfile.ZipFile(basis) as ein, zipfile.ZipFile(projekt, "w", zipfile.ZIP_DEFLATED) as aus:
            namen = ein.namelist()
            for n in namen:
                if n.endswith((".gcode", ".gcode.md5", "slice_info.config", "model_settings.config.rels")):
                    continue
                daten = ein.read(n)
                if n == "Metadata/model_settings.config":
                    daten = re.sub(rb'\s*<metadata key="gcode_file"[^>]*/>', b"", daten)
                aus.writestr(n, daten)
            aus.writestr("Metadata/layer_heights_profile.txt", "object_id=1|" + ";".join(str(w) for w in mach.PROFIL) + "\n")
        print("studio_profil.3mf aus", sorted(namen), flush=True)
        rc, vs, ende = voll_slice("studio_profil", projekt, vz, flach)
        sn = slice_(NEU, N, "P1s", projekt)
        if sn["exit"] == 0 and sn.get("schichten") and vs:
            zn, _ = hoehen(sn)
            sp = (b(sn).get("objekte") or [{}])[0].get("schichtprofil", {})
            abw = max((abs(a - c) for a, c in zip(zn, vs)), default=9.0) if len(zn) == len(vs) else None
            ist.append(f"studio_profil.3mf (von Bambu Studio geschrieben, Profil eingefügt): schlank {len(zn)} Schichten, voll {len(vs)}, "
                       f"größte Abweichung {abw}, Bericht {sp.get('stand')}")
            ok = abw is not None and abw <= 0.001 and len(zn) == len(zs) and sp.get("stand") == "angewandt"
        else:
            ist.append(f"studio_profil.3mf: schlank Exit {sn['exit']} {sn['fehler'][:120]}, voll Exit {rc}: {ende[-200:]}")
    fall("P1_voll", "Schichthöhen wie unverändertes Bambu Studio (voll, pp6-Release) ±0,001 mm", ok, "; ".join(ist))
else:
    fall("P1_voll", "Schichthöhen wie unverändertes Bambu Studio (voll)", None, "kein voll-Programm übergeben" if not VOLL else "P1 fehlgeschlagen")

# ---- A0: ohne neue Argumente inhaltlich gleich pp6 --------------------------------------------------------------
A0 = [("wuerfel_stl", T85 / "wuerfel.stl", 1), ("w_wuerfel", T85 / "w_wuerfel.3mf", 1), ("f_kopien_platte", T85 / "f_kopien_platte.3mf", 1),
      ("t_form", T85 / "t_form.stl", 1), ("wuerfel_3mf", D / "wuerfel.3mf", 1), ("zwei_filamente", D / "platten_turm.3mf", 2),
      ("bereich_ohne_argumente", D / "bereich.3mf", 1), ("profil_ohne_argumente", D / "profil.3mf", 1), ("platte_mit_einstellung", D / "nacheinander.3mf", 1)]
for name, modell, fil in A0:
    for binr, ordner in ((ALT, "alt"), (ALT, "alt2"), (NEU, "neu"), (NEU, "neu2")):
        r = slice_(binr, ZIEL / "a0" / ordner, name, modell, filamente=fil, bericht=False)
        print(f"A0 {name} ({ordner}): Exit {r['exit']} {r['fehler'][:100]}", flush=True)
vb = ZIEL / "a0" / "vergleich.md"
rc = subprocess.run([sys.executable, "-I", str(SKRIPTE / "pp3_vergleich.py"), str(vb), "--faelle", *[a[0] for a in A0],
                     "--neu", str(ZIEL / "a0" / "neu"), str(ZIEL / "a0" / "neu2"), "--alt", str(ZIEL / "a0" / "alt"), str(ZIEL / "a0" / "alt2")],
                    check=False).returncode
vtext = vb.read_text(encoding="utf-8") if vb.exists() else "(kein Vergleich geschrieben)"
print(vtext, flush=True)
fall("A0", f"{len(A0)} Fälle ohne neue Argumente inhaltlich gleich pp6 (Schichten, Filament, Zeit, Befehle, Einstellungen)", rc == 0,
     f"pp3_vergleich.py Exit {rc}; Einzelheiten a0/vergleich.md")

# ---- Ergebnis --------------------------------------------------------------------------------------------------
falsch = [x["fall"] for x in ERGEBNISSE if x["urteil"] == "FALSCH"]
offen = [x["fall"] for x in ERGEBNISSE if x["urteil"] == "OFFEN"]
kopf = ["# pp7-Probe: Studio-Daten am Modell", "",
        f"{len(ERGEBNISSE)} Fälle, {len(falsch)} FALSCH{' (' + ', '.join(falsch) + ')' if falsch else ''}, "
        f"{len(offen)} offen{' (' + ', '.join(offen) + ')' if offen else ''}. Nur Slice-Prüfungen, nichts am Drucker.", "",
        "| Fall | Erwartung | Ergebnis | Urteil |", "|---|---|---|---|"]
(ZIEL / "pp7.md").write_text("\n".join(kopf + [z.replace("\n", " ") for z in ZEILEN]) + "\n\n## A0 gegen pp6\n\n" + vtext + "\n", encoding="utf-8")
(ZIEL / "pp7.json").write_text(json.dumps(ERGEBNISSE, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
print("\n".join(kopf + ZEILEN))
# G-Code-Kopien nicht ins Artefakt (groß); Logs, Berichte und pp7.md bleiben
for g in ZIEL.rglob("*.gcode"):
    g.unlink()
sys.exit(1 if falsch else 0)
