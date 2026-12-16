#!/bin/bash
# Puts the Xbox build in dist/MomboQuest: mombo.xex and its data/, the folder to copy to the console.
PORT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$PORT" && python3 tools/package_xbox.py "${BUILD_DIR:-$HOME/mombo-xbox}/mombo.xex" dist/MomboQuest
