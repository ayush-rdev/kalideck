# Kali Deck API Reference

All `/api/*` routes except `/api/health`, `/api/login`, and `/api/logout` require the `HttpOnly` `dk` session cookie. All mutating (`POST`, `DELETE`) routes except `/api/login` and `/api/logout` require `X-CSRF-Token` matching the token returned by `/api/login` or `/api/me`.

## Auth & Health

- `GET /api/health` -> `{ ok, ts, mode, version }`
- `POST /api/login` `{ password }` -> sets `dk` cookie, returns `{ ok, csrf, mode }` (429 on lockout)
- `POST /api/logout` -> clears `dk` cookie
- `GET /api/me` -> `{ ok, since, csrf, mode, os, termux, wsl, dockerAvailable }`

## System & Services

- `GET /api/system` -> `{ ts, host, cpu, mem, disks, net, docker, services, servicesInfo }`
- `GET /api/services` -> map of service health checks

## Tools & Jobs

- `GET /api/tools[?refresh=1]` -> `{ categories, tools, mode, statusAt, statusError }`
- `GET /api/tools/status[?refresh=1]` -> `{ map, ts }`
- `GET /api/tools/:id/info[?refresh=1]` -> `{ tool, installed, version, mode }`
- `POST /api/tools/install` `{ ids: string[] }` -> `{ jobId }`
- `POST /api/run` `{ cmd, tor?, timeoutMs? }` -> `{ jobId }`
- `GET /api/jobs/:id` -> `{ id, kind, title, status, exitCode, createdAt, truncated, lines }`
- `POST /api/jobs/:id/abort` -> `{ ok: true }`

## Terminals

- `GET /api/terminals` -> `{ terminals, mode }`
- `DELETE /api/terminals/:id` -> `{ ok: true }`

## Docker

- `GET /api/docker/containers` -> `{ available, containers }`
- `POST /api/docker/containers/:id/:action` (`start|stop|restart|pause|unpause|kill|remove`) -> `{ ok: true }`
- `GET /api/docker/containers/:id/logs[?tail=200&follow=1]` -> `{ jobId }`
- `GET /api/docker/images` -> `{ images }`
- `GET /api/docker/stacks` -> `{ stacks }`
- `POST /api/docker/stacks/:project/:action` (`up|down|pull|restart`, `{ removeVolumes?: false }`) -> `{ jobId }`

## Privacy

- `GET /api/privacy[?refresh=1&tor=1]` -> non-blocking snapshot: `{ torRoute, tor, tools, vpn, wireguard, ip: { direct, directChecking, tor, torChecking }, dns, ts }`
- `POST /api/privacy/action` `{ action, ... }` (`route_on|route_off|tor_start|tor_stop|ip_check|tor_ip_check|vpn_connect|vpn_disconnect|wg_up|wg_down`)

## LLMs

- `GET /api/llms` -> `{ llmsDir, llmsDirExists, ollama, llamaCpp, openWebUi, localModels, docs, prompts }`
- `GET /api/llms/doc/:name` (allowlisted: `llms.txt`, `AGENTS.md`, `api-reference.md`, `tools-schema.md`)
- `POST /api/llms/chat` `{ provider: "ollama"|"llama", model, prompt, system }` -> loopback-only inference proxy

## WebSockets (Cookie-only auth + strict Origin match)

- `WS /ws/term?preset=shell|root|tui|msf|cmd&cmd=...&cols=100&rows=30` or `?term=<id>`
  - Server -> client: JSON `{ t: "ready", term, label, backend }`, binary PTY output, JSON `{ t: "exit" | "error" }`
  - Client -> server: binary UTF-8 input OR JSON `{ t: "resize", cols, rows }`, `{ t: "in", d }`, `{ t: "kill" }`
- `WS /ws/job?job=<id>`
  - Server -> client: JSON `{ t: "open" | "line" | "status" | "error" }`
  - Client -> server: JSON `{ t: "abort" }`
