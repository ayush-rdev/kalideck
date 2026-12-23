// Runbooks: structured command builders executed as jobs or in interactive terminals.
import { useEffect, useMemo, useState } from 'react'
import { api, cx } from '../lib/api.js'
import { useHashRoute, go } from '../lib/hooks.js'
import Icon from '../components/Icon.jsx'
import { Modal, Pill, Spinner, CodeBlock, useToast } from '../components/ui.jsx'
import LogConsole from '../components/LogConsole.jsx'
import { useTerminals } from '../components/TerminalProvider.jsx'
import { RUNBOOKS, defaultValues, missingRequired } from '../lib/runbooks.js'

function queryId(route) {
  const i = route.indexOf('?id=')
  return i === -1 ? null : route.slice(i + 4)
}

export default function Runbooks() {
  const route = useHashRoute()
  const [privacy, setPrivacy] = useState(null)
  const [q, setQ] = useState('')
  const openId = queryId(route)
  const { openTerminal } = useTerminals()

  useEffect(() => {
    api('/api/privacy').then(setPrivacy).catch(() => {})
  }, [])

  const visible = RUNBOOKS.filter(
    (r) =>
      !q.trim() ||
      r.name.toLowerCase().includes(q.toLowerCase()) ||
      r.desc.toLowerCase().includes(q.toLowerCase()) ||
      r.cat.toLowerCase().includes(q.toLowerCase())
  )
  const open = openId ? RUNBOOKS.find((r) => r.id === openId) : null

  return (
    <div className="h-full overflow-y-auto">
      <div className="p-4 lg:p-6 max-w-[1440px] mx-auto pb-10 space-y-5 fade-in">
        <div className="flex flex-wrap items-center gap-3 pb-3 border-b-2 border-line2">
          <div>
            <div className="font-mono text-[11px] text-stamp mb-0.5">§ 04 · Standard Procedures</div>
            <h1 className="text-[24px] font-semibold tracking-tight text-txt leading-none">Runbooks</h1>
          </div>
          <div className="relative flex-1 min-w-[200px] max-w-sm ml-auto">
            <Icon name="search" size={15} className="pointer-events-none absolute left-3 top-1/2 -translate-y-1/2 text-dim" />
            <input
              className="input pl-9"
              placeholder="Search runbooks"
              value={q}
              onChange={(e) => setQ(e.target.value)}
            />
          </div>
          <Pill kind={privacy?.torRoute ? 'ok' : 'neutral'}>
            {privacy?.torRoute ? 'Via Tor' : 'Direct'}
          </Pill>
        </div>

        <div className="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 xl:grid-cols-4 gap-3">
          {visible.map((r) => (
            <button
              key={r.id}
              onClick={() => go(`/runbooks?id=${r.id}`)}
              className="card p-4 text-left hover:border-line2 hover:bg-panel2/50 transition-colors flex flex-col gap-2"
            >
              <div className="flex items-center justify-between gap-2">
                <div className="flex items-center gap-2 text-txt font-medium text-[14px]">
                  <Icon name={r.icon} size={15} className="text-dim shrink-0" />
                  <span>{r.name}</span>
                </div>
                <span className="text-[11px] font-mono text-dim">{r.cat}</span>
              </div>
              <p className="text-[12.5px] text-dim leading-snug line-clamp-2">{r.desc}</p>
            </button>
          ))}
        </div>

        {visible.length === 0 && (
          <div className="text-center text-dim text-[13px] py-16">No matching runbooks</div>
        )}
      </div>

      {open && (
        <RunbookModal
          runbook={open}
          torRoute={!!privacy?.torRoute}
          torUp={!!privacy?.tor?.socksUp}
          onClose={() => go('/runbooks')}
          onTerminal={(cmd) => {
            openTerminal({ title: open.name, preset: 'cmd', cmd })
          }}
        />
      )}
    </div>
  )
}

