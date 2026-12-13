#!/usr/bin/env bash
# T86: alle Fälle aus t86_vorbereiten.py slicen (nur slicen, kein Druck).
# Aufruf: t86_slicen.sh <bambu-studio (voll)> <printpi-slicer (schlank) oder -> <resources-Ordner von voll> <vorbereitet> <ziel>
# Je Fall: <ziel>/<fall>/voll/ (log.txt, exitcode.txt, result.json, t86.gcode.3mf, plate_1.gcode, slice_info.config)
#          <ziel>/<fall>/schlank/ (nur Fälle mit schlank=true; Modell = 3MF aus dem voll-Lauf desselben Falls)
set -u
VOLL="$1"; SCHLANK="$2"; RES="$3"; VOR="$4"; ZIEL="$5"
mkdir -p "$ZIEL"
REGELN="$RES/info/multi_nozzle_rules.json"

auspacken() {  # G-Code und slice_info aus der .gcode.3mf holen
  python3 -I - "$1" "$2" <<'PY'
import sys, zipfile, os
quelle, ziel = sys.argv[1], sys.argv[2]
if not os.path.isfile(quelle):
    sys.exit(0)
with zipfile.ZipFile(quelle) as z:
    for n in z.namelist():
        if n == 'Metadata/plate_1.gcode':
            open(os.path.join(ziel, 'plate_1.gcode'), 'wb').write(z.read(n))
        elif n == 'Metadata/slice_info.config':
            open(os.path.join(ziel, 'slice_info.config'), 'wb').write(z.read(n))
        elif n == 'Metadata/project_settings.config':
            open(os.path.join(ziel, 'project_settings.config'), 'wb').write(z.read(n))
PY
}

FAELLE=$(python3 -I -c 'import json,sys; [print(f["fall"]) for f in json.load(open(sys.argv[1]))]' "$VOR/faelle.json")
for FALL in $FAELLE; do
  D="$VOR/$FALL"; A="$ZIEL/$FALL/voll"; mkdir -p "$A"
  # Fallangaben lesen (Schalter als eine Zeile je Wert)
  mapfile -t SCHALTER < <(python3 -I -c 'import json,sys
f=[x for x in json.load(open(sys.argv[1])) if x["fall"]==sys.argv[2]][0]
print("\n".join(f["schalter"]))' "$VOR/faelle.json" "$FALL")
  LISTE=$(python3 -I -c 'import json,sys; print([x for x in json.load(open(sys.argv[1])) if x["fall"]==sys.argv[2]][0]["liste"])' "$VOR/faelle.json" "$FALL")
  H2C_REGELN=$(python3 -I -c 'import json,sys; print(int([x for x in json.load(open(sys.argv[1])) if x["fall"]==sys.argv[2]][0]["regeln_h2c"]))' "$VOR/faelle.json" "$FALL")
  MIT_SCHLANK=$(python3 -I -c 'import json,sys; print(int([x for x in json.load(open(sys.argv[1])) if x["fall"]==sys.argv[2]][0]["schlank"]))' "$VOR/faelle.json" "$FALL")

  if [ "$H2C_REGELN" = 1 ]; then
    # Nur für diesen Fall: H2C mit den Werten des H2D in die Regeltabelle eintragen (Paket-Kopie, nicht Bambu-Quelle)
    cp "$REGELN" /tmp/regeln.orig
    python3 -I - "$REGELN" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
d['printer_models']['Bambu Lab H2C'] = d['printer_models']['Bambu Lab H2D']
json.dump(d, open(sys.argv[1], 'w'), indent=1)
PY
  fi

  echo "== Fall $FALL (voll): ${SCHALTER[*]}"
  /usr/bin/time -v timeout 900 "$VOLL" --debug 3 --slice 0 \
    --load-settings "$D/machine.json;$D/process.json" \
    --load-filaments "$D/filament1.json;$D/filament2.json" \
    --load-assemble-list "$LISTE" "${SCHALTER[@]}" \
    --outputdir "$A" --export-3mf t86.gcode.3mf < /dev/null > "$A/log.txt" 2>&1
  echo $? > "$A/exitcode.txt"
  echo "Exitcode: $(cat "$A/exitcode.txt")"
  [ "$H2C_REGELN" = 1 ] && cp /tmp/regeln.orig "$REGELN"
  auspacken "$A/t86.gcode.3mf" "$A"
  ls -la "$A"

  if [ "$MIT_SCHLANK" = 1 ] && [ "$SCHLANK" != "-" ] && [ -f "$A/t86.gcode.3mf" ]; then
    S="$ZIEL/$FALL/schlank"; mkdir -p "$S"
    echo "== Fall $FALL (schlank, Modell aus dem voll-Lauf)"
    /usr/bin/time -v timeout 900 "$SCHLANK" --log 2 --profile-dir "$RES/profiles/BBL" \
      --machine "$D/machine.json" --process "$D/process.json" \
      --filament "$D/filament1.json" --filament "$D/filament2.json" \
      --out "$S/t86.gcode.3mf" "$A/t86.gcode.3mf" > "$S/log.txt" 2>&1
    echo $? > "$S/exitcode.txt"
    echo "Exitcode: $(cat "$S/exitcode.txt")"
    auspacken "$S/t86.gcode.3mf" "$S"
  fi
done
exit 0
