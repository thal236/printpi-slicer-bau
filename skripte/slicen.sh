#!/usr/bin/env bash
# Probe-Slices (Würfel, Pilz) für eine Variante. Aufruf: slicen.sh <voll|schlank|pi> <programm> <profil-dir BBL>
# Beide Varianten bekommen dieselben flachen Profile (profil_flach.py). Schreibt ergebnis/gcode/<v>[-gross].gcode.
V="$1"; BIN="$2"; P="$3"
mkdir -p ergebnis /tmp/flach
echo "## Probe-Slice (Würfel 20 mm, X1C, PLA)"
python3 - <<'PY'
import struct
v=[(0,0,0),(20,0,0),(20,20,0),(0,20,0),(0,0,20),(20,0,20),(20,20,20),(0,20,20)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open('/tmp/wuerfel.stl','wb') as d:
    d.write(b'\0'*80+struct.pack('<I',len(f)))
    for a,b,c in f:
        d.write(struct.pack('<3f',0,0,0))
        for i in (a,b,c): d.write(struct.pack('<3f',*v[i]))
        d.write(b'\0\0')
PY
P=bs/resources/profiles/BBL
MA='Bambu Lab X1 Carbon 0.4 nozzle.json'
PR='0.20mm Standard @BBL X1C.json'
FI='Bambu PLA Basic @BBL X1C.json'
# Flache Profile für beide Varianten (gleiche Eingabe = vergleichbarer G-Code)
python3 -I skripte/profil_flach.py "$P" machine "$MA" /tmp/flach/machine.json
python3 -I skripte/profil_flach.py "$P" process "$PR" /tmp/flach/process.json
python3 -I skripte/profil_flach.py "$P" filament "$FI" /tmp/flach/filament.json
FM=/tmp/flach/machine.json; FP=/tmp/flach/process.json; FF=/tmp/flach/filament.json
for f in "machine/$MA" "process/$PR" "filament/$FI"; do [ -f "$P/$f" ] || echo "FEHLT: $f"; done
echo "Profile: $MA | $PR | $FI"
echo '```'
mkdir -p /tmp/aus
if [ "$V" = schlank ]; then
  /usr/bin/time -v timeout 600 "$BIN" --profile-dir "$P" --machine "$FM" --process "$FP" --filament "$FF" \
    --out /tmp/aus/wuerfel.gcode.3mf /tmp/wuerfel.stl > /tmp/slice.log 2>&1; echo "Exitcode: $?"
else
  /usr/bin/time -v timeout 600 "$BIN" --slice 0 --load-settings "$FM;$FP" \
    --load-filaments "$FF" --outputdir /tmp/aus --export-3mf wuerfel.gcode.3mf /tmp/wuerfel.stl \
    > /tmp/slice.log 2>&1; echo "Exitcode: $?"
fi
tail -25 /tmp/slice.log
grep -E "Maximum resident set size|Elapsed \(wall clock\)" /tmp/slice.log
echo '```'
ls -la /tmp/aus 2>/dev/null
# G-Code für den Vergleich ablegen (aus der .gcode.3mf: Metadata/plate_1.gcode)
mkdir -p ergebnis/gcode
python3 - "$V" <<'PY'
import sys, zipfile, glob, shutil
v = sys.argv[1]
for f in glob.glob('/tmp/aus/*.3mf'):
    with zipfile.ZipFile(f) as z:
        namen = [n for n in z.namelist() if n.endswith('.gcode')]
        print('3MF-Inhalt G-Code:', namen)
        if 'Metadata/plate_1.gcode' in namen:
            open(f'ergebnis/gcode/{v}.gcode', 'wb').write(z.read('Metadata/plate_1.gcode'))
            break
else:
    for f in glob.glob('/tmp/aus/*.gcode'):
        shutil.copy(f, f'ergebnis/gcode/{v}.gcode'); break
PY
ls -la ergebnis/gcode
echo
echo "## Großes Modell (Pilz, 1,9 Mio. Dreiecke, STL 96 MB, gepackt ~15 MB, Baumstützen, X1C, PLA)"
python3 -I skripte/testmodelle.py "$P" "${PR%.json}" /tmp/gross
echo '```'
rm -rf /tmp/aus-gross && mkdir -p /tmp/aus-gross
if [ "$V" = schlank ]; then
  /usr/bin/time -v timeout 1800 "$BIN" --profile-dir "$P" --machine "$FM" --process /tmp/gross/stuetzen.json \
    --filament "$FF" --out /tmp/aus-gross/pilz.gcode.3mf /tmp/gross/pilz.stl > /tmp/slice-gross.log 2>&1
  echo "Exitcode: $?"
else
  /usr/bin/time -v timeout 1800 "$BIN" --slice 0 --load-settings "$FM;/tmp/gross/stuetzen.json" \
    --load-filaments "$FF" --outputdir /tmp/aus-gross --export-3mf pilz.gcode.3mf /tmp/gross/pilz.stl \
    > /tmp/slice-gross.log 2>&1
  echo "Exitcode: $?"
fi
tail -15 /tmp/slice-gross.log
grep -E "Maximum resident set size|Elapsed \(wall clock\)|User time|Percent of CPU" /tmp/slice-gross.log
echo '```'
ls -la /tmp/aus-gross 2>/dev/null
python3 - "$V" <<'PY'
import sys, zipfile, glob
v = sys.argv[1]
for f in glob.glob('/tmp/aus-gross/*.3mf'):
    with zipfile.ZipFile(f) as z:
        if 'Metadata/plate_1.gcode' in z.namelist():
            open(f'ergebnis/gcode/{v}-gross.gcode', 'wb').write(z.read('Metadata/plate_1.gcode'))
            print('G-Code gross:', len(z.read('Metadata/plate_1.gcode')), 'Byte')
PY
