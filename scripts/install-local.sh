#!/usr/bin/env bash
set -euo pipefail
klap_source=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
klap_build="${KLAP_BUILD_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/klap/build}"
cmake -S "$klap_source" -B "$klap_build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DBUILD_TESTING=OFF
cmake --build "$klap_build" --parallel 4 --target klap
cmake --install "$klap_build"
if command -v update-desktop-database >/dev/null; then
    update-desktop-database "$HOME/.local/share/applications"
fi
if command -v kbuildsycoca6 >/dev/null; then
    QT_QPA_PLATFORM=offscreen kbuildsycoca6 --noincremental
fi
