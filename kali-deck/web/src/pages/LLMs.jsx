// LLMs: local model runtime detection, llms/ folder docs & prompts, and local chat proxy.
import { useEffect, useState } from 'react'
import { api, cx, fmtBytes } from '../lib/api.js'
import Icon from '../components/Icon.jsx'
import { Card, Pill, Spinner, StatusDot, SectionTitle, CodeBlock, ErrorBox, useToast } from '../components/ui.jsx'

export default function LLMs() {
  const [data, setData] = useState(null)
  const [err, setErr] = useState('')
  const [doc, setDoc] = useState(null)
  const [provider, setProvider] = useState('ollama')
  const [model, setModel] = useState('')
  const [system, setSystem] = useState('')
  const [prompt, setPrompt] = useState('')
  const [messages, setMessages] = useState([])
  const [sending, setSending] = useState(false)
  const toast = useToast()

  const load = async () => {
    try {
      const d = await api('/api/llms')
      setData(d)
      setErr('')
      if (d.ollama?.up && d.ollama.models?.length) {
        setProvider('ollama')
        setModel((cur) => cur || d.ollama.models[0].name)
      } else if (d.llamaCpp?.up) {
        setProvider('llama')
        setModel((cur) => cur || d.llamaCpp.models?.[0]?.name || '')
      }
      if (d.prompts?.length && !system) {
        setSystem(d.prompts[0].content || '')
      }
    } catch (e) {
      if (e.status !== 401) setErr(e.message)
    }
  }

  useEffect(() => {
    load()
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])

  const openDoc = async (name) => {
    try {
      setDoc(await api(`/api/llms/doc/${encodeURIComponent(name)}`))
    } catch (e) {
      toast(e.message, 'error')
    }
  }

  const sendChat = async (e) => {
    e?.preventDefault()
    if (!prompt.trim() || sending) return
    const text = prompt.trim()
    setPrompt('')
    setMessages((m) => [...m, { role: 'user', text }])
    setSending(true)
    try {
      const r = await api('/api/llms/chat', {
        method: 'POST',
        body: { provider, model, prompt: text, system },
      })
      setMessages((m) => [...m, { role: 'assistant', text: r.reply || '(empty response)' }])
    } catch (ex) {
      toast(ex.message, 'error')
      setMessages((m) => [...m, { role: 'error', text: ex.message }])
    } finally {
      setSending(false)
    }
  }

  if (!data && !err) {
    return (
      <div className="h-full grid place-items-center text-dim">
        <Spinner size={20} />
      </div>
    )
  }

  const ollama = data?.ollama || {}
  const llama = data?.llamaCpp || {}
  const webui = data?.openWebUi || {}
  const anyChat = (ollama.up && ollama.models?.length > 0) || llama.up

  return (
    <div className="h-full overflow-y-auto">
      <div className="p-4 lg:p-6 max-w-[1440px] mx-auto space-y-6 pb-10 fade-in">
        <div className="flex flex-wrap items-end justify-between gap-3 pb-3 border-b-2 border-line2">
          <div>
            <div className="font-mono text-[11px] text-stamp mb-1">§ 08 · Local Inference</div>
            <h1 className="text-[26px] font-semibold tracking-tight text-txt leading-none">Models</h1>
            <p className="text-[12.5px] text-dim mt-1.5 font-mono">
              {data?.llmsDir || 'llms/'}
            </p>
          </div>
          <button className="btn" onClick={load}>
            <Icon name="refresh" size={14} />
            Refresh
          </button>
        </div>

        {err && <ErrorBox onRetry={load}>{err}</ErrorBox>}

        {/* Runtime cards */}
        <div className="grid grid-cols-1 md:grid-cols-3 gap-4">
          <Card className="space-y-2">
            <div className="flex items-center justify-between">
              <span className="label">Ollama</span>
              <Pill kind={ollama.up ? 'ok' : 'neutral'}>{ollama.up ? 'Running' : ollama.binary ? 'Stopped' : 'Absent'}</Pill>
            </div>
            <div className="text-[13px] font-mono text-dim">{ollama.url}</div>
            <div className="text-[13px] text-sec tnum">
              {ollama.up ? `${ollama.models?.length || 0} ${(ollama.models?.length || 0) === 1 ? 'model' : 'models'} available` : 'Start with: ollama serve'}
            </div>
          </Card>

          <Card className="space-y-2">
            <div className="flex items-center justify-between">
              <span className="label">llama.cpp</span>
              <Pill kind={llama.up ? 'ok' : 'neutral'}>{llama.up ? 'Running' : llama.binary ? 'Stopped' : 'Absent'}</Pill>
            </div>
            <div className="text-[13px] font-mono text-dim">{llama.url}</div>
            <div className="text-[13px] text-sec tnum">
              {llama.up ? `${llama.models?.length || 0} ${(llama.models?.length || 0) === 1 ? 'model' : 'models'} served` : 'Start llama-server on :8081'}
            </div>
          </Card>

          <Card className="space-y-2">
            <div className="flex items-center justify-between">
              <span className="label">Open WebUI</span>
              <Pill kind={webui.up ? 'ok' : 'neutral'}>{webui.up ? 'Running' : 'Offline'}</Pill>
            </div>
            <div className="text-[13px] font-mono text-dim">{webui.url}</div>
            {webui.up ? (
              <a href={webui.url} target="_blank" rel="noreferrer" className="btn !h-7 text-[12px] inline-flex">
                Open interface
                <Icon name="external" size={12} />
              </a>
            ) : (
              <div className="text-[13px] text-sec">Loopback check only</div>
            )}
          </Card>
        </div>

        {/* Agent docs + local weights */}
        <div className="grid grid-cols-1 lg:grid-cols-3 gap-4">
          <Card className="lg:col-span-2 space-y-3">
            <SectionTitle>Agent context &amp; documentation (llms/)</SectionTitle>
            <div className="flex flex-wrap gap-2">
              {(data?.docs || []).map((d) => (
                <button
                  key={d.name}
                  className={cx('btn !h-8', doc?.name === d.name && 'btn-primary')}
                  onClick={() => openDoc(d.name)}
                >
                  <Icon name="file" size={14} />
                  {d.name}
                  <span className={cx('font-mono text-[11px] tnum', doc?.name === d.name ? 'text-rail/70' : 'text-dim')}>
                    {fmtBytes(d.size)}
                  </span>
                </button>
              ))}
            </div>
            {doc ? (
              <CodeBlock className="max-h-96 overflow-y-auto">{doc.content}</CodeBlock>
            ) : (
              <p className="text-[13px] text-dim py-2">
                Select a file above to inspect or copy structured context for AI coding agents.
              </p>
            )}
          </Card>

          <Card className="space-y-3">
            <SectionTitle>Local weights (llms/models/)</SectionTitle>
            {(data?.localModels || []).length > 0 ? (
              <div className="space-y-2">
                {data.localModels.map((m) => (
                  <div key={m.name} className="flex items-center gap-2 bg-ink border border-line rounded-[2px] px-3 py-2 text-[12.5px]">
                    <StatusDot on />
                    <span className="font-mono truncate flex-1 text-txt">{m.name}</span>
                    <span className="font-mono text-dim tnum shrink-0">{fmtBytes(m.size)}</span>
                  </div>
                ))}
              </div>
            ) : (
              <p className="text-[13px] text-dim leading-relaxed">
                Drop <code className="font-mono text-sec">.gguf</code> models into <code className="font-mono text-sec">llms/models/</code> to run offline with <code className="font-mono text-sec">llama-server</code>.
              </p>
            )}
          </Card>
        </div>

        {/* Local assistant chat */}
        <Card className="space-y-4">
          <SectionTitle
            right={
              anyChat ? (
                <div className="flex items-center gap-2">
                  <select
                    className="input !h-8 !w-auto text-[12px] font-mono"
                    value={provider}
                    onChange={(e) => setProvider(e.target.value)}
                  >
                    {ollama.up && <option value="ollama">ollama</option>}
                    {llama.up && <option value="llama">llama.cpp</option>}
                  </select>
                  {provider === 'ollama' && ollama.models?.length > 0 && (
                    <select
                      className="input !h-8 !w-auto text-[12px] font-mono"
                      value={model}
                      onChange={(e) => setModel(e.target.value)}
                    >
                      {ollama.models.map((m) => (
                        <option key={m.name} value={m.name}>{m.name}</option>
                      ))}
                    </select>
                  )}
                </div>
              ) : (
                <Pill kind="neutral">No local inference running</Pill>
              )
            }
          >
            Local security assistant
          </SectionTitle>

          {data?.prompts?.length > 0 && (
            <div className="flex flex-wrap items-center gap-1.5">
              <span className="text-[12px] text-dim mr-1">System prompt:</span>
              {data.prompts.map((pr) => (
                <button
                  key={pr.name}
                  className={cx('btn !h-7 !px-2.5 text-[12px]', system === pr.content && 'btn-primary')}
                  onClick={() => setSystem(pr.content)}
                >
                  {pr.name.replace(/\.(md|txt)$/i, '')}
                </button>
              ))}
            </div>
          )}

          {messages.length > 0 && (
            <div className="space-y-2 max-h-80 overflow-y-auto bg-ink border border-line2 rounded-[2px] p-3">
              {messages.map((m, i) => (
                <div
                  key={i}
                  className={cx(
                    'rounded-[2px] border px-3 py-2 text-[13.5px] whitespace-pre-wrap leading-relaxed',
                    m.role === 'user'
                      ? 'bg-panel2 border-line2 text-txt ml-8'
                      : m.role === 'error'
                        ? 'bg-stamp/10 border-stamp/40 text-stamp'
                        : 'bg-panel border-line text-sec mr-8'
                  )}
                >
                  {m.text}
                </div>
              ))}
            </div>
          )}

          <form onSubmit={sendChat} className="flex gap-2">
            <input
              className="input flex-1"
              placeholder={anyChat ? 'Ask about scan output, hardening, or tool flags' : 'Start Ollama or llama-server to enable chat'}
              disabled={!anyChat || sending}
              value={prompt}
              onChange={(e) => setPrompt(e.target.value)}
            />
            <button className="btn btn-primary shrink-0" disabled={!anyChat || sending || !prompt.trim()}>
              {sending ? <Spinner size={14} /> : <Icon name="send" size={14} />}
              Send
            </button>
          </form>
        </Card>
      </div>
    </div>
  )
}
