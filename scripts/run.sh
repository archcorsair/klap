#!/usr/bin/env bash
set -euo pipefail
klap_source=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
"$klap_source/scripts/install-local.sh"
exec "$HOME/.local/bin/klap" "$@"
