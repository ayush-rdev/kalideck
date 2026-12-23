// Read-only xterm console with intelligent Readable | Raw output interpretation.
import { useEffect, useMemo, useRef, useState } from 'react'
import { Terminal } from '@xterm/xterm'
import { FitAddon } from '@xterm/addon-fit'
import { WebLinksAddon } from '@xterm/addon-web-links'
import { api, wsUrl, cx } from '../lib/api.js'
import { analyzeOutput } from '../lib/outputParser.js'
import Icon from './Icon.jsx'
import { Pill, Spinner, useToast } from './ui.jsx'

// Archival phosphor-on-carbon terminal theme (keeps high contrast on both Carbon and Paper sheets).
const TERM_THEME = {
  background: '#0f0e0d',
  foreground: '#ece7dc',
  cursor: '#c94a38',
  cursorAccent: '#0f0e0d',
  selectionBackground: 'rgba(201, 74, 56, 0.30)',
  black: '#1b1a17',
  red: '#c94a38',
  green: '#72a870',
  yellow: '#c79a4b',
  blue: '#8a9bb0',
  magenta: '#a88fa8',
  cyan: '#6f9b98',
  white: '#ece7dc',
  brightBlack: '#666156',
  brightRed: '#e06755',
  brightGreen: '#8fc08d',
  brightYellow: '#ddb66d',
  brightBlue: '#aab8ca',
  brightMagenta: '#c1aac1',
  brightCyan: '#8fbab7',
  brightWhite: '#faf7f0',
}

