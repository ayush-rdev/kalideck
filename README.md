# Kali Deck (`KD-20`)

<p>
  <a href="https://github.com/ayush-rdev/kalideck/actions/workflows/ci.yml"><img src="https://github.com/ayush-rdev/kalideck/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="https://github.com/ayush-rdev/kalideck/releases"><img src="https://img.shields.io/github/v/release/ayush-rdev/kalideck?display_name=tag&amp;color=2e6d36" alt="Release" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-434039" alt="MIT License" /></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-191815" alt="C++20" />
  <img src="https://img.shields.io/badge/platforms-Linux%20%7C%20Termux%20%7C%20macOS%20%7C%20Windows-434039" alt="Platforms" />
</p>

**Turn any Linux, Termux, macOS, or Windows server into a fast, self-contained browser GUI for authorized security labs.**

Built in **C++20** with zero mandatory external libraries and zero Node.js runtime — the entire React 19 + xterm.js interface (including **Space Grotesk** and **iA Writer Mono S** fonts) is gzip-embedded into a single `~1.5 MB` binary (`20` assets).

> **Authorized testing only.** Use Kali Deck exclusively on infrastructure you own or have explicit permission to assess.

<p align="center">
  <img src="docs/media/demo.gif" alt="Kali Deck live walkthrough: Carbon/Paper themes, 180-tool catalog, Readable nmap table, Privacy leak audit, Local LLMs, and Terminals" width="100%" />
</p>
<p align="center">
  <sub>Full-resolution walkthrough video: <a href="docs/media/demo.mp4"><code>docs/media/demo.mp4</code></a> (1280x720 H.264, 17s, all public IPs/hostnames masked with RFC 5737 / RFC 3849 documentation values).</sub>
</p>

---

## Why Kali Deck

SSH terminals are great until you are bouncing across a phone, a tablet, and a laptop while running long scans, switching between 180 tools, tailing container logs, and checking Tor/VPN leak posture. Kali Deck turns **any server** — a home lab box, a cloud VPS, a Raspberry Pi, or an old Ubuntu machine — into a unified, responsive control deck in your browser:

- **Single binary, instant startup** — C++20 HTTP/1.1 + RFC 6455 WebSocket server with embedded UI; no Node.js or Python daemon required at runtime.
- **Native PTY + optional Docker mode** — automatically drives the `kali-lab` container over the Docker socket when running, or falls back cleanly to local `forkpty` (POSIX/Termux/macOS) or ConPTY (Windows).
- **180 instruments, 100% documented** — every tool in `kali-lab/catalog.json` includes a hand-written manual, flags, runnable recipes, Saved Targets auto-fill, Pinned favorites, 8 chained Pipelines, Run History, Loot archival (`~/kalideck-loot/`), and live parallel smoke-tests.
- **Readable | Raw intelligent output** — converts raw ANSI output into structured port tables, severity counts, HTTP hit lists, WHOIS fields, IP/CVE extraction, exit-code explanations, and concrete next-step commands (`nmap -Pn -sV -p ...`).
- **Carbon & Paper archival sheets** — high-contrast dark (`Carbon`) and matte light (`Paper`) themes with self-hosted **Space Grotesk** + **iA Writer Mono S** (IBM Plex Mono) typography.
- **Built for desktop, tablet, and phone** — ruled desktop rail (`>=1024px`), compact tablet icon rail (`768–1023px`), and thumb-friendly phone dock (`<768px`) with a touch keycap bar inside terminals.
- **Local LLM workbench (`llms/`)** — auto-detects Ollama, `llama-server`, and Open WebUI, exposes structured AI-agent docs (`llms.txt`, `AGENTS.md`, `api-reference.md`, `tools-schema.md`), and provides a loopback-only assistant panel.

---

## One-command setup

### Linux (Ubuntu / Debian / Kali / Arch / Omarchy / Fedora), Termux, or macOS

```bash
git clone https://github.com/ayush-rdev/kalideck.git && cd kalideck && bash setup.sh
```

### Windows (PowerShell)

```powershell
git clone https://github.com/ayush-rdev/kalideck.git; cd kalideck; pwsh -ExecutionPolicy Bypass -File .\setup.ps1
```

`setup.sh` detects your OS and package manager, installs missing build dependencies (`cmake`, compiler, `make`, `python3`, and `node`/`npm` if `dist/` is not prebuilt), compiles the embedded C++20 binary, installs `kalideck` into `~/.local/bin` (or `$PREFIX/bin` / `/usr/local/bin`), runs the 38-check `self-test` suite, prints `kalideck doctor`, and registers a `systemd --user` service when available.

