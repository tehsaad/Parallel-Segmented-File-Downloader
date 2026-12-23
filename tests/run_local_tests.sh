#!/usr/bin/env bash
# Runs test_local against tests/server.py on a free port. Usage:
#   tests/run_local_tests.sh build/test_local
set -euo pipefail
bin="${1:-build/test_local}"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) py="$(command -v python || command -v python3)" ;;  # Windows: "python"
  *) py="$(command -v python3 || command -v python)" ;;
esac
port=$("$py" -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$py" "$here/server.py" "$port" "$work/static" &
server=$!
trap 'kill $server 2>/dev/null; rm -rf "$work"' EXIT
mkdir -p "$work/static"
for _ in $(seq 50); do
  "$py" -c "import urllib.request; urllib.request.urlopen('http://127.0.0.1:$port/file/1')" 2>/dev/null && break
  sleep 0.1
done
"$bin" "http://127.0.0.1:$port" "$work"
