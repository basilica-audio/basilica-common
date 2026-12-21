#!/bin/bash
# Puts the bundles from the newest backup (or the folder given as $1) back.
set -euo pipefail
DIST=$(cd "$(dirname "$0")" && pwd)
BACKUP=${1:-$(ls -d "$DIST"/backups/*/ 2>/dev/null | tail -1)}
[ -d "$BACKUP" ] || { echo "no backup found"; exit 1; }
PLUGINS="$HOME/Library/Audio/Plug-Ins"
for bundle in "${BACKUP%/}"/VST3/* "${BACKUP%/}"/Components/*; do
    [ -e "$bundle" ] || continue
    rel="$(basename "$(dirname "$bundle")")/$(basename "$bundle")"
    rm -rf "${PLUGINS:?}/$rel"
    ditto "$bundle" "$PLUGINS/$rel"
    echo "restored $rel"
done
killall -9 AudioComponentRegistrar 2>/dev/null || true
