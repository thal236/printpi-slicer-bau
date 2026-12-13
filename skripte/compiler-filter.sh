#!/usr/bin/env bash
# Compiler-Filter für arm64: entfernt nur die x86-Schalter -msse2 und -DOMC_ENABLE_SSE2.
# Grund: Bambus deps/OpenMeshCraft schaltet SSE2 nur für Apple ab (OMC_CMAKE_ENABLE_SSE2=OFF), nicht für Linux-ARM.
# Ergebnis = gleiche Einstellung wie Bambus eigener ARM-Bau (macOS). Der Quelltext bleibt unverändert.
# Aufruf über die Links cc-filter / c++-filter; $0 entscheidet, welcher echte Compiler läuft.
case "$(basename "$0")" in
  c++-filter) echt=/usr/bin/c++ ;;
  *)          echt=/usr/bin/cc ;;
esac
args=()
for a in "$@"; do
  case "$a" in
    -msse2|-DOMC_ENABLE_SSE2) ;;
    *) args+=("$a") ;;
  esac
done
exec "$echt" "${args[@]}"
