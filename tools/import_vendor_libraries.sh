#!/usr/bin/env bash
# Converts the KiCad libraries of Espressif and Würth Elektronik into
# ctrlBOARD libraries under libraries/. Run it again to take in new parts.
#
#   tools/import_vendor_libraries.sh <ctrlboard-cli> <espressif kicad-libraries> <WurthElektronik KiCad-Library>
#
# The two folders are checkouts of
#   https://github.com/espressif/kicad-libraries
#   https://github.com/WurthElektronik/KiCad-Library
set -euo pipefail
cli=$1; espressif=$2; wurth=$3
out="$(cd "$(dirname "$0")/.." && pwd)/libraries"
note="Converted from the KiCad format to the ctrlBOARD format by ctrlBOARD; not the original file"

mkdir -p "$out/Espressif"
"$cli" convert-kicad "$espressif/footprints" "$espressif/symbols" -o "$out/Espressif/Espressif.ctrllib" \
  --field "manufacturer=Espressif Systems" \
  --field "license=CC-BY-SA-4.0 with the KiCad library exception for designs" \
  --field "source=https://github.com/espressif/kicad-libraries" \
  --field "modified=$note"
cp "$espressif/LICENSE.md" "$out/Espressif/LICENSE.md"

# Würth Elektronik: one library per kind of part, each with the footprints its symbols use.
rm -rf "$out/Wurth_Elektronik"; mkdir -p "$out/Wurth_Elektronik"
cp "$wurth/License_Terms_WE_KiCad_library.pdf" "$out/Wurth_Elektronik/"
for kind in $(ls "$wurth/symbols" | sed 's/_Wurth.*//; s/\.kicad_sym//' | tr '[:lower:]' '[:upper:]' | sort -u); do
  files=()
  for file in "$wurth"/symbols/*.kicad_sym; do
    name=$(basename "$file" | sed 's/_Wurth.*//; s/\.kicad_sym//' | tr '[:lower:]' '[:upper:]')
    if [ "$name" = "$kind" ]; then files+=("$file"); fi
  done
  pretty=$(echo "${kind:0:1}$(echo "${kind:1}" | tr '[:upper:]' '[:lower:]')")
  "$cli" convert-kicad "$wurth/footprints" "${files[@]}" -o "$out/Wurth_Elektronik/Wurth_$pretty.ctrllib" \
    --only-used-footprints \
    --field "manufacturer=Würth Elektronik" \
    --field "license=Würth Elektronik eiSos License Terms, see License_Terms_WE_KiCad_library.pdf" \
    --field "source=https://github.com/WurthElektronik/KiCad-Library" \
    --field "modified=$note; the original model was provided by Würth Elektronik eiSos GmbH & Co. KG" > /dev/null
done
du -sh "$out"/*
