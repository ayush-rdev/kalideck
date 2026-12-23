// Privacy: non-blocking egress path diagram, Tor SOCKS5 control, WireGuard, ProtonVPN, DNS.
import { useState } from 'react'
import { api, cx } from '../lib/api.js'
import { usePoll } from '../lib/hooks.js'
import Icon from '../components/Icon.jsx'
import { Card, Pill, Spinner, ErrorBox, Toggle, StatusDot, CodeBlock, useToast, SectionTitle } from '../components/ui.jsx'
import { useTerminals } from '../components/TerminalProvider.jsx'

export default function Privacy() {
  const [p, setP] = useState(null)
  const [err, setErr] = useState('')
  const [busy, setBusy] = useState('')
  const [vpnCountry, setVpnCountry] = useState('')
  const toast = useToast()
  const { openTerminal } = useTerminals()

  const load = async (refresh = false) => {
    try {
      setP(await api(`/api/privacy${refresh ? '?refresh=1&tor=1' : ''}`))
      setErr('')
    } catch (e) {
      if (e.status !== 401) setErr(e.message)
    }
  }

  // Faster poll while async IP check is running so UI updates smoothly without blocking.
  const checking = !!(p?.ip?.directChecking || p?.ip?.directIpv6Checking || p?.ip?.torChecking || p?.vpn?.checking)
  usePoll(() => load(false), checking ? 1000 : 12000)

  const act = async (action, params = {}, successMsg) => {
    setBusy(action)
    try {
      const r = await api('/api/privacy/action', { method: 'POST', body: { action, ...params } })
      if (r.ok === false) toast(r.error || 'Action failed', 'error')
      else if (successMsg) toast(successMsg, 'ok')
      await load(action === 'ip_check' || action === 'tor_ip_check')
      return r
    } catch (e) {
      toast(e.message, 'error')
      return { ok: false, error: e.message }
    } finally {
      setBusy('')
    }
  }

  if (!p && !err) {
    return (
      <div className="h-full grid place-items-center text-dim">
        <Spinner size={20} />
      </div>
    )
  }

  const ip = p?.ip?.direct || {}
  const ipv6 = p?.ip?.directIpv6 || {}
  const torIp = p?.ip?.tor || null
  const directChecking = !!p?.ip?.directChecking
  const torChecking = !!p?.ip?.torChecking
  const leaks = p?.leaks || []
  const vpn = p?.vpn || {}
  const wg = p?.wireguard || {}
  const tor = p?.tor || {}
  const vpnActive = !!(wg.active || vpn.connected)
  const routed = !!(p?.torRoute && tor.socksUp)

  return (
    <div className="h-full overflow-y-auto">
      <div className="p-4 lg:p-6 max-w-[1280px] mx-auto space-y-6 pb-10 fade-in">
        <div className="flex flex-wrap items-end justify-between gap-3 pb-3 border-b-2 border-line2">
          <div>
            <div className="font-mono text-[11px] text-stamp mb-1">§ 07 · Egress Control</div>
            <h1 className="text-[26px] font-semibold tracking-tight text-txt leading-none">Privacy</h1>
            <p className="text-[13px] text-dim mt-1.5">
              Tor SOCKS5 routing, WireGuard tunnels, ProtonVPN, and DNS resolvers
            </p>
          </div>
          <button className="btn" disabled={busy !== ''} onClick={() => load(true)}>
            {checking ? <Spinner size={13} /> : <Icon name="refresh" size={14} />}
            Re-check egress
          </button>
        </div>

        {err && <ErrorBox onRetry={() => load()}>{err}</ErrorBox>}

        {/* Signature moment: live 4-hop egress schematic */}
        <Card className="p-5">
          <SectionTitle
            index="I."
            right={
              <Pill kind={routed ? 'ok' : vpnActive ? 'info' : 'neutral'}>
                {routed ? 'Tor + ' + (vpnActive ? 'VPN' : 'Direct') : vpnActive ? 'VPN egress' : 'Direct egress'}
              </Pill>
            }
          >
            Egress schematic
          </SectionTitle>
          <div className="grid grid-cols-1 sm:grid-cols-2 md:grid-cols-[1fr_auto_1fr_auto_1fr_auto_1fr] gap-2.5 items-stretch">
            <HopCard
              step="01"
              title="Local host"
              detail={tor.mode === 'docker' ? 'kali-lab container' : 'Native process'}
              active
            />
            <span className="hidden md:grid place-items-center font-mono text-[13px] text-dim select-none" aria-hidden="true">→</span>
            <HopCard
              step="02"
              title="VPN layer"
              detail={wg.active ? 'WireGuard tunnel up' : vpn.connected ? vpn.server || 'ProtonVPN up' : 'Bypassed'}
              active={vpnActive}
            />
            <span className="hidden md:grid place-items-center font-mono text-[13px] text-dim select-none" aria-hidden="true">→</span>
            <HopCard
              step="03"
              title="Tor SOCKS5"
              detail={tor.socksUp ? `127.0.0.1:${tor.socksPort || 9050}` : 'Stopped'}
              active={!!tor.socksUp}
              dimmed={!p?.torRoute && !!tor.socksUp}
            />
            <span className="hidden md:grid place-items-center font-mono text-[13px] text-dim select-none" aria-hidden="true">→</span>
            <HopCard
              step="04"
              title="Exit IP"
              detail={
                routed
                  ? torIp?.ip || (torChecking ? 'Checking Tor...' : 'Pending')
                  : ip.ip || (directChecking ? 'Checking...' : ip.error || 'Unavailable')
              }
              active={routed ? !!torIp?.ip : !!ip.ip}
              mono
            />
          </div>
        </Card>

        {/* Public IP + Tor daemon */}
        <div className="grid grid-cols-1 lg:grid-cols-3 gap-4">
          <Card className="lg:col-span-2 flex flex-col justify-between gap-4">
            <div>
              <SectionTitle
                right={directChecking ? <span className="text-[12px] text-dim flex items-center gap-1.5"><Spinner size={12} /> Checking</span> : <Pill kind="neutral">Direct</Pill>}
              >
                Public IP
              </SectionTitle>
              <div className="text-[28px] font-medium font-mono tnum text-txt leading-tight">
                {ip.ip ? ip.ip : ip.error ? <span className="text-[15px] text-stamp">{ip.error}</span> : directChecking ? 'Resolving...' : 'Not checked'}
              </div>
              <div className="text-[13px] text-dim mt-1.5">
                {[ip.city, ip.region, ip.country].filter(Boolean).join(', ') || 'Location unavailable'}
                {ip.org ? ` · ${ip.org}` : ''}
              </div>
              {ipv6.exposed && ipv6.ip && (
                <div className="mt-2 font-mono text-[12px] text-stamp break-all">
                  IPv6 exposed: {ipv6.ip}
                </div>
              )}
            </div>

            <div className="pt-4 border-t border-line flex flex-wrap items-center justify-between gap-3">
              <div className="min-w-0">
                <div className="label mb-1">Tor exit IP</div>
                <div className="font-mono text-[16px] tnum">
                  {tor.socksUp ? (
                    torIp?.ip ? (
                      <span className="text-accent">{torIp.ip}{torIp.isTor ? ' (verified Tor exit)' : ''}</span>
                    ) : torIp?.error ? (
                      <span className="text-stamp text-[13px]">{torIp.error}</span>
                    ) : (
                      <span className="text-dim text-[13px]">{torChecking ? 'Checking via SOCKS5...' : 'Not checked yet'}</span>
                    )
                  ) : (
                    <span className="text-dim text-[13px]">Start Tor daemon to verify</span>
                  )}
                </div>
              </div>
              <button
                className="btn"
                disabled={!tor.socksUp || busy !== ''}
                onClick={() => act('tor_ip_check', {}, null)}
              >
                {busy === 'tor_ip_check' ? <Spinner size={13} /> : <Icon name="globe" size={14} />}
                Check via Tor
              </button>
            </div>
          </Card>

          <Card className="flex flex-col justify-between gap-4">
            <div>
              <SectionTitle right={<span className="font-mono text-[12px] text-dim tnum">127.0.0.1:{tor.socksPort || 9050}</span>}>
                Tor daemon
              </SectionTitle>
              <div className="flex items-center gap-2.5 mb-2">
                <StatusDot on={!!tor.socksUp} />
                <span className="text-[16px] font-medium text-txt">
                  {tor.socksUp ? 'Running' : 'Stopped'}
                </span>
              </div>
              <p className="text-[12.5px] text-dim leading-relaxed">
                {tor.mode === 'docker'
                  ? 'Runs inside kali-lab with host networking so port 9050 stays loopback-reachable.'
                  : 'Runs locally on loopback (127.0.0.1:9050) with an RFC 1928 SOCKS5 check.'}
              </p>
            </div>

            <div className="space-y-3">
              {!tor.socksUp ? (
                <button
                  className="btn btn-primary w-full"
                  disabled={busy !== ''}
                  onClick={() => act('tor_start', {}, 'Tor started')}
                >
                  {busy === 'tor_start' ? <Spinner size={13} /> : <Icon name="play" size={13} />}
                  Start Tor
                </button>
              ) : (
                <button
                  className="btn btn-danger w-full"
                  disabled={busy !== ''}
                  onClick={() => act('tor_stop', {}, 'Tor stopped')}
                >
                  {busy === 'tor_stop' ? <Spinner size={13} /> : <Icon name="stop" size={13} />}
                  Stop Tor
                </button>
              )}
              <div className="flex flex-wrap items-center gap-3 text-[12px] font-mono text-dim">
                <span className="inline-flex items-center gap-1.5">
                  <StatusDot on={!!p?.tools?.tor} />
                  tor {p?.tools?.tor ? 'ok' : 'missing'}
                </span>
                <span className="inline-flex items-center gap-1.5">
                  <StatusDot on={!!p?.tools?.proxychains} />
                  proxychains {p?.tools?.proxychains ? 'ok' : 'missing'}
                </span>
              </div>
            </div>
          </Card>
        </div>

        {/* Proxy routing toggle */}
        <Card>
          <SectionTitle
            right={<Pill kind={p?.torRoute ? 'ok' : 'neutral'}>{p?.torRoute ? 'Enabled' : 'Disabled'}</Pill>}
          >
            Proxy routing
          </SectionTitle>
          <Toggle
            checked={!!p?.torRoute}
            onChange={(v) =>
              act(v ? 'route_on' : 'route_off', {}, v ? 'Quick runs routed through Tor' : 'Direct routing restored')
            }
            label="Route runbook and tool executions through Tor"
            hint="Prefixes commands run from Tools and Runbooks with proxychains4 -q. Interactive terminals remain direct unless you invoke proxychains yourself."
          />
          <div className="mt-4 font-mono text-[12px] bg-ink border border-line2 rounded-[2px] px-3.5 py-2.5 text-sec break-all">
            <span className="text-dim">$ </span>
            {p?.torRoute ? <><span className="text-accent">proxychains4 -q</span> nmap -sT -Pn target</> : 'nmap -sV target'}
          </div>
          {p?.torRoute && !tor.socksUp && (
            <div className="mt-2.5 text-[12.5px] text-warn flex items-center gap-2">
              <Icon name="alert" size={14} className="shrink-0" />
              Tor is currently stopped — routed runs will fail until started
            </div>
          )}
        </Card>

        {/* WireGuard + ProtonVPN side-by-side */}
        <div className="grid grid-cols-1 lg:grid-cols-2 gap-4">
          <Card className="space-y-3">
            <SectionTitle right={<Pill kind={wg.active ? 'ok' : 'neutral'}>{wg.active ? 'Up' : 'Down'}</Pill>}>
              WireGuard
            </SectionTitle>
            {wg.interfaces?.length ? (
              <div className="space-y-2">
                {wg.interfaces.map((i) => (
                  <div key={i.name} className="flex items-center gap-3 bg-ink border border-line rounded-[2px] px-3.5 py-2.5">
                    <StatusDot on={i.up} />
                    <span className="font-mono text-[13px] text-txt flex-1 truncate">{i.name}</span>
                    <button
                      className={cx('btn !h-7 text-[12px]', i.up && 'btn-danger')}
                      disabled={busy !== ''}
                      onClick={() => act(i.up ? 'wg_down' : 'wg_up', { name: i.name }, i.up ? 'Tunnel down' : 'Tunnel up')}
                    >
                      {busy === (i.up ? 'wg_down' : 'wg_up') ? <Spinner size={12} /> : <Icon name={i.up ? 'stop' : 'play'} size={12} />}
                      {i.up ? 'Down' : 'Up'}
                    </button>
                  </div>
                ))}
              </div>
            ) : (
              <p className="text-[13px] text-dim leading-relaxed">
                No <code className="font-mono text-sec">wg-*</code> interface active in <code className="font-mono text-sec">/sys/class/net</code>.
                Keys never leave the kernel — only interface names and state are inspected.
              </p>
            )}
            <div className="text-[12px] text-dim">
              Toggling requires the scoped sudoers wrapper from <code className="font-mono text-sec">kali-deck/setup-sudo.sh</code>
            </div>
          </Card>

          <Card className="space-y-3">
            <SectionTitle
              right={
                <Pill kind={!vpn.available ? 'neutral' : vpn.connected ? 'ok' : 'warn'}>
                  {!vpn.available ? 'Not installed' : vpn.connected ? 'Connected' : vpn.initialized ? 'Disconnected' : 'Not initialized'}
                </Pill>
              }
            >
              ProtonVPN
            </SectionTitle>
            {vpn.connected ? (
              <div className="flex flex-wrap items-center gap-6 py-1">
                <div>
                  <div className="label">Server</div>
                  <div className="font-mono text-[14px] text-txt mt-0.5">{vpn.server || '-'}</div>
                </div>
                {vpn.ip && (
                  <div>
                    <div className="label">Exit IP</div>
                    <div className="font-mono text-[14px] text-accent tnum mt-0.5">{vpn.ip}</div>
                  </div>
                )}
                {vpn.protocol && (
                  <div>
                    <div className="label">Protocol</div>
                    <div className="font-mono text-[14px] text-txt mt-0.5">{vpn.protocol}</div>
                  </div>
                )}
              </div>
            ) : (
              <p className="text-[13px] text-dim leading-relaxed">
                {vpn.available
                  ? vpn.initialized
                    ? 'Ready to connect via the host CLI.'
                    : 'CLI detected. Initialize once inside a terminal using your credentials.'
                  : 'protonvpn CLI not detected on this host.'}
              </p>
            )}

            <div className="flex flex-wrap items-center gap-2">
              {vpn.available && !vpn.initialized && (
                <button
                  className="btn btn-primary"
                  onClick={() => openTerminal({ title: 'protonvpn init', preset: 'cmd', cmd: 'protonvpn init' })}
                >
                  <Icon name="terminal" size={14} />
                  Initialize in terminal
                </button>
              )}
              {vpn.initialized && vpn.connected && (
                <button
                  className="btn btn-danger"
                  disabled={busy !== ''}
                  onClick={() => act('vpn_disconnect', {}, 'Disconnect requested')}
                >
                  {busy === 'vpn_disconnect' ? <Spinner size={13} /> : <Icon name="power" size={13} />}
                  Disconnect
                </button>
              )}
              {vpn.initialized && !vpn.connected && (
                <>
                  <button
                    className="btn btn-primary"
                    disabled={busy !== ''}
                    onClick={() => act('vpn_connect', { mode: 'fastest' }, 'Connect requested')}
                  >
                    Fastest
                  </button>
                  <button
                    className="btn"
                    disabled={busy !== ''}
                    onClick={() => act('vpn_connect', { mode: 'random' }, 'Connect requested')}
                  >
                    Random
                  </button>
                  <input
                    className="input !w-14 !h-8 text-center font-mono uppercase"
                    placeholder="US"
                    maxLength={2}
                    value={vpnCountry}
                    onChange={(e) => setVpnCountry(e.target.value.replace(/[^a-zA-Z]/g, '').toUpperCase())}
                  />
                  <button
                    className="btn"
                    disabled={busy !== '' || vpnCountry.length !== 2}
                    onClick={() => act('vpn_connect', { mode: 'country', cc: vpnCountry }, 'Connect requested')}
                  >
                    Connect CC
                  </button>
                </>
              )}
            </div>
          </Card>
        </div>

        {/* DNS + Security posture */}
        <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
          <Card>
            <SectionTitle>System DNS resolvers</SectionTitle>
            {(p?.dns || []).length > 0 ? (
              <div className="space-y-1.5">
                {p.dns.map((d) => (
                  <div key={d} className="font-mono text-[13px] tnum bg-ink border border-line rounded-[2px] px-3 py-2 text-sec">
                    {d}
                  </div>
                ))}
              </div>
            ) : (
              <div className="text-[13px] text-dim">No resolvers readable in /etc/resolv.conf</div>
            )}
          </Card>

          <Card>
            <SectionTitle>Security posture</SectionTitle>
            <ul className="space-y-2 text-[13px] text-sec leading-relaxed">
              <li className="flex gap-2.5">
                <Icon name="check" size={15} className="text-accent mt-0.5 shrink-0" />
                <span>HttpOnly + SameSite=Strict cookies with SHA-256 hashed session IDs and CSRF headers</span>
              </li>
              <li className="flex gap-2.5">
                <Icon name="check" size={15} className="text-accent mt-0.5 shrink-0" />
                <span>Tor-routed Quick Runs fail closed if proxychains4 is absent or raw-socket flags are used</span>
              </li>
              <li className="flex gap-2.5">
                <Icon name="alert" size={15} className="text-warn mt-0.5 shrink-0" />
                <span>Plain HTTP binds loopback by default — terminate TLS via Tailscale Serve or SSH tunnel</span>
              </li>
            </ul>
          </Card>
        </div>

        {/* Live leak audit + safe Internet commands */}
        <div className="grid grid-cols-1 lg:grid-cols-2 gap-4">
          <Card className="space-y-3">
            <SectionTitle index="II." right={<Pill kind={leaks.some((l) => l.severity === 'high') ? 'danger' : leaks.some((l) => l.severity === 'warn') ? 'warn' : 'ok'}>{leaks.length} checks</Pill>}>
              Leak &amp; exposure audit
            </SectionTitle>
            <div className="space-y-2">
              {leaks.map((l) => (
                <div
                  key={l.id}
                  className={cx(
                    'border rounded-[2px] px-3 py-2 space-y-0.5',
                    l.severity === 'high'
                      ? 'border-stamp/50 bg-stamp/10'
                      : l.severity === 'warn'
                        ? 'border-warn/40 bg-warn/5'
                        : l.severity === 'ok'
                          ? 'border-accent/40 bg-accent/5'
                          : 'border-line bg-ink/40'
                  )}
                >
                  <div className="flex items-center gap-2">
                    <Pill kind={l.severity === 'high' ? 'danger' : l.severity === 'warn' ? 'warn' : l.severity === 'ok' ? 'ok' : 'neutral'}>
                      {l.severity}
                    </Pill>
                    <span className="text-[13px] font-semibold text-txt">{l.title}</span>
                  </div>
                  <p className="text-[12.5px] text-sec leading-snug">{l.detail}</p>
                </div>
              ))}
            </div>
          </Card>

          <Card className="space-y-3">
            <SectionTitle index="III.">Safe Internet routing commands</SectionTitle>
            <p className="text-[13px] text-dim leading-relaxed">
              For Internet targets, <code className="font-mono text-sec">proxychains4</code> only intercepts dynamically linked TCP. Pass native SOCKS5h flags to Go tools and use TCP-connect scans. For OS-wide anonymity, run inside a dedicated kill-switched VPN VM, Whonix, or Tails.
            </p>
            <div className="space-y-2">
              <div className="label">Verify Tor exit + remote DNS (socks5h)</div>
              <CodeBlock>curl --socks5-hostname 127.0.0.1:9050 https://check.torproject.org/api/ip</CodeBlock>
              <div className="label pt-1">TCP-connect scan (never -sS / UDP / ICMP)</div>
              <CodeBlock>proxychains4 -q nmap -sT -Pn -p 80,443 target.example</CodeBlock>
              <div className="label pt-1">Static Go tools (bypass LD_PRELOAD)</div>
              <CodeBlock>nuclei -proxy socks5://127.0.0.1:9050 -u https://target.example</CodeBlock>
            </div>
          </Card>
        </div>
      </div>
    </div>
  )
}

function HopCard({ step, title, detail, active, dimmed, mono }) {
  return (
    <div
      className={cx(
        'rounded-[2px] border px-3.5 py-3 flex flex-col justify-between gap-2 transition-colors',
        active && !dimmed ? 'border-line2 bg-panel2/70' : 'border-line bg-ink/50'
      )}
    >
      <div className="flex items-center gap-2">
        <StatusDot on={active} tone={dimmed ? 'warn' : 'ok'} />
        <span className="font-mono text-[10.5px] text-stamp">{step}</span>
        <span className="text-[12.5px] font-semibold text-sec">{title}</span>
      </div>
      <div className={cx('text-[13px] truncate', mono ? 'font-mono tnum' : '', active ? 'text-txt' : 'text-dim')}>
        {detail}
      </div>
    </div>
  )
}