export default function LogConsole({
  jobId,
  className,
  height = 'h-64',
  onStatus,
  autoScroll = true,
  saveName,
  defaultView = 'readable',
}) {
  const hostRef = useRef(null)
  const termRef = useRef(null)
  const fitRef = useRef(null)
  const linesRef = useRef([])
  const atBottomRef = useRef(true)
  const [status, setStatus] = useState('running')
  const [exitCode, setExitCode] = useState(null)
  const [lineCount, setLineCount] = useState(0)
  const [view, setView] = useState(defaultView) // readable | raw
  const toast = useToast()

  useEffect(() => {
    if (!hostRef.current) return undefined
    const term = new Terminal({
      fontFamily: '"iA Writer Mono S", ui-monospace, SFMono-Regular, Menlo, Consolas, monospace',
      fontSize: 12.5,
      lineHeight: 1.32,
      convertEol: false,
      disableStdin: true,
      cursorBlink: false,
      scrollback: 20000,
      theme: TERM_THEME,
      allowTransparency: false,
    })
    const fit = new FitAddon()
    term.loadAddon(fit)
    term.loadAddon(new WebLinksAddon())
    term.open(hostRef.current)
    term.onScroll(() => {
      const v = term.buffer.active.viewportY
      const base = term.buffer.active.length - term.rows
      atBottomRef.current = v >= base - 2
    })
    termRef.current = term
    fitRef.current = fit
    const raf = requestAnimationFrame(() => {
      try {
        fit.fit()
      } catch {}
    })
    let t
    const ro = new ResizeObserver(() => {
      clearTimeout(t)
      t = setTimeout(() => {
        try {
          fit.fit()
        } catch {}
      }, 80)
    })
    ro.observe(hostRef.current)
    return () => {
      cancelAnimationFrame(raf)
      clearTimeout(t)
      ro.disconnect()
      term.dispose()
    }
  }, [])

  useEffect(() => {
    if (view === 'raw') {
      requestAnimationFrame(() => {
        try {
          fitRef.current?.fit()
        } catch {}
      })
    }
  }, [view])

  useEffect(() => {
    if (!jobId || !termRef.current) return undefined
    const term = termRef.current
    linesRef.current = []
    setLineCount(0)
    const ws = new WebSocket(wsUrl('/ws/job', { job: jobId }))

    const writeLines = (lines) => {
      if (!lines.length) return
      const keep = autoScroll && atBottomRef.current
      term.write(lines.map((l) => l + '\r\n').join(''))
      if (keep) term.scrollToBottom()
    }

    ws.onmessage = (ev) => {
      let msg
      try {
        msg = JSON.parse(ev.data)
      } catch {
        return
      }
      if (msg.t === 'line') {
        linesRef.current.push(...msg.lines)
        if (linesRef.current.length > 20000) {
          linesRef.current.splice(0, linesRef.current.length - 20000)
        }
        setLineCount(linesRef.current.length)
        writeLines(msg.lines)
      } else if (msg.t === 'status') {
        setStatus(msg.status)
        setExitCode(msg.exitCode)
        onStatus?.(msg.status, msg.exitCode)
        if (msg.status !== 'running') setTimeout(() => ws.close(), 250)
      } else if (msg.t === 'error') {
        setStatus('error')
        writeLines([`[KD-20] ${msg.error}`])
      }
    }

    return () => {
      try {
        ws.close()
      } catch {}
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [jobId])

  const summary = useMemo(
    () => analyzeOutput(linesRef.current, { exitCode, status, hint: saveName }),
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [lineCount, exitCode, status, saveName]
  )

  const running = status === 'running'
  const failed = status === 'error' || (exitCode !== null && exitCode !== 0)

  const saveToLoot = async () => {
    const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19)
    const cleanBase = String(saveName || 'run').replace(/[^A-Za-z0-9._-]/g, '-').slice(0, 40)
    const name = `${cleanBase}-${stamp}.txt`
    try {
      await api('/api/loot/save', {
        method: 'POST',
        body: { name, content: linesRef.current.join('\n') },
      })
      toast(`Archived to loot: ${name}`, 'ok')
    } catch (e) {
      toast(e.message, 'error')
    }
  }

  return (
    <div className={cx('flex flex-col border border-line2 rounded-[2px] overflow-hidden bg-panel', className ?? height)}>
      <div className="flex items-center gap-2 h-9 px-3 border-b border-line2 bg-rail/70 shrink-0">
        {running ? (
          <Spinner size={12} className="text-sec" />
        ) : (
          <Icon name={failed ? 'alert' : 'check'} size={13} className={failed ? 'text-stamp' : 'text-accent'} />
        )}
        <span className="font-mono text-[11.5px] tnum text-sec truncate">
          {running ? 'Running' : status === 'aborted' ? 'Halted' : `Exit ${exitCode ?? '?'}`}
          {lineCount > 0 ? ` · ${lineCount} ln` : ''}
        </span>

        <div className="ml-2 flex items-center border border-line bg-ink rounded-[2px] p-[1px]">
          {[['readable', 'Readable'], ['raw', 'Raw']].map(([k, l]) => (
            <button
              key={k}
              onClick={() => setView(k)}
              className={cx(
                'px-2 h-5 font-mono text-[11px] rounded-[1px] transition-colors',
                view === k ? 'bg-panel2 text-txt' : 'text-dim hover:text-sec'
              )}
            >
              {l}
            </button>
          ))}
        </div>

        <div className="ml-auto flex items-center gap-1">
          {running && jobId && (
            <button
              className="btn btn-danger !h-6 !px-2 text-[11px] font-mono"
              onClick={async () => {
                try {
                  await api(`/api/jobs/${jobId}/abort`, { method: 'POST' })
                } catch (e) {
                  toast(e.message, 'error')
                }
              }}
            >
              <Icon name="stop" size={11} />
              Halt
            </button>
          )}
          {!running && lineCount > 0 && (
            <button className="btn btn-ghost !h-6 !px-2 text-[11px] font-mono" onClick={saveToLoot} title="Save output to ~/kalideck-loot/">
              <Icon name="download" size={12} />
              Save
            </button>
          )}
          <button
            className="btn btn-ghost !h-6 !w-6 !p-0"
            title={view === 'readable' ? 'Copy readable summary' : 'Copy raw output'}
            onClick={async () => {
              try {
                await navigator.clipboard.writeText(
                  view === 'readable' ? summary.markdown : linesRef.current.join('\n')
                )
                toast(view === 'readable' ? 'Summary copied' : 'Raw output copied', 'ok')
              } catch {
                toast('Clipboard unavailable', 'error')
              }
            }}
          >
            <Icon name="copy" size={12} />
          </button>
        </div>
      </div>

      {/* Readable structured digest */}
      <div className={cx('flex-1 min-h-0 overflow-y-auto p-3.5 space-y-3 bg-ink', view !== 'readable' && 'hidden')}>
        <div
          className={cx(
            'border px-3 py-2 rounded-[2px] flex flex-wrap items-baseline justify-between gap-2',
            summary.exit.tone === 'ok'
              ? 'border-accent/50 bg-accent/10'
              : summary.exit.tone === 'danger'
                ? 'border-stamp/50 bg-stamp/10'
                : summary.exit.tone === 'warn'
                  ? 'border-warn/50 bg-warn/10'
                  : 'border-line2 bg-panel'
          )}
        >
          <span className="text-[13.5px] font-semibold text-txt">{summary.exit.title}</span>
          <span className="text-[12px] text-sec">{summary.exit.detail}</span>
        </div>

        <div className="flex flex-wrap gap-2">
          {summary.stats.map((s) => (
            <div key={s.label} className="border border-line bg-panel px-2.5 py-1.5 rounded-[2px] min-w-[78px]">
              <div className="font-mono text-[10.5px] text-dim">{s.label}</div>
              <div
                className={cx(
                  'font-mono text-[16px] font-semibold tnum leading-tight mt-0.5',
                  s.tone === 'danger' ? 'text-stamp' : s.tone === 'warn' ? 'text-warn' : s.accent ? 'text-accent' : 'text-txt'
                )}
              >
                {s.value}
              </div>
            </div>
          ))}
        </div>

        {summary.tables.map((tbl) => (
          <div key={tbl.title} className="space-y-1.5">
            <div className="label">{tbl.title}</div>
            <div className="overflow-x-auto border border-line2 rounded-[2px]">
              <table className="w-full text-left border-collapse font-mono text-[12px]">
                <thead>
                  <tr className="border-b border-line2 bg-panel">
                    {tbl.columns.map((col) => (
                      <th key={col} className="px-2.5 py-1.5 font-normal text-dim whitespace-nowrap">
                        {col}
                      </th>
                    ))}
                  </tr>
                </thead>
                <tbody className="divide-y divide-line">
                  {tbl.rows.map((row, ri) => (
                    <tr key={ri} className="bg-ink hover:bg-panel/60">
                      {row.map((cell, ci) => (
                        <td
                          key={ci}
                          className={cx(
                            'px-2.5 py-1.5 whitespace-nowrap',
                            ci === 0 ? 'text-txt' : cell === 'open' ? 'text-accent' : 'text-sec'
                          )}
                        >
                          {cell}
                        </td>
                      ))}
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </div>
        ))}

        {summary.kv.length > 0 && (
          <div className="grid grid-cols-1 sm:grid-cols-2 gap-1.5">
            {summary.kv.map((pair) => (
              <div key={pair.k} className="border border-line bg-panel px-2.5 py-1.5 rounded-[2px] flex gap-2">
                <span className="font-mono text-[11px] text-dim shrink-0">{pair.k}:</span>
                <span className="font-mono text-[12px] text-txt truncate">{pair.v}</span>
              </div>
            ))}
          </div>
        )}

        {summary.findings.length > 0 && (
          <div className="space-y-1.5">
            <div className="label">Findings</div>
            <div className="space-y-1">
              {summary.findings.slice(0, 30).map((f, i) => (
                <div key={i} className="border border-line bg-panel px-2.5 py-1.5 rounded-[2px] flex items-start gap-2 text-[12px] font-mono">
                  <Pill kind={f.severity === 'critical' || f.severity === 'high' ? 'danger' : f.severity === 'medium' ? 'warn' : 'neutral'}>
                    {f.severity}
                  </Pill>
                  <span className="text-sec break-all">{f.text}</span>
                </div>
              ))}
            </div>
          </div>
        )}

        {summary.lists.map((lst) => (
          <div key={lst.title} className="space-y-1">
            <div className="label">{lst.title} ({lst.items.length})</div>
            <div className="flex flex-wrap gap-1.5">
              {lst.items.map((item) => (
                <span key={item} className="font-mono text-[11.5px] bg-panel border border-line px-2 py-0.5 rounded-[2px] text-sec break-all">
                  {item}
                </span>
              ))}
            </div>
          </div>
        ))}

        {summary.errors.length > 0 && (
          <div className="space-y-1">
            <div className="label text-stamp">Warnings &amp; errors</div>
            <div className="border border-stamp/40 bg-stamp/5 rounded-[2px] p-2.5 space-y-1 font-mono text-[11.5px] text-stamp">
              {summary.errors.map((e, i) => (
                <div key={i} className="break-all">{e}</div>
              ))}
            </div>
          </div>
        )}

        {summary.nextSteps.length > 0 && (
          <div className="border-t border-line pt-2.5 space-y-1">
            <div className="label">Recommended next steps</div>
            <ul className="space-y-1 text-[13px] text-sec">
              {summary.nextSteps.map((ns, i) => (
                <li key={i} className="flex gap-2">
                  <span className="text-stamp font-mono shrink-0">→</span>
                  <span>{ns}</span>
                </li>
              ))}
            </ul>
          </div>
        )}

        {lineCount > 0 && summary.tables.length === 0 && summary.kv.length === 0 && summary.findings.length === 0 && (
          <div className="space-y-1">
            <div className="label">Excerpt (switch to Raw for full ANSI output)</div>
            <pre className="font-mono text-[11.5px] leading-relaxed bg-panel border border-line rounded-[2px] p-2.5 overflow-x-auto text-sec whitespace-pre-wrap break-all">
              {summary.rawPreview}
            </pre>
          </div>
        )}
      </div>

      {/* Raw xterm view (always mounted so live ANSI buffer never drops lines) */}
      <div ref={hostRef} className={cx('xterm-host flex-1 min-h-0', view !== 'raw' && 'hidden')} />
    </div>
  )
}

export { TERM_THEME }
