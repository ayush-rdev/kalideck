// § 01 Overview: ruled host telemetry plates, active services, and quick dispatch.
import { useState } from 'react'
import { api, fmtBytes, fmtRate, fmtDuration } from '../lib/api.js'
import { usePoll, go } from '../lib/hooks.js'
import Icon from '../components/Icon.jsx'
import { Card, Meter, StatusDot, Pill, Spinner, ErrorBox, SectionTitle } from '../components/ui.jsx'
import { useTerminals } from '../components/TerminalProvider.jsx'
import { RUNBOOKS } from '../lib/runbooks.js'

export default function Dashboard() {
  const [sys, setSys] = useState(null)
  const [err, setErr] = useState('')
  const { openTerminal } = useTerminals()

  usePoll(async () => {
    try {
      setSys(await api('/api/system'))
      setErr('')
    } catch (e) {
      if (e.status !== 401) setErr(e.message)
    }
  }, 3000)

  if (!sys && !err) {
    return (
      <div className="h-full grid place-items-center text-dim">
        <Spinner size={20} />
      </div>
    )
  }

  const host = sys?.host || {}
  const cpu = sys?.cpu || {}
  const mem = sys?.mem || {}
  const memUsed = Math.max(0, (mem.total || 0) - (mem.available || 0))
  const memPct = mem.total ? Math.round((memUsed / mem.total) * 100) : 0
  const swapUsed = Math.max(0, (mem.swapTotal || 0) - (mem.swapFree || 0))
  const swapPct = mem.swapTotal ? Math.round((swapUsed / mem.swapTotal) * 100) : 0
  const docker = sys?.docker || {}
  const services = sys?.servicesInfo || []
  const primaryDisk = (sys?.disks || [])[0]
  const load = (cpu.load || []).map((l) => Number(l || 0).toFixed(2))

  return (
    <div className="h-full overflow-y-auto">
      <div className="p-4 lg:p-6 max-w-[1440px] mx-auto space-y-6 pb-10 fade-in">
        {/* Ruled monograph header */}
        <div className="flex flex-wrap items-end justify-between gap-3 pb-3 border-b-2 border-line2">
          <div>
            <div className="font-mono text-[11px] text-stamp mb-1">§ 01 · System Ledger</div>
            <h1 className="text-[26px] font-semibold tracking-tight text-txt leading-none">Overview</h1>
            <p className="text-[12.5px] text-dim mt-1.5 font-mono tnum">
              {host.hostname || 'host'} · {host.os || 'linux'}/{host.arch || 'unknown'} · up {fmtDuration(host.uptime)}
            </p>
          </div>
          <div className="flex items-center gap-2 flex-wrap">
            <Pill kind="neutral">
              <StatusDot on tone={host.mode === 'docker' ? 'ok' : 'warn'} />
              {host.mode === 'docker' ? `docker · ${host.container || 'kali-lab'}` : 'native pty'}
            </Pill>
            <button
              className="btn btn-primary"
              onClick={() => openTerminal({ title: 'shell', preset: 'shell' })}
            >
              <Icon name="terminal" size={14} />
              Open terminal
            </button>
          </div>
        </div>

        {err && <ErrorBox onRetry={() => setErr('')}>{err}</ErrorBox>}

        {/* 4 equal-height ruled telemetry plates */}
        <div className="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-4 gap-3 sm:gap-4">
          <Card className="flex flex-col justify-between gap-3 !p-4">
            <div className="flex items-center justify-between">
              <span className="label">Processor</span>
              <span className="text-[11.5px] font-mono text-dim tnum">{cpu.cores || 1} cores</span>
            </div>
            <div className="text-[30px] font-semibold leading-none font-mono tnum text-txt">
              {cpu.pct ?? 0}
              <span className="text-[15px] text-dim ml-0.5">%</span>
            </div>
            <div className="space-y-2">
              <Meter pct={cpu.pct ?? 0} />
              <div className="text-[11.5px] text-dim font-mono tnum">
                Load {load.length ? load.join(' · ') : 'n/a'}
              </div>
            </div>
          </Card>

          <Card className="flex flex-col justify-between gap-3 !p-4">
            <div className="flex items-center justify-between">
              <span className="label">Memory</span>
              <span className="text-[11.5px] font-mono text-dim tnum">{memPct}%</span>
            </div>
            <div className="text-[28px] font-semibold leading-none font-mono tnum text-txt">
              {fmtBytes(memUsed)}
              <span className="text-[13px] text-dim ml-1.5 font-normal">/ {fmtBytes(mem.total)}</span>
            </div>
            <div className="space-y-2">
              <Meter pct={memPct} />
              <div className="text-[11.5px] text-dim font-mono tnum">
                {mem.swapTotal ? `Swap ${fmtBytes(swapUsed)} (${swapPct}%)` : `${fmtBytes(mem.available)} free`}
              </div>
            </div>
          </Card>

          <Card className="flex flex-col justify-between gap-3 !p-4">
            <div className="flex items-center justify-between">
              <span className="label">Storage</span>
              <span className="text-[11.5px] font-mono text-dim tnum">{primaryDisk?.path || '/'}</span>
            </div>
            <div className="text-[30px] font-semibold leading-none font-mono tnum text-txt">
              {primaryDisk ? primaryDisk.pct : 0}
              <span className="text-[15px] text-dim ml-0.5">%</span>
            </div>
            <div className="space-y-2">
              <Meter pct={primaryDisk?.pct ?? 0} />
              <div className="text-[11.5px] text-dim font-mono tnum">
                {primaryDisk ? `${fmtBytes(primaryDisk.used)} of ${fmtBytes(primaryDisk.total)}` : 'Unavailable'}
              </div>
            </div>
          </Card>

          <Card className="flex flex-col justify-between gap-3 !p-4">
            <div className="flex items-center justify-between">
              <span className="label">Network</span>
              <span className="text-[11.5px] font-mono text-dim">Live</span>
            </div>
            <div className="grid grid-cols-2 gap-3">
              <div>
                <div className="font-mono text-[10.5px] text-dim">Rx rate</div>
                <div className="text-[18px] font-semibold font-mono tnum text-txt mt-0.5">
                  {fmtRate(sys?.net?.rxRate)}
                </div>
              </div>
              <div>
                <div className="font-mono text-[10.5px] text-dim">Tx rate</div>
                <div className="text-[18px] font-semibold font-mono tnum text-txt mt-0.5">
                  {fmtRate(sys?.net?.txRate)}
                </div>
              </div>
            </div>
            <div className="text-[11.5px] text-dim font-mono tnum">
              Rx {fmtBytes(sys?.net?.rx)} · Tx {fmtBytes(sys?.net?.tx)}
            </div>
          </Card>
        </div>

        {/* Active local services + Containers/Dispatch */}
        <div className="grid grid-cols-1 lg:grid-cols-3 gap-4">
          <Card className="lg:col-span-2 flex flex-col">
            <SectionTitle
              index="I."
              right={<span className="text-[11.5px] font-mono text-dim tnum">{services.length} listening</span>}
            >
              Active local services
            </SectionTitle>
            {services.length === 0 ? (
              <div className="text-[13.5px] text-dim py-6">No local services detected.</div>
            ) : (
              <div className="divide-y divide-line">
                {services.map((s) => (
                  <div key={s.id} className="h-11 flex items-center gap-3">
                    <StatusDot on={s.up} />
                    <span className="text-[14px] text-txt flex-1 truncate">{s.name}</span>
                    <span className="font-mono text-[12px] text-dim tnum">:{s.port}</span>
                    {!s.self ? (
                      <a
                        href={`http://${location.hostname}:${s.port}/`}
                        target="_blank"
                        rel="noreferrer"
                        className="btn btn-ghost !h-7 !px-2 text-[12px]"
                      >
                        Open
                        <Icon name="external" size={12} />
                      </a>
                    ) : (
                      <span className="text-[11px] font-mono text-dim px-2">Active</span>
                    )}
                  </div>
                ))}
              </div>
            )}
          </Card>

          <Card className="flex flex-col gap-5">
            <div>
              <SectionTitle
                index="II."
                right={
                  <button className="btn btn-ghost !h-6 !px-1.5 text-[11.5px] font-mono" onClick={() => go('/docker')}>
                    Manage
                    <Icon name="chevron" size={13} />
                  </button>
                }
              >
                Containers
              </SectionTitle>
              {docker.available ? (
                <div className="flex items-baseline gap-2">
                  <span className="text-[30px] font-semibold font-mono tnum text-txt leading-none">
                    {docker.running ?? 0}
                  </span>
                  <span className="text-[12.5px] font-mono text-dim tnum">
                    running of {docker.total ?? 0}
                  </span>
                </div>
              ) : (
                <div className="text-[13px] text-dim">Docker socket inactive — native PTY mode engaged.</div>
              )}
            </div>

            <div className="pt-1">
              <SectionTitle index="III.">Quick dispatch</SectionTitle>
              <div className="grid grid-cols-2 lg:grid-cols-1 xl:grid-cols-2 gap-2">
                <button className="btn justify-start text-[13px] min-w-0 !px-2.5" onClick={() => openTerminal({ title: 'shell', preset: 'shell' })}>
                  <Icon name="terminal" size={14} className="text-dim shrink-0" />
                  <span className="truncate">Shell</span>
                </button>
                <button className="btn justify-start text-[13px] min-w-0 !px-2.5" onClick={() => openTerminal({ title: 'kali-tui', preset: 'tui' })}>
                  <Icon name="layers" size={14} className="text-dim shrink-0" />
                  <span className="truncate">kali-tui</span>
                </button>
                <button className="btn justify-start text-[13px] min-w-0 !px-2.5" onClick={() => go('/tools')}>
                  <Icon name="crosshair" size={14} className="text-dim shrink-0" />
                  <span className="truncate">Instruments</span>
                </button>
                <button className="btn justify-start text-[13px] min-w-0 !px-2.5" onClick={() => go('/privacy')}>
                  <Icon name="shield" size={14} className="text-dim shrink-0" />
                  <span className="truncate">Privacy</span>
                </button>
                <button className="btn justify-start text-[13px] min-w-0 !px-2.5" onClick={() => go('/docker')}>
                  <Icon name="box" size={14} className="text-dim shrink-0" />
                  <span className="truncate">Containers</span>
                </button>
                <button className="btn justify-start text-[13px] min-w-0 !px-2.5" onClick={() => go('/llms')}>
                  <Icon name="cpu" size={14} className="text-dim shrink-0" />
                  <span className="truncate">Models</span>
                </button>
              </div>
            </div>
          </Card>
        </div>

        {/* Standard runbook quick index */}
        <div>
          <SectionTitle
            index="IV."
            right={
              <button className="btn btn-ghost !h-6 !px-1.5 text-[11.5px] font-mono" onClick={() => go('/runbooks')}>
                Full index
                <Icon name="chevron" size={13} />
              </button>
            }
          >
            Frequent runbooks
          </SectionTitle>
          <div className="grid grid-cols-2 sm:grid-cols-3 lg:grid-cols-6 gap-3">
            {RUNBOOKS.slice(0, 6).map((r) => (
              <button
                key={r.id}
                onClick={() => go(`/runbooks?id=${r.id}`)}
                className="card px-3.5 py-3 text-left hover:border-line2 hover:bg-panel2/60 transition-colors"
              >
                <div className="flex items-center gap-2 text-txt text-[13.5px] font-semibold truncate">
                  <Icon name={r.icon} size={14} className="text-dim shrink-0" />
                  <span className="truncate">{r.name}</span>
                </div>
                <div className="font-mono text-[11px] text-dim truncate mt-1">{r.cat}</div>
              </button>
            ))}
          </div>
        </div>
      </div>
    </div>
  )
}
