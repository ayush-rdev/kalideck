// Hand-written guides, key flags, and runnable recipes: ad (9), exploit (16), cloud (7), blue (11), wordlists (3), wireless (10).
const F = (k, label, extra = {}) => ({ k, label, ...extra })
const TARGET = F('target', 'Target', { ph: '10.10.10.5 or example.com', required: true })
const FILE = F('file', 'Input file', { ph: '/work/input', required: true })
const DIR = F('dir', 'Directory', { ph: '/work', def: '.', required: true })
const USER = F('user', 'Username', { ph: 'administrator', required: true })
const PASS = F('pass', 'Password', { ph: 'Password123', secret: true })
const DOMAIN = F('domain', 'Domain', { ph: 'corp.local', required: true })
const IFACE = F('iface', 'Wireless iface', { ph: 'wlan0mon', def: 'wlan0mon', required: true })
const WORDLIST = F('wordlist', 'Wordlist', { ph: '/usr/share/wordlists/rockyou.txt', def: '/usr/share/wordlists/rockyou.txt', required: true })
const R = (name, desc, cmd, fields = [], risk = 'active', interactive = false) => ({ name, desc, cmd, fields, risk, interactive })

export const GUIDES_EXTRA_2 = {
  // -------------------------------------------------------------------- ad ---
  powershell: {
    about: 'Cross-platform PowerShell 7 runtime for AD auditing scripts, Graph/Azure queries, and parsing structured JSON/XML outputs.',
    when: ['Run PowerShell-based AD or cloud inspection scripts on Linux'],
    flags: [['-NoLogo', 'skip startup banner'], ['-Command', 'inline command'], ['-File', 'run .ps1 script']],
    recipes: [
      R('Interactive pwsh shell', 'Open PowerShell 7 session.', 'pwsh -NoLogo', [], 'passive', true),
      R('Check version & modules', 'Verify pwsh runtime and loaded modules.', 'pwsh -NoLogo -Command "$PSVersionTable.PSVersion"', [], 'passive'),
    ],
    docs: 'https://learn.microsoft.com/en-us/powershell/',
  },
  bloodyad: {
    about: 'Lightweight LDAP AD privilege-escalation and object-manipulation tool for auditing ACLs, GenericAll, WriteDACL, and group memberships.',
    when: ['Test writable AD object permissions identified in BloodHound'],
    flags: [['-u / -p', 'credentials'], ['-d', 'domain'], ['--host', 'DC IP/hostname'], ['get writable', 'list writable AD objects']],
    recipes: [
      R('Find writable AD objects', 'Enumerate objects modifiable by the given user.', 'bloodyAD --host {{target}} -d {{domain}} -u {{user}} -p "{{pass}}" get writable', [TARGET, DOMAIN, USER, PASS], 'active'),
    ],
    docs: 'https://github.com/CravateRouge/bloodyAD',
  },
  lsassy: {
    about: 'Extracts credentials from LSASS remotely over SMB using selectable dump methods in authorized AD tests.',
    when: ['Post-compromise credential exposure testing on lab hosts'],
    flags: [['-d', 'domain'], ['-u / -p', 'admin credentials'], ['-m', 'dump method']],
    recipes: [
      R('Check local admin dump', 'Test LSASS access against a lab target.', 'lsassy -d {{domain}} -u {{user}} -p "{{pass}}" {{target}}', [TARGET, DOMAIN, USER, PASS], 'intrusive'),
    ],
    docs: 'https://github.com/Hackndo/lsassy',
  },
  coercer: {
    about: 'Audits Windows servers for RPC authentication coercion flaws (PetitPotam, PrinterBug, DFSCoerce, etc.) across multiple interfaces.',
    when: ['Check domain controllers and file servers for unpatched coercion vectors'],
    flags: [['scan', 'non-destructive check'], ['-t', 'target'], ['-l', 'listener IP'], ['-u / -p', 'credentials']],
    recipes: [
      R('Scan for coercion vectors', 'Non-destructive check against a Windows host.', 'coercer scan -t {{target}} -d {{domain}} -u {{user}} -p "{{pass}}"', [TARGET, DOMAIN, USER, PASS], 'active'),
    ],
    docs: 'https://github.com/p0dalirius/Coercer',
  },
  mitm6: {
    about: 'Tests Windows networks for IPv6 DHCPv6 DNS takeover risk where IPv4 is hardened but IPv6 remains enabled by default.',
    when: ['Demonstrate IPv6 DNS hardening gaps in an authorized AD lab'],
    flags: [['-d', 'target domain'], ['-i', 'network interface']],
    recipes: [
      R('Run against lab domain', 'Start DHCPv6 responder scoped strictly to one domain.', 'mitm6 -d {{domain}}', [DOMAIN], 'intrusive', true),
    ],
    docs: 'https://github.com/dirkjanm/mitm6',
  },
  donpapi: {
    about: 'Audits exposed Windows DPAPI secrets (browser stores, Credential Manager, WiFi profiles) across authorized AD machines.',
    when: ['Assess lateral-movement credential blast radius in an AD lab'],
    flags: [['collect', 'collection mode'], ['-u / -p', 'credentials'], ['-d', 'domain'], ['-t', 'target']],
    recipes: [
      R('Collect DPAPI secrets', 'Check accessible secrets on a target host.', 'donpapi collect -u {{user}} -p "{{pass}}" -d {{domain}} -t {{target}}', [TARGET, DOMAIN, USER, PASS], 'intrusive'),
    ],
    docs: 'https://github.com/login-securite/DonPAPI',
  },
  pywhisker: {
    about: 'Python implementation of Whisker for auditing Shadow Credentials (msDS-KeyCredentialLink) write privileges in Active Directory.',
    when: ['Verify AD CS / KeyCredentialLink abuse paths from BloodHound'],
    flags: [['-d', 'domain'], ['-u / -p', 'credentials'], ['--target', 'target account'], ['--action', 'list / add / remove']],
    recipes: [
      R('List KeyCredentials', 'Inspect existing Shadow Credentials on an account.', 'pywhisker -d {{domain}} -u {{user}} -p "{{pass}}" --target {{acct}} --action list --dc-ip {{target}}', [TARGET, DOMAIN, USER, PASS, F('acct', 'Target account', { ph: 'svc_app', required: true })], 'active'),
    ],
    docs: 'https://github.com/ShutdownRepo/pywhisker',
  },
  pkinittools: {
    about: 'Kerberos PKINIT helper scripts (gettgtpkinit.py, getnthash.py) for testing certificate-based TGT requests and UnPAC-the-Hash flows.',
    when: ['Follow up on AD CS certificate findings from certipy'],
    flags: [['-cert-pfx', 'PFX certificate path'], ['-dc-ip', 'domain controller IP']],
    recipes: [
      R('Request TGT with PFX', 'Authenticate via PKINIT and save ccache.', 'gettgtpkinit.py -cert-pfx {{file}} -dc-ip {{target}} {{domain}}/{{user}} /work/tgt.ccache', [FILE, TARGET, DOMAIN, USER], 'active'),
    ],
    docs: 'https://github.com/dirkjanm/PKINITtools',
  },
  rusthound: {
    about: 'Fast Rust-based Active Directory data collector generating BloodHound-compatible JSON graphs with low memory overhead.',
    when: ['Quick alternative to bloodhound.py for large AD forests'],
    flags: [['-d', 'domain'], ['-u / -p', 'credentials'], ['-i', 'DC IP'], ['-z', 'zip output']],
    recipes: [
      R('Collect AD graph (zipped)', 'Dump BloodHound data archive into /work.', 'rusthound -d {{domain}} -i {{target}} -u {{user}} -p "{{pass}}" -z -o /work', [DOMAIN, TARGET, USER, PASS], 'active'),
    ],
    docs: 'https://github.com/NH-RED-TEAM/RustHound',
  },

  // --------------------------------------------------------------- exploit ---
  sliver: {
    about: 'Open-source adversary emulation framework (Bishop Fox) with mTLS, WireGuard, HTTP(S), and DNS implants for authorized red-team labs.',
    when: ['Purple-team detection engineering and EDR telemetry testing'],
    flags: [['server', 'start teamserver / console'], ['generate', 'build lab implant']],
    recipes: [
      R('Start Sliver console', 'Launch interactive sliver-server console.', 'sliver-server', [], 'intrusive', true),
    ],
    docs: 'https://sliver.sh/docs',
  },
  pwncat: {
    about: 'Post-exploitation listener that automatically stabilizes reverse shells, adds tab-completion, file upload/download, and enumeration modules.',
    when: ['Upgrade raw netcat shells into reliable interactive sessions'],
    flags: [['-l', 'listen mode'], ['-p', 'port']],
    recipes: [
      R('Start pwncat listener', 'Listen on a TCP port with automatic TTY upgrade.', 'pwncat-cs -lp {{port}}', [F('port', 'Port', { ph: '4444', def: '4444', required: true })], 'active', true),
    ],
    docs: 'https://pwncat.readthedocs.io/',
  },
  pwntools: {
    about: 'CTF and binary-exploitation Python framework shipping checksec, cyclic, ROP helpers, and pwnlib socket/ELF automation.',
    when: ['Check NX/PIE/Canary/RELRO protections or write exploit scripts'],
    flags: [['checksec', 'inspect ELF hardening'], ['cyclic', 'De Bruijn pattern generator']],
    recipes: [
      R('Check ELF protections', 'Inspect RELRO, Stack Canary, NX, and PIE.', 'checksec --file={{file}}', [FILE], 'passive'),
    ],
    docs: 'https://docs.pwntools.com/',
  },
  ropper: {
    about: 'Fast multi-architecture ROP/JOP/SYS gadget finder for ELF, PE, and Mach-O binaries.',
    when: ['Build return-oriented programming chains in binary-exploitation labs'],
    flags: [['--file', 'binary path'], ['--search', 'instruction regex'], ['--ropchain', 'auto-build chain']],
    recipes: [
      R('Search gadgets', 'Search for pop rdi; ret style gadgets.', 'ropper --file {{file}} --search "{{query}}"', [FILE, F('query', 'Gadget query', { ph: 'pop rdi; ret', def: 'pop rdi', required: true })], 'passive'),
    ],
    docs: 'https://github.com/sashs/Ropper',
  },
  radare2: {
    about: 'Portable command-line reverse engineering framework with disassembler, hex editor, debugger, and visual graph mode.',
    when: ['Fast headless disassembly, string search, or function listing'],
    flags: [['-A', 'analyze all on open'], ['-q -c', 'run batch command and exit'], ['-d', 'debug mode']],
    recipes: [
      R('Analyze & list functions', 'Run static analysis and print discovered functions.', 'r2 -q -c "aaa; afl" {{file}}', [FILE], 'passive'),
      R('Interactive r2 shell', 'Open binary interactively for reverse engineering.', 'r2 -A {{file}}', [FILE], 'passive', true),
    ],
    docs: 'https://book.rada.re/',
  },
  ghidra: {
    about: 'NSA software reverse engineering suite featuring a full decompiler across x86, ARM, MIPS, and firmware binaries.',
    when: ['Deep decompilation of unfamiliar binaries or firmware images'],
    flags: [['analyzeHeadless', 'CLI batch analysis']],
    recipes: [
      R('Launch Ghidra GUI', 'Start Ghidra desktop (requires X11/Wayland display).', 'ghidra', [], 'passive', true),
    ],
    docs: 'https://ghidra-sre.org/',
  },
  medusa: {
    about: 'Parallel, modular network login cracker supporting SSH, FTP, HTTP, SMB, RDP, and database services.',
    when: ['Alternative brute-forcer when hydra trips on protocol edge cases'],
    flags: [['-h', 'host'], ['-u / -U', 'user / list'], ['-P', 'password list'], ['-M', 'module']],
    recipes: [
      R('Test SSH credentials', 'Check a single user against a wordlist.', 'medusa -h {{target}} -u {{user}} -P {{wordlist}} -M ssh -t 4', [TARGET, USER, WORDLIST], 'intrusive'),
    ],
    docs: 'https://github.com/jmk-foofus/medusa',
  },
  ncrack: {
    about: 'High-speed authentication auditing tool from the Nmap project supporting SSH, RDP, SMB, HTTP, and PostgreSQL.',
    when: ['Reliable slow-and-steady credential auditing with Nmap syntax'],
    flags: [['-p', 'service:port'], ['-U / -P', 'user/password lists'], ['--user', 'single user']],
    recipes: [
      R('Audit SSH service', 'Test credentials against SSH with conservative timing.', 'ncrack -p 22 --user {{user}} -P {{wordlist}} {{target}}', [TARGET, USER, WORDLIST], 'intrusive'),
    ],
    docs: 'https://nmap.org/ncrack/',
  },
  crunch: {
    about: 'Pattern-based wordlist generator for creating exact-length and character-set dictionaries.',
    when: ['Generate constrained PIN or policy-matching password dictionaries'],
    flags: [['min max', 'password length bounds'], ['-t', 'pattern (@,%,^,)'], ['-o', 'output file']],
    recipes: [
      R('Generate numeric PIN list', 'Create 4-digit numeric wordlist.', 'crunch 4 4 0123456789 -o /work/pins4.txt', [], 'passive'),
    ],
    docs: 'https://sourceforge.net/projects/crunch-wordlist/',
  },
  cewl: {
    about: 'Spiders a target website to compile a bespoke wordlist from real words, product names, and emails found on the site.',
    when: ['Build org-specific password lists for authorized audits'],
    flags: [['-d', 'crawl depth'], ['-m', 'min word length'], ['-w', 'output file'], ['-e', 'extract emails']],
    recipes: [
      R('Build custom wordlist', 'Crawl depth 2, minimum word length 6.', 'cewl -d 2 -m 6 -w /work/custom-words.txt {{target}}', [F('target', 'Target URL', { ph: 'https://example.com', required: true })], 'active'),
    ],
    docs: 'https://digi.ninja/projects/cewl.php',
  },
  patator: {
    about: 'Multi-purpose brute-force tool with modular syntax and strong response filtering across HTTP, SSH, FTP, DNS, and LDAP.',
    when: ['Fine-grained custom form or API fuzzing beyond hydra'],
    flags: [['ssh_login / http_fuzz', 'module name'], ['-x ignore', 'filter failed responses']],
    recipes: [
      R('Show modules & help', 'Display all supported patator attack modules.', 'patator --help', [], 'passive'),
    ],
    docs: 'https://github.com/lanjelot/patator',
  },
  semgrep: {
    about: 'Fast, syntax-aware static analysis scanner for finding security bugs, injection sinks, and bad patterns across 30+ languages.',
    when: ['Audit source code repositories locally with zero compilation'],
    flags: [['--config auto', 'auto-pick language security packs'], ['--severity ERROR', 'high-signal only'], ['--json', 'machine output']],
    recipes: [
      R('Auto security scan', 'Scan directory with official security rulesets.', 'semgrep scan --config auto {{dir}}', [DIR], 'passive'),
      R('Errors only (CI mode)', 'Show only high-severity findings cleanly.', 'semgrep scan --config p/security-audit --severity ERROR {{dir}}', [DIR], 'passive'),
    ],
    docs: 'https://semgrep.dev/docs/',
  },
  jadx: {
    about: 'Decompiles Android APKs and DEX files back into readable Java source code and decoded manifests/resources.',
    when: ['Reverse engineer Android apps and hunt hardcoded API endpoints/keys'],
    flags: [['-d', 'output directory'], ['--deobf', 'rename obfuscated identifiers']],
    recipes: [
      R('Decompile APK to /work/apk-src', 'Extract readable Java sources and AndroidManifest.xml.', 'jadx -d /work/apk-src {{file}}', [FILE], 'passive'),
    ],
    docs: 'https://github.com/skylot/jadx',
  },
  'flare-floss': {
    about: 'Mandiant FLOSS automatically extracts static, stack, tight, and decoded obfuscated strings from malware or packed binaries.',
    when: ['When plain `strings` returns gibberish on a suspicious sample'],
    flags: [['-n', 'minimum string length'], ['--only', 'stack, tight, decoded']],
    recipes: [
      R('Extract all string types', 'Recover stack and obfuscated strings from a binary.', 'floss -n 6 {{file}}', [FILE], 'passive'),
    ],
    docs: 'https://github.com/mandiant/flare-floss',
  },
  strace: {
    about: 'Traces Linux system calls and signals made by a process — essential for debugging crashes, config lookups, and suspicious binaries.',
    when: ['See exact files opened, sockets dialed, or syscalls failing in a binary'],
    flags: [['-f', 'follow child processes'], ['-e trace=', 'filter syscall class (network, file)'], ['-p', 'attach to PID']],
    recipes: [
      R('Trace file & network calls', 'Run a command while logging open/connect syscalls.', 'strace -f -e trace=file,network {{command}}', [F('command', 'Command', { ph: 'curl -s https://example.com', required: true })], 'passive'),
    ],
    docs: 'https://strace.io/',
  },
  ltrace: {
    about: 'Intercepts and records dynamic library calls (strcmp, getenv, strlen, malloc) executed by a Linux binary.',
    when: ['Inspect libc comparisons or environment lookups in ELF binaries'],
    flags: [['-f', 'follow forks'], ['-s', 'max string print length'], ['-e', 'filter library symbols']],
    recipes: [
      R('Trace library calls', 'Inspect dynamic calls with longer string output.', 'ltrace -s 128 {{file}}', [FILE], 'passive'),
    ],
    docs: 'https://www.ltrace.org/',
  },

  // ----------------------------------------------------------------- cloud ---
  scoutsuite: {
    about: 'Multi-cloud security posture auditing tool (AWS, Azure, GCP, Alibaba, Oracle) generating an interactive offline HTML report.',
    when: ['Point-in-time cloud configuration review with read-only IAM keys'],
    flags: [['aws / azure / gcp', 'provider subcommand'], ['--report-dir', 'output path']],
    recipes: [
      R('Audit AWS account', 'Generate HTML cloud posture report in /work.', 'scout aws --report-dir /work/scout-aws', [], 'passive'),
    ],
    docs: 'https://github.com/nccgroup/ScoutSuite',
  },
  'kube-hunter': {
    about: 'Kubernetes cluster security scanner searching for exposed APIs, kubelet misconfigs, and RBAC weaknesses.',
    when: ['Assess Kubernetes node/pod exposure from outside or inside a cluster'],
    flags: [['--remote', 'scan remote cluster IP'], ['--pod', 'run inside cluster'], ['--report', 'json/yaml/plain']],
    recipes: [
      R('Scan remote K8s host', 'Check exposed Kubernetes ports and APIs.', 'kube-hunter --remote {{target}}', [TARGET], 'active'),
    ],
    docs: 'https://github.com/aquasecurity/kube-hunter',
  },
  syft: {
    about: 'Anchore SBOM generator producing CycloneDX or SPDX inventories from Docker images, tarballs, and local directories.',
    when: ['Inventory exact packages and versions inside a container or repo'],
    flags: [['-o', 'output format (table, cyclonedx-json, spdx-json)']],
    recipes: [
      R('Generate image SBOM', 'List all packages in a container image.', 'syft {{image}} -o table', [F('image', 'Image or dir', { ph: 'alpine:latest', required: true })], 'passive'),
      R('Export CycloneDX JSON', 'Save SBOM to /work/sbom.json for grype.', 'syft {{image}} -o cyclonedx-json=/work/sbom.json', [F('image', 'Image or dir', { ph: 'alpine:latest', required: true })], 'passive'),
    ],
    docs: 'https://github.com/anchore/syft',
  },
  grype: {
    about: 'Fast vulnerability scanner for container images, filesystems, and Syft SBOMs.',
    when: ['Check Docker images or project directories for known CVEs'],
    flags: [['--only-fixed', 'show only vulnerabilities with patches'], ['--fail-on', 'exit non-zero on severity']],
    recipes: [
      R('Scan container image', 'Report CVEs with available fixes first.', 'grype {{image}} --only-fixed', [F('image', 'Image or sbom:', { ph: 'alpine:latest', required: true })], 'passive'),
      R('Scan local directory', 'Check dependencies in a source tree.', 'grype dir:{{dir}}', [DIR], 'passive'),
    ],
    docs: 'https://github.com/anchore/grype',
  },
  'kube-bench': {
    about: 'Checks whether Kubernetes control-plane and worker nodes conform to the CIS Kubernetes Benchmark.',
    when: ['Hardening reviews of self-hosted Kubernetes clusters'],
    flags: [['run', 'execute benchmark'], ['--targets', 'master,node,etcd,policies']],
    recipes: [
      R('Run node checks', 'Run CIS checks applicable to this host.', 'kube-bench run', [], 'passive'),
    ],
    docs: 'https://github.com/aquasecurity/kube-bench',
  },
  hadolint: {
    about: 'Dockerfile linter parsing AST + running ShellCheck on RUN instructions to catch root users, unpinned images, and secret leaks.',
    when: ['Review Dockerfiles before building or shipping container images'],
    flags: [['-f', 'output format (tty, json, sarif)']],
    recipes: [
      R('Lint Dockerfile', 'Audit Dockerfile security and best practices.', 'hadolint {{file}}', [F('file', 'Dockerfile path', { ph: 'kali-lab/Dockerfile', def: 'Dockerfile', required: true })], 'passive'),
    ],
    docs: 'https://github.com/hadolint/hadolint',
  },
  pacu: {
    about: 'Rhino Security Labs open-source AWS exploitation framework for testing IAM escalation paths and guardrails.',
    when: ['Validate AWS IAM permissions and CloudTrail alerting in a sandbox account'],
    flags: [['--session', 'session name']],
    recipes: [
      R('Open Pacu console', 'Launch interactive AWS assessment shell.', 'pacu', [], 'intrusive', true),
    ],
    docs: 'https://github.com/RhinoSecurityLabs/pacu',
  },

  // ------------------------------------------------------------------ blue ---
  suricata: {
    about: 'High-performance IDS/IPS/NSM engine supporting Snort-compatible rules, EVE JSON logging, and offline PCAP inspection.',
    when: ['Run signature detection over captured PCAPs or lab interfaces'],
    flags: [['-r', 'read PCAP offline'], ['-i', 'live interface'], ['-T', 'test configuration']],
    recipes: [
      R('Analyze PCAP offline', 'Generate EVE alerts into /work/suricata.', 'mkdir -p /work/suricata && suricata -r {{file}} -l /work/suricata', [FILE], 'passive'),
      R('Check version & build', 'Verify Suricata features and engine version.', 'suricata --build-info | head -30', [], 'passive'),
    ],
    docs: 'https://docs.suricata.io/',
  },
  zeek: {
    about: 'Passive network security monitor emitting structured conn.log, dns.log, http.log, and ssl.log telemetry.',
    when: ['Turn raw PCAPs into clean structured connection and TLS logs'],
    flags: [['-r', 'read PCAP'], ['-C', 'ignore checksum errors']],
    recipes: [
      R('Process PCAP to logs', 'Emit conn/dns/http/ssl logs into /work/zeek.', 'mkdir -p /work/zeek && cd /work/zeek && zeek -C -r {{file}}', [FILE], 'passive'),
    ],
    docs: 'https://docs.zeek.org/',
  },
  ttyd: {
    about: 'Lightweight C web-terminal server sharing any CLI command over HTTP/WebSocket.',
    when: ['Serve kali-tui standalone on a loopback port or inside Docker'],
    flags: [['-p', 'listen port'], ['-c', 'basic auth user:pass'], ['-W', 'writable terminal']],
    recipes: [
      R('Check ttyd version', 'Verify installed ttyd build.', 'ttyd --version', [], 'passive'),
    ],
    docs: 'https://github.com/tsl0922/ttyd',
  },
  rkhunter: {
    about: 'Host rootkit, backdoor, and local exploit scanner comparing system binaries and kernel checks against known signatures.',
    when: ['Periodic integrity baseline check on Linux hosts'],
    flags: [['--check', 'run scan'], ['--sk', 'skip keypress prompts'], ['--rwo', 'warnings only']],
    recipes: [
      R('Run warnings-only check', 'Check system files and report anomalies only.', 'sudo rkhunter --check --sk --rwo', [], 'passive'),
    ],
    docs: 'https://rkhunter.sourceforge.net/',
  },
  chkrootkit: {
    about: 'Lightweight local rootkit detector scanning common binaries, hidden processes, and suspicious /dev entries.',
    when: ['Fast second check alongside rkhunter and lynis'],
    flags: [['-q', 'quiet (infected/suspicious only)']],
    recipes: [
      R('Quick quiet scan', 'Show only suspicious or warning hits.', 'sudo chkrootkit -q', [], 'passive'),
    ],
    docs: 'http://www.chkrootkit.org/',
  },
  auditd: {
    about: 'Linux kernel auditing framework (auditctl, ausearch, aureport) tracking syscalls, file integrity, and privilege escalation events.',
    when: ['Inspect login/sudo/execve history or verify audit rules on a Linux host'],
    flags: [['-l', 'list active rules'], ['-s', 'audit subsystem status']],
    recipes: [
      R('Check audit status & rules', 'View kernel audit status and loaded rules.', 'auditctl -s; auditctl -l', [], 'passive'),
    ],
    docs: 'https://linux.die.net/man/8/auditctl',
  },
  chainsaw: {
    about: 'Blazing-fast Rust DFIR tool for hunting Windows EVTX event logs with built-in Sigma rules and structured timelines.',
    when: ['Rapid incident response triage on collected Windows Event Logs'],
    flags: [['hunt', 'match Sigma rules'], ['search', 'keyword/regex search'], ['--json', 'JSON export']],
    recipes: [
      R('Hunt EVTX directory', 'Run Chainsaw hunt against EVTX files.', 'chainsaw hunt {{dir}}', [DIR], 'passive'),
    ],
    docs: 'https://github.com/WithSecureLabs/chainsaw',
  },
  hayabusa: {
    about: 'Sigma-based Windows event log timeline generator producing fast, prioritized threat-hunting CSV/JSON summaries.',
    when: ['Build an incident timeline from Windows EVTX folders'],
    flags: [['csv-timeline', 'generate CSV timeline'], ['-d', 'EVTX directory'], ['-o', 'output CSV']],
    recipes: [
      R('Generate CSV timeline', 'Hunt EVTX files and save CSV timeline.', 'hayabusa csv-timeline -d {{dir}} -o /work/hayabusa.csv', [DIR], 'passive'),
    ],
    docs: 'https://github.com/Yamato-Security/hayabusa',
  },
  bandit: {
    about: 'Static security linter for Python repositories flagging eval/exec, subprocess shell=True, weak hashes, and hardcoded secrets.',
    when: ['Quick audit of Python scripts, Flask/FastAPI apps, or tooling'],
    flags: [['-r', 'recursive directory'], ['-ll', 'medium+ severity'], ['-f', 'output format']],
    recipes: [
      R('Audit Python directory', 'Scan recursively for medium and high findings.', 'bandit -r {{dir}} -ll', [DIR], 'passive'),
    ],
    docs: 'https://bandit.readthedocs.io/',
  },
  tcpflow: {
    about: 'Reassembles TCP streams from PCAP files or live interfaces into per-connection files for easy payload reading.',
    when: ['Recover transferred files or plaintext protocols from a PCAP'],
    flags: [['-r', 'input PCAP'], ['-o', 'output directory'], ['-c', 'print to console']],
    recipes: [
      R('Reassemble PCAP streams', 'Write each TCP flow to /work/flows.', 'mkdir -p /work/flows && tcpflow -r {{file}} -o /work/flows', [FILE], 'passive'),
    ],
    docs: 'https://github.com/simsong/tcpflow',
  },
  jq: {
    about: 'Fast, expressive JSON processor used to slice nuclei, httpx, trivy, syft, and Kali Deck API outputs cleanly.',
    when: ['Extract URLs, severities, or fields from JSON/JSONL tool outputs'],
    flags: [['-r', 'raw strings (no quotes)'], ['-c', 'compact single-line output']],
    recipes: [
      R('Pretty-print & inspect JSON', 'Format a JSON file cleanly.', 'jq . {{file}} | head -80', [FILE], 'passive'),
    ],
    docs: 'https://jqlang.github.io/jq/',
  },

  // ------------------------------------------------------------- wordlists ---
  fuzzdb: {
    about: 'Attack pattern, payload, and discovery wordlist collection curated for fuzzing web apps and APIs.',
    when: ['Locate SQLi, XSS, path-traversal, or predictable-file payloads'],
    flags: [['ls', 'browse categories under /opt/wordlists/fuzzdb']],
    recipes: [
      R('List FuzzDB categories', 'Inspect installed FuzzDB folders.', 'ls -la /opt/wordlists/fuzzdb ~/.local/share/kalideck/tools/fuzzdb 2>/dev/null', [], 'passive'),
    ],
    docs: 'https://github.com/fuzzdb-project/fuzzdb',
  },
  'assetnote-wordlists': {
    about: 'High-signal wordlists built by Assetnote from real internet-wide HTTP and API route datasets.',
    when: ['Best-in-class web path and API wordlists for ffuf/feroxbuster'],
    flags: [['ls', 'browse downloaded wordlists']],
    recipes: [
      R('List Assetnote files', 'Check available wordlist files on disk.', 'ls -lh /opt/wordlists/assetnote ~/.local/share/kalideck/tools/assetnote-wordlists 2>/dev/null', [], 'passive'),
    ],
    docs: 'https://wordlists.assetnote.io/',
  },
  onelistforall: {
    about: 'Curated, deduplicated web fuzzing wordlist merging top sources while trimming junk entries.',
    when: ['Single strong wordlist for ffuf or gobuster without juggling dozens of files'],
    flags: [['wc -l', 'check line counts']],
    recipes: [
      R('Show OneListForAll files', 'Verify installed wordlist sizes.', 'ls -lh /opt/wordlists/OneListForAll ~/.local/share/kalideck/tools/onelistforall 2>/dev/null', [], 'passive'),
    ],
    docs: 'https://github.com/six2dez/OneListForAll',
  },

  // -------------------------------------------------------------- wireless ---
  kismet: {
    about: 'Passive wireless detector, sniffer, WIDS, and wardriving tool supporting WiFi, Bluetooth, Zigbee, and SDR.',
    when: ['Map RF environment passively without transmitting frames'],
    flags: [['-c', 'capture source interface']],
    recipes: [
      R('Start passive Kismet', 'Launch Kismet capturing on a wireless interface.', 'sudo kismet -c {{iface}}', [IFACE], 'passive', true),
    ],
    docs: 'https://www.kismetwireless.net/',
  },
  wifite: {
    about: 'Automated wireless auditing wrapper orchestrating aircrack-ng, reaver, hcxdumptool, and hashcat in authorized labs.',
    when: ['Streamlined end-to-end WiFi lab audits'],
    flags: [['--kill', 'stop conflicting network managers'], ['--wpa', 'target WPA only']],
    recipes: [
      R('Launch interactive wifite', 'Run automated wireless audit menu.', 'sudo wifite', [], 'intrusive', true),
    ],
    docs: 'https://github.com/derv82/wifite2',
  },
  reaver: {
    about: 'WPS Registrar PIN brute-force tool testing weak or unlocked WPS implementations on authorized access points.',
    when: ['Audit WPS exposure on your own test router'],
    flags: [['-i', 'monitor interface'], ['-b', 'target BSSID'], ['-vv', 'very verbose']],
    recipes: [
      R('Audit target WPS BSSID', 'Test WPS PIN handling on an authorized AP.', 'sudo reaver -i {{iface}} -b {{bssid}} -vv', [IFACE, F('bssid', 'BSSID', { ph: 'AA:BB:CC:DD:EE:FF', required: true })], 'intrusive', true),
    ],
    docs: 'https://github.com/t6x/reaver-wps-fork-t6x',
  },
  bully: {
    about: 'C implementation of WPS brute force offering cleaner error handling and packet timing compared to older reaver versions.',
    when: ['Fallback WPS test tool on picky chipsets'],
    flags: [['-b', 'target BSSID'], ['-d', 'pixie dust attack']],
    recipes: [
      R('Run bully pixie dust', 'Test offline WPS weakness on authorized AP.', 'sudo bully {{iface}} -b {{bssid}} -d', [IFACE, F('bssid', 'BSSID', { ph: 'AA:BB:CC:DD:EE:FF', required: true })], 'intrusive', true),
    ],
    docs: 'https://github.com/aanarchyy/bully',
  },
  pixiewps: {
    about: 'Offline WPS PIN recovery tool exploiting weak PRNG implementations (pixie-dust vulnerability).',
    when: ['Test whether captured WPS nonces are predictable'],
    flags: [['-h', 'show nonce flags']],
    recipes: [
      R('Show pixiewps usage', 'Display required nonce arguments (-e, -r, -s, -z, -a, -n).', 'pixiewps --help', [], 'passive'),
    ],
    docs: 'https://github.com/wiire-a/pixiewps',
  },
  hcxtools: {
    about: 'Converts pcapng captures from hcxdumptool into hashcat mode 22000 format (hcxpcapngtool) and inspects WiFi metadata.',
    when: ['Convert handshake/PMKID captures for offline password auditing'],
    flags: [['-o', 'output .hc22000 file']],
    recipes: [
      R('Convert capture to hc22000', 'Prepare pcapng for hashcat -m 22000.', 'hcxpcapngtool -o /work/wifi.hc22000 {{file}}', [FILE], 'passive'),
    ],
    docs: 'https://github.com/ZerBea/hcxtools',
  },
  mdk4: {
    about: 'WiFi protocol stress-testing and fuzzing suite for validating AP resilience inside shielded lab setups.',
    when: ['Test wireless IDS alerting and client reconnection behavior in a lab'],
    flags: [['b', 'beacon flood mode'], ['d', 'deauth mode']],
    recipes: [
      R('Show mdk4 modes', 'Inspect available wireless testing modules.', 'mdk4 --help', [], 'passive'),
    ],
    docs: 'https://github.com/aircrack-ng/mdk4',
  },
  cowpatty: {
    about: 'Classic WPA-PSK dictionary auditing tool operating on captured four-way handshakes.',
    when: ['Quick handshake check when hashcat GPU is unavailable'],
    flags: [['-r', 'capture file'], ['-f', 'wordlist'], ['-s', 'SSID']],
    recipes: [
      R('Check handshake capture', 'Test dictionary against a WPA handshake.', 'cowpatty -r {{file}} -f {{wordlist}} -s "{{ssid}}"', [FILE, WORDLIST, F('ssid', 'SSID', { ph: 'LabWiFi', required: true })], 'passive'),
    ],
    docs: 'https://github.com/joswr1ght/cowpatty',
  },
  wifiphisher: {
    about: 'Automated rogue-AP wireless security testing tool for authorized awareness and evil-twin lab exercises.',
    when: ['Test wireless client auto-connect and certificate-warning behavior'],
    flags: [['-i', 'wireless interface'], ['--nojamming', 'skip deauth']],
    recipes: [
      R('Show wifiphisher options', 'Inspect interfaces and templates without launching.', 'wifiphisher --help', [], 'passive'),
    ],
    docs: 'https://github.com/wifiphisher/wifiphisher',
  },
  eaphammer: {
    about: 'Targeted evil-twin and RADIUS assessment tool for auditing WPA2/WPA3-Enterprise deployments.',
    when: ['Test whether enterprise WiFi clients validate server certificates'],
    flags: [['--creds', 'harvest test creds'], ['--interface', 'wireless adapter']],
    recipes: [
      R('Show eaphammer help', 'Review enterprise wireless audit flags.', 'eaphammer --help', [], 'passive'),
    ],
    docs: 'https://github.com/s0lst1c3/eaphammer',
  },
}
