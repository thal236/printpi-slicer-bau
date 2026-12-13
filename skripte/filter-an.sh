#!/usr/bin/env bash
# Legt cc-filter/c++-filter an (Links auf compiler-filter.sh) und gibt die export-Zeilen aus. Nur auf arm64.
set -euo pipefail
[ "$(uname -m)" = aarch64 ] || exit 0
d="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$d/../filter"
ln -sf "$d/compiler-filter.sh" "$d/../filter/cc-filter"
ln -sf "$d/compiler-filter.sh" "$d/../filter/c++-filter"
echo "export CC=$(cd "$d/../filter" && pwd)/cc-filter CXX=$(cd "$d/../filter" && pwd)/c++-filter"
