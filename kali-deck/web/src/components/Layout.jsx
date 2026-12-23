// Shell: desktop drafting rail (>=1024px), tablet icon rail (768-1023px), phone dock (<768px).
import { useEffect, useMemo, useRef, useState } from 'react'
import Icon from './Icon.jsx'
import { api, cx } from '../lib/api.js'
import { go, useHashRoute } from '../lib/hooks.js'
import { useTerminals } from './TerminalProvider.jsx'
import { StatusDot } from './ui.jsx'

export const NAV = [
  { route: '/dashboard', sec: '01', label: 'Overview', icon: 'grid', group: 'Workspace' },
  { route: '/terminals', sec: '02', label: 'Terminals', icon: 'terminal', group: 'Workspace' },
  { route: '/tools', sec: '03', label: 'Instruments', icon: 'crosshair', group: 'Workspace' },
  { route: '/runbooks', sec: '04', label: 'Runbooks', icon: 'sliders', group: 'Workspace' },
  { route: '/library', sec: '05', label: 'Reference', icon: 'layers', group: 'Workspace' },
  { route: '/docker', sec: '06', label: 'Containers', icon: 'box', group: 'System' },
  { route: '/privacy', sec: '07', label: 'Privacy', icon: 'shield', group: 'System' },
  { route: '/llms', sec: '08', label: 'Models', icon: 'cpu', group: 'System' },
]

const MOBILE_MAIN = ['/dashboard', '/terminals', '/tools', '/privacy']
const MOBILE_MORE = NAV.filter((n) => !MOBILE_MAIN.includes(n.route))

function useTheme() {
  const [theme, setTheme] = useState(() => document.documentElement.dataset.theme || 'carbon')
  const toggle = () => {
    const next = theme === 'carbon' ? 'paper' : 'carbon'
    document.documentElement.dataset.theme = next
    setTheme(next)
    try {
      localStorage.setItem('deck.theme', next)
    } catch {}
  }
  return [theme, toggle]
}

