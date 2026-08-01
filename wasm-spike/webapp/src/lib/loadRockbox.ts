import { writable } from 'svelte/store'

export interface RockboxStatus {
  text: string
  // 0-100, or null when the message isn't a download/init progress update
  progress: number | null
}

export const status = writable<RockboxStatus>({ text: 'Loading…', progress: null })
export const ready = writable(false)

let started = false
let resolveReady: () => void
export const whenReady = new Promise<void>((resolve) => {
  resolveReady = resolve
})

// Sets up window.Module the same way the stock Emscripten shell's inline
// script used to (see the old wasm-spike/out/rockbox.html), then injects the
// rockbox.js loader script. Must run before that script tag is added, since
// rockbox.js reads Module (including Module.canvas) as soon as it starts
// executing rather than waiting for it.
export function loadRockbox(canvas: HTMLCanvasElement) {
  if (started) return
  started = true

  let totalDependencies = 0

  window.Module = {
    canvas,
    // rockbox.wasm resolves fine without this (Emscripten derives it from
    // the <script>'s own src), but the --preload-file package loader
    // (rockbox.data) falls back to a bare relative path when locateFile is
    // unset -- which resolves against the *page's* URL, not the script's.
    // Since the page is served from "/" and the build output lives under
    // "/rb/", that silently 404s -- except Vite's dev/preview SPA fallback
    // returns index.html with a 200 for any unmatched path, so Emscripten
    // sees a "successful" fetch and loads index.html's bytes as if they
    // were the 13MB data package instead of failing loudly.
    locateFile(path: string) {
      return `/rb/${path}`
    },
    print(...args: unknown[]) {
      console.log(...args)
    },
    printErr(...args: unknown[]) {
      console.error(...args)
    },
    setStatus(text: string) {
      const m = text.match(/([^(]+)\((\d+(\.\d+)?)\/(\d+)\)/)
      if (m) {
        status.set({ text: m[1].trim(), progress: (parseFloat(m[2]) / parseFloat(m[4])) * 100 })
      } else {
        status.set({ text, progress: null })
      }
    },
    monitorRunDependencies(left: number) {
      totalDependencies = Math.max(totalDependencies, left)
      window.Module.setStatus(
        left
          ? `Preparing… (${totalDependencies - left}/${totalDependencies})`
          : 'All downloads complete.',
      )
    },
    onRuntimeInitialized() {
      ready.set(true)
      resolveReady()
    },
  }

  window.Module.setStatus('Downloading…')

  window.addEventListener('error', () => {
    status.set({ text: 'Something went wrong -- see the console.', progress: null })
  })

  const script = document.createElement('script')
  script.src = '/rb/rockbox.js'
  script.async = true
  document.body.appendChild(script)
}