| Flag | Purpose |
|---|---|
| `bash setup.sh` | Auto-detect OS, build binary, install CLI, start user service (if systemd user session exists) |
| `bash setup.sh --native` | Native local PTY mode (skip Docker completely) |
| `bash setup.sh --docker` | Also build and start the `kali-lab` Docker Compose stack |
| `bash setup.sh --system` | Install as a system-wide systemd service + Tailscale Serve (requires `sudo`) |
| `bash setup.sh --no-start` | Build, install, and run checks without starting a background service |

---

## Use any remote server as your browser GUI

Kali Deck binds **`127.0.0.1:8080`** by default so unencrypted HTTP is never exposed to the public Internet or LAN. Access a remote server securely using either pattern:

### Option A: SSH Tunnel (works on any server with SSH)

```bash
ssh -N -L 8080:127.0.0.1:8080 user@your-server
```

Then open **`http://127.0.0.1:8080/`** in your local browser. Retrieve the generated passphrase on the server with:

```bash
kalideck password show
```

### Option B: Tailscale Serve (HTTPS from phone, tablet, or laptop)

On the server (`sudo kali-deck/deploy.sh` automates this):

```bash
sudo tailscale serve --bg http://127.0.0.1:8080
```

You get automatic HTTPS with zero open router ports — ideal for opening Kali Deck as a mobile/tablet web app on the road.

---

## Screenshots

### Overview (`§ 01`) — Carbon & Paper themes

| Carbon (dark) | Paper (light) |
|---|---|
| ![Overview Carbon](docs/dashboard-carbon.png) | ![Overview Paper](docs/dashboard-paper.png) |

### Instruments (`§ 03`) & Readable Output Interpreter

| 180-Tool Catalog with Smoke Verification | Live `nmap` Scan in Readable Mode |
|---|---|
| ![Instruments catalog](docs/tools.png) | ![ToolRunner Readable output](docs/runner-readable.png) |

### Privacy (`§ 07`) — Egress Schematic & Leak Audit

| 4-Hop Egress Schematic + Tor Control | Live Leak & Exposure Audit + Safe Commands |
|---|---|
| ![Privacy schematic](docs/privacy.png) | ![Privacy leak audit](docs/privacy-leaks.png) |

### Terminals (`§ 02`), Models (`§ 08`), & Mobile (`390px`)

| Interactive PTY Launcher | Local LLM Workbench (`llms/`) | Phone Dock (`390x844`) |
|---|---|---|
| ![Terminals](docs/terminals.png) | ![Models](docs/models.png) | ![Mobile Tools](docs/mobile.png) |

---

## Internet-target privacy & leak reality

When assessing **Internet hosts**, a proxy toggle alone never equals complete anonymity. Kali Deck's `§ 07 Privacy` panel tests and surfaces real exposure honestly:

| Vector | Behavior in Kali Deck | Limitation / Best Practice |
|---|---|---|
| **Tor SOCKS5h (`127.0.0.1:9050`)** | Real RFC 1928 handshake + remote-DNS exit check (`check.torproject.org/api/ip`) | Only covers traffic explicitly sent via `socks5h://` |
| **Quick Run `torRoute` toggle** | **Fails closed (`HTTP 400`)** if `proxychains4` is missing or if raw-socket flags are used (`nmap -sS/-sU/-O/-sn/-sF/-sX`, `masscan`, `ping`, `traceroute`, `hping3`) | Always use TCP connect (`nmap -sT -Pn`) over SOCKS5 |
| **Static Go binaries (`subfinder`, `httpx`, `nuclei`, `ffuf`)** | Flagged in **Leak & exposure audit** | Often ignore `LD_PRELOAD` — pass `-proxy socks5://127.0.0.1:9050` natively |
| **Global IPv6** | Async probe flags live IPv6 without VPN (`high` severity) | Dual-stack apps can leak your real ISP IPv6 prefix unless tunnel/firewall drops non-VPN IPv6 |
| **DNS outside Tor** | Checks `/etc/resolv.conf` and `proxychains` `proxy_dns` setting | Use `socks5h://` everywhere or a transparent Tor/VPN firewall gateway |
| **LAN targets** | — | Same-subnet traffic goes straight over Layer-2 with your real MAC/local IP |
| **Interactive terminals (`§ 02`)** | Never auto-proxied | Use explicit `proxychains4`, `-proxy`, or a host-level kill-switched VPN/Whonix/Tails VM |