export default function Layout({ children, onLogout, meta }) {
  const route = useHashRoute()
  const [sheet, setSheet] = useState(false)
  const [paletteOpen, setPaletteOpen] = useState(false)
  const [theme, toggleTheme] = useTheme()
  const { tabs, openTerminal } = useTerminals()
  const runningTabs = tabs.length
  const current = NAV.find((n) => route.startsWith(n.route)) || NAV[0]

  useEffect(() => {
    const onKey = (e) => {
      if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'k') {
        e.preventDefault()
        setPaletteOpen((v) => !v)
      } else if ((e.metaKey || e.ctrlKey) && e.shiftKey && e.key.toLowerCase() === 't') {
        e.preventDefault()
        openTerminal({ title: 'shell', preset: 'shell' })
      }
    }
    window.addEventListener('keydown', onKey)
    return () => window.removeEventListener('keydown', onKey)
  }, [openTerminal])

  const logout = async () => {
    try {
      await api('/api/logout', { method: 'POST' })
    } catch {}
    onLogout?.()
  }

  const workspaceNav = NAV.filter((n) => n.group === 'Workspace')
  const systemNav = NAV.filter((n) => n.group === 'System')

  const renderDesktopItem = (n) => {
    const active = route.startsWith(n.route)
    return (
      <button
        key={n.route}
        onClick={() => go(n.route)}
        className={cx(
          'w-full h-9 flex items-center gap-2.5 rounded-[2px] px-2.5 text-[14px] transition-colors border',
          active
            ? 'bg-panel2 text-txt font-semibold border-line2'
            : 'text-sec hover:text-txt hover:bg-panel border-transparent'
        )}
      >
        <span className={cx('font-mono text-[11px] tnum w-5 shrink-0 text-left', active ? 'text-stamp' : 'text-dim')}>
          {n.sec}
        </span>
        <span className="flex-1 text-left truncate">{n.label}</span>
        {n.route === '/terminals' && runningTabs > 0 && (
          <span className="font-mono text-[11px] tnum text-accent">{runningTabs}</span>
        )}
      </button>
    )
  }

  return (
    <div className="h-full flex bg-ink text-txt">
      {/* Desktop ruled drafting rail (>=1024px) */}
      <aside className="hidden lg:flex w-[236px] shrink-0 flex-col border-r border-line2 bg-rail">
        <div className="flex items-center gap-2.5 px-4 h-16 border-b border-line2 select-none">
          <span className="grid place-items-center h-8 w-8 rounded-[2px] border border-line2 bg-panel text-txt shrink-0">
            <Icon name="brand" size={16} />
          </span>
          <div className="min-w-0">
            <div className="text-[16px] font-semibold tracking-tight text-txt leading-none">
              Kali Deck
            </div>
            <div className="font-mono text-[11px] text-dim leading-none mt-1 truncate">
              KD-20 · {meta?.mode === 'docker' ? 'container' : 'native'}
            </div>
          </div>
        </div>

        <div className="px-3 pt-3">
          <button
            type="button"
            onClick={() => setPaletteOpen(true)}
            className="w-full h-9 flex items-center gap-2 rounded-[2px] border border-line2 bg-panel px-2.5 text-[13px] text-dim hover:text-txt transition-colors"
          >
            <Icon name="search" size={14} />
            <span className="flex-1 text-left font-mono text-[12px]">Index</span>
            <kbd className="kbd">Ctrl K</kbd>
          </button>
        </div>

        <nav className="flex-1 px-3 py-4 overflow-y-auto">
          <div className="px-2.5 mb-2 label">§ Operations</div>
          <div className="space-y-0.5">{workspaceNav.map(renderDesktopItem)}</div>

          <div className="px-2.5 mt-6 mb-2 label">§ Apparatus</div>
          <div className="space-y-0.5">{systemNav.map(renderDesktopItem)}</div>
        </nav>

        <div className="p-3 border-t border-line2 space-y-1.5">
          <button
            onClick={toggleTheme}
            className="w-full h-8 flex items-center gap-2.5 rounded-[2px] px-2.5 text-[12.5px] font-mono text-sec hover:text-txt hover:bg-panel transition-colors"
          >
            <Icon name="contrast" size={14} />
            <span className="flex-1 text-left">Sheet: {theme === 'paper' ? 'Paper' : 'Carbon'}</span>
          </button>
          <div className="flex items-center gap-2 px-2.5 py-1 text-[11.5px] font-mono text-dim">
            <StatusDot on />
            <span className="truncate">
              {meta?.os || 'linux'}
              {meta?.termux ? ' · termux' : meta?.wsl ? ' · wsl' : ''}
            </span>
          </div>
          <button
            onClick={logout}
            className="w-full h-8 flex items-center gap-2.5 rounded-[2px] px-2.5 text-[13px] text-sec hover:text-stamp hover:bg-panel transition-colors"
          >
            <Icon name="logout" size={14} />
            <span>Sign out</span>
          </button>
        </div>
      </aside>

      {/* Tablet compact icon rail (768px – 1023px) */}
      <aside className="hidden md:flex lg:hidden w-[68px] shrink-0 flex-col items-center border-r border-line2 bg-rail py-3 gap-2">
        <button
          onClick={() => go('/dashboard')}
          className="h-9 w-9 grid place-items-center rounded-[2px] border border-line2 bg-panel text-txt mb-2"
          title="Kali Deck · KD-20"
        >
          <Icon name="brand" size={16} />
        </button>
        <nav className="flex-1 flex flex-col items-center gap-1.5 overflow-y-auto">
          {NAV.map((n) => {
            const active = route.startsWith(n.route)
            return (
              <button
                key={n.route}
                onClick={() => go(n.route)}
                title={`${n.sec} ${n.label}`}
                aria-label={n.label}
                className={cx(
                  'relative h-10 w-10 grid place-items-center rounded-[2px] border transition-colors',
                  active ? 'bg-panel2 border-line2 text-txt' : 'border-transparent text-dim hover:text-txt hover:bg-panel'
                )}
              >
                <Icon name={n.icon} size={17} />
                {n.route === '/terminals' && runningTabs > 0 && (
                  <span className="absolute top-1 right-1 h-1.5 w-1.5 rounded-[1px] bg-accent" />
                )}
              </button>
            )
          })}
        </nav>
        <button
          onClick={toggleTheme}
          title="Toggle Paper / Carbon sheet"
          className="h-9 w-9 grid place-items-center rounded-[2px] border border-line text-dim hover:text-txt"
        >
          <Icon name="contrast" size={16} />
        </button>
        <button
          onClick={logout}
          title="Sign out"
          className="h-9 w-9 grid place-items-center rounded-[2px] border border-line text-dim hover:text-stamp"
        >
          <Icon name="logout" size={16} />
        </button>
      </aside>

      {/* Main viewport */}
      <div className="flex-1 flex flex-col min-w-0">
        {/* Phone header (<768px) */}
        <header className="md:hidden flex items-center gap-2.5 h-12 px-3 border-b border-line2 bg-rail shrink-0">
          <span className="grid place-items-center h-7 w-7 rounded-[2px] border border-line2 bg-panel text-txt">
            <Icon name="brand" size={14} />
          </span>
          <span className="font-mono text-[11px] text-stamp">§{current.sec}</span>
          <span className="text-[15px] font-semibold truncate">{current.label}</span>
          <div className="ml-auto flex items-center gap-1">
            <button onClick={toggleTheme} className="btn btn-ghost !h-8 !w-8 !p-0" aria-label="Toggle theme">
              <Icon name="contrast" size={16} />
            </button>
            <button onClick={() => setPaletteOpen(true)} className="btn btn-ghost !h-8 !w-8 !p-0" aria-label="Index">
              <Icon name="search" size={16} />
            </button>
            <button onClick={logout} className="btn btn-ghost !h-8 !w-8 !p-0" aria-label="Sign out">
              <Icon name="logout" size={16} />
            </button>
          </div>
        </header>

        <main className="flex-1 min-h-0 overflow-hidden">{children}</main>

        {/* Phone bottom dock (<768px) */}
        <nav
          className="md:hidden shrink-0 border-t border-line2 bg-rail flex items-stretch"
          style={{ paddingBottom: 'env(safe-area-inset-bottom)' }}
        >
          {NAV.filter((n) => MOBILE_MAIN.includes(n.route)).map((n) => {
            const active = route.startsWith(n.route)
            return (
              <button
                key={n.route}
                onClick={() => go(n.route)}
                className={cx(
                  'flex-1 flex flex-col items-center justify-center gap-0.5 py-2 min-h-[54px] relative border-t-2',
                  active ? 'text-txt border-stamp' : 'text-dim border-transparent'
                )}
              >
                <Icon name={n.icon} size={17} />
                <span className="text-[11px] font-mono">{n.label === 'Instruments' ? 'Tools' : n.label}</span>
                {n.route === '/terminals' && runningTabs > 0 && (
                  <span className="absolute top-1.5 right-[24%] h-1.5 w-1.5 rounded-[1px] bg-accent" />
                )}
              </button>
            )
          })}
          <button
            onClick={() => setSheet(true)}
            className={cx(
              'flex-1 flex flex-col items-center justify-center gap-0.5 py-2 min-h-[54px] border-t-2',
              MOBILE_MORE.some((n) => route.startsWith(n.route)) ? 'text-txt border-stamp' : 'text-dim border-transparent'
            )}
          >
            <Icon name="more" size={17} />
            <span className="text-[11px] font-mono">More</span>
          </button>
        </nav>
      </div>

      {/* Phone More drawer */}
      {sheet && (
        <div className="md:hidden fixed inset-0 z-50 flex items-end" onClick={() => setSheet(false)}>
          <div className="absolute inset-0 bg-black/65" />
          <div
            className="fade-in relative w-full bg-panel border-t border-line2 pb-[env(safe-area-inset-bottom)]"
            onClick={(e) => e.stopPropagation()}
          >
            <div className="flex items-center justify-between h-11 px-4 border-b border-line2">
              <span className="label">Additional sections</span>
              <button className="btn btn-ghost !h-8 !w-8 !p-0" onClick={() => setSheet(false)}>
                <Icon name="x" size={16} />
              </button>
            </div>
            <div className="p-3 grid grid-cols-2 gap-2">
              {MOBILE_MORE.map((n) => (
                <button
                  key={n.route}
                  className="btn !h-11 justify-start"
                  onClick={() => {
                    go(n.route)
                    setSheet(false)
                  }}
                >
                  <span className="font-mono text-[11px] text-stamp">{n.sec}</span>
                  <span>{n.label}</span>
                </button>
              ))}
              <button
                className="btn btn-danger !h-11 justify-start col-span-2"
                onClick={() => {
                  setSheet(false)
                  logout()
                }}
              >
                <Icon name="logout" size={15} />
                <span>Sign out</span>
              </button>
            </div>
          </div>
        </div>
      )}

      {paletteOpen && (
        <CommandPalette
          onClose={() => setPaletteOpen(false)}
          onNewTerm={(preset, title) => openTerminal({ title, preset })}
          onToggleTheme={toggleTheme}
        />
      )}
    </div>
  )
}

