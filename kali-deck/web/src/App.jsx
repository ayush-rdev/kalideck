// App root: ErrorBoundary + session gate + route switch + global providers.
import { Component, lazy, Suspense, useEffect, useState } from 'react'
import { api } from './lib/api.js'
import { useHashRoute, go } from './lib/hooks.js'
import Login from './pages/Login.jsx'
import Layout from './components/Layout.jsx'
import { ToastProvider, Spinner } from './components/ui.jsx'
import { TerminalProvider } from './components/TerminalProvider.jsx'
import Icon from './components/Icon.jsx'

const Dashboard = lazy(() => import('./pages/Dashboard.jsx'))
const Tools = lazy(() => import('./pages/Tools.jsx'))
const Terminals = lazy(() => import('./pages/Terminals.jsx'))
const Docker = lazy(() => import('./pages/Docker.jsx'))
const Privacy = lazy(() => import('./pages/Privacy.jsx'))
const Runbooks = lazy(() => import('./pages/Runbooks.jsx'))
const Library = lazy(() => import('./pages/Library.jsx'))
const LLMs = lazy(() => import('./pages/LLMs.jsx'))

const PAGES = {
  '/dashboard': Dashboard,
  '/tools': Tools,
  '/terminals': Terminals,
  '/docker': Docker,
  '/privacy': Privacy,
  '/runbooks': Runbooks,
  '/library': Library,
  '/llms': LLMs,
}

class ErrorBoundary extends Component {
  constructor(props) {
    super(props)
    this.state = { error: null }
  }
  static getDerivedStateFromError(error) {
    return { error }
  }
  render() {
    if (this.state.error) {
      return (
        <div className="h-full grid place-items-center p-6 bg-ink text-txt">
          <div className="card p-6 max-w-md w-full space-y-4">
            <div className="label text-stamp">Fault · View Recovery</div>
            <h1 className="text-[20px] font-semibold">Module interrupted</h1>
            <p className="text-[14px] text-sec leading-relaxed">
              {String(this.state.error?.message || this.state.error)}
            </p>
            <div className="flex gap-2">
              <button
                className="btn btn-primary"
                onClick={() => {
                  this.setState({ error: null })
                  go('/dashboard')
                }}
              >
                Return to Overview
              </button>
              <button className="btn" onClick={() => location.reload()}>
                Reload apparatus
              </button>
            </div>
          </div>
        </div>
      )
    }
    return this.props.children
  }
}

function Splash() {
  return (
    <div className="h-full grid place-items-center bg-ink">
      <div className="flex flex-col items-center gap-3 text-dim">
        <span className="grid place-items-center h-10 w-10 rounded-[2px] border border-line2 bg-panel text-txt">
          <Icon name="brand" size={18} />
        </span>
        <span className="label">Initializing KD-20</span>
      </div>
    </div>
  )
}

export default function App() {
  const [session, setSession] = useState('loading') // loading | ok | none
  const [meta, setMeta] = useState(null)
  const route = useHashRoute()
  const baseRoute = route.split('?')[0]

  const check = async () => {
    try {
      const me = await api('/api/me')
      setMeta(me)
      setSession('ok')
    } catch {
      setMeta(null)
      setSession('none')
    }
  }

  useEffect(() => {
    check()
    const onUnauth = () => {
      setMeta(null)
      setSession('none')
    }
    window.addEventListener('deck:unauthorized', onUnauth)
    return () => window.removeEventListener('deck:unauthorized', onUnauth)
  }, [])

  if (session === 'loading') return <Splash />
  if (session === 'none') {
    return (
      <ErrorBoundary>
        <Login
          onOk={() => {
            check()
            if (baseRoute === '/') go('/dashboard')
          }}
        />
      </ErrorBoundary>
    )
  }

  const Page = PAGES[baseRoute] || Dashboard

  return (
    <ErrorBoundary>
      <ToastProvider>
        <TerminalProvider>
          <Layout
            meta={meta}
            onLogout={() => {
              setMeta(null)
              setSession('none')
            }}
          >
            <ErrorBoundary key={baseRoute}>
              <Suspense
                fallback={
                  <div className="h-full grid place-items-center text-dim">
                    <Spinner size={18} />
                  </div>
                }
              >
                <Page meta={meta} />
              </Suspense>
            </ErrorBoundary>
          </Layout>
        </TerminalProvider>
      </ToastProvider>
    </ErrorBoundary>
  )
}
