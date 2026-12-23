#!/usr/bin/env bash
# deploy-user.sh - run the C++20 kalideck binary as a systemd user service.
set -euo pipefail

DECK_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$DECK_DIR/.." && pwd)"
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
UNIT_FILE="${UNIT_DIR}/kali-deck.service"
TEMPLATE="${DECK_DIR}/systemd/kali-deck.user.service.in"
DECK_PORT="${DECK_PORT:-8080}"

BIN="$(command -v kalideck || true)"
[[ -n "$BIN" ]] || BIN="$ROOT_DIR/build/kalideck"
[[ -x "$BIN" ]] || { echo "kalideck binary not found — run: bash setup.sh" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "missing unit template: $TEMPLATE" >&2; exit 1; }

say() { printf '\n\033[1m==>\033[0m %s\n' "$*"; }

say "installing user unit ${UNIT_FILE}"
mkdir -p "$UNIT_DIR"
sed \
  -e "s|__ROOT__|${ROOT_DIR}|g" \
  -e "s|__DIR__|${DECK_DIR}|g" \
  -e "s|__BIN__|${BIN}|g" \
  -e "s|__PORT__|${DECK_PORT}|g" \
  "$TEMPLATE" >"$UNIT_FILE"

systemctl --user daemon-reload
systemctl --user enable kali-deck.service
systemctl --user restart kali-deck.service
sleep 1

say "health check on 127.0.0.1:${DECK_PORT}"
ok=no
for _ in $(seq 1 10); do
  if curl -fsS -m 3 "http://127.0.0.1:${DECK_PORT}/api/health" >/dev/null 2>&1; then
    echo "    backend is healthy"
    ok=yes
    break
  fi
  sleep 1
done
[[ "$ok" == yes ]] || echo "    [warn] not healthy — see: journalctl --user -u kali-deck -n 50" >&2

say "done"
echo "    url:      http://127.0.0.1:${DECK_PORT}/"
echo "    password: kalideck password show"
echo "    doctor:   kalideck doctor"
