// Library: in-depth reference guide for catalog tools.
import { useEffect, useMemo, useState } from 'react'
import { api, cx } from '../lib/api.js'
import { toolkitFor, hasGuide } from '../lib/toolkit.js'
import Icon from '../components/Icon.jsx'
import { Pill, Spinner, ErrorBox } from '../components/ui.jsx'
import ToolRunner from '../components/ToolRunner.jsx'

export default function Library() {
  const [data, setData] = useState(null)
  const [err, setErr] = useState('')
  const [q, setQ] = useState('')
  const [cat, setCat] = useState('all')
  const [showGeneric, setShowGeneric] = useState(false)
  const [open, setOpen] = useState(null)

  useEffect(() => {
    api('/api/tools')
      .then(setData)
      .catch((e) => e.status !== 401 && setErr(e.message))
  }, [])

  const tools = data?.tools || []
  const categories = data?.categories || []

  const entries = useMemo(() => {
    const needle = q.trim().toLowerCase()
    const list = tools
      .filter((t) => (showGeneric ? true : hasGuide(t.id)))
      .filter((t) => cat === 'all' || t.cat === cat)
      .map((t) => ({ tool: t, tk: toolkitFor(t) }))
    if (!needle) return list
    return list.filter(({ tool, tk }) =>
      `${tool.name} ${tool.id} ${tool.desc} ${tk.about}`.toLowerCase().includes(needle)
    )
  }, [tools, q, cat, showGeneric])

  const guidedTotal = tools.filter((t) => hasGuide(t.id)).length

  return (
    <div className="h-full flex flex-col min-h-0">
      <div className="shrink-0 border-b border-line2 bg-rail/70">
        <div className="px-4 lg:px-6 pt-3.5 pb-3 max-w-[1440px] mx-auto space-y-3">
          <div className="flex flex-wrap items-center gap-3">
            <span className="font-mono text-[11px] text-stamp">§05</span>
            <h1 className="text-[18px] font-semibold text-txt mr-2">Reference</h1>
            <div className="relative flex-1 min-w-[190px] max-w-md">
              <Icon name="search" size={15} className="pointer-events-none absolute left-3 top-1/2 -translate-y-1/2 text-dim" />
              <input
                className="input pl-9"
                placeholder="Search manuals"
                value={q}
                onChange={(e) => setQ(e.target.value)}
                type="search"
              />
            </div>
            <label className="flex items-center gap-2 text-[12.5px] text-sec cursor-pointer">
              <input
                type="checkbox"
                className="accent-[var(--color-ok)] h-3.5 w-3.5"
                checked={showGeneric}
                onChange={(e) => setShowGeneric(e.target.checked)}
              />
              Include generic
            </label>
            <span className="ml-auto hidden sm:inline font-mono text-[12px] text-dim tnum">
              {guidedTotal} / {tools.length} manuals
            </span>
          </div>
          <div className="flex gap-1.5 overflow-x-auto pb-0.5 no-scrollbar">
            <button
              className={cx('btn !h-7 !px-2.5 text-[12px] shrink-0', cat === 'all' && 'btn-primary')}
              onClick={() => setCat('all')}
            >
              All
            </button>
            {categories.map((c) => (
              <button
                key={c.id}
                className={cx('btn !h-7 !px-2.5 text-[12px] shrink-0', cat === c.id && 'btn-primary')}
                onClick={() => setCat(c.id)}
              >
                {c.name}
              </button>
            ))}
          </div>
        </div>
      </div>

      {err && <div className="p-4"><ErrorBox onRetry={() => location.reload()}>{err}</ErrorBox></div>}

      <div className="flex-1 min-h-0 overflow-y-auto">
        <div className="max-w-[1440px] mx-auto p-4 lg:p-6 pb-10">
          {!data && !err ? (
            <div className="grid place-items-center py-20 text-dim"><Spinner size={20} /></div>
          ) : entries.length === 0 ? (
            <div className="text-center text-dim py-16 text-[13px]">No matching guides</div>
          ) : (
            <div className="grid grid-cols-1 md:grid-cols-2 xl:grid-cols-3 gap-3">
              {entries.map(({ tool, tk }) => (
                <button
                  key={tool.id}
                  onClick={() => setOpen(tool)}
                  className="text-left card p-4 hover:border-line2 hover:bg-panel2/50 transition-colors flex flex-col gap-2"
                >
                  <div className="flex items-center gap-2 min-w-0">
                    <span className="font-mono text-[13.5px] font-medium text-txt truncate">{tool.name}</span>
                    <span className="ml-auto shrink-0">
                      <Pill kind={tool.installed ? 'ok' : 'neutral'}>
                        {tool.installed ? 'Ready' : 'Missing'}
                      </Pill>
                    </span>
                  </div>
                  <p className="text-[13px] text-sec leading-relaxed line-clamp-3">{tk.about}</p>
                  <div className="mt-auto pt-1 flex items-center gap-3 text-[11.5px] font-mono text-dim">
                    <span>{tool.cat}</span>
                    {tk.flags?.length > 0 && <span>{tk.flags.length} flags</span>}
                    {tk.recipes?.length > 0 && <span>{tk.recipes.length} recipes</span>}
                  </div>
                </button>
              ))}
            </div>
          )}
        </div>
      </div>

      {open && <ToolRunner tool={open} defaultTab="guide" onClose={() => setOpen(null)} />}
    </div>
  )
}
