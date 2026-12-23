// Tools hub: 180-tool catalog, Saved Targets bar, Pinned favorites,
// Chained Pipelines, Run History, Loot browser, and live Smoke-test verification.
import { useEffect, useMemo, useRef, useState } from 'react'
import { api, cx, fmtAgo, fmtBytes, wsUrl } from '../lib/api.js'
import { usePoll } from '../lib/hooks.js'
import Icon from '../components/Icon.jsx'
import { Card, Pill, Spinner, ErrorBox, StatusDot, Modal, CodeBlock, useToast } from '../components/ui.jsx'
import LogConsole from '../components/LogConsole.jsx'
import ToolRunner from '../components/ToolRunner.jsx'
import { PIPELINES } from '../lib/pipelines.js'
import { useTerminals } from '../components/TerminalProvider.jsx'

export default function Tools() {
  const [view, setView] = useState('catalog') // catalog | pinned | pipelines | history | loot
  const [data, setData] = useState(null)
  const [ws, setWs] = useState({ targets: [], activeTargetId: '', pins: [], history: [] })
  const [smoke, setSmoke] = useState({})
  const [smoking, setSmoking] = useState(false)
  const [loot, setLoot] = useState({ dir: '', files: [] })
  const [lootOpen, setLootOpen] = useState(null)
  const [targetModal, setTargetModal] = useState(false)
  const [newTarget, setNewTarget] = useState({ label: '', target: '', domain: '', url: '', cidr: '' })
  const [err, setErr] = useState('')
  const [q, setQ] = useState('')
  const [cat, setCat] = useState('all')
  const [status, setStatus] = useState('all')
  const [selected, setSelected] = useState(() => new Set())
  const [runner, setRunner] = useState(null)
  const [job, setJob] = useState(null)
  const [busyId, setBusyId] = useState(null)
  const [logOpen, setLogOpen] = useState(true)
  const toast = useToast()
  const searchRef = useRef(null)
  const { openTerminal } = useTerminals()

  const load = async (refresh = false) => {
    try {
      setData(await api(`/api/tools${refresh ? '?refresh=1' : ''}`))
      setErr('')
    } catch (e) {
      if (e.status !== 401) setErr(e.message)
    }
  }

  const loadWorkspace = async () => {
    try {
      const d = await api('/api/workspace')
      setWs({
        targets: d.targets || [],
        activeTargetId: d.activeTargetId || '',
        pins: d.pins || [],
        history: d.history || [],
      })
    } catch {}
  }

  const loadSmokeCache = async () => {
    try {
      const d = await api('/api/tools/smoke')
      if (d?.results) {
        const map = {}
        for (const r of d.results) map[r.id] = r
        setSmoke(map)
      }
    } catch {}
  }

  const loadLoot = async () => {
    try {
      setLoot(await api('/api/loot'))
    } catch {}
  }

  const saveWsPatch = async (patch) => {
    try {
      const d = await api('/api/workspace', { method: 'POST', body: patch })
      setWs({
        targets: d.targets || [],
        activeTargetId: d.activeTargetId || '',
        pins: d.pins || [],
        history: d.history || [],
      })
    } catch (e) {
      toast(e.message, 'error')
    }
  }

  useEffect(() => {
    load()
    loadWorkspace()
    loadSmokeCache()
    const onKey = (e) => {
      if (e.key === '/' && document.activeElement?.tagName !== 'INPUT' && document.activeElement?.tagName !== 'TEXTAREA') {
        e.preventDefault()
        setView('catalog')
        setTimeout(() => searchRef.current?.focus(), 0)
      }
    }
    window.addEventListener('keydown', onKey)
    return () => window.removeEventListener('keydown', onKey)
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  usePoll(() => load(), 60000, { enabled: !!data })

  const tools = data?.tools || []
  const categories = data?.categories || []
  const toolMap = useMemo(() => {
    const m = {}
    for (const t of tools) m[t.id] = t
    return m
  }, [tools])

  const pinSet = useMemo(() => new Set(ws.pins || []), [ws.pins])
  const activeTarget = ws.targets.find((t) => t.id === ws.activeTargetId) || ws.targets[0] || null

  const filtered = useMemo(() => {
    const needle = q.trim().toLowerCase()
    return tools.filter((t) => {
      if (view === 'pinned' && !pinSet.has(t.id)) return false
      if (view === 'catalog' && cat !== 'all' && t.cat !== cat) return false
      if (status === 'installed' && !t.installed) return false
      if (status === 'missing' && t.installed) return false
      if (!needle) return true
      return (
        t.id.toLowerCase().includes(needle) ||
        t.name.toLowerCase().includes(needle) ||
        (t.desc || '').toLowerCase().includes(needle) ||
        t.cat.toLowerCase().includes(needle)
      )
    })
  }, [tools, q, cat, status, view, pinSet])

  const installedCount = tools.filter((t) => t.installed).length

  const togglePin = (id) => {
    const next = new Set(ws.pins || [])
    if (next.has(id)) next.delete(id)
    else next.add(id)
    saveWsPatch({ pins: [...next] })
  }

  const recordRun = ({ toolId, toolName, cmd }) => {
    const entry = {
      id: `r${Date.now().toString(36)}`,
      toolId,
      toolName,
      cmd,
      ts: Date.now(),
      mode: data?.mode || 'native',
    }
    const next = [entry, ...(ws.history || []).filter((h) => h.cmd !== cmd)].slice(0, 40)
    saveWsPatch({ history: next })
  }

  const runSmokeTests = async () => {
    setSmoking(true)
    try {
      const d = await api('/api/tools/smoke', { method: 'POST', body: {} })
      const map = {}
      for (const r of d.results || []) map[r.id] = r
      setSmoke(map)
      toast(`Verified ${d.ok} ok, ${d.broken} broken (of ${d.installed} installed)`, d.broken ? 'error' : 'ok')
    } catch (e) {
      toast(e.message, 'error')
    } finally {
      setSmoking(false)
    }
  }

  const addTarget = async (e) => {
    e?.preventDefault()
    const raw = (newTarget.target || newTarget.domain || newTarget.url || '').trim()
    if (!raw) return
    const item = {
      id: `tgt${Date.now().toString(36)}`,
      label: (newTarget.label || raw).slice(0, 32),
      target: newTarget.target.trim(),
      domain: newTarget.domain.trim(),
      url: newTarget.url.trim(),
      cidr: newTarget.cidr.trim(),
    }
    const next = [item, ...ws.targets].slice(0, 20)
    await saveWsPatch({ targets: next, activeTargetId: item.id })
    setNewTarget({ label: '', target: '', domain: '', url: '', cidr: '' })
    setTargetModal(false)
    toast(`Target saved: ${item.label}`, 'ok')
  }

  const watchJob = (jobId) => {
    const sock = new WebSocket(wsUrl('/ws/job', { job: jobId }))
    sock.onmessage = (ev) => {
      try {
        const m = JSON.parse(ev.data)
        if (m.t === 'status' && m.status !== 'running') {
          sock.close()
          load(true)
          toast(
            m.status === 'done'
              ? m.exitCode === 0 ? 'Finished' : 'Finished with errors'
              : 'Stopped',
            m.status === 'done' && m.exitCode === 0 ? 'ok' : 'error'
          )
        }
      } catch {}
    }
  }

  const install = async (ids) => {
    if (!ids.length) return
    const ttyTools = ids.map((id) => toolMap[id]).filter((t) => t && t.installNeedsTty && t.installCmd)
    if (data?.mode === 'native' && ttyTools.length > 0 && ttyTools.length === ids.length) {
      const cmd = ttyTools.map((t) => t.installCmd).join(' && ')
      const title = ttyTools.length === 1 ? `install ${ttyTools[0].name}` : `install (${ttyTools.length})`
      toast('Opened interactive installer in §02 Terminal (sudo/AUR/toolchain)', 'info')
      setSelected(new Set())
      openTerminal({ title, preset: 'cmd', cmd })
      return
    }
    setBusyId(ids[0])
    try {
      const { jobId } = await api('/api/tools/install', { method: 'POST', body: { ids } })
      setJob({ id: jobId, label: `Installing ${ids.length} tool${ids.length > 1 ? 's' : ''}` })
      setLogOpen(true)
      setSelected(new Set())
      watchJob(jobId)
    } catch (e) {
      toast(e.message, 'error')
    } finally {
      setBusyId(null)
    }
  }

  const runCmdJob = async (label, cmd, toolId = 'pipeline') => {
    try {
      const { jobId } = await api('/api/run', { method: 'POST', body: { cmd, timeoutMs: 30 * 60 * 1000 } })
      setJob({ id: jobId, label })
      setLogOpen(true)
      recordRun({ toolId, toolName: label, cmd })
      watchJob(jobId)
    } catch (e) {
      toast(e.message, 'error')
    }
  }

  if (!data && !err) {
    return (
      <div className="h-full grid place-items-center text-dim">
        <Spinner size={20} />
      </div>
    )
  }

  return (
    <div className="h-full flex flex-col min-h-0">
      {/* Header tabs + Active Target bar */}
      <div className="shrink-0 border-b border-line2 bg-rail/70">
        <div className="px-4 lg:px-6 max-w-[1440px] mx-auto">
          <div className="flex flex-wrap items-center justify-between gap-x-2 gap-y-1.5 pt-2 sm:pt-3 border-b border-line">
            <div className="flex items-center gap-x-1 overflow-x-auto no-scrollbar max-w-full">
              <span className="hidden md:inline font-mono text-[11px] text-stamp pr-2 pb-1.5 shrink-0">§03</span>
              {[
                ['catalog', `Catalog (${tools.length})`, 'crosshair'],
                ['pinned', `Pinned (${ws.pins.length})`, 'star'],
                ['pipelines', `Pipelines (${PIPELINES.length})`, 'layers'],
                ['history', `History (${ws.history.length})`, 'history'],
                ['loot', 'Loot', 'bookmark'],
              ].map(([id, label, icon]) => (
                <button
                  key={id}
                  onClick={() => {
                    setView(id)
                    if (id === 'loot') loadLoot()
                  }}
                  className={cx(
                    'flex items-center gap-1.5 px-2.5 sm:px-3 py-2 text-[12.5px] sm:text-[13px] border-b-2 -mb-px transition-colors whitespace-nowrap shrink-0',
                    view === id ? 'border-stamp text-txt font-semibold' : 'border-transparent text-dim hover:text-sec'
                  )}
                >
                  <Icon name={icon} size={14} />
                  <span>{label}</span>
                </button>
              ))}
            </div>

            {/* Active Target quick switcher */}
            <div className="flex items-center gap-1.5 pb-1.5 ml-auto">
              {ws.targets.length > 0 && (
                <select
                  className="input !h-7 !w-auto max-w-[150px] text-[12px] font-mono"
                  value={activeTarget?.id || ''}
                  onChange={(e) => saveWsPatch({ activeTargetId: e.target.value })}
                  title="Active target auto-fills recipes"
                >
                  {ws.targets.map((t) => (
                    <option key={t.id} value={t.id}>{t.label}</option>
                  ))}
                </select>
              )}
              <button className="btn !h-7 !px-2.5 text-[12px]" onClick={() => setTargetModal(true)}>
                <Icon name="plus" size={13} />
                Target
              </button>
              <button
                className="btn !h-7 !px-2.5 text-[12px]"
                disabled={smoking}
                onClick={runSmokeTests}
                title="Smoke-test all installed binaries"
              >
                {smoking ? <Spinner size={12} /> : <Icon name="check" size={13} />}
                <span className="hidden sm:inline">Verify</span>
              </button>
            </div>
          </div>

          {(view === 'catalog' || view === 'pinned') && (
            <div className="py-2 sm:py-3 space-y-2 sm:space-y-3">
              <div className="flex flex-wrap items-center gap-3">
                <div className="relative flex-1 min-w-[200px] max-w-md">
                  <Icon
                    name="search"
                    size={15}
                    className="pointer-events-none absolute left-3 top-1/2 -translate-y-1/2 text-dim"
                  />
                  <input
                    ref={searchRef}
                    className="input pl-9 pr-10"
                    placeholder="Search tools"
                    value={q}
                    onChange={(e) => setQ(e.target.value)}
                    type="search"
                  />
                  {!q && (
                    <kbd className="kbd hidden sm:inline-flex absolute right-2.5 top-1/2 -translate-y-1/2">/</kbd>
                  )}
                </div>

                <div className="flex items-center gap-0.5 bg-ink p-1 rounded-[2px] border border-line2">
                  {[['all', 'All'], ['installed', 'Ready'], ['missing', 'Absent']].map(([v, l]) => (
                    <button
                      key={v}
                      className={cx(
                        'h-7 px-3 rounded-[2px] font-mono text-[12px] transition-colors',
                        status === v ? 'bg-panel2 text-txt font-semibold' : 'text-dim hover:text-sec'
                      )}
                      onClick={() => setStatus(v)}
                    >
                      {l}
                    </button>
                  ))}
                </div>

                <div className="ml-auto flex items-center gap-2">
                  <span className="hidden md:inline font-mono text-[12px] text-dim tnum">
                    <span className="text-txt">{installedCount}</span> / {tools.length} installed
                  </span>
                  {data?.mode && <Pill kind="neutral">{data.mode}</Pill>}
                  <button
                    className="btn !px-2.5"
                    title="Re-probe tool status"
                    onClick={() => {
                      load(true)
                      toast('Status refreshed', 'ok')
                    }}
                  >
                    <Icon name="refresh" size={14} />
                  </button>
                </div>
              </div>

              {view === 'catalog' && (
                <div className="flex gap-1.5 overflow-x-auto lg:flex-wrap pb-0.5 no-scrollbar">
                  <button
                    className={cx('btn !h-7 !px-2.5 text-[12px] shrink-0', cat === 'all' && 'btn-primary')}
                    onClick={() => setCat('all')}
                  >
                    All
                  </button>
                  {categories.map((c) => (
                    <button
                      key={c.id}
                      className={cx('btn !h-7 !px-2.5 text-[12px] shrink-0', cat === c.id && 'btn-primary')}
                      onClick={() => setCat(c.id)}
                    >
                      <span>{c.name}</span>
                      <span className={cx('font-mono text-[11px] tnum', cat === c.id ? 'text-rail/70' : 'text-dim')}>
                        {c.installed}/{c.total}
                      </span>
                    </button>
                  ))}
                </div>
              )}
            </div>
          )}
        </div>

        {selected.size > 0 && (
          <div className="border-t border-line bg-panel px-4 lg:px-6 py-2">
            <div className="max-w-[1440px] mx-auto flex items-center gap-3">
              <span className="font-mono text-[12px] text-txt tnum">{selected.size} selected</span>
              <button
                className="btn btn-primary !h-7 text-[12px]"
                disabled={busyId !== null}
                onClick={() => install([...selected])}
              >
                <Icon name="download" size={13} />
                Install selected
              </button>
              <button className="btn btn-ghost !h-7 text-[12px]" onClick={() => setSelected(new Set())}>
                Clear
              </button>
            </div>
          </div>
        )}
      </div>

      {err && (
        <div className="p-4 max-w-[1440px] mx-auto w-full">
          <ErrorBox onRetry={() => load()}>{err}</ErrorBox>
        </div>
      )}

      {/* Body views */}
      <div className="flex-1 min-h-0 overflow-y-auto">
        <div className="max-w-[1440px] mx-auto px-4 lg:px-6 py-4 pb-10">
          {(view === 'catalog' || view === 'pinned') && (
            filtered.length === 0 ? (
              <div className="text-center text-dim py-16 text-[13px]">
                {view === 'pinned'
                  ? 'No pinned tools yet — click the star icon on any tool to keep it here.'
                  : `No tools match “${q || cat}”`}
              </div>
            ) : (
              <div className="border border-line2 rounded-[2px] bg-panel divide-y divide-line overflow-hidden">
                {filtered.map((t) => {
                  const sm = smoke[t.id]
                  const isPinned = pinSet.has(t.id)
                  return (
                    <div
                      key={t.id}
                      className={cx(
                        'flex items-center gap-3 px-4 py-2.5 min-h-[52px] hover:bg-panel2/50 transition-colors',
                        selected.has(t.id) && 'bg-panel2/80'
                      )}
                    >
                      <input
                        type="checkbox"
                        className="h-3.5 w-3.5 rounded-[2px] accent-[var(--color-ok)] shrink-0"
                        checked={selected.has(t.id)}
                        onChange={(e) =>
                          setSelected((prev) => {
                            const next = new Set(prev)
                            e.target.checked ? next.add(t.id) : next.delete(t.id)
                            return next
                          })
                        }
                        aria-label={`Select ${t.name}`}
                      />
                      <StatusDot
                        on={t.installed}
                        tone={sm ? (sm.ok ? 'ok' : 'danger') : 'ok'}
                      />
                      <button
                        className="flex-1 min-w-0 text-left"
                        onClick={() => setRunner({ tool: t, tab: 'run' })}
                      >
                        <div className="flex items-center gap-2 min-w-0">
                          <span className="font-mono text-[13px] font-semibold text-txt truncate">
                            {t.name}
                          </span>
                          <span className="hidden sm:inline font-mono text-[11px] text-dim shrink-0">
                            {t.kind}
                          </span>
                          {sm && (
                            <span className={cx('hidden lg:inline text-[10.5px] font-mono shrink-0', sm.ok ? 'text-accent' : 'text-stamp')}>
                              {sm.ok ? `verified ${sm.ms}ms` : 'fault'}
                            </span>
                          )}
                        </div>
                        <div className="text-[12.5px] text-dim truncate mt-0.5">{t.desc}</div>
                      </button>

                      <button
                        className={cx('btn btn-ghost !h-7 !w-7 !p-0 shrink-0', isPinned && 'text-warn')}
                        onClick={() => togglePin(t.id)}
                        title={isPinned ? 'Unpin' : 'Pin'}
                        aria-label={isPinned ? `Unpin ${t.name}` : `Pin ${t.name}`}
                      >
                        <Icon name="star" size={14} className={isPinned ? 'fill-current' : ''} />
                      </button>

                      {!t.installed && (
                        <button
                          className="btn !h-7 !px-2.5 text-[12px] shrink-0"
                          disabled={busyId !== null}
                          onClick={() => install([t.id])}
                          title={t.installNeedsTty ? 'Opens interactive §02 Terminal (sudo/AUR/toolchain)' : 'Install tool'}
                        >
                          {busyId === t.id ? <Spinner size={12} /> : <Icon name={t.installNeedsTty ? 'terminal' : 'download'} size={13} />}
                          <span className="hidden sm:inline">Install</span>
                        </button>
                      )}
                      <button
                        className="btn !h-7 !px-2.5 text-[12px] shrink-0"
                        disabled={!t.installed}
                        onClick={() => setRunner({ tool: t, tab: 'run' })}
                      >
                        <Icon name="play" size={12} />
                        <span className="hidden sm:inline">Execute</span>
                      </button>
                    </div>
                  )
                })}
              </div>
            )
          )}

          {view === 'pipelines' && (
            <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
              {PIPELINES.map((pl) => {
                const val =
                  activeTarget?.[pl.field.k] ||
                  activeTarget?.target ||
                  activeTarget?.domain ||
                  pl.field.ph
                const cmd = pl.build(val)
                const readyCount = pl.tools.filter((id) => toolMap[id]?.installed).length
                return (
                  <Card key={pl.id} className="flex flex-col gap-3 !p-4">
                    <div className="flex items-start justify-between gap-2">
                      <div>
                        <div className="text-[14.5px] font-medium text-txt">{pl.name}</div>
                        <p className="text-[12.5px] text-dim mt-0.5 leading-snug">{pl.desc}</p>
                      </div>
                      <Pill kind={readyCount === pl.tools.length ? 'ok' : 'warn'}>
                        {readyCount}/{pl.tools.length} ready
                      </Pill>
                    </div>
                    <div className="flex flex-wrap gap-1.5">
                      {pl.tools.map((tid) => (
                        <span key={tid} className="inline-flex items-center gap-1.5 text-[11px] font-mono text-sec bg-ink border border-line rounded-[2px] px-2 py-0.5">
                          <StatusDot on={!!toolMap[tid]?.installed} />
                          {tid}
                        </span>
                      ))}
                    </div>
                    <CodeBlock>{cmd}</CodeBlock>
                    <div className="flex gap-2 mt-auto">
                      <button
                        className="btn btn-primary flex-1 !h-8 text-[12px]"
                        onClick={() => runCmdJob(pl.name, cmd, pl.id)}
                      >
                        <Icon name="play" size={12} />
                        Run pipeline
                      </button>
                      <button
                        className="btn !h-8 text-[12px]"
                        onClick={() => {
                          recordRun({ toolId: pl.id, toolName: pl.name, cmd })
                          openTerminal({ title: pl.name, preset: 'cmd', cmd, input: '\n' })
                        }}
                      >
                        <Icon name="terminal" size={12} />
                        Terminal
                      </button>
                    </div>
                  </Card>
                )
              })}
            </div>
          )}

          {view === 'history' && (
            ws.history.length === 0 ? (
              <div className="text-center text-dim py-16 text-[13px]">No runs recorded yet.</div>
            ) : (
              <div className="border border-line2 rounded-[2px] bg-panel divide-y divide-line overflow-hidden">
                {ws.history.map((h) => (
                  <div key={h.id} className="flex flex-wrap items-center gap-3 px-4 py-3">
                    <div className="min-w-0 flex-1">
                      <div className="flex items-center gap-2">
                        <span className="text-[13px] font-medium text-txt">{h.toolName}</span>
                        <span className="text-[11px] font-mono text-dim">{fmtAgo(h.ts)}</span>
                      </div>
                      <div className="font-mono text-[12px] text-sec truncate mt-0.5">{h.cmd}</div>
                    </div>
                    <button
                      className="btn !h-7 text-[12px]"
                      onClick={() => runCmdJob(h.toolName, h.cmd, h.toolId)}
                    >
                      <Icon name="play" size={12} />
                      Re-run
                    </button>
                    <button
                      className="btn !h-7 text-[12px]"
                      onClick={() => openTerminal({ title: h.toolName, preset: 'cmd', cmd: h.cmd, input: '\n' })}
                    >
                      <Icon name="terminal" size={12} />
                    </button>
                  </div>
                ))}
              </div>
            )
          )}

          {view === 'loot' && (
            <div className="space-y-4">
              <div className="flex items-center justify-between">
                <span className="text-[13px] font-mono text-dim">{loot.dir || '~/kalideck-loot'}</span>
                <button className="btn !h-7 text-[12px]" onClick={loadLoot}>
                  <Icon name="refresh" size={13} />
                  Refresh
                </button>
              </div>
              {(loot.files || []).length === 0 ? (
                <div className="text-center text-dim py-16 text-[13px]">
                  No saved loot yet — click Save inside any job output console.
                </div>
              ) : (
                <div className="border border-line2 rounded-[2px] bg-panel divide-y divide-line overflow-hidden">
                  {loot.files.map((f) => (
                    <button
                      key={f.name}
                      className="w-full flex items-center gap-3 px-4 py-3 text-left hover:bg-panel2/60 transition-colors"
                      onClick={async () => {
                        try {
                          setLootOpen(await api(`/api/loot/${encodeURIComponent(f.name)}`))
                        } catch (e) {
                          toast(e.message, 'error')
                        }
                      }}
                    >
                      <Icon name="file" size={14} className="text-dim shrink-0" />
                      <span className="font-mono text-[13px] text-txt flex-1 truncate">{f.name}</span>
                      <span className="font-mono text-[12px] text-dim tnum">{fmtBytes(f.size)}</span>
                    </button>
                  ))}
                </div>
              )}
            </div>
          )}
        </div>
      </div>

      {job && (
        <div className="shrink-0 border-t border-line bg-rail px-4 lg:px-6 py-2.5 space-y-2">
          <div className="flex items-center gap-2 max-w-[1440px] mx-auto w-full">
            <span className="label flex-1 truncate">{job.label}</span>
            <button className="btn !h-7 text-[12px]" onClick={() => setLogOpen((o) => !o)}>
              {logOpen ? 'Hide log' : 'Show log'}
            </button>
            <button className="btn btn-ghost !h-7 !w-7 !p-0" onClick={() => setJob(null)}>
              <Icon name="x" size={14} />
            </button>
          </div>
          {logOpen && (
            <LogConsole
              jobId={job.id}
              height="h-44 sm:h-56"
              saveName={job.label}
              defaultView={job.label.startsWith('Installing') ? 'raw' : 'readable'}
              className="max-w-[1440px] mx-auto w-full"
            />
          )}
        </div>
      )}

      {runner && (
        <ToolRunner
          tool={runner.tool}
          defaultTab={runner.tab}
          onClose={() => setRunner(null)}
          onInstall={() => install([runner.tool.id])}
          installing={busyId === runner.tool.id}
          activeTarget={activeTarget}
          savedTargets={ws.targets}
          pinned={pinSet.has(runner.tool.id)}
          onTogglePin={togglePin}
          onRecordRun={recordRun}
        />
      )}

      {targetModal && (
        <Modal open onClose={() => setTargetModal(false)} title="Save target preset">
          <form onSubmit={addTarget} className="p-5 space-y-3">
            <p className="text-[12.5px] text-dim">
              Saved targets automatically pre-fill recipes and chained pipelines across devices.
            </p>
            <input className="input" placeholder="Label (e.g. Lab Box)" value={newTarget.label} onChange={(e) => setNewTarget((s) => ({ ...s, label: e.target.value }))} />
            <input className="input font-mono" placeholder="Target IP/Host (e.g. 10.10.10.5)" value={newTarget.target} onChange={(e) => setNewTarget((s) => ({ ...s, target: e.target.value }))} />
            <input className="input font-mono" placeholder="Domain (e.g. target.local)" value={newTarget.domain} onChange={(e) => setNewTarget((s) => ({ ...s, domain: e.target.value }))} />
            <input className="input font-mono" placeholder="URL (e.g. https://target.local/)" value={newTarget.url} onChange={(e) => setNewTarget((s) => ({ ...s, url: e.target.value }))} />
            <input className="input font-mono" placeholder="CIDR (e.g. 10.10.10.0/24)" value={newTarget.cidr} onChange={(e) => setNewTarget((s) => ({ ...s, cidr: e.target.value }))} />
            <div className="flex justify-end gap-2 pt-2">
              <button type="button" className="btn" onClick={() => setTargetModal(false)}>Cancel</button>
              <button type="submit" className="btn btn-primary">Save target</button>
            </div>
          </form>
        </Modal>
      )}

      {lootOpen && (
        <Modal open wide onClose={() => setLootOpen(null)} title={`Loot · ${lootOpen.name}`}>
          <div className="p-4">
            <CodeBlock className="max-h-[65vh] overflow-y-auto">{lootOpen.content}</CodeBlock>
          </div>
        </Modal>
      )}
    </div>
  )
}
