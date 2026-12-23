// Interactive native-feeling terminal: xterm.js <-> /ws/term (Docker PTY or local forkpty/ConPTY).
import { useCallback, useEffect, useRef, useState } from 'react'
import { Terminal } from '@xterm/xterm'
import { FitAddon } from '@xterm/addon-fit'
import { WebLinksAddon } from '@xterm/addon-web-links'
import { wsUrl, cx } from '../lib/api.js'
import { useStored } from '../lib/hooks.js'
import Icon from './Icon.jsx'
import { TERM_THEME } from './LogConsole.jsx'
import { useTerminals } from './TerminalProvider.jsx'
import { StatusDot, useToast } from './ui.jsx'

const CTRL_CHARS = {
  ' ': '\x00',
  '?': '\x7f',
  '@': '\x00',
  '[': '\x1b',
  '\\': '\x1c',
  ']': '\x1d',
  '^': '\x1e',
  _: '\x1f',
}

const enc = new TextEncoder()

export default function TerminalView({ tab, active }) {
  const hostRef = useRef(null)
  const termRef = useRef(null)
  const fitRef = useRef(null)
  const wsRef = useRef(null)
  const termIdRef = useRef(tab.termId)
  const ctrlRef = useRef(false)
  const retryRef = useRef(0)
  const timerRef = useRef(null)
  const unmountedRef = useRef(false)
  const [ctrlArmed, setCtrlArmed] = useState(false)
  const [status, setStatus] = useState('connecting') // connecting | ready | reconnect | exited
  const [backend, setBackend] = useState('')
  const [pasteOpen, setPasteOpen] = useState(false)
  const [pasteText, setPasteText] = useState('')
  const [fontSize, setFontSize] = useStored('deck.fontsize', 13)
  const { patchTab } = useTerminals()
  const toast = useToast()
  const inputSentRef = useRef(!!tab.inputSent)

  const sendInput = useCallback((text) => {
    const ws = wsRef.current
    if (!ws || ws.readyState !== 1) return
    // Binary frames avoid JSON overhead for crisp native typing latency.
    ws.send(enc.encode(text))
  }, [])

  const sendCtrl = useCallback((obj) => {
    const ws = wsRef.current
    if (ws && ws.readyState === 1) ws.send(JSON.stringify(obj))
  }, [])

  useEffect(() => {
    unmountedRef.current = false
    const term = new Terminal({
      fontFamily: '"iA Writer Mono S", ui-monospace, SFMono-Regular, Menlo, Consolas, monospace',
      fontSize,
      lineHeight: 1.2,
      cursorBlink: true,
      cursorStyle: 'block',
      scrollback: 10000,
      macOptionIsMeta: true,
      theme: TERM_THEME,
      allowTransparency: false,
    })
    const fit = new FitAddon()
    term.loadAddon(fit)
    term.loadAddon(new WebLinksAddon())
    term.open(hostRef.current)
    termRef.current = term
    fitRef.current = fit

    term.onData((d) => {
      let data = d
      if (ctrlRef.current && d.length === 1) {
        ctrlRef.current = false
        setCtrlArmed(false)
        const up = d.toUpperCase()
        data = CTRL_CHARS[d] ?? (/[a-zA-Z@]/.test(d) ? String.fromCharCode(up.charCodeAt(0) - 64) : d)
      }
      sendInput(data)
    })

    const raf = requestAnimationFrame(() => {
      try {
        fit.fit()
        term.focus()
      } catch {}
    })
    return () => {
      unmountedRef.current = true
      cancelAnimationFrame(raf)
      clearTimeout(timerRef.current)
      try {
        wsRef.current?.close()
      } catch {}
      term.dispose()
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  const connect = useCallback(() => {
    if (unmountedRef.current) return
    const term = termRef.current
    if (!term) return
    try {
      fitRef.current?.fit()
    } catch {}
    const cols = term.cols || 100
    const rows = term.rows || 30
    const params = termIdRef.current
      ? { term: termIdRef.current, cols, rows }
      : { preset: tab.preset, cmd: tab.cmd, cols, rows }

    setStatus((s) => (s === 'ready' ? 'reconnect' : 'connecting'))
    const ws = new WebSocket(wsUrl('/ws/term', params))
    ws.binaryType = 'arraybuffer'
    wsRef.current = ws

    ws.onopen = () => {
      retryRef.current = 0
      setStatus('ready')
      sendCtrl({ t: 'resize', cols, rows })
      term.focus()
      if (tab.input && !inputSentRef.current) {
        inputSentRef.current = true
        patchTab(tab.id, { inputSent: true })
        setTimeout(() => sendInput(tab.input), 350)
      }
    }

    ws.onmessage = (ev) => {
      if (typeof ev.data === 'string') {
        let msg
        try {
          msg = JSON.parse(ev.data)
        } catch {
          return
        }
        if (msg.t === 'ready') {
          termIdRef.current = msg.term
          if (msg.backend) setBackend(msg.backend)
          patchTab(tab.id, { termId: msg.term })
        } else if (msg.t === 'exit') {
          setStatus('exited')
          term.write('\r\n\x1b[2m[session exited]\x1b[0m\r\n')
        } else if (msg.t === 'error') {
          setStatus('exited')
          term.write(`\r\n\x1b[31m[kalideck] ${msg.error}\x1b[0m\r\n`)
        }
        return
      }
      term.write(new Uint8Array(ev.data))
    }

    ws.onclose = () => {
      if (unmountedRef.current) return
      setStatus((s) => {
        if (s === 'exited') return 'exited'
        if (retryRef.current < 4 && termIdRef.current) {
          const delay = Math.min(800 * 2 ** retryRef.current, 6000)
          retryRef.current += 1
          timerRef.current = setTimeout(() => connect(), delay)
        }
        return 'reconnect'
      })
    }
    ws.onerror = () => {}
  }, [tab, sendCtrl, sendInput, patchTab])

  useEffect(() => {
    connect()
    return () => {
      clearTimeout(timerRef.current)
      try {
        wsRef.current?.close()
      } catch {}
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  useEffect(() => {
    if (!active || !hostRef.current) return undefined
    let t
    const refit = () => {
      clearTimeout(t)
      t = setTimeout(() => {
        if (!termRef.current || !fitRef.current) return
        const beforeC = termRef.current.cols
        const beforeR = termRef.current.rows
        try {
          fitRef.current.fit()
        } catch {}
        if (beforeC !== termRef.current.cols || beforeR !== termRef.current.rows) {
          sendCtrl({ t: 'resize', cols: termRef.current.cols, rows: termRef.current.rows })
        }
      }, 60)
    }
    const ro = new ResizeObserver(refit)
    ro.observe(hostRef.current)
    window.addEventListener('orientationchange', refit)
    window.addEventListener('resize', refit)
    window.visualViewport?.addEventListener('resize', refit)
    return () => {
      clearTimeout(t)
      ro.disconnect()
      window.removeEventListener('orientationchange', refit)
      window.removeEventListener('resize', refit)
      window.visualViewport?.removeEventListener('resize', refit)
    }
  }, [active, sendCtrl])

  useEffect(() => {
    if (termRef.current) termRef.current.options.fontSize = fontSize
    try {
      fitRef.current?.fit()
      if (termRef.current) {
        sendCtrl({ t: 'resize', cols: termRef.current.cols, rows: termRef.current.rows })
      }
    } catch {}
  }, [fontSize, sendCtrl])

  const restartSession = () => {
    clearTimeout(timerRef.current)
    try {
      wsRef.current?.close()
    } catch {}
    termIdRef.current = null
    retryRef.current = 0
    patchTab(tab.id, { termId: null, inputSent: true })
    termRef.current?.clear()
    connect()
  }

  const sendKeys = (s) => {
    sendInput(s)
    termRef.current?.focus()
  }

  const handlePaste = async () => {
    try {
      const text = await navigator.clipboard.readText()
      if (text) sendInput(text)
      termRef.current?.focus()
    } catch {
      setPasteText('')
      setPasteOpen(true)
    }
  }

  if (!active) return null

  const keyBtn = 'btn !h-9 !min-w-[38px] !px-2.5 font-mono text-[12px] shrink-0'

  return (
    <div className="flex flex-col h-full min-h-0 bg-[var(--bg-term)]">
      {/* Slim drafting status strip */}
      <div className="flex items-center gap-2 px-3 h-9 border-b border-line2 bg-panel shrink-0">
        <StatusDot
          on={status !== 'exited'}
          tone={status === 'ready' ? 'ok' : status === 'exited' ? 'danger' : 'warn'}
        />
        <span className="font-mono text-[12px] text-sec truncate flex-1">
          {tab.title}
          <span className="text-dim">
            {backend ? ` · ${backend}` : ''} · {status}
          </span>
        </span>
        <button
          className="btn btn-ghost !h-7 !px-2 font-mono text-[11px]"
          onClick={() => setFontSize((f) => Math.max(10, f - 1))}
          title="Smaller font"
        >
          A-
        </button>
        <button
          className="btn btn-ghost !h-7 !px-2 font-mono text-[11px]"
          onClick={() => setFontSize((f) => Math.min(22, f + 1))}
          title="Larger font"
        >
          A+
        </button>
        <button
          className="btn btn-ghost !h-7 !w-7 !p-0"
          title="Restart session"
          onClick={restartSession}
        >
          <Icon name="refresh" size={14} />
        </button>
      </div>

      {/* Main terminal surface */}
      <div className="relative flex-1 min-h-0">
        <div ref={hostRef} className="xterm-host absolute inset-0" />
        {(status === 'connecting' || status === 'reconnect') && (
          <div className="absolute inset-0 grid place-items-center bg-ink/80">
            <button className="btn btn-primary" onClick={() => connect()}>
              <Icon name="refresh" size={14} />
              {status === 'connecting' ? 'Connecting' : 'Reconnect'}
            </button>
          </div>
        )}
        {status === 'exited' && (
          <div className="absolute inset-x-0 bottom-4 flex justify-center">
            <button className="btn btn-primary" onClick={restartSession}>
              <Icon name="refresh" size={14} />
              Restart session
            </button>
          </div>
        )}
        {pasteOpen && (
          <div className="absolute inset-0 z-20 grid place-items-center bg-black/70 p-4">
            <div className="w-full max-w-md card p-4 space-y-3">
              <div className="label">Paste text into terminal</div>
              <textarea
                rows={4}
                className="input font-mono text-[12px]"
                value={pasteText}
                onChange={(e) => setPasteText(e.target.value)}
                autoFocus
              />
              <div className="flex justify-end gap-2">
                <button className="btn" onClick={() => setPasteOpen(false)}>
                  Cancel
                </button>
                <button
                  className="btn btn-primary"
                  onClick={() => {
                    if (pasteText) sendInput(pasteText)
                    setPasteOpen(false)
                    termRef.current?.focus()
                  }}
                >
                  Paste
                </button>
              </div>
            </div>
          </div>
        )}
      </div>

      {/* Touch-friendly keycap bar */}
      <div className="shrink-0 border-t border-line bg-rail overflow-x-auto no-scrollbar">
        <div className="flex items-center gap-1.5 px-2.5 py-1.5 min-w-max">
          <button
            className={cx(keyBtn, ctrlArmed && 'btn-primary')}
            onClick={() => {
              ctrlRef.current = !ctrlRef.current
              setCtrlArmed((v) => !v)
            }}
          >
            Ctrl
          </button>
          <button className={keyBtn} onClick={() => sendKeys('\x1b')}>Esc</button>
          <button className={keyBtn} onClick={() => sendKeys('\t')}>Tab</button>
          <span className="w-px h-5 bg-line mx-0.5" />
          <button className={keyBtn} onClick={() => sendKeys('\x1b[A')}>↑</button>
          <button className={keyBtn} onClick={() => sendKeys('\x1b[B')}>↓</button>
          <button className={keyBtn} onClick={() => sendKeys('\x1b[D')}>←</button>
          <button className={keyBtn} onClick={() => sendKeys('\x1b[C')}>→</button>
          <span className="w-px h-5 bg-line mx-0.5" />
          <button className={keyBtn} onClick={() => sendKeys('\x03')}>^C</button>
          <button className={keyBtn} onClick={() => sendKeys('\x04')}>^D</button>
          <button className={keyBtn} onClick={() => sendKeys('\x0c')}>^L</button>
          <button className={keyBtn} onClick={() => sendKeys('/')}>/</button>
          <button className={keyBtn} onClick={() => sendKeys('|')}>|</button>
          <button className={keyBtn} onClick={() => sendKeys('-')}>-</button>
          <button className={keyBtn} onClick={() => sendKeys('~')}>~</button>
          <span className="w-px h-5 bg-line mx-0.5" />
          <button
            className={keyBtn}
            onClick={() => {
              termRef.current?.focus()
              toast('Keyboard focused', 'info')
            }}
            aria-label="Focus keyboard"
            title="Focus keyboard"
          >
            <Icon name="keyboard" size={14} />
          </button>
          <button className={keyBtn} onClick={handlePaste} aria-label="Paste" title="Paste">
            <Icon name="clipboard" size={14} />
          </button>
        </div>
      </div>
    </div>
  )
}
