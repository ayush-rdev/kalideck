// Resilient API client: CSRF memory token, automatic 403 CSRF refresh retry once,
// AbortController timeouts, and human-readable network error messages.
let csrfToken = ''

export function setCsrfToken(token) {
  csrfToken = typeof token === 'string' ? token : ''
}

export function getCsrfToken() {
  return csrfToken
}

export class ApiError extends Error {
  constructor(message, status, data) {
    super(message)
    this.status = status
    this.data = data
  }
}

async function rawFetch(path, { method = 'GET', body, timeoutMs = 25000 } = {}) {
  const controller = new AbortController()
  const timer = setTimeout(() => controller.abort(), timeoutMs)
  const headers = {}
  if (body !== undefined) headers['content-type'] = 'application/json'
  if (method !== 'GET' && method !== 'HEAD' && csrfToken) {
    headers['x-csrf-token'] = csrfToken
  }
  try {
    const res = await fetch(path, {
      method,
      credentials: 'same-origin',
      headers,
      body: body !== undefined ? JSON.stringify(body) : undefined,
      signal: controller.signal,
    })
    return res
  } catch (e) {
    if (e?.name === 'AbortError') {
      throw new ApiError('Request timed out — check service status or retry', 0)
    }
    throw new ApiError('Connection lost — verify kalideck is running on this host', 0)
  } finally {
    clearTimeout(timer)
  }
}

export async function api(path, opts = {}, _retried = false) {
  const method = opts.method || 'GET'
  const res = await rawFetch(path, opts)

  if (res.status === 401) {
    csrfToken = ''
    window.dispatchEvent(new Event('deck:unauthorized'))
    throw new ApiError('Session expired — please sign in again', 401)
  }

  const text = await res.text()
  let data = null
  if (text) {
    try {
      data = JSON.parse(text)
    } catch {
      data = text
    }
  }
  if (data && typeof data === 'object' && typeof data.csrf === 'string') {
    csrfToken = data.csrf
  }

  // Self-heal once if CSRF rotated (e.g. tab slept or server restarted with existing cookie)
  if (res.status === 403 && !_retried && method !== 'GET' && path !== '/api/login' && String(data?.error || '').toLowerCase().includes('csrf')) {
    try {
      const me = await rawFetch('/api/me')
      if (me.ok) {
        const mj = await me.json()
        if (mj?.csrf) {
          csrfToken = mj.csrf
          return api(path, opts, true)
        }
      }
    } catch {}
  }

  if (!res.ok) {
    throw new ApiError(data?.error || `HTTP ${res.status}`, res.status, data)
  }
  return data
}

export function wsUrl(path, params = {}) {
  const u = new URL(path, location.origin)
  u.protocol = location.protocol === 'https:' ? 'wss:' : 'ws:'
  for (const [k, v] of Object.entries(params)) {
    if (v !== undefined && v !== null && v !== '') u.searchParams.set(k, String(v))
  }
  return u.toString()
}

export const cx = (...a) => a.filter(Boolean).join(' ')

const UNITS = ['B', 'KB', 'MB', 'GB', 'TB']
export function fmtBytes(n) {
  if (n === null || n === undefined || Number.isNaN(Number(n))) return '—'
  let v = Number(n)
  let i = 0
  while (v >= 1024 && i < UNITS.length - 1) {
    v /= 1024
    i++
  }
  return `${v >= 100 || i === 0 ? Math.round(v) : v.toFixed(1)} ${UNITS[i]}`
}

export function fmtRate(bytesPerSec) {
  if (!bytesPerSec) return '0 B/s'
  return `${fmtBytes(bytesPerSec)}/s`
}

export function fmtDuration(sec) {
  sec = Math.floor(sec || 0)
  const d = Math.floor(sec / 86400)
  const h = Math.floor((sec % 86400) / 3600)
  const m = Math.floor((sec % 3600) / 60)
  if (d > 0) return `${d}d ${h}h`
  if (h > 0) return `${h}h ${m}m`
  if (m > 0) return `${m}m`
  return `${sec}s`
}

export function fmtAgo(ts) {
  if (!ts) return '—'
  const s = Math.floor((Date.now() - ts) / 1000)
  if (s < 10) return 'just now'
  if (s < 60) return `${s}s ago`
  if (s < 3600) return `${Math.floor(s / 60)}m ago`
  return `${Math.floor(s / 3600)}h ago`
}
