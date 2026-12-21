#!/bin/bash
# Backs up the installed bundles that are about to be replaced, then installs
# the builds in this folder. Undo with restore.sh.
set -euo pipefail
DIST=$(cd "$(dirname "$0")" && pwd)
PLUGINS="$HOME/Library/Audio/Plug-Ins"
BACKUP="$DIST/backups/$(date +%Y%m%d-%H%M%S)"

for pair in VST3:vst3 Components:component; do
    dir=${pair%:*}; ext=${pair#*:}
    mkdir -p "$BACKUP/$dir" "$PLUGINS/$dir"
    for new in "$DIST/$dir"/*."$ext"; do
        [ -e "$new" ] || continue
        name=$(basename "$new")
        if [ -e "$PLUGINS/$dir/$name" ]; then
            ditto "$PLUGINS/$dir/$name" "$BACKUP/$dir/$name"
            rm -rf "${PLUGINS:?}/$dir/$name"
        fi
        ditto "$new" "$PLUGINS/$dir/$name"
        echo "installed $dir/$name"
    done
done
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "backup: $BACKUP"
echo "undo:   bash $DIST/restore.sh"
