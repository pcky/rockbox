# Rockbox web PWA

A Svelte + Tailwind PWA that hosts the Emscripten-built Rockbox module in its
own page, replacing the stock `rockbox.html` shell. See
`../../firmware/target/hosted/wasm/*.c` for the driver side of this split:
the wasm drivers own the canvas pixel contract, the button bitmask, and FS
mounting; this app owns all layout, styling, the D-pad/import UI, a loading
screen, and the PWA manifest/service worker.

## Build

```sh
# 1. Build the emscripten module
(cd ../../build-wasm && source ~/emsdk/emsdk_env.sh && make -j"$(nproc)")

# 2. Copy its output (+ the dev sample tracks) in
mkdir -p public/rb/samples
cp ../../build-wasm/rockbox.js ../../build-wasm/rockbox.wasm ../../build-wasm/rockbox.data public/rb/
cp ../out/samples/* public/rb/samples/   # or wherever the sample set lives

# 3. Build the PWA
npm install   # first time only
npm run build
```

## Serving

- **Dev iteration** (no service worker, fast HMR): `npm run dev`.
- **Full PWA, incl. service worker precache**: `npm run build && npm run preview`.
- For phone testing over HTTPS (required for iOS Safari to register the
  service worker / offer install), put a tunnel (`cloudflared`, `ngrok`) or a
  real TLS cert in front of whichever server you use -- the LAN-IP HTTP setup
  used for earlier UI testing shows the app fine but won't register the
  service worker.

## Layout

- `src/lib/loadRockbox.ts` -- sets `window.Module` and injects the
  `rockbox.js` script tag; exposes `status`/`ready` Svelte stores.
- `src/lib/buttonBits.ts` -- must be kept in sync by hand with the key map in
  `button-wasm.c`.
- `src/lib/media.ts` -- drag/drop + file picker import into `/music`, and the
  dev sample-track fetcher into `/sample-tracks`, both operating on the
  global `FS`/`IDBFS` that `rockbox.js` exposes once loaded.
- `src/lib/Screen.svelte`, `Controls.svelte`, `ImportBar.svelte`,
  `LoadingScreen.svelte`, composed in `src/App.svelte`.
