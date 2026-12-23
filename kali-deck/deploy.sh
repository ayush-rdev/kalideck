#!/usr/bin/env bash
# deploy.sh - install C++20 kalideck as a hardened systemd service + Tailscale HTTPS.
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
  echo "run with sudo: sudo $0" >&2
  exit 1
fi

DECK_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$DECK_DIR/.." && pwd)"
SERVICE_NAME=kali-deck
DECK_PORT="${DECK_PORT:-8080}"
DECK_HOST="${DECK_HOST:-127.0.0.1}"
UNIT_FILE="/etc/systemd/system/${SERVICE_NAME}.service"
TEMPLATE="${DECK_DIR}/systemd/${SERVICE_NAME}.service.in"

TARGET_USER="${DECK_USER:-${SUDO_USER:-}}"
if [[ -z "$TARGET_USER" ]] || ! id "$TARGET_USER" >/dev/null 2>&1; then
  echo "cannot determine target user — pass DECK_USER=<name>" >&2
  exit 1
fi
TARGET_GROUP="$(id -gn "$TARGET_USER")"

BIN="$(command -v kalideck || true)"
[[ -n "$BIN" ]] || BIN="$ROOT_DIR/build/kalideck"
[[ -x "$BIN" ]] || { echo "kalideck binary not found — run: bash setup.sh" >&2; exit 1; }

say() { printf '\n\033[1m==>\033[0m %s\n' "$*"; }

say "installing ${UNIT_FILE}"
sed \
  -e "s|__USER__|${TARGET_USER}|g" \
  -e "s|__GROUP__|${TARGET_GROUP}|g" \
  -e "s|__ROOT__|${ROOT_DIR}|g" \
  -e "s|__DIR__|${DECK_DIR}|g" \
  -e "s|__BIN__|${BIN}|g" \
  -e "s|__PORT__|${DECK_PORT}|g" \
  -e "s|__HOST__|${DECK_HOST}|g" \
  "$TEMPLATE" >"$UNIT_FILE"
chmod 0644 "$UNIT_FILE"

systemctl daemon-reload
systemctl enable --now "${SERVICE_NAME}.service"

say "checking backend on 127.0.0.1:${DECK_PORT}"
for _ in $(seq 1 10); do
  if curl -fsS -m 3 "http://127.0.0.1:${DECK_PORT}/api/health" >/dev/null 2>&1; then
    echo "    backend is healthy"
    break
  fi
  sleep 1
done

if ! command -v tailscale >/dev/null 2>&1; then
  say "tailscale not installed — skipping tailnet publish"
  exit 0
fi

say "configuring Tailscale Serve"
tailscale set --operator="$TARGET_USER" >/dev/null 2>&1 || true
if ! tailscale status >/dev/null 2>&1; then
  echo "    tailscale is not logged in; run: sudo tailscale up"
  exit 0
fi

timeout 20 tailscale serve --bg --https=443 "http://127.0.0.1:${DECK_PORT}" 2>&1 || true
HOSTNAME_TS="$(tailscale status --json 2>/dev/null | grep -o '"DNSName"[^,]*' | head -1 | sed -E 's/.*"DNSName": *"([^"]+)".*/\1/' | sed 's/\.$//')"
say "done"
echo "    deck URL: https://${HOSTNAME_TS:-<machine>.<tailnet>.ts.net}/"
echo "    password: ${BIN} password show"