For strongest isolation on authorized Internet assessments, run Kali Deck inside a dedicated VM or host whose **hypervisor/firewall drops all non-tunnel IPv4, IPv6, UDP, and DNS egress** (e.g., WireGuard kill-switch, Whonix, or Tails).

---

## Smart cross-distro installers

- **Arch / Omarchy (`pacman` + AUR):** Checks `pacman -Si <pkg>` first; if absent from official repos (e.g. `amass`) and `yay` or `paru` is present, clicking **Install** opens **§ 02 Terminal** directly with `yay -S --needed <pkg>` so prompts work interactively instead of failing with `sudo -n`.
- **Debian / Ubuntu / Kali (`apt-get`) & Fedora (`dnf`):** Opens **§ 02 Terminal** when `sudo` requires a password.
- **Termux (`pkg`) & macOS (`brew`):** Maps distro-specific package names from `kali-lab/catalog.json`.
- **Go tools (`26` tools):** Installs directly into `~/.local/bin` via `GOBIN="$HOME/.local/bin"`; if `go` is absent, prints the exact distro install command (`sudo pacman -S go`, `sudo apt install golang-go`, etc.).
- **Python tools (`34` `pipx` tools):** Uses `pipx` when installed, or automatically falls back to isolated per-tool venvs under `~/.local/share/kalideck/venvs/<id>` symlinked into `~/.local/bin/` — zero `sudo`, zero PEP 668 conflicts.
- **Git tools (`10` tools):** Clones safely via validated `https://` URLs into `~/.local/share/kalideck/tools/<id>`.

---

## CLI reference

```bash
kalideck serve [--host 127.0.0.1] [--port 8080] [--mode auto|docker|native] [--env <path>]
kalideck setup [--docker|--native|--system]
kalideck doctor [--json]
kalideck tools status | list | verify [--run] | search <query> | install <id...>
kalideck privacy status | tor-start | tor-stop | ip
kalideck password show | reset [pw] | hash [pw]
kalideck self-test
kalideck version
```

---

## Security model

- **Zero mandatory C/C++ dependencies:** self-contained FIPS 180-4 SHA-256, HMAC-SHA256, PBKDF2-HMAC-SHA256, OS CSPRNG (`getrandom` / `arc4random_buf` / `BCryptGenRandom`), and bounded-depth JSON parser.
- **Hardened auth & transport:** 256-bit random session tokens stored SHA-256-hashed in memory, `HttpOnly; SameSite=Strict` cookies, IP lockout after 5 failures, `Origin` + `X-CSRF-Token` checks on state-changing APIs, cookie-only WebSocket auth (never `?tk=`) with strict CSWSH checks.
- **Hardened process execution:** `FD_CLOEXEC` on listening, accepted, loopback client, and pipe descriptors; closes inherited FDs `>= 3` before `execvp` in both job runners and `forkpty` children; aborts active jobs cleanly on server shutdown (`JobManager::abort_all()`).
- **Strict input containment:** allowlists for container IDs, compose projects, WireGuard interfaces, tool IDs, package specs, `https://` git URLs, `llms/` docs, and loot filenames; static fallback enforces trailing-separator containment; CRLF stripping on response headers; strict CSP (`script-src 'self'`), `X-Frame-Options: DENY`, `nosniff`, `COOP`, and `CORP`.
- **Secret file hygiene:** `.env`, `.deck-state.json`, and per-user `torrc` are written atomically with mode `0600`; run `kalideck password hash` to migrate plaintext passphrases to PBKDF2-HMAC-SHA256.

---

## Repository layout

```text
CMakeLists.txt       Cross-platform C++20 build (Linux, Termux, macOS, Windows)
setup.sh / setup.ps1 One-command intelligent installers
src/                 C++20 backend, crypto, HTTP/WS server, PTY, Docker, tools, privacy, LLMs, CLI
scripts/             Asset gzip-embedding generator (embed_assets.py)
kali-deck/web/       React 19 + xterm.js + Tailwind v4 UI source + embedded fonts
kali-lab/            Optional Docker Compose Kali Linux toolbox + 180-tool catalog.json
llms/                Agent docs, API/tools schemas, local GGUF models dir, prompt templates
docs/                README screenshots and walkthrough media (docs/media/demo.{mp4,gif})
```

## Contributing & Security

- Contributions welcome — see [CONTRIBUTING.md](CONTRIBUTING.md) and [llms/AGENTS.md](llms/AGENTS.md).
- Report security issues privately — see [SECURITY.md](SECURITY.md).

## License

[MIT](LICENSE)
