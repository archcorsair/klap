#!/usr/bin/env bash
set -euo pipefail
klap_source=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
klap_build="${KLAP_BUILD_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/klap/build}"
cmake -S "$klap_source" -B "$klap_build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DBUILD_TESTING=ON
cmake --build "$klap_build" --parallel 4 --target all all_qmllint
ctest --test-dir "$klap_build" --output-on-failure
