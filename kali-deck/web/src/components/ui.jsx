// Shared UI primitives: archival drafting plates, stamped badges, gauges, modals.
import { createContext, useCallback, useContext, useEffect, useState } from 'react'
import Icon from './Icon.jsx'
import { cx } from '../lib/api.js'

const ToastCtx = createContext(() => {})

export function ToastProvider({ children }) {
  const [toasts, setToasts] = useState([])
  const push = useCallback((msg, kind = 'info') => {
    const id = `${Date.now()}-${Math.random().toString(36).slice(2, 6)}`
    setToasts((t) => [...t.slice(-3), { id, msg, kind }])
    setTimeout(() => setToasts((t) => t.filter((x) => x.id !== id)), 4200)
  }, [])
  return (
    <ToastCtx.Provider value={push}>
      {children}
      <div className="fixed inset-x-0 bottom-20 md:inset-x-auto md:right-6 md:bottom-6 z-[60] flex flex-col gap-2 items-center md:items-end pointer-events-none px-4">
        {toasts.map((t) => (
          <div
            key={t.id}
            role="status"
            className={cx(
              'fade-in pointer-events-auto max-w-[92vw] md:max-w-sm rounded-[2px] border px-3.5 py-2 text-[13px] font-mono bg-panel text-txt',
              t.kind === 'error'
                ? 'border-stamp text-stamp'
                : t.kind === 'ok'
                  ? 'border-accent text-accent'
                  : 'border-line2 text-txt'
            )}
          >
            {t.msg}
          </div>
        ))}
      </div>
    </ToastCtx.Provider>
  )
}

export const useToast = () => useContext(ToastCtx)

export function Card({ className, children, ...rest }) {
  return (
    <div className={cx('card p-5', className)} {...rest}>
      {children}
    </div>
  )
}

export function SectionTitle({ children, right, index }) {
  return (
    <div className="flex items-center justify-between gap-3 pb-2 mb-3 border-b border-line">
      <h2 className="label flex items-center gap-2">
        {index && <span className="text-stamp">{index}</span>}
        <span>{children}</span>
      </h2>
      {right}
    </div>
  )
}

export function Pill({ kind = 'neutral', children, className }) {
  const styles = {
    neutral: 'border-line2 text-dim bg-ink/40',
    ok: 'border-accent/60 text-accent bg-accent/10',
    warn: 'border-warn/60 text-warn bg-warn/10',
    danger: 'border-stamp/60 text-stamp bg-stamp/10',
    info: 'border-line2 text-sec bg-panel2',
  }
  return (
    <span
      className={cx(
        'inline-flex items-center gap-1.5 rounded-[2px] px-2 py-0.5 border text-[11px] font-mono tnum whitespace-nowrap',
        styles[kind],
        className
      )}
    >
      {children}
    </span>
  )
}

export function StatusDot({ on, tone = 'ok', className }) {
  const color = !on
    ? 'bg-line2'
    : tone === 'danger'
      ? 'bg-stamp'
      : tone === 'warn'
        ? 'bg-warn'
        : 'bg-accent'
  return <span className={cx('inline-block h-2 w-2 rounded-[1px] shrink-0', color, className)} />
}

export function Toggle({ checked, onChange, disabled, label, hint }) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      disabled={disabled}
      onClick={() => onChange?.(!checked)}
      className={cx('flex items-start gap-3 text-left w-full', disabled && 'opacity-40 pointer-events-none')}
    >
      <span
        className={cx(
          'mt-0.5 relative h-6 w-12 shrink-0 rounded-[2px] border transition-colors',
          checked ? 'bg-accent/20 border-accent' : 'bg-ink border-line2'
        )}
      >
        <span
          className={cx(
            'absolute top-[3px] left-[3px] h-4 w-5 rounded-[1px] transition-transform',
            checked ? 'translate-x-5 bg-accent' : 'translate-x-0 bg-dim'
          )}
        />
      </span>
      {(label || hint) && (
        <span className="min-w-0">
          {label && <span className="block text-[14px] font-semibold text-txt leading-snug">{label}</span>}
          {hint && <span className="block text-[13px] text-dim leading-snug mt-0.5">{hint}</span>}
        </span>
      )}
    </button>
  )
}

export function Spinner({ size = 14, className }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" className={cx('animate-spin', className)} aria-hidden="true">
      <circle cx="12" cy="12" r="9" fill="none" stroke="currentColor" strokeWidth="2" opacity="0.25" />
      <path d="M21 12a9 9 0 0 0-9-9" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="square" />
    </svg>
  )
}

