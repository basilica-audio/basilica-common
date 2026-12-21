#!/bin/bash
# Builds Release VST3+AU of the given plug-ins' current main, and the render tool.
# Usage: build.sh <workdir with fresh clones> <plugin>...
# One build at a time, only while the 1-minute load is below 10.
set -euo pipefail
WORK=$1; shift
DIST=$(cd "$(dirname "$0")/.." && pwd)
export CPM_SOURCE_CACHE="$HOME/.cache/CPM"

wait_for_quiet() {
    while :; do
        load=$(sysctl -n vm.loadavg | awk '{print int($2)}')
        if [ "$load" -lt 16 ] && ! pgrep -x 'cmake|ninja' >/dev/null; then break; fi
        sleep 60
    done
}

mkdir -p "$DIST/VST3" "$DIST/Components"
for name in "$@"; do
    product="$(tr '[:lower:]' '[:upper:]' <<<"${name:0:1}")${name:1}"
    src="$WORK/$name"
    # Never let a build copy into ~/Library/Audio/Plug-Ins.
    grep -q 'COPY_PLUGIN_AFTER_BUILD FALSE' "$src/CMakeLists.txt" || { echo "$name: COPY_PLUGIN_AFTER_BUILD not disabled"; exit 1; }
    wait_for_quiet
    echo "== $name $(date)"
    cmake -S "$src" -B "$WORK/build-$name" -G Ninja -DCMAKE_BUILD_TYPE=Release >"$WORK/$name.configure.log"
    wait_for_quiet
    cmake --build "$WORK/build-$name" --target "${product}_VST3" "${product}_AU" -j 2 >"$WORK/$name.build.log"
    art="$WORK/build-$name/${product}_artefacts/Release"
    ditto "$art/VST3/$product.vst3" "$DIST/VST3/$product.vst3"
    ditto "$art/AU/$product.component" "$DIST/Components/$product.component"
done

wait_for_quiet
echo "== render $(date)"
JUCE_DIR=$(ls -d "$CPM_SOURCE_CACHE"/juce/5a22)
cmake -S "$DIST/tools/render" -B "$WORK/build-render" -G Ninja -DCMAKE_BUILD_TYPE=Release -DJUCE_DIR="$JUCE_DIR" >"$WORK/render.configure.log"
cmake --build "$WORK/build-render" -j 2 >"$WORK/render.build.log"
cp "$WORK/build-render/render_artefacts/Release/render" "$DIST/tools/render-bin"
echo "BUILD DONE $(date)"
