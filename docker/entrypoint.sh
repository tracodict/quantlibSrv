#!/usr/bin/env bash
set -euo pipefail
PORT_ARG=${1:-${PORT:-8080}}
# If first arg looks like a number treat as port; otherwise pass all through
if [[ "$PORT_ARG" =~ ^[0-9]+$ ]]; then
  exec /usr/local/bin/pricing_service "$PORT_ARG"
else
  exec /usr/local/bin/pricing_service "$@"
fi