export function Meter({ pct = 0, tone = 'default', className }) {
  const clamped = Math.min(100, Math.max(0, Number(pct) || 0))
  const bg =
    tone === 'muted'
      ? 'var(--text-dim)'
      : clamped > 85
        ? 'var(--color-stamp)'
        : clamped > 68
          ? 'var(--color-warn)'
          : 'var(--color-ok)'
  return (
    <div className={cx('h-2 w-full border border-line bg-ink overflow-hidden p-[1px]', className)}>
      <div className="h-full transition-[width] duration-300" style={{ width: `${clamped}%`, backgroundColor: bg }} />
    </div>
  )
}

export function Modal({ open, onClose, title, children, className, wide }) {
  useEffect(() => {
    if (!open) return undefined
    const onKey = (e) => {
      if (e.key === 'Escape') onClose?.()
    }
    window.addEventListener('keydown', onKey)
    return () => window.removeEventListener('keydown', onKey)
  }, [open, onClose])
  if (!open) return null
  return (
    <div className="fixed inset-0 z-50 flex items-end sm:items-center justify-center p-0 sm:p-4">
      <div className="absolute inset-0 bg-black/65" onClick={onClose} />
      <div
        role="dialog"
        aria-modal="true"
        className={cx(
          'fade-in relative w-full flex flex-col bg-panel border border-line2 rounded-[2px] max-h-[92dvh]',
          wide ? 'sm:max-w-4xl' : 'sm:max-w-xl',
          className
        )}
      >
        <div className="flex items-center justify-between gap-3 px-5 h-12 border-b border-line2 shrink-0 bg-rail/60">
          <span className="text-[15px] font-semibold truncate text-txt">{title}</span>
          <button className="btn btn-ghost !h-8 !w-8 !p-0" onClick={onClose} aria-label="Close">
            <Icon name="x" size={16} />
          </button>
        </div>
        <div className="overflow-y-auto min-h-0 flex-1">{children}</div>
      </div>
    </div>
  )
}

export function CopyBtn({ text, label = 'Copy', className }) {
  const [done, setDone] = useState(false)
  return (
    <button
      type="button"
      className={cx('btn', className)}
      onClick={async () => {
        try {
          await navigator.clipboard.writeText(text)
        } catch {
          const ta = document.createElement('textarea')
          ta.value = text
          document.body.appendChild(ta)
          ta.select()
          document.execCommand?.('copy')
          ta.remove()
        }
        setDone(true)
        setTimeout(() => setDone(false), 1200)
      }}
    >
      <Icon name={done ? 'check' : 'copy'} size={14} />
      {done ? 'Copied' : label}
    </button>
  )
}

export function ErrorBox({ children, onRetry }) {
  if (!children) return null
  return (
    <div className="rounded-[2px] border border-stamp bg-stamp/10 px-4 py-3 text-[13.5px] text-stamp flex items-start gap-2.5">
      <Icon name="alert" size={16} className="mt-0.5 shrink-0" />
      <div className="flex-1 break-words">{children}</div>
      {onRetry && (
        <button className="btn !h-7 !px-2.5 text-[12px]" onClick={onRetry}>
          Retry
        </button>
      )}
    </div>
  )
}

export function EmptyState({ icon = 'terminal', title, hint, action }) {
  return (
    <div className="flex flex-col items-center justify-center text-center py-16 px-6 gap-2.5">
      <div className="h-10 w-10 rounded-[2px] border border-line2 bg-panel grid place-items-center text-dim mb-1">
        <Icon name={icon} size={18} />
      </div>
      <div className="text-[16px] font-semibold text-txt">{title}</div>
      {hint && <div className="text-[13.5px] text-dim max-w-md leading-relaxed">{hint}</div>}
      {action && <div className="mt-3">{action}</div>}
    </div>
  )
}

export function CodeBlock({ children, className }) {
  const [done, setDone] = useState(false)
  return (
    <div className={cx('relative group', className)}>
      <pre className="font-mono text-[12.5px] leading-relaxed bg-ink border border-line2 rounded-[2px] px-3.5 py-3 pr-20 overflow-x-auto whitespace-pre-wrap break-all text-txt">
        {children}
      </pre>
      <button
        type="button"
        className="btn !h-7 !px-2.5 text-[12px] absolute top-2 right-2 opacity-85 sm:opacity-0 group-hover:opacity-100 focus:opacity-100 transition-opacity"
        onClick={async () => {
          try {
            await navigator.clipboard.writeText(String(children))
            setDone(true)
            setTimeout(() => setDone(false), 1200)
          } catch {}
        }}
      >
        <Icon name={done ? 'check' : 'copy'} size={13} />
        {done ? 'Copied' : 'Copy'}
      </button>
    </div>
  )
}
