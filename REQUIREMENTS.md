# Requirements

## Runtime (compiled binary)

The compiled `kalideck` binary has **no Node.js, Python, or external crypto library dependency**.

| Requirement | Notes |
|---|---|
| OS | Linux (x86_64/arm64), Termux (Android), macOS, or Windows 10/11 |
| Disk | ~2 MB for the binary (plus optional Docker images and local LLM models) |
| RAM | Minimal (~10–30 MB idle depending on active terminals/jobs) |
| Docker | Optional — enables `kali-lab` container orchestration |
| Tor / proxychains4 | Optional — enables local SOCKS5 daemon and routed tool runs |
| WireGuard / ProtonVPN | Optional — enables VPN panel controls (`sudo kali-deck/setup-sudo.sh`) |
| Ollama / llama.cpp / Open WebUI | Optional — auto-detected on loopback in the LLMs tab |

## Build requirements (handled by `setup.sh` / `setup.ps1`)

- CMake 3.16+
- C++20 compiler (`g++`, `clang++`, or MSVC)
- Python 3 (only for `scripts/embed_assets.py` during build)
- Node.js + npm (only to build `kali-deck/dist/` before embedding; not needed at runtime)

## Verify

```bash
kalideck self-test
kalideck doctor
curl -s http://127.0.0.1:8080/api/health
```
