# Contributing to Kali Deck

Thank you for helping improve Kali Deck.

## Local Setup

```bash
git clone https://github.com/ayush-rdev/kalideck.git
cd kalideck
bash setup.sh --no-start
```

Run the UI dev server separately if iterating on `kali-deck/web/`:

```bash
cd kali-deck && npm run dev:web
```

Rebuild and verify before opening a PR:

```bash
bash setup.sh --no-start
kalideck self-test
kalideck tools verify --run
```

## Good Areas to Contribute

- **Output parsers** (`kali-deck/web/src/lib/outputParser.js`): add structured table/field extraction for additional tools (e.g., `dig`, `sqlmap`, `nikto`, `enum4linux-ng`).
- **Tool catalog & guides** (`kali-lab/catalog.json`, `kali-deck/web/src/lib/guides_extra_*.js`): keep every `id`, `spec`, and `pkg` mapping safe and verified across distros (`apt`, `pacman`, `dnf`, `termux`, `brew`).
- **Cross-platform reports**: test reports and fixes on Windows ConPTY (`setup.ps1`), Termux/Android, macOS, and Linux ARM64.
- **Privacy checks** (`src/privacy.cpp`): additional leak checks or kill-switch documentation.

## Security Invariants for PRs

See [llms/AGENTS.md](llms/AGENTS.md) for the short architecture & security checklist. In short:
- Keep cookie-only WebSocket auth, strict `Origin` + `X-CSRF-Token` checks, and `script-src 'self'` CSP (no inline `<script>`).
- Validate all IDs, package specs, `https://` git URLs, doc names, and loot filenames via strict allowlists.
- Preserve `FD_CLOEXEC` and child FD closing before `execvp`.
- Do not add Node.js runtime dependencies or emojis/unnecessary gradients in the UI.
