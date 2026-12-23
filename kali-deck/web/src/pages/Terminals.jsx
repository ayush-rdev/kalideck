// § 02 Terminals: tabbed native/container PTY sessions with 512 KB replay.
import { useEffect, useRef, useState } from 'react'
import Icon from '../components/Icon.jsx'
import TerminalView from '../components/TerminalView.jsx'
import { cx } from '../lib/api.js'
import { useTerminals } from '../components/TerminalProvider.jsx'

const PRESETS = [
  { preset: 'shell', label: 'Shell', icon: 'terminal', hint: 'Default interactive shell' },
  { preset: 'tui', label: 'kali-tui', icon: 'layers', hint: 'Tool manager interface' },
  { preset: 'root', label: 'Root', icon: 'lock', hint: 'Elevated session (sudo/su)' },
  { preset: 'msf', label: 'Metasploit', icon: 'activity', hint: 'msfconsole -q' },
]

export default function Terminals({ meta }) {
  const { tabs, activeId, setActiveId, openTerminal, closeTab } = useTerminals()
  const [adding, setAdding] = useState(false)
  const stripRef = useRef(null)
  const active = tabs.find((t) => t.id === activeId) || null

  useEffect(() => {
    const el = stripRef.current?.querySelector('[data-active="1"]')
    el?.scrollIntoView({ block: 'nearest', inline: 'nearest' })
  }, [activeId])

  return (
    <div className="h-full flex flex-col min-h-0 bg-ink">
      {/* Compact ruled tab bar */}
      <div className="shrink-0 border-b border-line2 bg-rail flex items-center gap-2 px-3 h-11">
        <span className="hidden sm:inline font-mono text-[11px] text-stamp shrink-0 pr-1">§02</span>
        <div
          ref={stripRef}
          className="flex items-center gap-1 overflow-x-auto no-scrollbar flex-1 min-w-0"
        >
          {tabs.length === 0 ? (
            <span className="text-[12px] text-dim font-mono px-1">
              {meta?.mode === 'docker' ? 'docker · kali-lab' : `native · ${meta?.os || 'shell'}`}
            </span>
          ) : (
            tabs.map((t) => (
              <div
                key={t.id}
                data-active={t.id === activeId ? '1' : '0'}
                className={cx(
                  'group flex items-center gap-2 rounded-[2px] border px-2.5 h-7 shrink-0 max-w-[180px] cursor-pointer transition-colors',
                  t.id === activeId
                    ? 'border-line2 bg-panel2 text-txt'
                    : 'border-transparent text-dim hover:text-sec hover:bg-panel'
                )}
                onClick={() => setActiveId(t.id)}
              >
                <Icon name="terminal" size={13} className="shrink-0" />
                <span className="font-mono text-[12px] truncate">{t.title}</span>
                <button
                  className="text-dim hover:text-txt -mr-1"
                  onClick={(e) => {
                    e.stopPropagation()
                    closeTab(t.id)
                  }}
                  aria-label="Close tab"
                >
                  <Icon name="x" size={12} />
                </button>
              </div>
            ))
          )}
        </div>

        <div className="relative shrink-0">
          <button className="btn !h-7 !px-2.5 text-[12px]" onClick={() => setAdding((a) => !a)}>
            <Icon name="plus" size={13} />
            New
          </button>
          {adding && (
            <>
              <div className="fixed inset-0 z-30" onClick={() => setAdding(false)} />
              <div className="absolute right-0 top-[calc(100%+6px)] z-40 w-60 card border-line2 p-1.5 space-y-0.5 fade-in">
                {PRESETS.map((p) => (
                  <button
                    key={p.preset}
                    className="w-full flex items-center gap-2.5 rounded-[2px] px-2.5 py-2 text-left hover:bg-panel2 transition-colors"
                    onClick={() => {
                      setAdding(false)
                      openTerminal({ title: p.label, preset: p.preset })
                    }}
                  >
                    <Icon name={p.icon} size={15} className="text-dim shrink-0" />
                    <span className="min-w-0">
                      <span className="block text-[13.5px] font-semibold text-txt">{p.label}</span>
                      <span className="block text-[11.5px] text-dim font-mono">{p.hint}</span>
                    </span>
                  </button>
                ))}
              </div>
            </>
          )}
        </div>
      </div>

      {/* Terminal viewport */}
      <div className="flex-1 min-h-0">
        {active ? (
          <TerminalView key={active.id} tab={active} active />
        ) : (
          <div className="h-full grid place-items-center p-5 overflow-y-auto">
            <div className="w-full max-w-lg card overflow-hidden fade-in">
              <div className="h-[2px] bg-stamp" />
              <div className="p-6 space-y-5">
                <div>
                  <div className="font-mono text-[11px] text-stamp mb-1">§ 02 · Interactive PTY</div>
                  <h1 className="text-[22px] font-semibold text-txt leading-tight">Open a terminal</h1>
                  <p className="text-[13.5px] text-dim mt-1.5 leading-relaxed">
                    Native PTY sessions backed by a 512 KB scrollback ring. Switch tabs or reconnect without halting running commands.
                  </p>
                </div>
                <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5">
                  {PRESETS.map((p) => (
                    <button
                      key={p.preset}
                      onClick={() => openTerminal({ title: p.label, preset: p.preset })}
                      className={cx(
                        'flex items-start gap-3 rounded-[2px] border px-3.5 py-3 text-left transition-colors',
                        p.preset === 'shell'
                          ? 'border-line2 bg-panel2 hover:border-txt/50'
                          : 'border-line bg-ink/50 hover:bg-panel2/60 hover:border-line2'
                      )}
                    >
                      <Icon name={p.icon} size={16} className="text-dim mt-0.5 shrink-0" />
                      <div className="min-w-0">
                        <div className="text-[14px] font-semibold text-txt">{p.label}</div>
                        <div className="text-[11.5px] font-mono text-dim mt-0.5">{p.hint}</div>
                      </div>
                    </button>
                  ))}
                </div>
                <div className="flex flex-wrap items-center gap-2 text-[12px] text-dim pt-2 border-t border-line">
                  <span className="font-mono">Shortcut</span>
                  <kbd className="kbd">Ctrl</kbd>
                  <kbd className="kbd">Shift</kbd>
                  <kbd className="kbd">T</kbd>
                  <span className="ml-auto font-mono">
                    mode: {meta?.mode || 'auto'}
                  </span>
                </div>
              </div>
            </div>
          </div>
        )}
      </div>
    </div>
  )
}
