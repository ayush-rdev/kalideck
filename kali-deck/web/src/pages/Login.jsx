// Access control gate: KD-20 stamped drafting plate.
import { useEffect, useRef, useState } from 'react'
import { api } from '../lib/api.js'
import Icon from '../components/Icon.jsx'
import { Spinner } from '../components/ui.jsx'

export default function Login({ onOk }) {
  const [pw, setPw] = useState('')
  const [show, setShow] = useState(false)
  const [busy, setBusy] = useState(false)
  const [err, setErr] = useState('')
  const [theme, setTheme] = useState(() => document.documentElement.dataset.theme || 'carbon')
  const inputRef = useRef(null)

  useEffect(() => {
    inputRef.current?.focus()
  }, [])

  const toggleTheme = () => {
    const next = theme === 'carbon' ? 'paper' : 'carbon'
    document.documentElement.dataset.theme = next
    setTheme(next)
    try {
      localStorage.setItem('deck.theme', next)
    } catch {}
  }

  const submit = async (e) => {
    e?.preventDefault()
    if (busy || !pw) return
    setBusy(true)
    setErr('')
    try {
      await api('/api/login', { method: 'POST', body: { password: pw } })
      onOk?.()
    } catch (ex) {
      setErr(
        ex.status === 401
          ? 'Access denied: invalid passphrase'
          : ex.status === 429
            ? 'Rate limit active: wait before retrying'
            : ex.message
      )
      setPw('')
      inputRef.current?.focus()
    } finally {
      setBusy(false)
    }
  }

  return (
    <div className="min-h-full grid place-items-center p-5 bg-ink relative">
      <button
        type="button"
        onClick={toggleTheme}
        className="btn !h-8 !px-2.5 font-mono text-[11.5px] absolute top-4 right-4"
        aria-label="Toggle Paper or Carbon theme"
      >
        <Icon name="contrast" size={14} />
        Sheet: {theme === 'paper' ? 'Paper' : 'Carbon'}
      </button>

      <form onSubmit={submit} className="fade-in w-full max-w-[392px] border border-line2 bg-panel rounded-[2px] overflow-hidden">
        <div className="h-[3px] bg-stamp" />
        <div className="p-6 sm:p-7">
          <div className="flex items-start justify-between gap-3 pb-4 mb-5 border-b border-line2">
            <div className="flex items-center gap-3">
              <span className="grid place-items-center h-9 w-9 rounded-[2px] border border-line2 bg-rail text-txt shrink-0">
                <Icon name="brand" size={18} />
              </span>
              <div>
                <h1 className="text-[20px] font-semibold text-txt leading-none tracking-tight">Kali Deck</h1>
                <p className="font-mono text-[11px] text-dim leading-none mt-1.5">KD-20 · Authorized Laboratory Console</p>
              </div>
            </div>
            <span className="font-mono text-[10.5px] text-stamp border border-stamp/60 px-1.5 py-0.5 rounded-[2px] shrink-0">
              LOCAL
            </span>
          </div>

          <label className="label block mb-2" htmlFor="pw">
            Access passphrase
          </label>
          <div className="relative">
            <input
              id="pw"
              ref={inputRef}
              className="input pr-10 font-mono"
              type={show ? 'text' : 'password'}
              value={pw}
              autoComplete="current-password"
              placeholder="Enter passphrase"
              onChange={(e) => setPw(e.target.value)}
            />
            <button
              type="button"
              tabIndex={-1}
              className="absolute right-2 top-1/2 -translate-y-1/2 text-dim hover:text-txt p-1"
              onClick={() => setShow((s) => !s)}
              aria-label={show ? 'Hide passphrase' : 'Show passphrase'}
            >
              <Icon name={show ? 'eyeOff' : 'eye'} size={15} />
            </button>
          </div>

          {err && (
            <div className="mt-3 text-[12.5px] font-mono text-stamp flex items-center gap-2 border border-stamp/40 bg-stamp/10 px-2.5 py-1.5 rounded-[2px]" role="alert">
              <Icon name="alert" size={14} className="shrink-0" />
              <span>{err}</span>
            </div>
          )}

          <button type="submit" disabled={busy || !pw} className="btn btn-primary w-full !h-9 mt-5">
            {busy ? <Spinner size={14} /> : <Icon name="lock" size={14} />}
            <span>{busy ? 'Verifying' : 'Authenticate'}</span>
          </button>

          <div className="mt-5 pt-4 border-t border-line text-[12.5px] text-dim leading-relaxed">
            Retrieve passphrase via{' '}
            <code className="font-mono text-sec">kalideck password show</code>{' '}
            or from <code className="font-mono text-sec">kali-deck/.env</code>.
          </div>
        </div>
      </form>
    </div>
  )
}
