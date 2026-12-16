#!/usr/bin/env bash
# Mehrteil-Probe (E53): Projekt aus mehreren Modelldateien slicen. Aufruf:
#   mehrteil_probe.sh <schlank|voll> <programm> <profil-dir BBL> <ziel-ordner>
# Je Probe ein Ordner <ziel>/<probe> mit exit.txt, kurz.txt, slice.log und der .gcode.3mf.
# Auswertung: python3 -I skripte/mehrteil.py auswerten <ziel> <bericht.md>. Bricht nie ab (Probe soll berichten).
V="$1"; BIN="$2"; P="$3"; Z="$4"
mkdir -p "$Z"
Z="$(cd "$Z" && pwd)"
# absolut, weil jede Probe in ihrem Ordner läuft
P="$(cd "$P" && pwd)"
case "$BIN" in /*) ;; *) BIN="$PWD/$BIN" ;; esac
M=/tmp/mehrteil-modelle
rm -rf "$M" && python3 -I skripte/mehrteil.py vorbereiten "$M"
F=/tmp/mehrteil-flach && mkdir -p "$F"
flach() { python3 -I skripte/profil_flach.py "$P" "$1" "$2.json" "$F/$3.json"; }
flach machine "Bambu Lab X1 Carbon 0.4 nozzle" x1c_m
flach process "0.20mm Standard @BBL X1C" x1c_p
flach filament "Bambu PLA Basic @BBL X1C" x1c_f1
flach machine "Bambu Lab H2C 0.4 nozzle" h2c_m
flach process "0.20mm Standard @BBL H2C" h2c_p
flach filament "Bambu PLA Basic @BBL H2C" h2c_f1
# zweites Filament: dasselbe Profil (Farbe ist ein Projektwert, kein Filamentwert)
cp "$F/x1c_f1.json" "$F/x1c_f2.json"; cp "$F/h2c_f1.json" "$F/h2c_f2.json"
# Gegenprobe voll: Farbe im Filamentprofil (filament_colour). Verdacht: ohne Farbe zählt Bambu nur 1 Filament.
for f in x1c h2c; do
  python3 -I -c 'import json, sys; d = json.load(open(sys.argv[1])); d["filament_colour"] = [sys.argv[3]]; json.dump(d, open(sys.argv[2], "w"), indent=1)' \
    "$F/${f}_f1.json" "$F/${f}_f1c.json" "#FFFFFF"
  python3 -I -c 'import json, sys; d = json.load(open(sys.argv[1])); d["filament_colour"] = [sys.argv[3]]; json.dump(d, open(sys.argv[2], "w"), indent=1)' \
    "$F/${f}_f1.json" "$F/${f}_f2c.json" "#D02020"
done

lauf() { # <probe> <kurz> <args…>
  local name="$1" kurz="$2"; shift 2
  local d="$Z/$name"
  rm -rf "$d" && mkdir -p "$d"
  echo "$V" > "$d/variante.txt"
  echo "$kurz" > "$d/kurz.txt"
  local args=("$@")
  # Platzhalter @AUS@ = Ausgabeordner der Probe
  args=("${args[@]//@AUS@/$d}")
  ( cd "$d" && timeout 900 "$BIN" "${args[@]}" > "$d/slice.log" 2>&1 ); echo $? > "$d/exit.txt"
  echo "== $V $name: Exit $(cat "$d/exit.txt")"
  grep -E "FEHLER|Hinweis|Fertig|rror|failed" "$d/slice.log" | grep -v 'BOOST' | head -8 || true
}

if [ "$V" = schlank ]; then
  X1C=(--profile-dir "$P" --machine "$F/x1c_m.json" --process "$F/x1c_p.json")
  H2C=(--profile-dir "$P" --machine "Bambu Lab H2C 0.4 nozzle" --process "0.20mm Standard @BBL H2C")
  lauf a1_zwei_stl "2 STL als Eingabe" "${X1C[@]}" --filament "$F/x1c_f1.json" --out @AUS@/aus.gcode.3mf \
    "$M/boden.stl" "$M/deckel.stl"
  lauf a2_zwei_3mf "3MF aus 2 STL (stl3mf)" "${X1C[@]}" --filament "$F/x1c_f1.json" --out @AUS@/aus.gcode.3mf \
    "$M/a_zwei.3mf"
  lauf b_anzahl "3MF boden×1 + deckel×4" "${X1C[@]}" --filament "$F/x1c_f1.json" --out @AUS@/aus.gcode.3mf \
    "$M/b_anzahl.3mf"
  lauf c_ueberlauf "3MF gross×8 (passt nicht auf 1 Platte)" "${X1C[@]}" --filament "$F/x1c_f1.json" \
    --out @AUS@/aus.gcode.3mf "$M/c_ueberlauf.3mf"
  # d: eine Platte je Teil = ein Aufruf je Teil (schlank hat nur Platte 1)
  lauf d_je_platte_1 "Aufruf je Teil: boden.stl" "${X1C[@]}" --filament "$F/x1c_f1.json" --out @AUS@/boden.gcode.3mf \
    "$M/boden.stl"
  python3 -I skripte/mehrteil.py stl3mf "$M/d_deckel4.3mf" "$M/deckel.stl:4:1"
  lauf d_je_platte_2 "Aufruf je Teil: 3MF deckel×4" "${X1C[@]}" --filament "$F/x1c_f1.json" \
    --out @AUS@/deckel.gcode.3mf "$M/d_deckel4.3mf"
  lauf e_x1c_filament "X1C AMS: 3MF boden F1 + deckel×4 F2" "${X1C[@]}" --filament "$F/x1c_f1.json" \
    --filament "$F/x1c_f2.json" --out @AUS@/aus.gcode.3mf "$M/e_filament.3mf"
  lauf e_h2c_zwei "H2C --duesen teile: boden F1, deckel F2" "${H2C[@]}" --filament "Bambu PLA Basic @BBL H2C" \
    --filament "Bambu PLA Basic @BBL H2C" --duesen "$M/h2c_zwei.json" --out @AUS@/aus.gcode.3mf
  lauf e_h2c_anzahl "H2C --duesen teile: boden F1, deckel×4 F2" "${H2C[@]}" --filament "Bambu PLA Basic @BBL H2C" \
    --filament "Bambu PLA Basic @BBL H2C" --duesen "$M/h2c_anzahl.json" --out @AUS@/aus.gcode.3mf
  lauf e_h2c_3mf_ohne_plan "H2C 3MF F1/F2 ohne --duesen" "${H2C[@]}" --filament "Bambu PLA Basic @BBL H2C" \
    --filament "Bambu PLA Basic @BBL H2C" --out @AUS@/aus.gcode.3mf "$M/e_filament.3mf"
else
  X1C=(--slice 0 --load-settings "$F/x1c_m.json;$F/x1c_p.json" --outputdir @AUS@ --export-3mf aus.gcode.3mf)
  H2C=(--slice 0 --load-settings "$F/h2c_m.json;$F/h2c_p.json" --outputdir @AUS@ --export-3mf aus.gcode.3mf)
  lauf a1_zwei_stl "2 STL, --arrange 1" "${X1C[@]}" --arrange 1 --load-filaments "$F/x1c_f1.json" \
    "$M/boden.stl" "$M/deckel.stl"
  lauf a3_zwei_stl_ohne_arrange "2 STL ohne --arrange" "${X1C[@]}" --load-filaments "$F/x1c_f1.json" \
    "$M/boden.stl" "$M/deckel.stl"
  lauf b_anzahl "2 STL, --clone-objects 1,4" "${X1C[@]}" --arrange 1 --load-filaments "$F/x1c_f1.json" \
    --clone-objects "1,4" "$M/boden.stl" "$M/deckel.stl"
  lauf c_ueberlauf "gross.stl --clone-objects 8" "${X1C[@]}" --arrange 1 --load-filaments "$F/x1c_f1.json" \
    --clone-objects "8" "$M/gross.stl"
  lauf c2_ueberlauf_liste "Assemble-Liste 1 Platte, gross×8" "${X1C[@]}" --load-filaments "$F/x1c_f1.json" \
    --load-assemble-list "$M/c2_ueberlauf_liste.json"
  lauf d_je_platte "Assemble-Liste: Platte Boden, Platte Deckel×4" "${X1C[@]}" --load-filaments "$F/x1c_f1.json" \
    --load-assemble-list "$M/d_je_platte.json"
  lauf e_x1c_filament "X1C AMS: --load-filament-ids 1,2 + clone 1,4" "${X1C[@]}" --arrange 1 \
    --load-filaments "$F/x1c_f1.json;$F/x1c_f2.json" --load-filament-ids "1,2" --clone-objects "1,4" \
    "$M/boden.stl" "$M/deckel.stl"
  lauf g_liste_filament "Assemble-Liste 1 Platte: boden F1 + deckel×4 F2" "${X1C[@]}" \
    --load-filaments "$F/x1c_f1.json;$F/x1c_f2.json" --load-assemble-list "$M/g_eine_platte.json"
  lauf e_h2c_filament "H2C: --load-filament-ids 1,2 + clone 1,4" "${H2C[@]}" --arrange 1 \
    --load-filaments "$F/h2c_f1.json;$F/h2c_f2.json" --load-filament-ids "1,2" --clone-objects "1,4" \
    "$M/boden.stl" "$M/deckel.stl"
  lauf e_x1c_farbe "wie e_x1c_filament, filament_colour im Profil" "${X1C[@]}" --arrange 1 \
    --load-filaments "$F/x1c_f1c.json;$F/x1c_f2c.json" --load-filament-ids "1,2" --clone-objects "1,4" \
    "$M/boden.stl" "$M/deckel.stl"
  lauf g_liste_farbe "wie g_liste_filament, filament_colour im Profil" "${X1C[@]}" \
    --load-filaments "$F/x1c_f1c.json;$F/x1c_f2c.json" --load-assemble-list "$M/g_eine_platte.json"
  lauf e_h2c_farbe "wie e_h2c_filament, filament_colour im Profil" "${H2C[@]}" --arrange 1 \
    --load-filaments "$F/h2c_f1c.json;$F/h2c_f2c.json" --load-filament-ids "1,2" --clone-objects "1,4" \
    "$M/boden.stl" "$M/deckel.stl"
  lauf f_drehen "2 STL, --arrange 1 --orient 1 --allow-rotations" "${X1C[@]}" --arrange 1 --orient 1 \
    --allow-rotations --load-filaments "$F/x1c_f1.json" "$M/boden.stl" "$M/deckel.stl"
fi
exit 0
