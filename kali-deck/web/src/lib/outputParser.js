// Intelligent output interpreter: converts raw ANSI tool output into
// clear, structured summaries, tables, key findings, and next steps.

const ANSI_RE = /\x1b\[[0-9;?]*[A-Za-z]/g
export const stripAnsi = (s) => String(s || '').replace(ANSI_RE, '')

export function explainExitCode(code, status) {
  if (status === 'aborted' || code === 130) {
    return { tone: 'warn', title: 'Halted by operator', detail: 'Execution was terminated before completion.' }
  }
  if (status === 'running') {
    return { tone: 'neutral', title: 'In progress', detail: 'Streaming live output from the apparatus.' }
  }
  if (code === 0) {
    return { tone: 'ok', title: 'Completed normally (exit 0)', detail: 'Command finished without error.' }
  }
  if (code === 1) {
    return { tone: 'warn', title: 'Finished with warnings or no matches (exit 1)', detail: 'Many scanners exit 1 when nothing matched or a minor warning occurred.' }
  }
  if (code === 2) {
    return { tone: 'danger', title: 'Invalid arguments (exit 2)', detail: 'Check required inputs and flags in the recipe.' }
  }
  if (code === 124) {
    return { tone: 'warn', title: 'Timed out (exit 124)', detail: 'The command exceeded its deadline. Narrow the target scope or port range.' }
  }
  if (code === 126) {
    return { tone: 'danger', title: 'Permission denied (exit 126)', detail: 'The binary exists but lacks execute permission or requires elevated rights.' }
  }
  if (code === 127) {
    return { tone: 'danger', title: 'Binary not found (exit 127)', detail: 'Install this tool from § 03 Instruments or start the kali-lab container.' }
  }
  return { tone: 'danger', title: `Exited with status ${code ?? 'unknown'}`, detail: 'Inspect the highlighted error lines or switch to Raw output.' }
}

function unique(arr, limit = 40) {
  const seen = new Set()
  const out = []
  for (const x of arr) {
    const v = String(x).trim()
    if (!v || seen.has(v)) continue
    seen.add(v)
    out.push(v)
    if (out.length >= limit) break
  }
  return out
}

export function analyzeOutput(lines, { exitCode = null, status = 'done', hint = '' } = {}) {
  const cleanLines = (lines || []).map(stripAnsi)
  const text = cleanLines.join('\n')
  const nonEmpty = cleanLines.map((l) => l.trim()).filter(Boolean)
  const exit = explainExitCode(exitCode, status)
  const h = String(hint || '').toLowerCase()

  const summary = {
    kind: 'generic',
    exit,
    stats: [
      { label: 'Lines', value: nonEmpty.length },
    ],
    tables: [],
    findings: [],
    kv: [],
    lists: [],
    errors: [],
    nextSteps: [],
  }

  // 1. Nmap / Rustscan port table
  const portRows = []
  let nmapHost = ''
  let serviceInfo = ''
  for (const raw of cleanLines) {
    const hm = raw.match(/Nmap scan report for (.+)/i)
    if (hm) nmapHost = hm[1].trim()
    const sim = raw.match(/^Service Info:\s*(.+)$/i)
    if (sim) serviceInfo = sim[1].trim()
    const pm = raw.match(/^\s*(\d{1,5})\/(tcp|udp)\s+(open|filtered|closed|open\|filtered)\s+(\S+)(?:\s+(.*))?$/i)
    if (pm) {
      portRows.push({
        port: `${pm[1]}/${pm[2]}`,
        num: Number(pm[1]),
        state: pm[3].toLowerCase(),
        service: pm[4],
        version: (pm[5] || '').trim(),
      })
    }
  }
  if (portRows.length > 0) {
    summary.kind = 'ports'
    const open = portRows.filter((p) => p.state.includes('open'))
    summary.stats.push(
      { label: 'Open ports', value: open.length, accent: open.length > 0 },
      { label: 'Total entries', value: portRows.length }
    )
    if (nmapHost) summary.kv.push({ k: 'Target', v: nmapHost })
    if (serviceInfo) summary.kv.push({ k: 'Service Info', v: serviceInfo })
    summary.tables.push({
      title: 'Discovered ports',
      columns: ['Port', 'State', 'Service', 'Version'],
      rows: portRows.map((p) => [p.port, p.state, p.service, p.version || '—']),
    })
    const openNums = open.map((p) => p.num)
    const missingVersions = open.length > 0 && open.every((p) => !p.version)
    if (missingVersions) {
      const targetIp = (nmapHost.match(/\(([^)]+)\)/)?.[1] || nmapHost || '<target>').trim()
      summary.nextSteps.push(`No service versions probed: run nmap -Pn -sV -p ${openNums.join(',')} ${targetIp} to fingerprint open services.`)
    }
    const nums = new Set(openNums)
    const hasHttp = open.some((p) => /http|ssl|tls/i.test(`${p.service} ${p.version}`)) ||
      nums.has(80) || nums.has(443) || nums.has(3000) || nums.has(8080) || nums.has(8088) || nums.has(8443)
    if (hasHttp) {
      summary.nextSteps.push('Web/HTTP-like service detected: probe headers with curl -sI or httpx, then enumerate paths with ffuf or check CVEs with nuclei.')
    }
    if (nums.has(445) || nums.has(139)) {
      summary.nextSteps.push('SMB detected (139/445): inspect shares using smbclient -N or enum4linux-ng.')
    }
    if (nums.has(22)) {
      summary.nextSteps.push('SSH detected (22): verify banner/version and confirm key-only authentication.')
    }
    if (nums.has(53)) {
      summary.nextSteps.push('DNS detected (53): test record enumeration and AXFR posture with dig or dnsrecon.')
    }
    if (nums.has(161)) {
      summary.nextSteps.push('SNMP detected (161): verify default community strings with onesixtyone/snmpwalk.')
    }
    if (nums.has(3389)) {
      summary.nextSteps.push('RDP detected (3389): confirm NLA enforcement and restricted network scope.')
    }
  }

  // 2. Nuclei / Trivy / Grype / Semgrep / Bandit findings
  const sevCounts = { critical: 0, high: 0, medium: 0, low: 0, info: 0 }
  for (const l of nonEmpty) {
    const nm = l.match(/\[(critical|high|medium|low|info)\]/i)
    if (nm) {
      const s = nm[1].toLowerCase()
      sevCounts[s] += 1
      summary.findings.push({ severity: s, text: l.slice(0, 180) })
    } else if (/\b(CRITICAL|HIGH|MEDIUM|LOW)\b/.test(l) && /(CVE-\d{4}-\d+|severity|issue:|test id:)/i.test(l)) {
      const sm = l.match(/\b(CRITICAL|HIGH|MEDIUM|LOW)\b/i)
      const s = sm[1].toLowerCase()
      sevCounts[s] += 1
      summary.findings.push({ severity: s, text: l.slice(0, 180) })
    }
  }
  const totalSev = Object.values(sevCounts).reduce((a, b) => a + b, 0)
  if (totalSev > 0) {
    if (summary.kind === 'generic') summary.kind = 'findings'
    summary.stats.push({ label: 'Findings', value: totalSev, accent: sevCounts.critical + sevCounts.high > 0 })
    if (sevCounts.critical) summary.stats.push({ label: 'Critical', value: sevCounts.critical, tone: 'danger' })
    if (sevCounts.high) summary.stats.push({ label: 'High', value: sevCounts.high, tone: 'danger' })
    if (sevCounts.medium) summary.stats.push({ label: 'Medium', value: sevCounts.medium, tone: 'warn' })
  }

  // 3. HTTP probes / directory discovery (httpx, gobuster, ffuf, dirsearch, curl)
  const httpRows = []
  for (const l of nonEmpty) {
    const m = l.match(/(https?:\/\/[^\s]+).*?[\[\(]\s*([1-5]\d{2})\s*[\]\)]/)
    if (m) {
      const titleMatch = l.match(/\[([^\]\d][^\]]{1,60})\]\s*$/)
      httpRows.push([m[2], m[1], titleMatch ? titleMatch[1] : '—'])
      continue
    }
    const gm = l.match(/^(\/\S+)\s+\(Status:\s*([1-5]\d{2})\)/i)
    if (gm) {
      httpRows.push([gm[2], gm[1], '—'])
    }
  }
  if (httpRows.length > 0 && summary.tables.length === 0) {
    summary.kind = 'http'
    summary.stats.push({ label: 'HTTP hits', value: httpRows.length, accent: true })
    summary.tables.push({
      title: 'HTTP responses',
      columns: ['Status', 'Endpoint', 'Title'],
      rows: httpRows.slice(0, 80),
    })
    summary.nextSteps.push('Inspect interesting 200/401/403 paths and test high-value endpoints with nuclei or ffuf.')
  }

  // 4. WHOIS key-value extraction
  if (h.includes('whois') || /Domain Name:|Registrar:|Name Server:/i.test(text)) {
    const keys = ['Domain Name', 'Registrar', 'Creation Date', 'Registry Expiry Date', 'Updated Date', 'OrgName', 'Country', 'NetRange', 'CIDR']
    for (const k of keys) {
      const re = new RegExp(`^\\s*${k}:\\s*(.+)$`, 'im')
      const m = text.match(re)
      if (m) summary.kv.push({ k, v: m[1].trim() })
    }
    const ns = unique(
      [...text.matchAll(/^\s*Name Server:\s*(.+)$/gim)].map((m) => m[1].trim()),
      10
    )
    if (ns.length) summary.lists.push({ title: 'Nameservers', items: ns })
    if (summary.kv.length) {
      summary.kind = 'whois'
      summary.nextSteps.push('Pivot to DNS enumeration using dig/dnsrecon or passive subdomains via subfinder.')
    }
  }

  // 5. Generic entity extraction (IPv4s, URLs, emails, CVEs, hostnames)
  const ips = unique(text.match(/\b(?:\d{1,3}\.){3}\d{1,3}\b/g) || [], 30).filter((ip) =>
    ip.split('.').every((n) => Number(n) <= 255)
  )
  const urls = unique(text.match(/https?:\/\/[^\s"'<>)]+/g) || [], 30).filter(
    (u) => !/^https?:\/\/(?:www\.)?(?:nmap\.org|wireshark\.org|github\.com\/projectdiscovery|nuclei\.projectdiscovery\.io)\b/i.test(u)
  )
  const emails = unique(text.match(/[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}/g) || [], 20)
  const cves = unique(text.match(/CVE-\d{4}-\d{4,7}/gi) || [], 25)

  if (ips.length) {
    summary.stats.push({ label: 'IPs', value: ips.length })
    summary.lists.push({ title: 'IPv4 addresses', items: ips })
  }
  if (urls.length && summary.kind !== 'http') {
    summary.stats.push({ label: 'URLs', value: urls.length })
    summary.lists.push({ title: 'URLs', items: urls })
  }
  if (emails.length) {
    summary.lists.push({ title: 'Emails', items: emails })
  }
  if (cves.length) {
    summary.lists.push({ title: 'Referenced CVEs', items: cves })
    summary.nextSteps.push('Look up local exploit proofs or patches with searchsploit / grype.')
  }

  // 6. Highlight errors & warnings cleanly
  summary.errors = unique(
    nonEmpty.filter((l) =>
      /\b(error|failed|fatal|permission denied|not found|timed out|refused|traceback|cannot|denied)\b/i.test(l)
    ),
    8
  )

  if (summary.nextSteps.length === 0) {
    if (exitCode === 127) {
      summary.nextSteps.push('Install the missing binary in § 03 Instruments or start the kali-lab Docker stack.')
    } else if (exitCode === 0 && nonEmpty.length === 0) {
      summary.nextSteps.push('No output returned — the target may have produced zero matches or redirected results to a file.')
    } else if (exitCode === 0) {
      summary.nextSteps.push('Review key items above, click Save to archive this output in Loot, or inspect Raw for exact ANSI output.')
    }
  }

  // Plain-text markdown summary for 1-click Copy Summary
  const md = [
    `# Output Summary`,
    `Status: ${exit.title}`,
    summary.stats.map((s) => `${s.label}: ${s.value}`).join(' | '),
  ]
  if (summary.tables.length) {
    for (const tbl of summary.tables) {
      md.push(`\n## ${tbl.title}`)
      for (const r of tbl.rows.slice(0, 40)) md.push(`- ${r.join(' | ')}`)
    }
  }
  if (summary.kv.length) {
    md.push(`\n## Key Fields`)
    for (const pair of summary.kv) md.push(`- ${pair.k}: ${pair.v}`)
  }
  if (summary.findings.length) {
    md.push(`\n## Findings`)
    for (const f of summary.findings.slice(0, 40)) md.push(`- [${f.severity.toUpperCase()}] ${f.text}`)
  }
  if (summary.nextSteps.length) {
    md.push(`\n## Recommended Next Steps`)
    for (const ns of summary.nextSteps) md.push(`- ${ns}`)
  }
  summary.markdown = md.join('\n')
  summary.rawPreview = nonEmpty.slice(0, 24).join('\n')
  return summary
}
