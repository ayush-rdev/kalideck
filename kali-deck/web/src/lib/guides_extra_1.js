// Hand-written guides, key flags, and runnable recipes: web (23), net (30), osint (7).
const F = (k, label, extra = {}) => ({ k, label, ...extra })
const TARGET = F('target', 'Target', { ph: '10.10.10.5 or example.com', required: true })
const DOMAIN = F('domain', 'Domain', { ph: 'example.com', required: true })
const URL_F = F('url', 'URL', { ph: 'https://target/', required: true })
const CIDR = F('cidr', 'CIDR range', { ph: '10.10.10.0/24', required: true })
const IFACE = F('iface', 'Interface', { ph: 'eth0', def: 'eth0', required: true })
const PORT = F('port', 'Port', { ph: '443', def: '443', required: true })
const FILE = F('file', 'Input file', { ph: '/work/targets.txt', required: true })
const WORDLIST = F('wordlist', 'Wordlist', { ph: '/usr/share/seclists/Discovery/Web-Content/common.txt', def: '/usr/share/seclists/Discovery/Web-Content/common.txt', required: true })
const USER = F('user', 'Username', { ph: 'administrator' })
const PASS = F('pass', 'Password', { ph: 'Password123', secret: true })
const R = (name, desc, cmd, fields = [], risk = 'active', interactive = false) => ({ name, desc, cmd, fields, risk, interactive })

