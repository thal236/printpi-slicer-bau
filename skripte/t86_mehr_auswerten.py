#!/usr/bin/env python3
"""Düsenfälle (T86 und pp4) auswerten und Bericht schreiben.

Aufruf: t86_mehr_auswerten.py <fall-ordner> <bericht.md>

Erwartet je Fall <ordner>/<fall>/ mit plan.json, exitcode.txt, slice.log und ggf. aus.gcode.3mf.
Wertet aus: Exitcode, Fehler/Warnungen, Werkzeug- und Düsenwechsel (T…/H…, M620 … H…), angekündigte
Durchmesser (M620.10 … H…), Linienbreiten und Schichthöhen je Werkzeug, Kopf in slice_info.config.

Prüfungen (Fehler -> Exit 1, bau.yml sperrt dann das Release):
- Fehlerfälle (N…, NG…): Exit ≠ 0 mit der erwarteten Meldung.
- je_filament / auto_spuelen: group_id je Filament gegen den Plan, filament_maps (Seite) gegen group_id,
  Düsentyp der gewählten Düse gegen den Plan, bei High Flow im Plan die Profilvariante „High Flow“.
- mehrdurchmesser (pp4): multi_nozzle_diameter_mode = 1; je Filament zeigt group_id auf eine <nozzle> mit dem
  Durchmesser, Typ und der Seite aus dem Plan; jeder benutzte Durchmesser wird mit M620.10 … H… angekündigt;
  häufigste Linienbreite je Werkzeug 0,9–1,5 × Düse; häufigste Schichthöhe je Werkzeug im Fenster 0,2–0,7 × Düse.
- Stützen/Turm (P6): FEATURE Support und Prime tower im G-Code.
- Filamentweiche ("filamentweiche": true): has_filament_switcher = true in slice_info.config.
Nur Hinweis (nicht sperrend): genauer Lagerplatz bei zwei gleichen Düsen, Rückzug je Werkzeug, Spülblöcke.
Nur Text auswerten, nichts ausführen (Eingaben sind nicht vertrauenswürdig).
"""
import json
import os
import re
import sys
import zipfile
from collections import Counter, defaultdict

ordner, bericht = sys.argv[1], sys.argv[2]
ERWARTET_FEHLER = {'N1': 'Mehrdurchmesser-Regelsatz', 'N2': 'Plätze', 'NG1': 'zu viele Filamente',
                   'NG2': 'Druckerprofil ist für', 'NG3': 'gibt es rechts nicht',
                   'NG4': 'nur mit einem Düsentyp', 'NG5': 'gleicher Größe', 'NG6': 'passt nicht zur Düse',
                   'NG7': 'feinbereich" 0.07', 'NG8': '0,4-Variante', 'NG9': 'unbekannter Schlüssel',
                   'NG10': 'mehrere Objekte mit Reinigungsturm'}
# "feinbereich": "auto" – erwartete Werte (Schrift oben ab Z 21,2; Würfel 1,2–21,2 von 21,2 = 94 %)
# Feinschicht = Einstellwert (>= 0,08); Bambu teilt durch 2: im Teil-Feinbereich gedruckt 0,04 an der 0,2-Düse erlaubt
# (am Gerät ungetestet); einheitlich feine Schicht („bringt nichts“): gedruckt an jeder Düse >= 0,08 (Nutzer 16.12.2026).
FEIN_AUTO = {'FA1': {'aktiv': True, 'einheitlich': False, 'grundschicht': 0.2, 'feinschicht': 0.08, 'nur_oben': 21.0},
             'FA2': {'aktiv': False, 'einheitlich': True, 'feinschicht': 0.16, 'grundschicht': 0.16,
                     'hinweis': 'bringt nichts'},
             'FA3': {'aktiv': False, 'einheitlich': False, 'feine_duese': 0.0, 'grundschicht': 0.2,
                     'hinweis': 'kein Feinbereich'},
             'FA4': {'aktiv': True, 'einheitlich': False, 'grundschicht': 0.28, 'feinschicht': 0.08, 'nur_oben': 21.0},
             'FA5': {'aktiv': False, 'einheitlich': False, 'grundschicht': 0.2, 'hinweis': 'mehrere Objekte'}}
