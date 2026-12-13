#!/usr/bin/env bash
# Größe und Speicherbedarf messen. Schreibt ergebnis/messung.md. Bricht nie ab (Messung soll immer etwas liefern).
V="$1"; TAG="$2"
mkdir -p ergebnis
M=ergebnis/messung.md
{
echo "# Messung Bambu Studio $TAG – Variante $V (arm64)"
echo
echo "Quelle: $(cat quelle.txt 2>/dev/null)"
cat ergebnis/bauzeit.txt 2>/dev/null
if [ "$V" = schlank ]; then
  BIN=$(find bs/build -maxdepth 4 -type f -perm -u+x -name 'printpi-slicer' 2>/dev/null | head -1)
else
  BIN=$(find bs/build -maxdepth 3 -type f -perm -u+x \( -iname 'bambu-studio' -o -iname 'BambuStudio' \) 2>/dev/null | head -1)
fi
if [ -z "$BIN" ]; then echo; echo "**Kein Programm gebaut** – siehe bau.log"; exit 0; fi
echo "Programm: \`$BIN\`"
echo
echo "## Größe"
echo "| Teil | Größe |"
echo "|---|---|"
echo "| Programm (wie gebaut) | $(du -h "$BIN" | cut -f1) |"
cp "$BIN" /tmp/bs-strip && strip /tmp/bs-strip
echo "| Programm (strip) | $(du -h /tmp/bs-strip | cut -f1) |"
echo "| resources/ gesamt | $(du -sh bs/resources | cut -f1) |"
echo "| resources/profiles (alle Hersteller) | $(du -sh bs/resources/profiles | cut -f1) |"
for d in bs/resources/*/; do echo "| $(basename "$d") | $(du -sh "$d" | cut -f1) |"; done
mkdir -p /tmp/paket/printpi-slicer && cp /tmp/bs-strip /tmp/paket/printpi-slicer/bambu-studio && cp -r bs/resources /tmp/paket/printpi-slicer/
tar -C /tmp/paket -cJf /tmp/paket.tar.xz printpi-slicer
echo "| Paket (strip + alle resources, xz) | $(du -h /tmp/paket.tar.xz | cut -f1) |"
if [ "$V" = schlank ]; then
  # Was printpi-slicer wirklich braucht: Programm, BBL-Profile, flush-Daten (Mehrfarb-Spülmengen).
  mkdir -p /tmp/paket2/printpi-slicer/resources/profiles && cp /tmp/bs-strip /tmp/paket2/printpi-slicer/printpi-slicer
  cp -r bs/resources/profiles/BBL bs/resources/profiles/BBL.json /tmp/paket2/printpi-slicer/resources/profiles/
  [ -d bs/resources/flush ] && cp -r bs/resources/flush /tmp/paket2/printpi-slicer/resources/
  tar -C /tmp/paket2 -cJf /tmp/paket2.tar.xz printpi-slicer
  echo "| Paket (strip + profiles/BBL + flush, xz) | $(du -h /tmp/paket2.tar.xz | cut -f1) |"
fi
echo
echo "## Gebraucht zur Laufzeit (dynamische Bibliotheken)"
echo '```'
ldd "$BIN" 2>&1 | head -60
echo '```'
echo
echo "## Netz-Bibliotheken (soll bei schlank leer sein)"
echo '```'
ldd "$BIN" 2>&1 | grep -iE "curl|libssl|nghttp|libssh" || echo "keine"
echo '```'
echo
echo "## Hilfe (Auszug)"
echo '```'
timeout 60 "$BIN" --help 2>&1 | head -80
echo '```'
echo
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
for f in "machine/$MA" "process/$PR" "filament/$FI"; do [ -f "$P/$f" ] || echo "FEHLT: $f"; done
echo "Profile: $MA | $PR | $FI"
echo '```'
mkdir -p /tmp/aus
if [ "$V" = schlank ]; then
  /usr/bin/time -v timeout 600 "$BIN" --profile-dir "$P" --machine "$MA" --process "$PR" --filament "$FI" \
    --out /tmp/aus/wuerfel.gcode.3mf /tmp/wuerfel.stl > /tmp/slice.log 2>&1; echo "Exitcode: $?"
else
  /usr/bin/time -v timeout 600 "$BIN" --slice 0 --load-settings "$P/machine/$MA;$P/process/$PR" \
    --load-filaments "$P/filament/$FI" --outputdir /tmp/aus --export-3mf wuerfel.gcode.3mf /tmp/wuerfel.stl \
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
  /usr/bin/time -v timeout 1800 "$BIN" --profile-dir "$P" --machine "$MA" --process /tmp/gross/stuetzen.json \
    --filament "$FI" --out /tmp/aus-gross/pilz.gcode.3mf /tmp/gross/pilz.stl > /tmp/slice-gross.log 2>&1
  echo "Exitcode: $?"
else
  /usr/bin/time -v timeout 1800 "$BIN" --slice 0 --load-settings "$P/machine/$MA;/tmp/gross/stuetzen.json" \
    --load-filaments "$P/filament/$FI" --outputdir /tmp/aus-gross --export-3mf pilz.gcode.3mf /tmp/gross/pilz.stl \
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
} > "$M" 2>&1
cat "$M"
exit 0