export const GUIDES_EXTRA_1 = {
  // ------------------------------------------------------------------- web ---
  tlsx: {
    about: 'Fast TLS certificate grabber and analyzer. Extracts SANs, CNs, cipher suites, expiry dates, and JARM fingerprints across host lists to uncover hidden virtual hosts and weak TLS configs.',
    when: ['Pivot from IP ranges to hidden domains via TLS SANs', 'Audit expired or self-signed certificates at scale'],
    flags: [['-l', 'host list file'], ['-u', 'single host'], ['-san -cn', 'extract Subject Alt Names and CN'], ['-expired -self-signed', 'flag broken certs'], ['-json', 'JSONL output']],
    recipes: [
      R('Inspect single host TLS', 'Grab certificate details, CN, and SANs.', 'tlsx -u {{target}} -san -cn -tls-version -silent', [TARGET], 'passive'),
      R('Extract SANs from list', 'Discover extra hostnames from a list of hosts.', 'tlsx -l {{file}} -san -cn -resp-only -silent', [FILE], 'active'),
    ],
    docs: 'https://github.com/projectdiscovery/tlsx',
  },
  interactsh: {
    about: 'ProjectDiscovery out-of-band (OOB) interaction client for catching blind SSRF, blind XXE, RCE, and DNS/HTTP callbacks without running your own server.',
    when: ['Verify blind vulnerabilities that return no HTTP difference', 'Pass the generated callback domain into nuclei or curl probes'],
    flags: [['-s', 'custom Interactsh server'], ['-n', 'number of payload URLs'], ['-json', 'save interactions as JSONL'], ['-v', 'verbose DNS/HTTP details']],
    recipes: [
      R('Start OOB listener', 'Stream live DNS/HTTP/SMTP callbacks interactively.', 'interactsh-client -v', [], 'passive', true),
      R('Log callbacks to file', 'Capture interactions in JSONL for later review.', 'interactsh-client -json -o /work/oob.json', [], 'passive', true),
    ],
    docs: 'https://github.com/projectdiscovery/interactsh',
  },
  'nuclei-templates': {
    about: 'Community-maintained YAML check library driving nuclei. Keeping templates fresh matters more than upgrading the scanner binary itself.',
    when: ['Update before every assessment', 'Search local templates by CVE or technology'],
    flags: [['-update-templates', 'sync latest community templates'], ['-tags', 'filter template category']],
    recipes: [
      R('Update template library', 'Fetch latest nuclei templates into home directory.', 'nuclei -update-templates', [], 'passive'),
      R('Count CVE templates', 'Quick check of local template inventory.', 'find ~/nuclei-templates /root/nuclei-templates -name "*.yaml" 2>/dev/null | wc -l', [], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/nuclei-templates',
  },
  dalfox: {
    about: 'Parameter analysis and XSS scanner written in Go. Checks reflection contexts, WAF behavior, DOM sinks, and blindly fires OOB callbacks when requested.',
    when: ['Focused XSS verification on URLs with query parameters', 'Pipe directly from katana/gau/gf'],
    flags: [['url', 'single URL mode'], ['pipe', 'read URLs from stdin'], ['-b', 'blind XSS callback URL'], ['--silence', 'findings only'], ['--mining-dict', 'mine extra parameters']],
    recipes: [
      R('Scan single URL', 'Test parameters for reflected XSS with clean output.', 'dalfox url {{url}} --skip-bav', [URL_F], 'intrusive'),
      R('Scan URL list file', 'Batch scan filtered parameter URLs.', 'dalfox file {{file}} --worker 20 --skip-bav -o /work/dalfox.txt', [FILE], 'intrusive'),
    ],
    docs: 'https://github.com/hahwul/dalfox',
  },
  dirb: {
    about: 'Classic recursive web content scanner bundled with curated small/common wordlists. Slower than ffuf/feroxbuster, but zero-friction when quick baseline results are needed.',
    when: ['Quick sanity scan on a single target without picking wordlists'],
    flags: [['-r', 'non-recursive'], ['-X', 'extensions e.g. .php,.txt'], ['-S', 'silent mode'], ['-o', 'save output']],
    recipes: [
      R('Baseline scan', 'Default wordlist directory check.', 'dirb {{url}} -S', [URL_F], 'active'),
      R('With common extensions', 'Check .php, .txt, and .bak files.', 'dirb {{url}} -X .php,.txt,.bak -S', [URL_F], 'active'),
    ],
    docs: 'https://dirb.sourceforge.net/',
  },
  wfuzz: {
    about: 'Flexible Python web fuzzer supporting multiple FUZZ positions, payload encoders, and fine-grained response filters (--hh, --hl, --hw, --hc).',
    when: ['Multi-parameter or encoded fuzzing where custom filters shine'],
    flags: [['-w', 'wordlist'], ['-u', 'URL containing FUZZ'], ['--hc', 'hide status codes'], ['--hh', 'hide response char counts'], ['-H', 'custom header']],
    recipes: [
      R('Directory fuzz (hide 404)', 'Fuzz web paths while hiding 404 responses.', 'wfuzz -c -w {{wordlist}} --hc 404 {{url}}/FUZZ', [URL_F, WORDLIST], 'intrusive'),
      R('Hide soft-404 by length', 'Suppress catch-all pages by character count.', 'wfuzz -c -w {{wordlist}} --hh {{chars}} {{url}}/FUZZ', [URL_F, WORDLIST, F('chars', 'Chars to hide', { ph: '1234', def: '0', required: true })], 'intrusive'),
    ],
    docs: 'https://wfuzz.readthedocs.io/',
  },
  dirsearch: {
    about: 'Fast multi-threaded web path brute-forcer with smart extension substitution, soft-404 detection, and clean colored output.',
    when: ['Quick extension-aware directory scans with minimal flags'],
    flags: [['-u', 'target URL'], ['-e', 'comma-separated extensions'], ['-t', 'threads'], ['-x', 'exclude status codes'], ['-r', 'recursive']],
    recipes: [
      R('Standard scan', 'Common web extensions, excluding 404/429.', 'dirsearch -u {{url}} -e php,html,js,txt,json,bak -x 404,429', [URL_F], 'intrusive'),
      R('Recursive scan', 'Follow discovered folders two levels deep.', 'dirsearch -u {{url}} -r -R 2 -x 404', [URL_F], 'intrusive'),
    ],
    docs: 'https://github.com/maurosoria/dirsearch',
  },
  commix: {
    about: 'Automated OS command injection detection and exploitation tool covering direct, blind time-based, and file-based injection techniques.',
    when: ['Test parameters suspected of passing user input to shell commands'],
    flags: [['-u', 'target URL'], ['--data', 'POST body'], ['--batch', 'non-interactive defaults'], ['--level', 'depth 1-3']],
    recipes: [
      R('Test GET parameter', 'Non-interactive command injection check.', 'commix -u {{url}} --batch', [URL_F], 'intrusive'),
      R('Test POST body', 'Check a form or API payload for injection.', 'commix -u {{url}} --data {{data}} --batch', [URL_F, F('data', 'POST data', { ph: 'host=127.0.0.1', required: true })], 'intrusive'),
    ],
    docs: 'https://github.com/commixproject/commix',
  },
  xsser: {
    about: 'Cross-site scripting detection and exploitation framework with encoding bypass helpers and payload heuristics.',
    when: ['Alternative XSS test suite alongside dalfox on legacy apps'],
    flags: [['-u', 'target URL'], ['-g', 'GET query template'], ['--auto', 'automatic payload set'], ['--reverse-check', 'verify reflections']],
    recipes: [
      R('Auto GET check', 'Run built-in XSS payloads against a target URL.', 'xsser --url {{url}} --auto', [URL_F], 'intrusive'),
    ],
    docs: 'https://github.com/epsylon/xsser',
  },
  zaproxy: {
    about: 'OWASP ZAP — intercepting proxy, spider, and automated web scanner usable both interactively and headless via zap-baseline/CLI.',
    when: ['Automated OWASP baseline scans in CI or lab assessments', 'Full GUI/proxy inspection when Burp is unavailable'],
    flags: [['-cmd', 'CLI mode without GUI'], ['-quickurl', 'target URL for quick scan'], ['-quickout', 'HTML/XML report path']],
    recipes: [
      R('Headless quick scan', 'Run ZAP quick scan and save HTML report.', 'zaproxy -cmd -quickurl {{url}} -quickout /work/zap-report.html', [URL_F], 'intrusive'),
      R('Launch interactive ZAP', 'Open ZAP interactively inside terminal/display.', 'zaproxy', [], 'active', true),
    ],
    docs: 'https://www.zaproxy.org/docs/',
  },
  mitmproxy: {
    about: 'Interactive TLS-capable intercepting HTTP/HTTPS/WebSocket proxy with Python addon scripting for traffic modification and replay.',
    when: ['Inspect mobile or CLI app API calls', 'Replay and tamper requests straight from the terminal'],
    flags: [['-p', 'listen port (default 8080)'], ['--listen-host', 'bind address (keep 127.0.0.1)'], ['-s', 'Python addon script'], ['-w', 'save flows to file']],
    recipes: [
      R('Start terminal proxy on :8888', 'Bind loopback only so it never conflicts with Kali Deck.', 'mitmproxy --listen-host 127.0.0.1 -p 8888', [], 'active', true),
      R('Start mitmdump recorder', 'Capture HTTP flows to /work/flows.mitm.', 'mitmdump --listen-host 127.0.0.1 -p 8888 -w /work/flows.mitm', [], 'active', true),
    ],
    docs: 'https://docs.mitmproxy.org/',
  },
  sslyze: {
    about: 'Fast Python TLS/SSL scanner checking protocols, weak ciphers, certificate chains, Heartbleed, CCS injection, and HSTS.',
    when: ['Structured JSON TLS audit across hosts or custom ports'],
    flags: [['--json_out', 'write JSON report'], ['--mozilla_config', 'compare against Mozilla TLS profile']],
    recipes: [
      R('Standard TLS audit', 'Full TLS/certificate audit on a host.', 'sslyze {{target}}', [TARGET], 'active'),
      R('Save JSON report', 'Export structured findings to /work.', 'sslyze --json_out /work/sslyze.json {{target}}', [TARGET], 'active'),
    ],
    docs: 'https://nabla-c0d3.github.io/sslyze/',
  },
  anew: {
    about: 'Tiny Unix filter that prints only lines not already present in a file while appending them. Essential glue for continuous recon.',
    when: ['Deduplicate live subdomain or URL files without clobbering prior output'],
    flags: [['-q', 'quiet (append only, no stdout)'], ['-t', 'trim whitespace']],
    recipes: [
      R('Merge unique lines', 'Append new unique lines from input into master list.', 'anew /work/master.txt < {{file}}', [FILE], 'passive'),
    ],
    docs: 'https://github.com/tomnomnom/anew',
  },
  qsreplace: {
    about: 'Replaces every query string value in a stream of URLs with a probe string, making bulk parameter fuzzing effortless.',
    when: ['Prepare gau/katana URL lists for XSS, SSRF, or open-redirect checks'],
    flags: [['-a', 'append instead of replace']],
    recipes: [
      R('Normalize query params', 'Set every query parameter value to FUZZ and deduplicate.', 'cat {{file}} | qsreplace FUZZ | sort -u', [FILE], 'passive'),
    ],
    docs: 'https://github.com/tomnomnom/qsreplace',
  },
  gf: {
    about: 'Pattern-driven grep wrapper shipping reusable signatures for xss, sqli, ssrf, redirect, lfi, and secret parameters.',
    when: ['Prioritize thousands of archived URLs down to high-signal injection candidates'],
    flags: [['-list', 'show installed pattern templates']],
    recipes: [
      R('List gf patterns', 'See available vulnerability pattern filters.', 'gf -list', [], 'passive'),
      R('Filter URLs by pattern', 'Extract high-value parameter candidates.', 'cat {{file}} | gf {{pattern}} | sort -u', [FILE, F('pattern', 'Pattern', { ph: 'xss, sqli, ssrf, redirect', def: 'xss', required: true })], 'passive'),
    ],
    docs: 'https://github.com/tomnomnom/gf',
  },
  uro: {
    about: 'Intelligent URL deduplicator that strips static assets, numeric ID duplicates, and noisy pagination before active scanning.',
    when: ['Shrink massive katana/gau lists by 70-90% without losing unique endpoints'],
    flags: [['-i', 'input file'], ['-o', 'output file'], ['-w', 'whitelist extensions']],
    recipes: [
      R('Deduplicate URL list', 'Write clean unique endpoints to /work/urls-clean.txt.', 'uro -i {{file}} -o /work/urls-clean.txt', [FILE], 'passive'),
    ],
    docs: 'https://github.com/s0md3v/uro',
  },
  crlfuzz: {
    about: 'Fast Go scanner focused exclusively on CRLF / HTTP response splitting injections.',
    when: ['Quick targeted header-injection sweep across live web hosts'],
    flags: [['-u', 'single URL'], ['-l', 'URL list file'], ['-s', 'silent (hits only)'], ['-c', 'concurrency']],
    recipes: [
      R('Scan single URL', 'Test for CRLF injection on a URL.', 'crlfuzz -u {{url}} -s', [URL_F], 'active'),
      R('Scan URL list', 'Batch scan live URLs with 50 workers.', 'crlfuzz -l {{file}} -c 50 -s', [FILE], 'active'),
    ],
    docs: 'https://github.com/dwisiswant0/crlfuzz',
  },
  kxss: {
    about: 'Checks which query parameters reflect special characters (<, >, ", \', etc.) unfiltered so you only send heavy XSS scanners to real candidates.',
    when: ['Fast pre-filter between gau/uro and dalfox'],
    flags: [['stdin', 'reads newline-separated URLs from stdin']],
    recipes: [
      R('Probe reflected characters', 'Check which URLs reflect unfiltered characters.', 'cat {{file}} | kxss', [FILE], 'active'),
    ],
    docs: 'https://github.com/Emoe/kxss',
  },
  ghauri: {
    about: 'Modern Python SQL injection detection and exploitation tool with clean boolean, error, and time-based heuristics.',
    when: ['Fast second opinion or cleaner modern alternative to sqlmap'],
    flags: [['-u', 'target URL'], ['--batch', 'non-interactive'], ['--dbs', 'enumerate databases'], ['--level', 'depth 1-3']],
    recipes: [
      R('Detect + list databases', 'Check a parameter for SQLi and list databases.', 'ghauri -u {{url}} --batch --dbs --level 2', [URL_F], 'intrusive'),
    ],
    docs: 'https://github.com/r0oth3x49/ghauri',
  },
  'jwt-tool': {
    about: 'Complete JWT security testing toolkit: decode, tamper claims, test alg:none, key confusion (RS256->HS256), and crack weak HMAC secrets.',
    when: ['Audit Bearer tokens in web apps and APIs'],
    flags: [['-t', 'target URL'], ['-M', 'scan mode (at = all tests)'], ['-C -d', 'crack secret with wordlist'], ['-X a', 'alg:none attack']],
    recipes: [
      R('Decode & inspect token', 'Pretty-print header, payload, and expiry.', 'jwt_tool {{token}}', [F('token', 'JWT token', { ph: 'eyJhbGciOi...', required: true })], 'passive'),
      R('Crack HMAC secret', 'Test token against a wordlist.', 'jwt_tool {{token}} -C -d {{wordlist}}', [F('token', 'JWT token', { ph: 'eyJhbGciOi...', required: true }), WORDLIST], 'passive'),
    ],
    docs: 'https://github.com/ticarpi/jwt_tool',
  },
  graphw00f: {
    about: 'Fingerprints GraphQL server implementations (Apollo, Hasura, Graphene, etc.) and checks introspection, batching, and error disclosures.',
    when: ['Reconnaissance on any /graphql or /api/graphql endpoint'],
    flags: [['-t', 'GraphQL endpoint URL'], ['-d', 'detect engine'], ['-f', 'fingerprint mode']],
    recipes: [
      R('Fingerprint GraphQL engine', 'Identify backend engine and known security posture.', 'graphw00f -f -d -t {{url}}', [URL_F], 'active'),
    ],
    docs: 'https://github.com/dolevf/graphw00f',
  },
  kiterunner: {
    about: 'Assetnote contextual API route scanner that sends realistic HTTP methods, headers, and paths instead of blind flat wordlists.',
    when: ['Discover undocumented REST/JSON API endpoints (v1/v2/admin/internal)'],
    flags: [['scan', 'API route scan mode'], ['-w', 'kite/wordlist file'], ['-x', 'max connections per host']],
    recipes: [
      R('Scan API routes', 'Probe common API routes against a target URL.', 'kr scan {{url}} -w {{wordlist}} -x 10', [URL_F, WORDLIST], 'intrusive'),
    ],
    docs: 'https://github.com/assetnote/kiterunner',
  },
  subzy: {
    about: 'Fast concurrent subdomain takeover checker matching dangling CNAMEs and HTTP response fingerprints against known cloud services.',
    when: ['Verify subdomain lists produced by subfinder for takeover risks'],
    flags: [['--targets', 'file of subdomains'], ['--hide_fails', 'only show hits'], ['--verify_ssl', 'strict TLS check']],
    recipes: [
      R('Check takeover candidates', 'Test a subdomain list and print only vulnerable hits.', 'subzy run --targets {{file}} --hide_fails', [FILE], 'active'),
    ],
    docs: 'https://github.com/PentestPad/subzy',
  },

  // ------------------------------------------------------------------- net ---
  pdtm: {
    about: 'ProjectDiscovery Tool Manager — installs and updates subfinder, dnsx, httpx, naabu, nuclei, katana, tlsx, and more in one command.',
    when: ['Keep the entire ProjectDiscovery Go suite updated'],
    flags: [['-install-all', 'install full suite'], ['-update-all', 'update installed tools'], ['-l', 'list available tools']],
    recipes: [
      R('List managed tools', 'Show available and installed PD binaries.', 'pdtm -l', [], 'passive'),
      R('Update all PD tools', 'Upgrade installed ProjectDiscovery tools.', 'pdtm -update-all', [], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/pdtm',
  },
  amass: {
    about: 'OWASP deep attack-surface mapper combining passive OSINT sources, certificate data, ASN tracing, and active DNS enumeration.',
    when: ['Thorough external footprint discovery for a large organization'],
    flags: [['enum', 'enumeration mode'], ['-passive', 'no active DNS traffic'], ['-d', 'target domain'], ['-timeout', 'minutes limit']],
    recipes: [
      R('Passive enum (fast)', 'Gather subdomains passively with a 5 minute cap.', 'amass enum -passive -d {{domain}} -timeout 5', [DOMAIN], 'passive'),
      R('Active enum', 'Passive + active resolution against a domain.', 'amass enum -d {{domain}} -timeout 10', [DOMAIN], 'active'),
    ],
    docs: 'https://github.com/owasp-amass/amass',
  },
  dnsrecon: {
    about: 'Comprehensive DNS enumeration script checking zone transfers (AXFR), SRV records, DNSSEC, wildcard detection, and brute force.',
    when: ['Check for misconfigured zone transfers and internal SRV records'],
    flags: [['-d', 'domain'], ['-t', 'type (std, axfr, brt, srv)'], ['-j', 'JSON output']],
    recipes: [
      R('Standard DNS recon', 'Check NS, MX, TXT, SPF, SRV, and AXFR.', 'dnsrecon -d {{domain}} -t std', [DOMAIN], 'active'),
      R('Zone transfer test', 'Attempt AXFR against authoritative nameservers.', 'dnsrecon -d {{domain}} -t axfr', [DOMAIN], 'active'),
    ],
    docs: 'https://github.com/darkoperator/dnsrecon',
  },
  dnsutils: {
    about: 'Core DNS diagnostics suite (dig, nslookup, nsupdate) for manual record inspection, resolver comparison, and zone checks.',
    when: ['Quick A/TXT/MX/NS lookup or verifying DNS propagation and Tor/VPN leaks'],
    flags: [['+short', 'concise answers only'], ['+trace', 'follow delegation from root'], ['AXFR', 'request zone transfer']],
    recipes: [
      R('Full common records', 'Query A, MX, NS, and TXT records concisely.', 'dig {{domain}} A +short; dig {{domain}} MX +short; dig {{domain}} TXT +short', [DOMAIN], 'passive'),
      R('Trace DNS delegation', 'Follow full resolution path from root servers.', 'dig {{domain}} +trace', [DOMAIN], 'passive'),
    ],
    docs: 'https://bind9.readthedocs.io/',
  },
  fierce: {
    about: 'DNS reconnaissance scanner designed to locate non-contiguous IP blocks and internal hostnames near a domain.',
    when: ['Explore corporate DNS spaces beyond simple subdomain lists'],
    flags: [['--domain', 'target domain'], ['--wide', 'scan /24 around hits'], ['--dns-servers', 'custom resolver']],
    recipes: [
      R('Domain recon', 'Enumerate nearby hostnames and records.', 'fierce --domain {{domain}}', [DOMAIN], 'active'),
    ],
    docs: 'https://github.com/mschwager/fierce',
  },
  socat: {
    about: 'Multipurpose bidirectional byte relay — indispensable for TLS wrappers, port forwards, Unix socket bridges, and upgraded shells.',
    when: ['Forward ports across hosts or terminate TLS on ad-hoc listeners'],
    flags: [['TCP-LISTEN', 'bind TCP listener'], ['fork', 'handle multiple connections'], ['reuseaddr', 'fast restart'], ['OPENSSL', 'TLS client/server']],
    recipes: [
      R('TCP port forward', 'Forward local port to a remote target.', 'socat TCP-LISTEN:{{lport}},fork,reuseaddr TCP:{{target}}:{{port}}', [F('lport', 'Local port', { ph: '8443', def: '8443', required: true }), TARGET, PORT], 'active', true),
      R('Interactive TTY listener', 'Receive a stabilized reverse shell.', 'socat file:`tty`,raw,echo=0 TCP-LISTEN:{{port}},reuseaddr', [PORT], 'active', true),
    ],
    docs: 'http://www.dest-unreach.org/socat/',
  },
  chisel: {
    about: 'Fast TCP/UDP tunnel and SOCKS5 proxy transported over HTTP/WebSocket, ideal for pivoting through restricted egress firewalls.',
    when: ['Expose internal lab subnets over a single outbound HTTP connection'],
    flags: [['server', 'run relay server'], ['client', 'connect back to server'], ['--reverse', 'allow reverse port/SOCKS forwards'], ['--socks5', 'enable SOCKS5 proxy']],
    recipes: [
      R('Start reverse SOCKS server', 'Listen for an authorized pivot agent.', 'chisel server -p {{port}} --reverse', [F('port', 'Listen port', { ph: '8000', def: '8000', required: true })], 'active', true),
      R('Connect reverse SOCKS client', 'Expose local SOCKS5 through remote chisel server.', 'chisel client {{target}}:{{port}} R:socks', [TARGET, F('port', 'Server port', { ph: '8000', def: '8000', required: true })], 'active', true),
    ],
    docs: 'https://github.com/jpillora/chisel',
  },
  'ligolo-ng': {
    about: 'Modern TUN-based pivoting tool that lets you route real nmap/SMB traffic directly into internal subnets without slow proxychains overhead.',
    when: ['Clean native-speed pivoting across multi-segment lab networks'],
    flags: [['-selfcert', 'auto-generate TLS cert'], ['-laddr', 'listen address:port'], ['-autocert', 'Let’s Encrypt mode']],
    recipes: [
      R('Start ligolo proxy', 'Launch the interactive proxy console with self-signed cert.', 'ligolo-proxy -selfcert -laddr 0.0.0.0:{{port}}', [F('port', 'Listen port', { ph: '11601', def: '11601', required: true })], 'active', true),
    ],
    docs: 'https://github.com/nicocha30/ligolo-ng',
  },
  tor: {
    about: 'The Onion Router daemon providing a loopback SOCKS5 proxy on 127.0.0.1:9050. Kali Deck manages this directly on the Privacy page too.',
    when: ['Route authorized external checks through Tor circuits'],
    flags: [['--SocksPort', 'bind SOCKS5 listener'], ['--DataDirectory', 'runtime state dir']],
    recipes: [
      R('Verify Tor SOCKS5 exit IP', 'Check whether 127.0.0.1:9050 exits through Tor.', 'curl -4 -sS --socks5-hostname 127.0.0.1:9050 https://check.torproject.org/api/ip', [], 'passive'),
      R('Show Tor version', 'Verify local Tor build and OpenSSL linkage.', 'tor --version', [], 'passive'),
    ],
    docs: 'https://www.torproject.org/',
  },
  tshark: {
    about: 'Wireshark’s headless CLI packet analyzer — full protocol dissection, display filters, credential/DNS extraction, and statistics in pipelines.',
    when: ['Inspect PCAPs quickly without opening a GUI'],
    flags: [['-r', 'read PCAP file'], ['-i', 'capture interface'], ['-Y', 'display filter'], ['-T fields -e', 'extract exact fields'], ['-c', 'packet limit']],
    recipes: [
      R('List HTTP hosts in PCAP', 'Extract HTTP Host headers and URIs from a capture.', 'tshark -r {{file}} -Y http.request -T fields -e ip.src -e http.host -e http.request.uri', [FILE], 'passive'),
      R('Summarize DNS queries', 'Extract queried domain names from a PCAP.', 'tshark -r {{file}} -Y dns.qry.name -T fields -e dns.qry.name | sort -u', [FILE], 'passive'),
    ],
    docs: 'https://www.wireshark.org/docs/man-pages/tshark.html',
  },
  scapy: {
    about: 'Python packet crafting, sniffing, and protocol-testing library for building custom probes or inspecting malformed frames.',
    when: ['Prototype custom network packets or verify firewall/IDS behavior'],
    flags: [['sr1()', 'send and receive one packet'], ['sniff()', 'capture packets'], ['rdpcap()', 'read PCAP into Python']],
    recipes: [
      R('Interactive Scapy shell', 'Open Python REPL with Scapy imported.', 'scapy', [], 'active', true),
    ],
    docs: 'https://scapy.net/',
  },
  dsniff: {
    about: 'Legacy network auditing suite including arpspoof, dnsspoof, tcpkill, and urlsnarf for testing unencrypted LAN protocols.',
    when: ['Verify whether plaintext protocols remain active on an authorized lab segment'],
    flags: [['-i', 'network interface']],
    recipes: [
      R('Sniff plaintext HTTP URLs', 'Run urlsnarf on a lab interface.', 'urlsnarf -i {{iface}}', [IFACE], 'intrusive', true),
    ],
    docs: 'https://www.monkey.org/~dugsong/dsniff/',
  },
  ettercap: {
    about: 'MITM and LAN auditing framework supporting ARP poisoning, packet filtering, and passive host/protocol discovery.',
    when: ['Demonstrate ARP spoofing impact inside an isolated lab VLAN'],
    flags: [['-T', 'text-only interface'], ['-i', 'interface'], ['-M arp', 'ARP MITM mode'], ['-q', 'quiet']],
    recipes: [
      R('Passive text-mode sniff', 'Start headless observer without active poisoning.', 'ettercap -T -q -i {{iface}}', [IFACE], 'active', true),
    ],
    docs: 'https://www.ettercap-project.org/',
  },
  responder: {
    about: 'LLMNR, NBT-NS, and mDNS poisoner for testing Windows name-resolution fallback vulnerabilities on authorized internal segments.',
    when: ['Check whether internal Windows hosts leak NTLMv2 hashes via broadcast fallbacks'],
    flags: [['-I', 'network interface'], ['-A', 'analyze-only passive mode'], ['-v', 'verbose']],
    recipes: [
      R('Analyze mode (passive)', 'Observe LLMNR/NBT-NS broadcasts without poisoning.', 'responder -I {{iface}} -A -v', [IFACE], 'passive', true),
      R('Active lab responder', 'Respond to broadcast queries on authorized segment.', 'responder -I {{iface}} -wv', [IFACE], 'intrusive', true),
    ],
    docs: 'https://github.com/lgandx/Responder',
  },
  hping3: {
    about: 'Custom TCP/IP/UDP/ICMP packet generator useful for firewall rule verification, MTU checks, and latency testing.',
    when: ['Confirm stateless firewall filters or test specific TCP flag combinations'],
    flags: [['-S', 'SYN flag'], ['-p', 'destination port'], ['-c', 'packet count'], ['--traceroute', 'TCP traceroute']],
    recipes: [
      R('SYN probe to port', 'Send 4 TCP SYN packets to check reachability.', 'hping3 -S -p {{port}} -c 4 {{target}}', [TARGET, PORT], 'active'),
      R('TCP traceroute', 'Trace hops using TCP SYN packets.', 'hping3 -S -p {{port}} --traceroute -c 15 {{target}}', [TARGET, PORT], 'active'),
    ],
    docs: 'http://www.hping.org/',
  },
  nbtscan: {
    about: 'Fast NetBIOS name scanner listing Windows hostnames, workgroups/domains, logged-in users, and MAC addresses across a subnet.',
    when: ['Quick inventory of Windows hosts on an internal LAN'],
    flags: [['-v', 'verbose NetBIOS services'], ['-r', 'use source port 137']],
    recipes: [
      R('Scan subnet NetBIOS', 'Map Windows hosts and workgroups across a CIDR.', 'nbtscan -v {{cidr}}', [CIDR], 'active'),
    ],
    docs: 'https://github.com/resurrecting-open-source-projects/nbtscan',
  },
  enum4linux: {
    about: 'Classic wrapper around smbclient, rpcclient, and nmblookup to enumerate Windows/Samba users, shares, groups, and password policies.',
    when: ['Baseline SMB/RPC enumeration when port 445/139 is open'],
    flags: [['-a', 'all simple enumeration'], ['-u / -p', 'credentials']],
    recipes: [
      R('Anonymous full enum', 'Run standard unauthenticated SMB/RPC checks.', 'enum4linux -a {{target}}', [TARGET], 'active'),
    ],
    docs: 'https://labs.portcullis.co.uk/tools/enum4linux/',
  },
  'enum4linux-ng': {
    about: 'Modern Python rewrite of enum4linux with cleaner output, RID cycling improvements, and structured JSON/YAML export.',
    when: ['Preferred SMB/RPC enumerator for reports and automation'],
    flags: [['-A', 'all checks'], ['-u / -p', 'auth credentials'], ['-oJ', 'JSON output']],
    recipes: [
      R('Full enum to JSON', 'Run all checks and save JSON report.', 'enum4linux-ng -A {{target}} -oJ /work/enum4linux.json', [TARGET], 'active'),
      R('Authenticated enum', 'Enumerate with valid domain/local credentials.', 'enum4linux-ng -A -u {{user}} -p "{{pass}}" {{target}}', [TARGET, USER, PASS], 'active'),
    ],
    docs: 'https://github.com/cddmp/enum4linux-ng',
  },
  smbclient: {
    about: 'Interactive FTP-like SMB/CIFS client for listing shares, checking null sessions, and transferring files.',
    when: ['Browse shares or pull files discovered by netexec/enum4linux'],
    flags: [['-L', 'list shares'], ['-N', 'no password (null session)'], ['-U', 'username']],
    recipes: [
      R('List shares (null session)', 'Check for anonymous SMB shares.', 'smbclient -L //{{target}}/ -N', [TARGET], 'active'),
      R('Connect to share', 'Open interactive shell into an SMB share.', 'smbclient //{{target}}/{{share}} -U {{user}}', [TARGET, F('share', 'Share name', { ph: 'IPC$ or docs', required: true }), USER], 'active', true),
    ],
    docs: 'https://www.samba.org/samba/docs/current/man-html/smbclient.1.html',
  },
  onesixtyone: {
    about: 'High-speed SNMP community string scanner that sprays wordlists across subnets using UDP port 161.',
    when: ['Check for default public/private SNMP strings across network gear'],
    flags: [['-c', 'community strings file'], ['-i', 'hosts file']],
    recipes: [
      R('Test default strings', 'Check public and private against a host.', 'onesixtyone -c /usr/share/seclists/Discovery/SNMP/common-snmp-community-strings.txt {{target}}', [TARGET], 'active'),
    ],
    docs: 'https://github.com/trailofbits/onesixtyone',
  },
  snmp: {
    about: 'Net-SNMP client utilities (snmpwalk, snmpget, snmpbulkwalk) for querying device info, interfaces, processes, and installed software.',
    when: ['Enumerate a host once an SNMP community string is found'],
    flags: [['-v2c', 'SNMP version'], ['-c', 'community string'], ['-On', 'numeric OIDs']],
    recipes: [
      R('Walk system tree', 'Dump full readable SNMP v2c MIB.', 'snmpwalk -v2c -c {{community}} {{target}} 1.3.6.1.2.1.1', [TARGET, F('community', 'Community', { ph: 'public', def: 'public', required: true })], 'active'),
    ],
    docs: 'http://www.net-snmp.org/',
  },
  'ike-scan': {
    about: 'Discovers and fingerprints IPSec IKE VPN gateways, checking aggressive mode and supported transforms.',
    when: ['Audit UDP/500 VPN endpoints for aggressive-mode PSK exposure'],
    flags: [['-A', 'aggressive mode'], ['-M', 'multiline output'], ['--pskcrack', 'dump crackable PSK hash']],
    recipes: [
      R('Fingerprint VPN gateway', 'Probe standard IKEv1/IKEv2 transforms.', 'ike-scan -M {{target}}', [TARGET], 'active'),
    ],
    docs: 'https://github.com/royhills/ike-scan',
  },
  smbmap: {
    about: 'Maps SMB share permissions (READ, WRITE, NO ACCESS) across hosts and supports recursive directory listings.',
    when: ['Quickly spot writable or sensitive SMB shares'],
    flags: [['-H', 'target host'], ['-u / -p', 'credentials'], ['-R', 'recursive listing'], ['-d', 'domain']],
    recipes: [
      R('Check anonymous access', 'Test guest and null SMB share permissions.', 'smbmap -H {{target}}', [TARGET], 'active'),
      R('Authenticated recursive list', 'List accessible share contents with credentials.', 'smbmap -H {{target}} -u {{user}} -p "{{pass}}" -R', [TARGET, USER, PASS], 'active'),
    ],
    docs: 'https://github.com/ShawnDEvans/smbmap',
  },
  alterx: {
    about: 'Fast, DSL-driven subdomain permutation generator creating realistic dev/staging/internal hostname candidates from known seeds.',
    when: ['Expand passive subdomain hits before resolving with dnsx'],
    flags: [['-l', 'seed subdomain file'], ['-silent', 'output hostnames only'], ['-en', 'enriched wordlist']],
    recipes: [
      R('Generate permutations', 'Expand known subdomains into candidate hostnames.', 'alterx -l {{file}} -silent -o /work/perms.txt', [FILE], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/alterx',
  },
  shuffledns: {
    about: 'Massdns wrapper for blazing-fast active subdomain brute forcing with built-in wildcard filtering.',
    when: ['Resolve huge alterx/wordlist subdomain lists reliably'],
    flags: [['-d', 'domain'], ['-w', 'wordlist'], ['-r', 'resolvers file'], ['-mode', 'bruteforce or resolve']],
    recipes: [
      R('Resolve candidate list', 'Filter live hosts from a permutation file.', 'shuffledns -d {{domain}} -list {{file}} -r /usr/share/seclists/Miscellaneous/dns-resolvers.txt -mode resolve -silent', [DOMAIN, FILE], 'active'),
    ],
    docs: 'https://github.com/projectdiscovery/shuffledns',
  },
  cdncheck: {
    about: 'Identifies IPs sitting behind CDNs, WAFs, or cloud providers so you avoid wasting port scans on Cloudflare edge nodes.',
    when: ['Separate origin IPs from CDN edges before nmap/naabu'],
    flags: [['-i', 'input host/IP'], ['-l', 'list file'], ['-exclude-cdn', 'output non-CDN hosts only']],
    recipes: [
      R('Filter out CDN hosts', 'Keep only direct/origin hosts from a target list.', 'cdncheck -l {{file}} -exclude-cdn -silent', [FILE], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/cdncheck',
  },
  uncover: {
    about: 'Unified search CLI across Shodan, Censys, FOFA, and ZoomEye using your API keys in ~/.config/uncover.',
    when: ['Passive internet asset discovery before touching the target'],
    flags: [['-q', 'search query'], ['-e', 'engine(s)'], ['-l', 'result limit'], ['-silent', 'hosts only']],
    recipes: [
      R('Query internet search engines', 'Pull exposed hosts for a query or org.', 'uncover -q {{query}} -l 50 -silent', [F('query', 'Query', { ph: 'org:"Example Corp"', required: true })], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/uncover',
  },
  asnmap: {
    about: 'Maps domains, org names, or IPs to owning ASNs and advertised CIDR ranges.',
    when: ['Define external network scope from a single company name or domain'],
    flags: [['-d', 'domain'], ['-org', 'organization'], ['-silent', 'CIDRs only']],
    recipes: [
      R('Map domain to CIDRs', 'Resolve ASN and IP ranges for a domain.', 'asnmap -d {{domain}} -silent', [DOMAIN], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/asnmap',
  },
  notify: {
    about: 'Streams tool output lines directly to Slack, Discord, Telegram, or custom webhooks during long scans.',
    when: ['Get pinged on your phone the second nuclei finds a critical hit'],
    flags: [['-silent', 'suppress banner'], ['-bulk', 'batch lines'], ['-id', 'provider config id']],
    recipes: [
      R('Send file lines to webhook', 'Pipe completed scan hits to configured provider.', 'cat {{file}} | notify -silent', [FILE], 'passive'),
    ],
    docs: 'https://github.com/projectdiscovery/notify',
  },
  autorecon: {
    about: 'Multi-threaded reconnaissance orchestrator that runs nmap and automatically dispatches service-specific scanners (HTTP, SMB, SNMP, SSH).',
    when: ['Comprehensive hands-off initial enumeration in CTF/lab environments'],
    flags: [['-o', 'output directory'], ['--only-scans-dir', 'skip extra subdirs']],
    recipes: [
      R('Auto-recon target', 'Full multi-threaded recon saved under /work/autorecon.', 'autorecon -o /work/autorecon {{target}}', [TARGET], 'intrusive'),
    ],
    docs: 'https://github.com/Tib3rius/AutoRecon',
  },

  // ----------------------------------------------------------------- osint ---
  spiderfoot: {
    about: 'Automated OSINT correlation platform querying 200+ public modules for domains, IPs, emails, leaks, and infrastructure links.',
    when: ['Deep visual OSINT mapping with a local web UI'],
    flags: [['-l', 'listen IP:port'], ['-s', 'CLI scan target'], ['-u', 'module set (all, footprint, passive)']],
    recipes: [
      R('Passive CLI scan', 'Run passive modules against a domain.', 'spiderfoot -s {{domain}} -u passive', [DOMAIN], 'passive'),
      R('Start loopback Web UI', 'Serve SpiderFoot locally on 127.0.0.1:5001.', 'spiderfoot -l 127.0.0.1:5001', [], 'passive', true),
    ],
    docs: 'https://github.com/smicallef/spiderfoot',
  },
  'recon-ng': {
    about: 'Modular Python reconnaissance framework modeled like Metasploit, storing discovered hosts, contacts, and domains in workspaces.',
    when: ['Structured multi-source external recon across engagements'],
    flags: [['-w', 'workspace name'], ['-r', 'resource script']],
    recipes: [
      R('Launch interactive console', 'Open recon-ng workspace prompt.', 'recon-ng', [], 'passive', true),
    ],
    docs: 'https://github.com/lanmaster53/recon-ng',
  },
  ghunt: {
    about: 'OSINT framework investigating public Google account artifacts from an email address, Gaia ID, or Drive link.',
    when: ['Authorized attribution or exposure checks on corporate Gmail accounts'],
    flags: [['login', 'store session cookie'], ['email', 'investigate email']],
    recipes: [
      R('Lookup email address', 'Inspect public Google profile artifacts (requires login).', 'ghunt email {{email}}', [F('email', 'Email', { ph: 'user@example.com', required: true })], 'passive'),
    ],
    docs: 'https://github.com/mxrch/GHunt',
  },
  metagoofil: {
    about: 'Downloads public documents (PDF, DOC, XLS, PPT) from a domain to extract author names, software versions, and internal paths.',
    when: ['Gather employee usernames and metadata leakage from public docs'],
    flags: [['-d', 'domain'], ['-t', 'file types'], ['-l', 'search limit'], ['-o', 'output folder']],
    recipes: [
      R('Harvest public PDFs/DOCs', 'Download up to 50 documents for metadata review.', 'metagoofil -d {{domain}} -t pdf,docx,xlsx -l 50 -n 20 -o /work/meta', [DOMAIN], 'passive'),
    ],
    docs: 'https://github.com/opsdisk/metagoofil',
  },
  socialscan: {
    about: 'Checks email and username availability accurately across major platforms with minimal false positives.',
    when: ['Fast low-noise verification of account presence across top services'],
    flags: [['--show-urls', 'print profile URLs'], ['--json', 'save JSON results']],
    recipes: [
      R('Check username/email', 'Verify availability across supported platforms.', 'socialscan {{query}} --show-urls', [F('query', 'Email or username', { ph: 'alice', required: true })], 'passive'),
    ],
    docs: 'https://github.com/iojw/socialscan',
  },
  photon: {
    about: 'Fast multi-threaded OSINT web crawler extracting URLs, emails, subdomains, social handles, JS files, and secret strings.',
    when: ['Map public content and leaked links from a single website quickly'],
    flags: [['-u', 'target URL'], ['-l', 'crawl depth'], ['--keys', 'hunt API keys'], ['-o', 'output folder']],
    recipes: [
      R('Crawl site + extract keys', 'Crawl depth 2 extracting links, emails, and keys.', 'photon -u {{url}} -l 2 --keys -o /work/photon', [URL_F], 'active'),
    ],
    docs: 'https://github.com/s0md3v/Photon',
  },
  whois: {
    about: 'Queries domain registrar and IP allocation registries to check ownership, ASN contacts, nameservers, and registration dates.',
    when: ['First passive check on any unfamiliar domain or IP address'],
    flags: [['-h', 'specific whois server']],
    recipes: [
      R('Domain/IP ownership lookup', 'Query registrar and nameserver details.', 'whois {{target}}', [TARGET], 'passive'),
    ],
    docs: 'https://www.rfc-editor.org/rfc/rfc3912',
  },
}
