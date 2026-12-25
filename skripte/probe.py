"""Probe-Läufe: Modelle eines Ordners mit printpi-slicer slicen und den G-Code auswerten (Workflow probe-3mf).

Aufruf: python3 -I skripte/probe.py <printpi-slicer> <Profilordner BBL> <machine.json> <process.json> <filament.json>
        <Modellordner> <Ergebnisordner>
Läufe stehen in <Modellordner>/einstellungen.json ({"laeufe": [{name, datei, prozess: {Schlüssel: Wert},
erwartung}]}); fehlt die Datei, wird jede .3mf/.stl einmal mit dem Profil geslict. <Modellordner>/erwartet.json
({datei: [[x, y], …]}) nennt die Lage je Objekt aus Platte 1; verglichen wird mit der Mitte der Extrusionen je Objekt.

Bambu-G-Code: Abschnitte „; FEATURE: <Art>“ (Support, Support interface, Support transition = Stützen), Objekte
ab „; OBJECT_ID: N“ (bzw. „; start printing object, unique label id: N“ bis „; stop printing object“) bis zum
nächsten Objekt oder zur nächsten Schicht „; CHANGE_LAYER“.
"""
import json
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ZAHL = r"(-?(?:\d+(?:\.\d*)?|\.\d+))"            # Bambu schreibt E.05124 (ohne 0)


def auswerten(gcode: Path) -> dict:
    """Schichten, Objekte (Mitte der Extrusionen je Objekt), Stützen (Abschnitte, Extrusion in mm Filament)."""
    schichten = stuetz_abschnitte = 0
    stuetz_e = 0.0
    art = ""
    obj = None
    x = y = 0.0
    grenzen: dict = {}
    for z in gcode.open(encoding="utf-8", errors="replace"):
        if z.startswith(";"):
            if z.startswith("; CHANGE_LAYER"):
                schichten += 1
                obj = None
            elif z.startswith("; OBJECT_ID:"):
                obj = int(z.split(":", 1)[1])
            elif z.startswith("; FEATURE:"):
                art = z[10:].strip()
                if art.startswith("Support"):
                    stuetz_abschnitte += 1
            elif z.startswith("; start printing object, unique label id:"):
                obj = int(z.rsplit(":", 1)[1])
            elif z.startswith("; stop printing object"):
                obj = None
            continue
        if not (z.startswith("G1 ") or z.startswith("G0 ") or z.startswith("G2 ") or z.startswith("G3 ")):
            continue
        mx = re.search(r" X" + ZAHL, z)
        my = re.search(r" Y" + ZAHL, z)
        me = re.search(r" E" + ZAHL, z)
        nx = float(mx.group(1)) if mx else x
        ny = float(my.group(1)) if my else y
        e = float(me.group(1)) if me else 0.0
        if e > 0 and (mx or my):
            if art.startswith("Support"):
                stuetz_e += e
            elif obj is not None:                    # Lage nur aus dem Teil selbst, ohne Stützen
                g = grenzen.setdefault(obj, [nx, ny, nx, ny])
                for px, py in ((x, y), (nx, ny)):
                    g[0], g[1], g[2], g[3] = min(g[0], px), min(g[1], py), max(g[2], px), max(g[3], py)
        x, y = nx, ny
    mitten = sorted([round((g[0] + g[2]) / 2, 1), round((g[1] + g[3]) / 2, 1)] for g in grenzen.values())
    return {"schichten": schichten, "objekte": len(grenzen), "mitten": mitten,
            "stuetz_abschnitte": stuetz_abschnitte, "stuetz_mm": round(stuetz_e, 1)}


def schicht_daten(zeilen) -> dict:
    """Schichten mit Höhe und Ereignissen aus Bambu-G-Code (für die pp7-Probe, probe/pp7/pp7_probe.py).

    zeilen: G-Code als Zeilen. Je Schicht („; CHANGE_LAYER“, Höhe aus „; Z_HEIGHT: z“): z, Pausen-Marke
    („; PAUSE_PRINTING“) mit der Befehlszeile danach, Marke für eigenen G-Code („; CUSTOM_GCODE“) mit der Zeile
    danach, Filamentwechsel (M620 S<n>A, n < 255) und ob extrudiert wird. „vor“ sind die Wechsel vor der ersten Schicht.
    """
    schichten: list = []
    vor: list = []
    marke = None
    for z in zeilen:
        z = z.rstrip("\r\n")
        if marke and z.strip():
            schichten[-1][marke].append(z.strip())
            marke = None
            continue
        if z.startswith("; CHANGE_LAYER"):
            schichten.append({"z": None, "pause": [], "eigen": [], "wechsel": [], "druckt": False})
        elif z.startswith("; Z_HEIGHT:") and schichten and schichten[-1]["z"] is None:
            schichten[-1]["z"] = float(z.split(":", 1)[1])
        elif z == "; PAUSE_PRINTING" and schichten:
            marke = "pause"
        elif z == "; CUSTOM_GCODE" and schichten:
            marke = "eigen"
        elif z.startswith("M620 S"):
            m = re.match(r"M620 S(\d+)A", z)
            if m and int(m.group(1)) < 255:
                (schichten[-1]["wechsel"] if schichten else vor).append(int(m.group(1)))
        elif schichten and z.startswith("G1 ") and re.search(r" E" + ZAHL, z) and (" X" in z or " Y" in z):
            if float(re.search(r" E" + ZAHL, z).group(1)) > 0:
                schichten[-1]["druckt"] = True
    return {"schichten": schichten, "vor": vor}


