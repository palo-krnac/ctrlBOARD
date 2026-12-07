#!/usr/bin/env bash
# Converts the KiCad library of a manufacturer into a ctrlBOARD library with
# its 3D models (STEP files). Run it again to take in new parts.
#
#   tools/import_vendor_libraries.sh <ctrlboard-cli> espressif <checkout> <output folder>
#   tools/import_vendor_libraries.sh <ctrlboard-cli> wurth     <checkout> <output folder>
#
# The checkouts are
#   https://github.com/espressif/kicad-libraries          (comes with the program: libraries/Espressif)
#   https://github.com/WurthElektronik/KiCad-Library      (a library pack, see .github/workflows/library-packs.yml)
#
# ctrlboard-cli must be built with Open CASCADE, which reads the STEP files.
set -euo pipefail
cli=$1; which=$2; source=$3; out=$4
note="Converted from the KiCad format to the ctrlBOARD format by ctrlBOARD; not the original file"
mkdir -p "$out"

case "$which" in
  espressif)
    "$cli" convert-kicad "$source/footprints" "$source/symbols" -o "$out/Espressif.ctrllib" \
      --models "$source/3dmodels" \
      --field "manufacturer=Espressif Systems" \
      --field "license=CC-BY-SA-4.0 with the KiCad library exception for designs" \
      --field "source=https://github.com/espressif/kicad-libraries" \
      --field "modified=$note"
    cp "$source/LICENSE.md" "$out/LICENSE.md"
    ;;
  wurth)
    # One library per kind of part, each with the footprints its symbols use.
    rm -f "$out"/Wurth_*.ctrllib "$out"/Wurth_*.ctrlmodels
    cp "$source/License_Terms_WE_KiCad_library.pdf" "$out/"
    for kind in $(ls "$source/symbols" | sed 's/_Wurth.*//; s/\.kicad_sym//' | tr '[:lower:]' '[:upper:]' | sort -u); do
      files=()
      for file in "$source"/symbols/*.kicad_sym; do
        name=$(basename "$file" | sed 's/_Wurth.*//; s/\.kicad_sym//' | tr '[:lower:]' '[:upper:]')
        if [ "$name" = "$kind" ]; then files+=("$file"); fi
      done
      pretty=$(echo "${kind:0:1}$(echo "${kind:1}" | tr '[:upper:]' '[:lower:]')")
      # Reading thousands of STEP files takes long: several kinds at a time.
      while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-$(nproc)}" ]; do wait -n; done
      (
      "$cli" convert-kicad "$source/footprints" "${files[@]}" -o "$out/Wurth_$pretty.ctrllib" \
        --only-used-footprints \
        --models "$source/3dmodels" \
        --field "manufacturer=Würth Elektronik" \
        --field "license=Würth Elektronik eiSos License Terms, see License_Terms_WE_KiCad_library.pdf" \
        --field "source=https://github.com/WurthElektronik/KiCad-Library" \
        --field "modified=$note; the original model was provided by Würth Elektronik eiSos GmbH & Co. KG" \
        | grep -E "footprints with|models" | sed "s/^/Wurth_$pretty: /" || true
      ) &
    done
    wait
    # A kind that failed to convert must not go unnoticed.
    for kind in $(ls "$source/symbols" | sed 's/_Wurth.*//; s/\.kicad_sym//' | tr '[:lower:]' '[:upper:]' | sort -u); do
      pretty=$(echo "${kind:0:1}$(echo "${kind:1}" | tr '[:upper:]' '[:lower:]')")
      if [ ! -s "$out/Wurth_$pretty.ctrllib" ]; then
        echo "Wurth_$pretty was not converted" >&2
        exit 1
      fi
    done
    ;;
  *)
    echo "The library is espressif or wurth" >&2
    exit 2
    ;;
esac
du -sh "$out"
