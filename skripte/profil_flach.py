#!/usr/bin/env python3
"""Profil mit aufgelöster Vererbung (inherits/include) als eine flache JSON-Datei schreiben.

Aufruf: profil_flach.py <profil-dir (z. B. resources/profiles/BBL)> <machine|process|filament> <name oder datei.json> <aus.json>

Grund: Die Kommandozeile von Bambu Studio löst bei --load-settings/--load-filaments die Vererbung nicht auf
(Start-G-Code und Filamentdichte fehlen dann). Damit voll und schlank wirklich dasselbe rechnen, bekommen beide
dieselbe flache Datei.
"""
import glob
import json
import os
import sys

profil_dir, typ, angabe, aus = sys.argv[1:5]
nach_name = {}
for f in glob.glob(os.path.join(profil_dir, typ, '**', '*.json'), recursive=True):
    try:
        with open(f, encoding='utf-8') as h:
            d = json.load(h)
    except (OSError, ValueError):
        continue
    if isinstance(d, dict) and 'name' in d:
        nach_name[d['name']] = d


def laden(angabe):
    if os.path.isfile(angabe):
        with open(angabe, encoding='utf-8') as h:
            return json.load(h)
    p = os.path.join(profil_dir, typ, angabe)
    if os.path.isfile(p):
        with open(p, encoding='utf-8') as h:
            return json.load(h)
    name = angabe[:-5] if angabe.endswith('.json') else angabe
    if name not in nach_name:
        raise SystemExit(f'Profil nicht gefunden: {angabe}')
    return nach_name[name]


def aufloesen(d, tiefe=0):
    if tiefe > 20:
        raise SystemExit('Vererbung zu tief')
    erg = {}
    if d.get('inherits'):
        erg.update(aufloesen(laden(d['inherits']), tiefe + 1))
    for inc in d.get('include', []) or []:
        erg.update(aufloesen(laden(inc), tiefe + 1))
    erg.update(d)
    return erg


cfg = aufloesen(laden(angabe))
for k in ('inherits', 'include'):
    cfg.pop(k, None)
with open(aus, 'w', encoding='utf-8') as h:
    json.dump(cfg, h, indent=1, ensure_ascii=False)
print(f'{typ}: {cfg.get("name")} → {aus} ({len(cfg)} Schlüssel)')