# Fälle, die die Düsenplan-Prüfung mit Exit 6 abweisen muss (NG5 scheitert schon beim Lesen: Exit 2)
EXIT_6 = {'NG1', 'NG2', 'NG3', 'NG4', 'NG6', 'NG7', 'NG10'}
EXIT_2 = {'NG5', 'NG8', 'NG9'}
# Fälle mit Stützen und Reinigungsturm
STUETZEN_TURM = {'P6'}


def lies(p, n=None):
    try:
        with open(p, encoding='utf-8', errors='replace') as h:
            return h.read() if n is None else h.read(n)
    except OSError:
        return ''


def gcode_und_info(pfad):
    if not os.path.isfile(pfad):
        return '', ''
    try:
        with zipfile.ZipFile(pfad) as z:
            namen = z.namelist()
            g = z.read('Metadata/plate_1.gcode').decode('utf-8', 'replace') if 'Metadata/plate_1.gcode' in namen else ''
            i = z.read('Metadata/slice_info.config').decode('utf-8', 'replace') if 'Metadata/slice_info.config' in namen else ''
            return g, i
    except (zipfile.BadZipFile, KeyError, OSError):
        return '', ''


def auswerten(gcode):
    werkzeug = None
    breite = None
    schicht = None
    breiten = defaultdict(Counter)        # werkzeug -> Counter(Breite)
    schichten = defaultdict(Counter)      # werkzeug -> Counter(Schichthöhe) beim Extrudieren
    erste = defaultdict(Counter)          # dasselbe nur für die erste Schicht (eigene Höhe, von Prüfungen ausgenommen)
    # Brücken melden als LAYER_HEIGHT die Fadendicke (≈ Düse), Turm und Stützen folgen der Schichtung aller Objekte:
    # diese Höhen getrennt zählen (nur Hinweis), nicht als Schichthöhe des Werkzeugs.
    neben = defaultdict(Counter)          # werkzeug -> Counter((Merkmal, Höhe))
    merkmal = None
    nr_schicht = 0
    rueckzug = defaultdict(Counter)       # werkzeug -> Counter(Rückzuglänge, nur G1 E-… ohne XY)
    merkmale = Counter()                  # ; FEATURE: …
    t_folge, h_folge, m620_h, ankuendigung = [], [], [], Counter()
    spuelen = 0
    for zeile in gcode.splitlines():
        if zeile.startswith(';'):
            if zeile.startswith('; LINE_WIDTH: '):
                breite = zeile.split(':', 1)[1].strip()
            elif zeile.startswith('; LAYER_HEIGHT: '):
                schicht = zeile.split(':', 1)[1].strip()
                nr_schicht += 1
            elif zeile.startswith('; FEATURE: '):
                merkmal = zeile.split(':', 1)[1].strip()
                merkmale[merkmal] += 1
            elif zeile.startswith('; FLUSH_START'):
                spuelen += 1
            continue
        befehl = zeile.split(';', 1)[0].strip()
        if not befehl:
            continue
        m = re.match(r'^T(\d+)(?:\s+H(-?\d+))?$', befehl)
        if m:
            t = int(m.group(1))
            if t < 255:  # T255/T1000 usw. sind Sonderbefehle
                werkzeug = t
                t_folge.append(t)
                if m.group(2) is not None:
                    h_folge.append(int(m.group(2)))
            continue
        m = re.match(r'^M620 S(\d+)A?(?:\s+H(-?\d+))?', befehl)
        if m and m.group(2) is not None:
            m620_h.append((int(m.group(1)), int(m.group(2))))
            continue
        m = re.match(r'^M620\.10 A[01] .*\bH([0-9.]+)', befehl)
        if m:
            ankuendigung[m.group(1)] += 1
            continue
        if werkzeug is None or not befehl.startswith(('G1 ', 'G2 ', 'G3 ')):
            continue
        me = re.search(r'\bE(-?[0-9.]+)', befehl)
        if not me:
            continue
        try:
            e = float(me.group(1))
        except ValueError:
            continue
        hat_xy = 'X' in befehl or 'Y' in befehl
        if e > 0 and hat_xy:
            if breite:
                breiten[werkzeug][breite] += 1
            if schicht and merkmal and (merkmal == 'Bridge' or merkmal == 'Prime tower' or merkmal.startswith('Support')):
                neben[werkzeug][(merkmal, schicht)] += 1
            elif schicht:
                schichten[werkzeug][schicht] += 1
                if nr_schicht == 1:
                    erste[werkzeug][schicht] += 1
        elif e < 0 and not hat_xy:
            rueckzug[werkzeug][f'{-e:g}'] += 1
    return {'t': t_folge, 'h': h_folge, 'm620_h': m620_h, 'ankuendigung': ankuendigung, 'breiten': breiten,
            'schichten': schichten, 'erste': erste, 'neben': neben, 'rueckzug': rueckzug, 'merkmale': merkmale, 'spuelen': spuelen}


