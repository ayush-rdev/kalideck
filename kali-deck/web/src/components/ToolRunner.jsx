// ToolRunner: recipe runner + reference guide drawer with pre-flight checks,
// Saved Target auto-fill, Pin toggle, Run History, and Readable|Raw output analysis.
import { useEffect, useMemo, useRef, useState } from 'react'
import { api, cx } from '../lib/api.js'
import { go } from '../lib/hooks.js'
import { toolkitFor, renderCommand, missingFields } from '../lib/toolkit.js'
import Icon from '../components/Icon.jsx'
import LogConsole from '../components/LogConsole.jsx'
import { Pill, Spinner, useToast, CodeBlock } from '../components/ui.jsx'
import { useTerminals } from '../components/TerminalProvider.jsx'

function seedFromTarget(fields, activeTarget) {
  const seed = {}
  for (const f of fields || []) {
    if (f.def !== undefined && f.def !== '') {
      seed[f.k] = f.def
    } else if (activeTarget) {
      if (f.k === 'target') seed[f.k] = activeTarget.target || activeTarget.domain || ''
      else if (f.k === 'domain') seed[f.k] = activeTarget.domain || activeTarget.target || ''
      else if (f.k === 'url') seed[f.k] = activeTarget.url || (activeTarget.domain ? `https://${activeTarget.domain}/` : '')
      else if (f.k === 'cidr') seed[f.k] = activeTarget.cidr || ''
      else seed[f.k] = ''
    } else {
      seed[f.k] = ''
    }
  }
  return seed
}