function RunbookModal({ runbook: rb, torRoute, torUp, onClose, onTerminal }) {
  const [vals, setVals] = useState(() => defaultValues(rb))
  const [useTor, setUseTor] = useState(torRoute)
  const [job, setJob] = useState(null)
  const [running, setRunning] = useState(false)
  const [touched, setTouched] = useState(false)
  const toast = useToast()

  const cmd = useMemo(() => {
    let built = ''
    try {
      built = rb.build(vals)
    } catch {}
    return useTor && built ? `proxychains4 -q ${built}` : built
  }, [rb, vals, useTor])

  const invalid = missingRequired(rb, vals)

  const run = async () => {
    setTouched(true)
    if (invalid) return
    setRunning(true)
    try {
      const { jobId } = await api('/api/run', { method: 'POST', body: { cmd, tor: useTor } })
      setJob(jobId)
    } catch (e) {
      toast(e.message, 'error')
    } finally {
      setRunning(false)
    }
  }

  return (
    <Modal open onClose={onClose} title={rb.name} wide>
      <div className="p-5 grid grid-cols-1 md:grid-cols-2 gap-5">
        <div className="space-y-4">
          <p className="text-[13px] text-dim">{rb.desc}</p>
          {rb.fields.map((f) => (
            <Field
              key={f.k}
              field={f}
              value={vals[f.k]}
              onChange={(v) => setVals((s) => ({ ...s, [f.k]: v }))}
              invalid={touched && f.required && !String(vals[f.k] || '').trim()}
            />
          ))}
          <label className="flex items-center gap-2 text-[13px] text-sec cursor-pointer pt-1">
            <input
              type="checkbox"
              className="accent-[var(--color-ok)] h-4 w-4"
              checked={useTor}
              onChange={(e) => setUseTor(e.target.checked)}
            />
            Route through Tor (proxychains4)
          </label>
          {useTor && !torUp && (
            <div className="text-[12px] font-mono text-stamp border border-stamp/40 bg-stamp/10 rounded-[2px] px-2.5 py-1.5">
              Warning: Tor SOCKS5 (:9050) is stopped. Start Tor in §07 Privacy before running.
            </div>
          )}
        </div>

        <div className="flex flex-col gap-3 min-w-0">
          <div className="label">Command preview</div>
          <CodeBlock>{cmd || '...'}</CodeBlock>
          <div className="flex gap-2">
            <button className="btn btn-primary flex-1 !h-9" disabled={running || !!job} onClick={run}>
              {running ? <Spinner size={14} /> : <Icon name="play" size={14} />}
              {job ? 'Running' : 'Execute'}
            </button>
            <button
              className="btn flex-1 !h-9"
              disabled={invalid}
              onClick={() => {
                setTouched(true)
                if (!invalid) onTerminal(cmd)
              }}
            >
              <Icon name="terminal" size={14} />
              Terminal
            </button>
          </div>
          {job && (
            <div className="space-y-2">
              <div className="flex items-center justify-between">
                <span className="label">Output</span>
                <button className="btn btn-ghost !h-7 text-[12px]" onClick={() => setJob(null)}>Clear</button>
              </div>
              <LogConsole jobId={job} height="h-72" saveName={rb.id} defaultView="readable" />
            </div>
          )}
        </div>
      </div>
    </Modal>
  )
}

function Field({ field: f, value, onChange, invalid }) {
  if (f.type === 'check') {
    return (
      <label className="flex items-center gap-2 text-[13px] text-sec cursor-pointer">
        <input
          type="checkbox"
          className="accent-[var(--color-ok)] h-4 w-4"
          checked={!!value}
          onChange={(e) => onChange(e.target.checked)}
        />
        {f.label}
      </label>
    )
  }
  return (
    <div>
      <label className="label block mb-1.5" htmlFor={`f-${f.k}`}>
        {f.label}{f.required ? ' *' : ''}
      </label>
      {f.type === 'select' ? (
        <select id={`f-${f.k}`} className="input" value={value} onChange={(e) => onChange(e.target.value)}>
          {f.options.map((o) => <option key={o.v} value={o.v}>{o.l}</option>)}
        </select>
      ) : (
        <input
          id={`f-${f.k}`}
          className={cx('input font-mono', invalid && 'border-danger')}
          type="text"
          value={value}
          placeholder={f.placeholder || ''}
          onChange={(e) => onChange(e.target.value)}
          autoComplete="off"
          spellCheck={false}
        />
      )}
    </div>
  )
}