def kopf(info):
    werte = {}
    for k in ('nozzle_diameters', 'nozzle_volume_type', 'multi_nozzle_diameter_mode', 'printer_model_id',
              'filament_maps', 'enable_filament_dynamic_map', 'has_filament_switcher', 'support_used'):
        m = re.search(r'key="%s" value="([^"]*)"' % k, info)
        if m:
            werte[k] = m.group(1)
    duesen = re.findall(r'<nozzle ([^/]*)/>', info)
    filamente = re.findall(r'<filament ([^/]*)/>', info)
    return werte, duesen, filamente


def attr(text, name):
    m = re.search(r'\b%s="([^"]*)"' % name, text)
    return m.group(1) if m else None


def kurz(counter, n=6):
    return ', '.join(f'{k} ({v})' for k, v in counter.most_common(n)) or '–'


def zahl(text):
    try:
        return float(text)
    except (TypeError, ValueError):
        return None


zeilen = ['# Düsenfälle (T86, pp4) – Slice-Bericht', '',
          'Nur Slicen, kein Druck. Erwartungen: `docs/T86_MEHR_GROESSEN.md`, `docs/PP4_BERICHT.md`.', '']
urteil = []
schlecht = []  # Fälle mit ABWEICHUNG/UNERWARTET/kein G-Code -> Exit 1
for fall in sorted(d for d in os.listdir(ordner) if os.path.isdir(os.path.join(ordner, d))):
    p = os.path.join(ordner, fall)
    if not os.path.isfile(os.path.join(p, 'plan.json')):
        continue
    plan = json.loads(lies(os.path.join(p, 'plan.json')) or '{}')
    code = lies(os.path.join(p, 'exitcode.txt')).strip() or '?'
    log = lies(os.path.join(p, 'slice.log'))
    gcode, info = gcode_und_info(os.path.join(p, 'aus.gcode.3mf'))
    duesen_plan = {d['platz']: d for d in plan.get('duesen', [])}
    platz_d = {pl: d['durchmesser'] for pl, d in duesen_plan.items()}
    erwartet = json.loads(lies(os.path.join(p, 'erwartet.json')) or '{}').get('filament_platz')
    modus = plan.get('modus', 'ohne Angabe')
    weiche = bool(plan.get('filamentweiche'))
    zeilen += [f'## Fall {fall}', '', f"Modus: {modus}" + (', Filamentweiche' if weiche else ''),
               'Düsen: ' + ', '.join(f"Platz {d['platz']} {d['seite']} {d['durchmesser']} {d.get('typ', 'Standard')}"
                                     for d in plan.get('duesen', [])),
               'Filament → Platz: ' + ', '.join(f'F{i + 1}→{pl} ({platz_d.get(pl, "?")} mm)'
                                                for i, pl in enumerate(plan.get('filamente') or erwartet or [])),
               f"Schichthöhe: {plan.get('schichthoehe', 'Profil')}, Feinbereich: {plan.get('feinbereich', 'aus')}",
               '', f'**Exitcode: {code}**', '']
    meldungen = [z for z in log.splitlines()
                 if re.search(r'FEHLER|Warnung|Hinweis|error|Düsenplan|erwartet|Schichtraster|Feinbereich|Platz|Werte:|'
                              r'Filamentweiche', z)]
    if meldungen:
        zeilen += ['```'] + meldungen[:60] + ['```', '']
    if fall in ERWARTET_FEHLER:
        ok = code not in ('0', '?') and ERWARTET_FEHLER[fall] in log
        if fall in EXIT_6 and code != '6':
            ok = False
        if fall in EXIT_2 and code != '2':
            ok = False
        urteil.append(f'{fall}: ' + ('Fehler wie erwartet' if ok else 'UNERWARTET') + f' (Exit {code})')
        if not ok:
            schlecht.append(fall)
        continue
    if not gcode:
        urteil.append(f'{fall}: kein G-Code (Exit {code})')
        schlecht.append(fall)
        zeilen += ['Kein G-Code.', '']
        continue
    a = auswerten(gcode)
    wechsel = sum(1 for x, y in zip(a['t'], a['t'][1:]) if x != y)
    zeilen += [f"- Werkzeugwechsel: {wechsel} (T-Befehle {len(a['t'])}, Werkzeuge {sorted(set(a['t']))})",
               f"- Düsen-Nr. an T (H…): {kurz(Counter(a['h']))}",
               f"- M620 S… H… (Filament, Düse): {kurz(Counter(a['m620_h']))}",
               f"- angekündigte Durchmesser M620.10 H…: {kurz(a['ankuendigung'])}",
               f"- Merkmale: {kurz(a['merkmale'], 12)}",
               f"- Spülblöcke (FLUSH_START): {a['spuelen']}", '',
               '| Werkzeug (Filament) | Düse laut Plan | Linienbreiten (Anzahl Züge) | Schichthöhen (Anzahl Züge) | Rückzug (Anzahl) |',
               '|---|---|---|---|---|']
    filamente = plan.get('filamente') or erwartet or []
    for w in sorted(set(a['breiten']) | set(a['schichten'])):
        d = platz_d.get(filamente[w], '?') if w < len(filamente) else '?'
        zeilen.append(f"| T{w} (F{w + 1}) | {d} mm | {kurz(a['breiten'][w])} | {kurz(a['schichten'][w])} | "
                      f"{kurz(a['rueckzug'][w], 3)} |")
    werte, duesen, fil = kopf(info)
    zeilen += ['', '`slice_info.config`: ' + ', '.join(f'{k}={v}' for k, v in werte.items())]
    zeilen += [f'- `<nozzle {d.strip()}/>`' for d in duesen]
    zeilen += [f'- `<filament {f.strip()[:200]}/>`' for f in fil]
    zeilen.append('')
    # Filament -> Düse (group_id) und Düsen aus slice_info.config
    gruppen, fil_attr = {}, {}
    for f in fil:
        fid, g = attr(f, 'id'), attr(f, 'group_id')
        if fid and fid.isdigit() and g is not None:
            gruppen[int(fid)] = g
            fil_attr[int(fid)] = f
    duesen_info = {}
    for d in duesen:
        did = attr(d, 'id')
        if did and did.isdigit():
            duesen_info[int(did)] = {'seite': attr(d, 'extruder_id'), 'd': zahl(attr(d, 'nozzle_diameter')),
                                     'typ': attr(d, 'volume_type')}
    fehler = []
    hinweise = []
    # Filamentweiche
    if weiche and werte.get('has_filament_switcher') != 'true':
        fehler.append(f"has_filament_switcher={werte.get('has_filament_switcher')} (erwartet true)")
    if not weiche and werte.get('has_filament_switcher') not in (None, 'false'):
        fehler.append(f"has_filament_switcher={werte.get('has_filament_switcher')} ohne Weiche im Plan")
    # Düsentyp je Filament: gewählte Filament-Profilvariante (Diagnosezeile „Werte:“, filament_extruder_variant) muss
    # zum Typ der geplanten Düse passen; bei High Flow im Plan auch die Prozessvariante (print_extruder_variant).
    werte_zeile = next((z for z in log.splitlines() if 'Werte:' in z), '')
    m = re.search(r'filament_extruder_variant=(.*?) print_extruder_variant=', werte_zeile)
    varianten = re.findall(r'"([^"]*)"', m.group(1)) if m else []
    plan_duesen = plan.get('duesen', [])
    anzahl = len(plan.get('filamente') or erwartet or [])
    if modus in ('auto', 'auto_spuelen'):
        anzahl = len(varianten)
    if not varianten:
        fehler.append('keine Filament-Profilvarianten im Protokoll (Werte:)')
    for i in range(anzahl):
        if modus in ('auto', 'auto_spuelen'):
            soll_typ = plan_duesen[0].get('typ', 'Standard')
        else:
            pl = (plan.get('filamente') or erwartet)[i]
            soll_typ = duesen_plan.get(pl, {}).get('typ', 'Standard')
        if i >= len(varianten):
            fehler.append(f'F{i + 1}: keine Filament-Profilvariante im Protokoll (Werte:)')
        elif varianten[i] not in (f'Direct Drive {soll_typ}', f'Bowden {soll_typ}'):
            fehler.append(f'F{i + 1}: Filament-Profilvariante „{varianten[i]}“, Plan {soll_typ}')
    if any(d.get('typ', 'Standard') != 'Standard' for d in plan_duesen):
        if 'High Flow' not in werte_zeile.split('print_extruder_variant=')[-1]:
            fehler.append('Profilvariante High Flow nicht gewählt (print_extruder_variant)')
    # "feinbereich": "auto": maschinenlesbare Zeile „Feinbereich: {json}“ und erwartetes Ergebnis je Fall
    if plan.get('feinbereich') == 'auto':
        fz = next((z for z in log.splitlines() if z.startswith('Feinbereich: {')), '')
        try:
            fb = json.loads(fz.split(': ', 1)[1])
        except (IndexError, ValueError):
            fb = None
        if fb is None:
            fehler.append('keine Zeile „Feinbereich: {…}“ im Protokoll')
        else:
            zeilen.append(f'Feinbereich auto: `{json.dumps(fb, ensure_ascii=False)}`')
            soll = FEIN_AUTO.get(fall, {})
            for k, v in soll.items():
                if k == 'nur_oben':
                    if not fb['bereiche'] or any(b['von'] < v for b in fb['bereiche']):
                        fehler.append(f"Feinbereich nicht nur oben (ab {v} mm): {fb['bereiche']}")
                elif k == 'hinweis':
                    if v not in fb.get('hinweis', ''):
                        fehler.append(f"Feinbereich-Hinweis ohne „{v}“: {fb.get('hinweis')}")
                elif isinstance(v, float):
                    if abs(fb.get(k, -1) - v) > 1e-6:
                        fehler.append(f'Feinbereich {k}={fb.get(k)} (erwartet {v})')
                elif fb.get(k) != v:
                    fehler.append(f'Feinbereich {k}={fb.get(k)} (erwartet {v})')
            # Gedruckt (G-Code): an der feinen Düse kommt die gemeldete feine Höhe (gedruckt_fein) vor.
            if fb.get('aktiv') or fb.get('einheitlich'):
                soll_h = (fb.get('gedruckt_fein') or fb.get('gedruckt_grund') or {})
                for w, pl in enumerate(plan.get('filamente') or []):
                    d = platz_d.get(pl, 0)
                    if fb.get('feine_duese') and abs(d - fb['feine_duese']) < 1e-6 and a['schichten'][w]:
                        h_soll = soll_h.get(format(d, 'g'))
                        vorhanden = [zahl(k) for k in a['schichten'][w]]
                        if h_soll is None or all(h is None or abs(h - h_soll) > 5e-3 for h in vorhanden):
                            fehler.append(f'T{w}: gemeldete Feinschicht {h_soll} kommt an der feinen Düse nicht vor '
                                          f'({kurz(a["schichten"][w])})')
                    if fb.get('einheitlich'):
                        for k, n in a['schichten'][w].items():
                            h = zahl(k)
                            if h is not None and h + 1e-4 < 0.08 and n > a['erste'][w][k]:
                                fehler.append(f'T{w}: einheitlich, aber Schicht {h} mm gedruckt (< 0,08)')
                for dk, hg in (fb.get('gedruckt_grund') or {}).items():
                    if fb.get('einheitlich') and hg + 1e-4 < 0.08:
                        fehler.append(f'einheitlich: Düse {dk} gedruckt {hg} mm laut JSON (< 0,08)')
    # Stützen und Turm
    if fall in STUETZEN_TURM:
        for merkmal in ('Support', 'Prime tower'):
            if not a['merkmale'].get(merkmal):
                fehler.append(f'kein „{merkmal}“ im G-Code')

    if modus == 'mehrdurchmesser':
        if werte.get('multi_nozzle_diameter_mode') != '1':
            fehler.append(f"multi_nozzle_diameter_mode={werte.get('multi_nozzle_diameter_mode')} (erwartet 1)")
        benutzt = set()
        for i, pl in enumerate(filamente):
            soll = duesen_plan.get(pl)
            g = gruppen.get(i + 1)
            if soll is None or g is None:
                fehler.append(f'F{i + 1}: keine Gruppe in slice_info.config')
                continue
            for gid in [x.strip() for x in g.split(',') if x.strip()]:
                if not gid.lstrip('-').isdigit() or int(gid) not in duesen_info:
                    fehler.append(f'F{i + 1}: group_id {gid} ohne <nozzle>')
                    continue
                ist = duesen_info[int(gid)]
                seite_soll = '1' if soll['seite'] in ('links', 1, 'L', 'left') else '2'
                if ist['d'] is None or abs(ist['d'] - soll['durchmesser']) > 1e-3:
                    fehler.append(f"F{i + 1}: Düse {gid} hat {ist['d']} mm, Plan {soll['durchmesser']} mm")
                if ist['typ'] != soll.get('typ', 'Standard'):
                    fehler.append(f"F{i + 1}: Düse {gid} Typ {ist['typ']}, Plan {soll.get('typ', 'Standard')}")
                if ist['seite'] != seite_soll:
                    fehler.append(f"F{i + 1}: Düse {gid} Seite {ist['seite']}, Plan {seite_soll}")
                if int(gid) != pl:
                    hinweise.append(f'F{i + 1}: Platz {gid} statt {pl} (gleiche Größe/Art)')
            fd = zahl(attr(fil_attr.get(i + 1, ''), 'nozzle_diameter'))
            if fd is None or abs(fd - soll['durchmesser']) > 1e-3:
                fehler.append(f"F{i + 1}: <filament nozzle_diameter={fd}>, Plan {soll['durchmesser']}")
            benutzt.add(soll['durchmesser'])
        angekuendigt = {zahl(k) for k in a['ankuendigung']}
        for d in sorted(benutzt):
            if all(x is None or abs(d - x) > 1e-3 for x in angekuendigt):
                fehler.append(f'Durchmesser {d} nicht mit M620.10 angekündigt')
        for w in sorted(a['breiten']):
            if w >= len(filamente) or filamente[w] not in platz_d:
                continue
            d = platz_d[filamente[w]]
            b = zahl(a['breiten'][w].most_common(1)[0][0])
            if b is None or not 0.9 * d - 1e-3 <= b <= 1.5 * d + 1e-3:
                fehler.append(f'T{w}: häufigste Linienbreite {b} passt nicht zu Düse {d}')
            # Alle Schichten je Werkzeug (auch grobe Düsen im Feinbereich und Bereichsränder) im Fenster 0,2–0,7 × d;
            # ausgenommen die erste Schicht (initial_layer_print_height) und Brücke/Turm/Stützen (nur Hinweis).
            for (mk, k), n in sorted(a['neben'][w].items()):
                h = zahl(k)
                if mk != 'Bridge' and h is not None and not 0.2 * d - 5e-3 <= h <= 0.7 * d + 5e-3:
                    hinweise.append(f'T{w}: {mk} {h} mm ({n}×) außerhalb {0.2 * d:.2f}–{0.7 * d:.2f}')
            for k, n in sorted(a['schichten'][w].items()):
                h = zahl(k)
                if n <= a['erste'][w][k]:
                    continue
                if h is None or not 0.2 * d - 5e-3 <= h <= 0.7 * d + 5e-3:
                    fehler.append(f'T{w}: Schichthöhe {h} ({n}×) außerhalb {0.2 * d:.2f}–{0.7 * d:.2f} (Düse {d})')
        text = (f"Exit {code}, Größen {sorted(benutzt)}, group_id {[gruppen.get(i + 1, '?') for i in range(len(filamente))]}, "
                f"Plan {filamente}, {wechsel} Wechsel")
    else:
        # je_filament / auto_spuelen (gleiche Größe, Typen Standard/High Flow)
        ist = [gruppen.get(i + 1, '?') for i in range(len(erwartet or gruppen))]
        fmaps = (werte.get('filament_maps') or '').split()
        maps_ok = len(fmaps) >= len(ist) and bool(ist)
        for i, g in enumerate(ist):
            seiten = {1 if x.strip() == '0' else 2 for x in g.split(',') if x.strip().isdigit()}
            if len(seiten) != 1 or i >= len(fmaps) or fmaps[i] != str(seiten.pop()):
                maps_ok = False
        if not maps_ok:
            fehler.append(f'filament_maps {fmaps} passt nicht zu group_id {ist}')
        if erwartet is not None:
            if ist != [str(x) for x in erwartet]:
                fehler.append(f'group_id {ist}, Plan {erwartet}')
            text = f'Exit {code}, group_id je Filament {ist}, Plan {erwartet}, {wechsel} Wechsel'
        else:
            if not ist or '?' in ist:
                fehler.append(f'group_id unvollständig {ist}')
            eigene = len(set(ist)) == len(ist)
            text = (f'Exit {code}, Bambu wählte group_id {ist} (' + ('je Filament eigene Düse' if eigene else 'Düsen geteilt')
                    + f'), {wechsel} Wechsel')
        # Typ der gewählten Düse gegen den Plan (Platz -> Typ)
        for i, g in enumerate(ist):
            for gid in [x.strip() for x in g.split(',') if x.strip().isdigit()]:
                soll = duesen_plan.get(int(gid))
                if soll is None:
                    fehler.append(f'F{i + 1}: group_id {gid} ist keine Düse des Plans')
                elif int(gid) in duesen_info and duesen_info[int(gid)]['typ'] != soll.get('typ', 'Standard'):
                    fehler.append(f"F{i + 1}: Düse {gid} Typ {duesen_info[int(gid)]['typ']}, Plan {soll.get('typ', 'Standard')}")
    if code != '0':
        fehler.append(f'Exit {code}')
    if hinweise:
        zeilen += ['Hinweise: ' + '; '.join(hinweise), '']
    if fehler:
        zeilen += ['**ABWEICHUNG:** ' + '; '.join(fehler), '']
        schlecht.append(fall)
    urteil.append(f'{fall}: {text}' + (' – ABWEICHUNG: ' + '; '.join(fehler) if fehler else ' – ok')
                  + (f" (Hinweis: {'; '.join(hinweise)})" if hinweise else ''))

zeilen[4:4] = ['## Kurzurteil', ''] + [f'- {u}' for u in urteil] + ['']
with open(bericht, 'w', encoding='utf-8') as h:
    h.write('\n'.join(zeilen) + '\n')
print('\n'.join(urteil))
if schlecht:
    print('NICHT IN ORDNUNG:', ', '.join(schlecht))
    sys.exit(1)
