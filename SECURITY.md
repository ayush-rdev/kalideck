# Security Policy

## Scope & Authorized Use

Kali Deck is designed exclusively for **authorized security labs, personal servers, and defensive testing**. Do not run Kali Deck against targets you do not own or have explicit permission to assess.

## Reporting a Vulnerability

Please **do not** open public GitHub issues for security vulnerabilities.

Instead, use GitHub's **Private Vulnerability Reporting** feature under the repository's **Security** tab (`Report a vulnerability`), or contact the maintainer directly via GitHub. Include:
- Affected version/commit and OS (`linux`, `termux`, `macos`, `windows`)
- Runtime mode (`native` or `docker`)
- Minimal reproduction steps and impact

## Security Architecture & Known Boundaries

- **Default bind:** `127.0.0.1:8080` (plain HTTP). Always place behind **SSH port forwarding** or **Tailscale Serve / HTTPS reverse proxy** for remote access.
- **Session & WS auth:** 256-bit tokens stored SHA-256-hashed in memory, `HttpOnly; SameSite=Strict` cookies, `Origin` + `X-CSRF-Token` checks on state-changing API routes, and cookie-only WebSocket auth (no `?tk=` query tokens).
- **Tor & VPN limits:** `torRoute` fails closed (`HTTP 400`) when `proxychains4` is missing or when raw-socket/ICMP/UDP/SYN flags are supplied. Interactive terminals, static Go binaries without native `-proxy`, UDP, and same-subnet LAN traffic are **not** transparently proxied.
- **Secrets:** `.env`, `.deck-state.json`, and generated `torrc` files are written atomically with mode `0600`. Run `kalideck password hash` to migrate plaintext passphrases to PBKDF2-HMAC-SHA256.
