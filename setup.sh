#!/usr/bin/env bash
# setup.sh - one-command intelligent bootstrap for Kali Deck (C++20 single binary).
#
#   bash setup.sh              # auto-detect OS/tools, build UI + C++20 binary, install CLI
#   bash setup.sh --docker     # also build & start the kali-lab Docker stack
#   bash setup.sh --system     # install systemd system service + Tailscale Serve (requires sudo)
#   bash setup.sh --native     # native local PTY mode (skip Docker completely)
#   bash setup.sh --deck-only  # alias for --native
#
# Works on: Debian/Ubuntu/Kali, Arch/Omarchy, Fedora, Termux (Android), macOS.
# Every step is idempotent and safe to re-run.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DECK_DIR="$HERE/kali-deck"
LAB_DIR="$HERE/kali-lab"
BUILD_DIR="$HERE/build"

MODE="auto"
WITH_DOCKER=0
SYSTEM_MODE=0
NO_START=0

for arg in "$@"; do
  case "$arg" in
    --docker)      WITH_DOCKER=1; MODE="docker" ;;
    --native|--deck-only) WITH_DOCKER=0; MODE="native" ;;
    --system)      SYSTEM_MODE=1; WITH_DOCKER=1 ;;
    --no-start)    NO_START=1 ;;
    -h|--help)
      sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
      exit 0 ;;
    *) echo "unknown arg: $arg (try --help)" >&2; exit 2 ;;
  esac
done