function CommandPalette({ onClose, onNewTerm, onToggleTheme }) {
  const [q, setQ] = useState('')
  const [idx, setIdx] = useState(0)
  const inputRef = useRef(null)

  useEffect(() => {
    inputRef.current?.focus()
  }, [])

  const actions = useMemo(() => {
    const base = [
      ...NAV.map((n) => ({ id: n.route, label: `${n.sec} · ${n.label}`, icon: n.icon, hint: 'Section', run: () => go(n.route) })),
      { id: 't-shell', label: 'Open shell terminal', icon: 'terminal', hint: 'PTY', run: () => onNewTerm('shell', 'shell') },
      { id: 't-tui', label: 'Open kali-tui', icon: 'layers', hint: 'PTY', run: () => onNewTerm('tui', 'kali-tui') },
      { id: 't-root', label: 'Open root shell', icon: 'lock', hint: 'PTY', run: () => onNewTerm('root', 'root') },
      { id: 'theme', label: 'Switch sheet theme (Paper / Carbon)', icon: 'contrast', hint: 'Display', run: () => onToggleTheme() },
    ]
    const needle = q.trim().toLowerCase()
    if (!needle) return base
    return base.filter((a) => a.label.toLowerCase().includes(needle) || a.hint.toLowerCase().includes(needle))
  }, [q, onNewTerm, onToggleTheme])

  useEffect(() => {
    setIdx(0)
  }, [q])

  const onKeyDown = (e) => {
    if (e.key === 'Escape') onClose()
    else if (e.key === 'ArrowDown') {
      e.preventDefault()
      setIdx((i) => Math.min(i + 1, Math.max(0, actions.length - 1)))
    } else if (e.key === 'ArrowUp') {
      e.preventDefault()
      setIdx((i) => Math.max(i - 1, 0))
    } else if (e.key === 'Enter' && actions[idx]) {
      actions[idx].run()
      onClose()
    }
  }

  return (
    <div className="fixed inset-0 z-[70] flex items-start justify-center pt-[12vh] px-4" onClick={onClose}>
      <div className="absolute inset-0 bg-black/65" />
      <div
        className="fade-in relative w-full max-w-lg rounded-[2px] border border-line2 bg-panel overflow-hidden"
        onClick={(e) => e.stopPropagation()}
      >
        <div className="flex items-center gap-2.5 px-4 h-12 border-b border-line2 bg-rail/50">
          <Icon name="search" size={15} className="text-dim shrink-0" />
          <input
            ref={inputRef}
            className="flex-1 bg-transparent font-mono text-[13px] text-txt placeholder:text-dim outline-none"
            placeholder="Jump to section or command"
            value={q}
            onChange={(e) => setQ(e.target.value)}
            onKeyDown={onKeyDown}
          />
          <kbd className="kbd">Esc</kbd>
        </div>
        <div className="max-h-80 overflow-y-auto p-1.5">
          {actions.length === 0 ? (
            <div className="py-8 text-center text-[13px] text-dim font-mono">No matching entry</div>
          ) : (
            actions.map((a, i) => (
              <button
                key={a.id}
                onMouseEnter={() => setIdx(i)}
                onClick={() => {
                  a.run()
                  onClose()
                }}
                className={cx(
                  'w-full h-9 px-3 rounded-[2px] flex items-center gap-2.5 text-[13.5px] transition-colors',
                  i === idx ? 'bg-panel2 text-txt font-semibold' : 'text-sec'
                )}
              >
                <Icon name={a.icon} size={15} className="text-dim" />
                <span className="flex-1 text-left truncate">{a.label}</span>
                <span className="text-[11px] font-mono text-dim">{a.hint}</span>
              </button>
            ))
          )}
        </div>
      </div>
    </div>
  )
}
