# AGENTS.md — Kali Deck

Instructions for AI coding agents working in this repository.

## Architecture

- Backend & CLI: C++20 in `src/`, built by `CMakeLists.txt` into `build/kalideck`.
- Frontend: React 19 + Vite + Tailwind v4 + xterm.js in `kali-deck/web/`, compiled to `kali-deck/dist/`, and gzip-embedded into `embedded_assets.hpp` by `scripts/embed_assets.py`.
- Zero mandatory external C/C++ libraries (self-contained SHA-256, HMAC-SHA256, PBKDF2, RFC 6455 SHA-1, bounded-depth JSON parser, HTTP/WS sockets, Unix-socket Docker client, POSIX `forkpty` / Windows ConPTY).
- Dual runtime mode:
  - `docker`: drives `kali-lab` over `/var/run/docker.sock`
  - `native`: spawns local PTYs and scans `PATH` directly (Linux, Termux/Android, macOS, Windows)

## Commands

```bash
# Full one-command build & setup (Linux / Termux / macOS)
bash setup.sh

# Build C++ binary manually
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j

# Run built-in security & protocol tests
./build/kalideck self-test

# Inspect host health, Docker, tools, Tor, VPN, and local LLMs
./build/kalideck doctor
```

## Security Invariants (Never Break)

1. **Auth & CSRF**: Sessions are 256-bit CSPRNG tokens stored SHA-256-hashed in memory. Cookies are `HttpOnly; SameSite=Strict`. Every mutating `/api/*` request checks `Origin` and `X-CSRF-Token`.
2. **WebSocket Auth**: Never accept session tokens in URL query strings (`?tk=`). Authenticate exclusively via the `dk` cookie and reject mismatched `Origin` headers.
3. **No Path Injection**: Validate container IDs (`Config::is_valid_container_id`), compose project names (`Config::is_valid_project_name`), WireGuard interfaces (`Config::is_valid_wg_name`), and tool IDs (`ToolCatalog::is_valid_tool_id`) before building API paths or argv.
4. **No Shell Injection**: Never pass user-controlled strings to `sh -c` in C++. Always invoke `plat::run_process` with explicit `argv`. Keep static-file prefix checks ending with a path separator.
5. **Loopback Only by Default**: Default bind is `127.0.0.1:8080`. Local LLM proxy strictly refuses non-loopback hosts.
6. **Non-Destructive Compose**: `docker compose down` must not pass `-v` unless explicitly requested.
7. **Secrets**: `.env` and `.deck-state.json` are written atomically with mode `0600`.
8. **Non-Blocking Privacy**: `/api/privacy` must never block on external network calls; refresh direct/Tor IPs asynchronously.