say()  { printf '\n\033[1m==>\033[0m %s\n' "$*"; }
info() { printf '    %s\n' "$*"; }
warn() { printf '    [warn] %s\n' "$*" >&2; }
die()  { printf '\n[error] %s\n' "$*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

# ------------------------------------------------------------- 1. detect OS ---
IS_TERMUX=0
if [[ "${PREFIX:-}" == *"com.termux"* ]] || [[ -x /data/data/com.termux/files/usr/bin/pkg ]]; then
  IS_TERMUX=1
fi

OS="linux"
[[ "$(uname -s)" == "Darwin" ]] && OS="macos"
[[ $IS_TERMUX -eq 1 ]] && OS="termux"

SUDO=""
if [[ $IS_TERMUX -eq 0 ]] && [[ $EUID -ne 0 ]] && have sudo; then
  SUDO="sudo"
fi

say "detected environment: ${OS}/$(uname -m)"

pkg_install() {
  if [[ $IS_TERMUX -eq 1 ]]; then
    pkg update -y >/dev/null 2>&1 || true
    pkg install -y "$@"
  elif have apt-get; then
    $SUDO env DEBIAN_FRONTEND=noninteractive apt-get update -y
    $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "$@"
  elif have pacman; then
    $SUDO pacman -S --noconfirm --needed "$@"
  elif have dnf; then
    $SUDO dnf install -y "$@"
  elif have brew; then
    brew install "$@"
  else
    warn "no supported package manager found; please install: $*"
    return 1
  fi
}

# -------------------------------------------------------- 2. build deps check -
say "checking build dependencies"
missing_build=()
have cmake || missing_build+=(cmake)
if ! have g++ && ! have clang++; then
  if [[ $IS_TERMUX -eq 1 ]]; then
    missing_build+=(clang)
  elif have pacman; then
    missing_build+=(gcc)
  else
    missing_build+=(g++)
  fi
fi
have make || missing_build+=(make)
have python3 || missing_build+=(python3)

if [[ ${#missing_build[@]} -gt 0 ]]; then
  say "installing missing build tools: ${missing_build[*]}"
  pkg_install "${missing_build[@]}" || die "install ${missing_build[*]} and re-run setup.sh"
fi

# -------------------------------------------------------- 3. optional Node UI -
DIST_OK=0
if [[ -f "$DECK_DIR/dist/index.html" ]]; then
  DIST_OK=1
fi

if have node && have npm; then
  say "building web UI assets (embedded into C++20 binary)"
  (
    cd "$DECK_DIR"
    if [[ ! -d node_modules ]]; then
      npm install --no-audit --no-fund
    fi
    npm run build
  )
  DIST_OK=1
elif [[ $DIST_OK -eq 0 ]]; then
  say "installing node.js to build embedded UI assets (not required at runtime)"
  if [[ $IS_TERMUX -eq 1 ]]; then
    pkg_install nodejs-lts || true
  elif have pacman; then
    pkg_install nodejs npm || true
  elif have apt-get; then
    pkg_install nodejs npm || true
  elif have dnf; then
    pkg_install nodejs npm || true
  elif have brew; then
    brew install node || true
  fi
  if have node && have npm; then
    (cd "$DECK_DIR" && npm install --no-audit --no-fund && npm run build)
    DIST_OK=1
  else
    warn "node/npm unavailable — binary will compile without embedded UI (build dist/ later)"
  fi
else
  info "using existing built UI in kali-deck/dist/ (node not needed)"
fi

# -------------------------------------------------------- 4. compile C++20 ----
say "compiling kalideck (C++20 single binary)"
cmake -B "$BUILD_DIR" -S "$HERE" -DCMAKE_BUILD_TYPE=Release -DKALIDECK_EMBED_ASSETS=ON
cmake --build "$BUILD_DIR" --parallel "$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"

BIN="$BUILD_DIR/kalideck"
[[ -x "$BIN" ]] || die "build succeeded but $BIN is missing"

# Install single-command CLI into user PATH (or system PATH when root).
if [[ $IS_TERMUX -eq 1 ]]; then
  INSTALL_DIR="${PREFIX}/bin"
elif [[ $EUID -eq 0 ]]; then
  INSTALL_DIR="/usr/local/bin"
else
  INSTALL_DIR="$HOME/.local/bin"
fi
mkdir -p "$INSTALL_DIR"
install -m 0755 "$BIN" "$INSTALL_DIR/kalideck"
info "installed binary -> $INSTALL_DIR/kalideck"

# ---------------------------------------------------- 5. built-in self-test ---
say "running built-in security & protocol self-test"
"$INSTALL_DIR/kalideck" self-test

# -------------------------------------------------------- 6. optional Docker --
docker_cmd() {
  if docker info >/dev/null 2>&1; then
    docker "$@"
  elif [[ -n "$SUDO" ]] && $SUDO docker info >/dev/null 2>&1; then
    $SUDO docker "$@"
  else
    return 1
  fi
}

if [[ $WITH_DOCKER -eq 1 ]] && [[ $IS_TERMUX -eq 0 ]]; then
  if ! have docker; then
    say "installing docker engine"
    if have apt-get; then
      pkg_install ca-certificates curl gnupg
      OS_ID="$(. /etc/os-release && echo "$ID")"
      CODENAME="$(. /etc/os-release && echo "${VERSION_CODENAME:-bookworm}")"
      $SUDO install -m 0755 -d /etc/apt/keyrings
      curl -fsSL "https://download.docker.com/linux/${OS_ID}/gpg" | $SUDO gpg --dearmor -o /etc/apt/keyrings/docker.gpg
      echo "deb [arch=$(dpkg --print-architecture) signed-by=/etc/apt/keyrings/docker.gpg] https://download.docker.com/linux/${OS_ID} ${CODENAME} stable" \
        | $SUDO tee /etc/apt/sources.list.d/docker.list >/dev/null
      pkg_install docker-ce docker-ce-cli containerd.io docker-buildx-plugin docker-compose-plugin
    else
      warn "install docker manually for container mode; continuing in native mode"
      WITH_DOCKER=0
    fi
  fi
  if [[ $WITH_DOCKER -eq 1 ]] && docker_cmd info >/dev/null 2>&1; then
    say "building kali-toolbox image"
    BASE="kalilinux/kali-rolling"
    if docker_cmd image inspect kali-saved >/dev/null 2>&1; then
      BASE="kali-saved"
      info "using local kali-saved as base image"
    else
      info "using official kalilinux/kali-rolling base image"
    fi
    docker_cmd build --build-arg "KALI_BASE=$BASE" -t kali-toolbox:latest "$LAB_DIR"
    say "starting kali-lab compose stack"
    (cd "$LAB_DIR" && docker_cmd compose up -d)
  else
    warn "docker daemon not usable yet — continuing with native PTY mode"
  fi
fi

# ---------------------------------------------------- 7. doctor + start info --
say "running kalideck doctor"
"$INSTALL_DIR/kalideck" doctor || true

if [[ $SYSTEM_MODE -eq 1 ]] && [[ $EUID -eq 0 ]] && [[ -x "$DECK_DIR/deploy.sh" ]]; then
  exec "$DECK_DIR/deploy.sh"
fi

if [[ $NO_START -eq 1 ]]; then
  say "setup complete (not started due to --no-start)"
  info "run:  kalideck serve"
  exit 0
fi

# If systemd user session is available and we aren't on Termux/macOS, install user service.
if [[ $IS_TERMUX -eq 0 ]] && [[ "$OS" == "linux" ]] && have systemctl && systemctl --user status >/dev/null 2>&1; then
  if [[ -x "$DECK_DIR/deploy-user.sh" ]]; then
    say "installing systemd user service"
    exec "$DECK_DIR/deploy-user.sh"
  fi
fi

say "setup complete"
info "start:    kalideck serve --mode ${MODE}"
info "url:      http://127.0.0.1:8080/"
info "password: kalideck password show"
info "doctor:   kalideck doctor"
if [[ ":$PATH:" != *":$INSTALL_DIR:"* ]]; then
  info "note:     add $INSTALL_DIR to your PATH (e.g. export PATH=\"$INSTALL_DIR:\$PATH\")"
fi