def lage_pruefen(mitten: list, soll: list | None, versatz: tuple = (0.0, 0.0)) -> str:
    """Soll = Lage im Modell; im G-Code steht Modell − extruder_offset (X1: 0x2 → Y 2 mm kleiner)."""
    if not soll:
        return "–"
    soll = sorted([s[0] - versatz[0], s[1] - versatz[1]] for s in soll)
    if len(soll) != len(mitten):
        return f"FALSCH ({len(mitten)} statt {len(soll)})"
    abw = max(max(abs(a - b) for a, b in zip(m, s)) for m, s in zip(mitten, soll))
    return f"wie Datei (±{abw:.1f} mm)" if abw <= 1.0 else f"VERSCHOBEN (bis {abw:.1f} mm)"


def main():
    binr, profile, maschine, prozess, filament, ordner, ziel = sys.argv[1:8]
    ordner, ziel = Path(ordner), Path(ziel)
    ziel.mkdir(parents=True, exist_ok=True)
    e_datei = ordner / "einstellungen.json"
    if e_datei.exists():
        laeufe = json.loads(e_datei.read_text(encoding="utf-8"))["laeufe"]
    else:
        laeufe = [{"name": p.stem, "datei": p.name} for p in sorted(ordner.iterdir()) if p.suffix in (".3mf", ".stl")]
    soll_lagen = json.loads((ordner / "erwartet.json").read_text()) if (ordner / "erwartet.json").exists() else {}
    grund = json.loads(Path(prozess).read_text(encoding="utf-8"))
    versatz = (0.0, 0.0)
    eo = json.loads(Path(maschine).read_text(encoding="utf-8")).get("extruder_offset") or ["0x0"]
    if isinstance(eo, list) and eo and "x" in str(eo[0]):
        versatz = tuple(float(k) for k in str(eo[0]).split("x")[:2])

    zeilen = ["| Lauf | Datei | Prozess abweichend | Exit | Objekte | Lage | Schichten | Stützen-Abschnitte | "
              "Stützen mm | Filament mm | Erwartung | Log (Ende) |", "|" + "---|" * 12]
    ergebnisse = []
    for lf in laeufe:
        name, datei = lf["name"], ordner / lf["datei"]
        pr = prozess
        if lf.get("prozess"):
            neu = dict(grund, **lf["prozess"])
            pr = str(ziel / f"{name}.prozess.json")
            Path(pr).write_text(json.dumps(neu, indent=1), encoding="utf-8")
        aus = ziel / f"{name}.gcode.3mf"
        log = ziel / f"{name}.log"
        with log.open("w", encoding="utf-8") as fh:
            rc = subprocess.run([binr, "--profile-dir", profile, "--machine", maschine, "--process", pr,
                                 "--filament", filament, "--out", str(aus), str(datei)],
                                stdout=fh, stderr=subprocess.STDOUT, timeout=900, check=False).returncode
        text = log.read_text(encoding="utf-8", errors="replace")
        fil = re.search(r"Filament: " + ZAHL + " mm", text)
        erg = {"lauf": name, "datei": lf["datei"], "exit": rc, "prozess": lf.get("prozess") or {},
               "filament_mm": float(fil.group(1)) if fil else None, "erwartung": lf.get("erwartung", "")}
        if rc == 0 and aus.exists():
            with zipfile.ZipFile(aus) as z, tempfile.TemporaryDirectory() as tmp:
                namen = [n for n in z.namelist() if n.endswith(".gcode")]
                if namen:
                    z.extract(namen[0], tmp)
                    g = Path(tmp) / namen[0]
                    erg.update(auswerten(g))
                    (ziel / f"{name}.gcode").write_bytes(g.read_bytes())
        erg["lage"] = lage_pruefen(erg.get("mitten", []), soll_lagen.get(lf["datei"]), versatz) if rc == 0 else "–"
        ergebnisse.append(erg)
        ende = " ".join(text.strip().splitlines()[-2:]).replace("|", "/")[:110]
        abw = ", ".join(f"{k}={v}" for k, v in erg["prozess"].items()) or "–"
        zeilen.append(f"| {name} | {lf['datei']} | {abw} | {rc} | {erg.get('objekte', '-')} | {erg['lage']} | "
                      f"{erg.get('schichten', '-')} | {erg.get('stuetz_abschnitte', '-')} | {erg.get('stuetz_mm', '-')} | "
                      f"{erg['filament_mm'] if erg['filament_mm'] is not None else '-'} | {erg['erwartung']} | {ende} |")
    (ziel / "probe.md").write_text("\n".join(zeilen) + "\n", encoding="utf-8")
    (ziel / "probe.json").write_text(json.dumps(ergebnisse, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print("\n".join(zeilen))


if __name__ == "__main__":
    main()
