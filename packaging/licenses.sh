#!/usr/bin/env bash
# The licences of the program and of everything packed with it, into the folder given. Every package carries them.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p "$1"
cp LICENSE packaging/licenses/* core/fonts/LICENSE-DejaVu.txt "$1/"
cp core/src/third_party/clipper2/LICENSE "$1/Clipper2-BSL.txt"
