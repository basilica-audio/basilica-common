#!/bin/bash
# Renders the listening pack. Usage: bash render.sh <workdir with the source clones>
# Needs tools/render-bin (bash build.sh) and the new bundles in ../VST3.
set -euo pipefail
TOOLS=$(cd "$(dirname "$0")" && pwd)
[ -x "$TOOLS/render-bin" ] || { echo "tools/render-bin is missing: build it first"; exit 1; }
for name in Tenebrae Nave Overture; do
    [ -d "$TOOLS/../VST3/$name.vst3" ] || { echo "new build missing: VST3/$name.vst3"; exit 1; }
done
python3 "$TOOLS/make_pack.py" "${1:?workdir with source clones}"
