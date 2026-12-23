import { StrictMode } from 'react'
import { createRoot } from 'react-dom/client'
import '@xterm/xterm/css/xterm.css'
import './styles.css'
import App from './App.jsx'

// Apply saved theme synchronously before mount (keeps CSP script-src 'self' strict).
try {
  const saved = localStorage.getItem('deck.theme')
  const theme = saved === 'paper' ? 'paper' : 'carbon'
  document.documentElement.dataset.theme = theme
} catch {
  document.documentElement.dataset.theme = 'carbon'
}

createRoot(document.getElementById('root')).render(
  <StrictMode>
    <App />
  </StrictMode>
)
