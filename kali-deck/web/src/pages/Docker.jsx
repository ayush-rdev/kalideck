// Docker: container lifecycle, compose stacks (safe down without -v by default), images.
import { useEffect, useState } from 'react'
import { api, cx, fmtBytes, fmtAgo } from '../lib/api.js'
import { usePoll, go } from '../lib/hooks.js'
import Icon from '../components/Icon.jsx'
import { Card, Pill, Spinner, ErrorBox, Modal, EmptyState, StatusDot, useToast } from '../components/ui.jsx'
import LogConsole from '../components/LogConsole.jsx'

const TABS = [
  { id: 'containers', label: 'Containers', icon: 'box' },
  { id: 'stacks', label: 'Stacks', icon: 'layers' },
  { id: 'images', label: 'Images', icon: 'image' },
]

export default function Docker() {
  const [tab, setTab] = useState('containers')
  const [available, setAvailable] = useState(true)
  const [containers, setContainers] = useState(null)
  const [stacks, setStacks] = useState(null)
  const [images, setImages] = useState(null)
  const [err, setErr] = useState('')
  const [busy, setBusy] = useState('')
  const [logs, setLogs] = useState(null)
  const [compose, setCompose] = useState(null)
  const toast = useToast()

  const loadContainers = async (quiet) => {
    try {
      const d = await api('/api/docker/containers')
      setAvailable(d.available !== false)
      setContainers(d.containers || [])
      setErr('')
    } catch (e) {
      if (e.status !== 401 && !quiet) setErr(e.message)
    }
  }
  const loadStacks = async () => {
    try {
      const d = await api('/api/docker/stacks')
      setStacks(d.stacks || [])
    } catch {}
  }
  const loadImages = async () => {
    try {
      const d = await api('/api/docker/images')
      setImages(d.images || [])
    } catch {}
  }

  useEffect(() => {
    loadContainers()
    loadStacks()
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  usePoll(() => loadContainers(true), 8000, { enabled: tab === 'containers' && available })
  usePoll(() => loadStacks(), 15000, { enabled: tab === 'stacks' && available })

  const action = async (id, act, label) => {
    if (act === 'remove' && !window.confirm(`Remove container ${label}?`)) return
    setBusy(`${id}:${act}`)
    try {
      await api(`/api/docker/containers/${id}/${act}`, { method: 'POST' })
      toast(`${label}: ${act}`, 'ok')
      setTimeout(() => loadContainers(true), 500)
    } catch (e) {
      toast(`${label}: ${e.message}`, 'error')
    } finally {
      setBusy('')
    }
  }

  const openLogs = async (c, tail = 300, follow = true) => {
    try {
      const name = (c.Names?.[0] || c.Id).replace(/^\//, '')
      const { jobId } = await api(`/api/docker/containers/${c.Id}/logs?tail=${tail}&follow=${follow ? 1 : 0}`)
      setLogs({ jobId, name, containerId: c.Id, tail, follow })
    } catch (e) {
      toast(e.message, 'error')
    }
  }

  const composeAction = async (project, act) => {
    if (act === 'down' && !window.confirm(`Stop and remove stack "${project}"? Persistent volumes are kept.`)) return
    try {
      const { jobId } = await api(`/api/docker/stacks/${project}/${act}`, {
        method: 'POST',
        body: { removeVolumes: false },
      })
      setCompose({ jobId, label: `docker compose ${act} · ${project}` })
      setTimeout(() => {
        loadStacks()
        loadContainers(true)
      }, 2000)
    } catch (e) {
      toast(e.message, 'error')
    }
  }

  const running = (containers || []).filter((c) => c.State === 'running').length

  return (
    <div className="h-full flex flex-col min-h-0">
      <div className="shrink-0 border-b border-line2 bg-rail/70 px-4 lg:px-6 pt-3">
        <div className="flex items-center gap-1 max-w-[1440px] mx-auto">
          <span className="hidden sm:inline font-mono text-[11px] text-stamp pr-2 pb-1.5">§06</span>
          {TABS.map((t) => (
            <button
              key={t.id}
              className={cx(
                'flex items-center gap-2 px-3 py-2 text-[13px] border-b-2 -mb-px transition-colors',
                tab === t.id ? 'border-stamp text-txt font-semibold' : 'border-transparent text-dim hover:text-sec'
              )}
              onClick={() => {
                setTab(t.id)
                if (t.id === 'images' && !images) loadImages()
                if (t.id === 'stacks' && !stacks) loadStacks()
              }}
            >
              <Icon name={t.icon} size={15} />
              {t.label}
            </button>
          ))}
          <div className="ml-auto flex items-center gap-3 pb-2">
            {containers && available && (
              <span className="hidden sm:inline font-mono text-[12px] text-dim tnum">
                {running} running / {containers.length}
              </span>
            )}
            <button className="btn !h-7 !px-2.5" onClick={() => loadContainers(true)} aria-label="Refresh">
              <Icon name="refresh" size={14} />
            </button>
          </div>
        </div>
      </div>

      <div className="flex-1 min-h-0 overflow-y-auto">
        <div className="max-w-[1440px] mx-auto p-4 lg:p-6 pb-10 space-y-4">
          {err && <ErrorBox onRetry={() => loadContainers()}>{err}</ErrorBox>}

          {!available && (
            <EmptyState
              icon="box"
              title="Docker socket not available"
              hint="Kali Deck is running in native PTY mode on this host. Start Docker Engine (or run kali-lab with compose) to manage containers here."
              action={
                <button className="btn btn-primary" onClick={() => go('/terminals')}>
                  <Icon name="terminal" size={14} />
                  Open native terminal
                </button>
              }
            />
          )}

          {available && tab === 'containers' &&
            (!containers ? (
              <div className="py-20 grid place-items-center text-dim"><Spinner size={20} /></div>
            ) : containers.length === 0 ? (
              <EmptyState icon="box" title="No containers" hint="Create or start a container to manage it here." />
            ) : (
              <div className="grid grid-cols-1 md:grid-cols-2 xl:grid-cols-3 gap-4">
                {containers.map((c) => {
                  const name = (c.Names?.[0] || c.Id).replace(/^\//, '')
                  const isRun = c.State === 'running'
                  const unhealthy = (c.Status || '').includes('(unhealthy)')
                  const project = c.Labels?.['com.docker.compose.project']
                  const thisBusy = busy.startsWith(`${c.Id}:`)
                  return (
                    <Card key={c.Id} className="flex flex-col gap-3 !p-4">
                      <div className="flex items-start gap-2.5 min-w-0">
                        <StatusDot
                          on={isRun}
                          tone={unhealthy ? 'danger' : 'ok'}
                          className="mt-2"
                        />
                        <div className="min-w-0 flex-1">
                          <div className="flex items-center gap-2 min-w-0">
                            <span className="font-mono text-[13.5px] font-medium text-txt truncate">{name}</span>
                            {project && <span className="text-[11px] font-mono text-dim truncate">{project}</span>}
                          </div>
                          <div className="text-[12px] text-dim font-mono truncate mt-0.5">{c.Image}</div>
                          <div className="text-[12px] text-dim mt-1 truncate">{c.Status}</div>
                        </div>
                        <Pill kind={unhealthy ? 'danger' : isRun ? 'ok' : 'neutral'}>{c.State}</Pill>
                      </div>

                      <div className="flex items-center gap-1.5 flex-wrap pt-2 border-t border-line">
                        <button className="btn !h-7 !px-2.5 text-[12px]" disabled={thisBusy || isRun} onClick={() => action(c.Id, 'start', name)}>
                          Start
                        </button>
                        <button className="btn !h-7 !px-2.5 text-[12px]" disabled={thisBusy || !isRun} onClick={() => action(c.Id, 'stop', name)}>
                          Stop
                        </button>
                        <button className="btn !h-7 !px-2.5 text-[12px]" disabled={thisBusy || !isRun} onClick={() => action(c.Id, 'restart', name)}>
                          Restart
                        </button>
                        <button className="btn !h-7 !px-2.5 text-[12px]" onClick={() => openLogs(c)}>
                          Logs
                        </button>
                        <button
                          className="btn btn-danger !h-7 !w-7 !p-0 ml-auto"
                          disabled={thisBusy}
                          title="Remove container"
                          onClick={() => action(c.Id, 'remove', name)}
                        >
                          {thisBusy ? <Spinner size={12} /> : <Icon name="trash" size={13} />}
                        </button>
                      </div>
                    </Card>
                  )
                })}
              </div>
            ))}

          {available && tab === 'stacks' &&
            (!stacks ? (
              <div className="py-20 grid place-items-center text-dim"><Spinner size={20} /></div>
            ) : stacks.length === 0 ? (
              <EmptyState icon="layers" title="No compose stacks detected" />
            ) : (
              <div className="space-y-3">
                {stacks.map((s) => (
                  <Card key={s.name} className="!p-4">
                    <div className="flex flex-wrap items-center gap-4">
                      <div className="min-w-0 flex-1">
                        <div className="flex items-center gap-2.5">
                          <span className="font-mono text-[14px] font-medium text-txt">{s.name}</span>
                          <Pill kind={s.services.every((x) => x.state === 'running') ? 'ok' : 'warn'}>
                            {s.services.filter((x) => x.state === 'running').length}/{s.services.length} up
                          </Pill>
                        </div>
                        <div className="text-[12px] text-dim font-mono truncate mt-1">{s.workingDir}</div>
                      </div>
                      <div className="flex items-center gap-2">
                        <button className="btn !h-8" onClick={() => composeAction(s.name, 'up')}>Up</button>
                        <button className="btn !h-8" onClick={() => composeAction(s.name, 'pull')}>Pull</button>
                        <button className="btn btn-danger !h-8" onClick={() => composeAction(s.name, 'down')}>Down</button>
                      </div>
                    </div>
                  </Card>
                ))}
              </div>
            ))}

          {available && tab === 'images' &&
            (!images ? (
              <div className="py-20 grid place-items-center text-dim"><Spinner size={20} /></div>
            ) : (
              <div className="card divide-y divide-line overflow-hidden">
                {images
                  .slice()
                  .sort((a, b) => (b.Created || 0) - (a.Created || 0))
                  .map((im) => {
                    const tag = (im.RepoTags || [im.Id.slice(7, 19)]).join(', ')
                    return (
                      <div key={im.Id} className="flex items-center gap-3 px-4 py-3 text-[13px]">
                        <Icon name="image" size={14} className="text-dim shrink-0" />
                        <span className="font-mono truncate flex-1 text-txt">{tag}</span>
                        <span className="font-mono text-dim tnum shrink-0">{fmtBytes(im.Size)}</span>
                        <span className="hidden sm:block text-dim tnum shrink-0 w-24 text-right">
                          {fmtAgo((im.Created || 0) * 1000)}
                        </span>
                      </div>
                    )
                  })}
              </div>
            ))}
        </div>
      </div>

      {logs && (
        <Modal open wide onClose={() => setLogs(null)} title={`Logs · ${logs.name}`} className="h-[75vh]">
          <div className="p-4 flex flex-col h-full gap-3">
            <div className="flex items-center gap-2 flex-wrap">
              <span className="label">Tail</span>
              {[100, 300, 1000].map((t) => (
                <button
                  key={t}
                  className={cx('btn !h-7 text-[12px]', logs.tail === t && 'btn-primary')}
                  onClick={() => {
                    setLogs({ ...logs, jobId: null, tail: t })
                    openLogs({ Id: logs.containerId, Names: [logs.name] }, t, logs.follow)
                  }}
                >
                  {t}
                </button>
              ))}
              <label className="flex items-center gap-2 text-[12.5px] text-sec ml-2">
                <input
                  type="checkbox"
                  className="accent-[var(--color-ok)]"
                  checked={logs.follow}
                  onChange={(e) => {
                    setLogs({ ...logs, jobId: null, follow: e.target.checked })
                    openLogs({ Id: logs.containerId, Names: [logs.name] }, logs.tail, e.target.checked)
                  }}
                />
                Follow
              </label>
            </div>
            {logs.jobId ? (
              <LogConsole key={logs.jobId} jobId={logs.jobId} className="flex-1 min-h-0 w-full" height="" defaultView="raw" />
            ) : (
              <div className="flex-1 grid place-items-center text-dim"><Spinner size={20} /></div>
            )}
          </div>
        </Modal>
      )}

      {compose && (
        <Modal open wide onClose={() => setCompose(null)} title={compose.label} className="h-[70vh]">
          <div className="p-4 h-full flex flex-col">
            <LogConsole jobId={compose.jobId} className="flex-1 min-h-0 w-full" height="" defaultView="raw" />
          </div>
        </Modal>
      )}
    </div>
  )
}
