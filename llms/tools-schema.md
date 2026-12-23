# Tool Catalog Schema (`kali-lab/catalog.json`)

Each entry in `tools[]` follows:

```json
{
  "id": "nuclei",
  "name": "nuclei",
  "cat": "web",
  "bin": "nuclei",
  "desc": "Template-driven vulnerability scanner",
  "kind": "go",
  "spec": "github.com/projectdiscovery/nuclei/v3/cmd/nuclei@latest",
  "detect_paths": ["/optional/path/check"],
  "alt": { "kind": "apt", "spec": "nuclei" },
  "post": "optional post-install hook inside kali-lab"
}
```

## Constraints

- `id`: matches `^[A-Za-z0-9._-]{1,64}$`
- `cat`: matches one of `categories[].id` (`web`, `net`, `ad`, `exploit`, `osint`, `cloud`, `blue`, `wordlists`, `wireless`)
- `kind`: one of `apt`, `go`, `pipx`, `pip`, `cargo`, `gem`, `git`, `script`
- `spec` for package-manager kinds must match `^[A-Za-z0-9._/:@+=-]{1,200}$` (no shell metacharacters)
