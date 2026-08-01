// rockbox.js (built by build-wasm/, copied into public/rb/) is a classic,
// non-modularized Emscripten script: it declares Module, FS, IDBFS etc. as
// top-level `var`s, which become plain globals once the script tag runs.
// Types here are deliberately loose -- these are Emscripten runtime
// internals, not something we control the shape of.
export {}

declare global {
  interface Window {
    Module: any
    FS: any
    IDBFS: any
  }
}