export default function ToolRunner({
  tool,
  defaultTab = 'run',
  onClose,
  onInstall,
  installing,
  activeTarget,
  savedTargets = [],
  pinned = false,
  onTogglePin,
  onRecordRun,
}) {
  const [tab, setTab] = useState(defaultTab)
  const [recipeIdx, setRecipeIdx] = useState(0)
  const [values, setValues] = useState({})
  const [job, setJob] = useState(null)
  const [busy, setBusy] = useState(false)
  const [torWarning, setTorWarning] = useState(false)
  const outputRef = useRef(null)
  const toast = useToast()
  const { openTerminal } = useTerminals()

  const tk = useMemo(() => toolkitFor(tool), [tool])
  const recipes = tk.recipes || []
  const recipe = recipes[recipeIdx] || recipes[0]

  useEffect(() => {
    setValues(seedFromTarget(recipe?.fields, activeTarget))
    setJob(null)
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [recipeIdx, tool.id, activeTarget?.id])

  useEffect(() => {
    let alive = true
    api('/api/privacy')
      .then((p) => {
        if (alive) setTorWarning(!!(p?.torRoute && !p?.tor?.socksUp))
      })
      .catch(() => {})
    return () => {
      alive = false
    }
  }, [tool.id])

  useEffect(() => {
    if (job?.id) {
      requestAnimationFrame(() => {
        outputRef.current?.scrollIntoView({ behavior: 'smooth', block: 'start' })
      })
    }
  }, [job?.id])

  const cmd = recipe ? renderCommand(recipe.cmd, values) : ''
  const missing = recipe ? missingFields(recipe, values) : []
  const canRun = recipe && missing.length === 0
  const isInteractive = !!recipe?.interactive

  const runJob = async () => {
    if (!canRun) return
    setBusy(true)
    try {
      const { jobId } = await api('/api/run', { method: 'POST', body: { cmd, timeoutMs: 30 * 60 * 1000 } })
      setJob({ id: jobId, cmd })
      onRecordRun?.({ toolId: tool.id, toolName: tool.name, cmd })
    } catch (e) {
      toast(e.message, 'error')
    } finally {
      setBusy(false)
    }
  }

  const runTerminal = () => {
    if (!canRun) return
    onRecordRun?.({ toolId: tool.id, toolName: tool.name, cmd })
    openTerminal({ title: tool.name, preset: 'cmd', cmd, input: '\n' })
    onClose?.()
  }

  return (
    <>
      <div className="fixed inset-0 z-40 bg-black/65" onClick={onClose} />
      <div className="fixed inset-y-0 right-0 z-50 w-full sm:w-[600px] bg-panel border-l border-line2 flex flex-col fade-in">
        <div className="flex items-center gap-2.5 h-12 px-4 border-b border-line2 bg-rail/60 shrink-0">
          <span className="font-mono text-[11px] text-stamp shrink-0">§03</span>
          <span className="font-mono text-[14px] font-semibold text-txt flex-1 truncate">{tool.name}</span>
          {onTogglePin && (
            <button
              className={cx('btn btn-ghost !h-8 !w-8 !p-0', pinned && 'text-warn')}
              onClick={() => onTogglePin(tool.id)}
              title={pinned ? 'Unpin instrument' : 'Pin instrument'}
              aria-label={pinned ? 'Unpin instrument' : 'Pin instrument'}
            >
              <Icon name="star" size={15} className={pinned ? 'fill-current' : ''} />
            </button>
          )}
          <Pill kind={tool.installed ? 'ok' : 'danger'}>{tool.installed ? 'Ready' : 'Absent'}</Pill>
          <button className="btn btn-ghost !h-8 !w-8 !p-0" onClick={onClose} aria-label="Close">
            <Icon name="x" size={16} />
          </button>
        </div>

        <div className="flex items-center gap-1.5 px-4 py-2 border-b border-line shrink-0 bg-ink/30">
          {[['run', 'Procedure'], ['guide', 'Manual']].map(([k, l]) => (
            <button
              key={k}
              className={cx('btn !h-7 !px-3 text-[12.5px]', tab === k && 'btn-primary')}
              onClick={() => setTab(k)}
            >
              {l}
            </button>
          ))}
          <span className="ml-auto font-mono text-[11.5px] text-dim tnum">
            {recipes.length} recipe{recipes.length === 1 ? '' : 's'}
          </span>
        </div>

        <div className="flex-1 overflow-y-auto p-4 sm:p-5">
          {tab === 'guide' ? (
            <Guide tk={tk} tool={tool} />
          ) : (
            <div className="space-y-4">
              {/* Pre-flight diagnostic notices */}
              {!tool.installed && (onInstall || tool.installCmd) && (
                <div className="flex flex-wrap items-center justify-between gap-2 rounded-[2px] border border-warn/60 bg-warn/10 px-3.5 py-2.5">
                  <span className="text-[13px] text-warn">
                    {tool.installNeedsTty
                      ? 'Binary absent — interactive sudo/AUR/toolchain install required.'
                      : 'Binary absent in current environment.'}
                  </span>
                  <div className="flex items-center gap-1.5">
                    {tool.installCmd && (
                      <button
                        className={cx('btn !h-7 text-[12px]', tool.installNeedsTty && 'btn-primary')}
                        onClick={() => {
                          openTerminal({ title: `install ${tool.name}`, preset: 'cmd', cmd: tool.installCmd })
                          onClose?.()
                        }}
                      >
                        <Icon name="terminal" size={12} />
                        Install in terminal
                      </button>
                    )}
                    {onInstall && !tool.installNeedsTty && (
                      <button className="btn btn-primary !h-7 text-[12px]" onClick={onInstall} disabled={installing}>
                        {installing ? <Spinner size={12} /> : <Icon name="download" size={12} />}
                        Install
                      </button>
                    )}
                  </div>
                </div>
              )}

              {torWarning && (
                <div className="flex flex-wrap items-center justify-between gap-2 rounded-[2px] border border-stamp/50 bg-stamp/10 px-3.5 py-2">
                  <span className="text-[12.5px] text-stamp flex items-center gap-2">
                    <Icon name="alert" size={14} className="shrink-0" />
                    Tor routing is enabled while Tor SOCKS5 is stopped.
                  </span>
                  <button
                    className="btn !h-6 !px-2 text-[11px] font-mono"
                    onClick={() => {
                      onClose?.()
                      go('/privacy')
                    }}
                  >
                    §07 Privacy
                  </button>
                </div>
              )}

              {isInteractive && (
                <div className="rounded-[2px] border border-line2 bg-panel2/60 px-3.5 py-2 text-[12.5px] text-sec flex items-start gap-2">
                  <Icon name="terminal" size={14} className="mt-0.5 text-stamp shrink-0" />
                  <span>This procedure expects an interactive TTY. Launch in Terminal for full keyboard control.</span>
                </div>
              )}

              {/* Recipe selector (compact 2-col drafting grid keeps Output above the fold) */}
              <div className="space-y-2">
                <div className="label flex items-center justify-between">
                  <span>1. Select procedure</span>
                  <span className="text-dim hidden sm:inline">Verified templates</span>
                </div>
                <div className="grid grid-cols-1 sm:grid-cols-2 gap-1.5">
                  {recipes.map((r, i) => (
                    <button
                      key={i}
                      onClick={() => setRecipeIdx(i)}
                      className={cx(
                        'w-full text-left rounded-[2px] border px-3 py-2 transition-colors flex flex-col gap-0.5',
                        i === recipeIdx ? 'border-line2 bg-panel2' : 'border-line bg-ink/40 hover:border-line2'
                      )}
                    >
                      <div className="flex items-center gap-1.5">
                        <span className="font-mono text-[12px] font-semibold text-txt flex-1 truncate">{r.name}</span>
                        {r.interactive && <span className="text-[10px] font-mono text-dim border border-line px-1 rounded-[2px]">TTY</span>}
                        {r.risk && (
                          <span
                            className={cx(
                              'font-mono text-[10.5px] shrink-0',
                              r.risk === 'passive' ? 'text-accent' : r.risk === 'active' ? 'text-warn' : 'text-stamp'
                            )}
                          >
                            {r.risk}
                          </span>
                        )}
                      </div>
                      {r.desc && <div className="text-[11.5px] text-dim leading-snug line-clamp-2">{r.desc}</div>}
                    </button>
                  ))}
                </div>
              </div>

              {/* Inputs */}
              {(recipe?.fields || []).length > 0 && (
                <div className="space-y-3">
                  <div className="flex flex-wrap items-center justify-between gap-2">
                    <span className="label">2. Enter parameters</span>
                    {savedTargets.length > 0 && (
                      <div className="flex items-center gap-1 overflow-x-auto no-scrollbar">
                        {savedTargets.slice(0, 4).map((st) => (
                          <button
                            key={st.id}
                            type="button"
                            className="btn !h-6 !px-2 text-[11px] font-mono"
                            onClick={() => setValues((cur) => ({ ...cur, ...seedFromTarget(recipe.fields, st) }))}
                            title={`Fill parameters from ${st.label}`}
                          >
                            {st.label}
                          </button>
                        ))}
                      </div>
                    )}
                  </div>
                  {recipe.fields.map((f) => (
                    <label key={f.k} className="block">
                      <span className="label block mb-1">
                        {f.label}
                        {f.required ? <span className="text-stamp ml-1">*</span> : ''}
                      </span>
                      <input
                        className="input font-mono"
                        type={f.secret ? 'password' : 'text'}
                        placeholder={f.ph || ''}
                        value={values[f.k] ?? ''}
                        onChange={(e) => setValues((v) => ({ ...v, [f.k]: e.target.value }))}
                        autoCapitalize="off"
                        autoCorrect="off"
                        spellCheck={false}
                      />
                    </label>
                  ))}
                </div>
              )}

              {/* Command preview */}
              <div>
                <div className="label mb-1.5 flex items-center justify-between gap-2">
                  <span>{(recipe?.fields || []).length > 0 ? '3.' : '2.'} Command line</span>
                  <span className="text-dim">Parameters are shell-quoted</span>
                </div>
                <CodeBlock>{cmd}</CodeBlock>
                {missing.length > 0 && (
                  <div className="text-[12px] font-mono text-warn mt-1.5">
                    Required input missing: {missing.join(', ')}
                  </div>
                )}
              </div>

              {/* Execution actions */}
              <div className="flex gap-2">
                <button
                  className={cx('btn flex-1 !h-9', !isInteractive && 'btn-primary')}
                  disabled={!canRun || !tool.installed || busy}
                  onClick={runJob}
                >
                  {busy ? <Spinner size={13} /> : <Icon name="play" size={13} />}
                  Execute
                </button>
                <button
                  className={cx('btn flex-1 !h-9', isInteractive && 'btn-primary')}
                  disabled={!canRun || !tool.installed}
                  onClick={runTerminal}
                >
                  <Icon name="terminal" size={13} />
                  Terminal
                </button>
              </div>
              <div className="text-[12px] text-dim leading-snug">
                Output opens in <strong className="text-sec font-semibold">Readable</strong> mode (structured tables, counts, errors, and next steps). Switch to <strong className="text-sec font-semibold">Raw</strong> for full ANSI logs.
              </div>

              {job && (
                <div ref={outputRef} className="space-y-2 pt-1 scroll-mt-3">
                  <div className="flex items-center justify-between">
                    <span className="label">Output ledger</span>
                    <button className="btn btn-ghost !h-7 text-[12px]" onClick={() => setJob(null)}>
                      Clear
                    </button>
                  </div>
                  <LogConsole jobId={job.id} height="h-80" saveName={tool.id} defaultView="readable" />
                </div>
              )}
            </div>
          )}
        </div>
      </div>
    </>
  )
}

function Guide({ tk, tool }) {
  return (
    <div className="space-y-5">
      <p className="text-[14.5px] text-sec leading-relaxed whitespace-pre-line">{tk.about}</p>
      {tk.when?.length > 0 && (
        <div>
          <div className="label mb-2">Application</div>
          <ul className="space-y-1.5">
            {tk.when.map((w, i) => (
              <li key={i} className="flex gap-2 text-[13.5px] text-sec">
                <span className="text-stamp font-mono shrink-0">→</span>
                <span>{w}</span>
              </li>
            ))}
          </ul>
        </div>
      )}
      {tk.flags?.length > 0 && (
        <div>
          <div className="label mb-2">Reference flags</div>
          <div className="rounded-[2px] border border-line2 divide-y divide-line overflow-hidden">
            {tk.flags.map(([f, d], i) => (
              <div key={i} className="flex gap-3 px-3 py-2 text-[12.5px] bg-ink/40">
                <span className="font-mono text-txt w-28 shrink-0 break-all">{f}</span>
                <span className="text-dim">{d}</span>
              </div>
            ))}
          </div>
        </div>
      )}
      <div className="text-[12px] text-dim font-mono flex flex-wrap gap-4 pt-2 border-t border-line">
        <span>bin: {tool.bin || tool.id}</span>
        <span>cat: {tool.cat}</span>
        <span>source: {tool.kind}</span>
      </div>
      {tk.docs && (
        <a className="btn inline-flex" href={tk.docs} target="_blank" rel="noreferrer">
          Official manual
          <Icon name="external" size={13} />
        </a>
      )}
    </div>
  )
}
