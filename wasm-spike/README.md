# Phase 0 spike — de-risking the WebAssembly port

Scratch code for Phase 0 of `docs/wasm-port-plan.md`. Its only job is to retire
the two hard-decision risks before any Rockbox code is touched:

1. **pthreads hosting** — can we run the SDL-threads execution model in a
   browser (Web Workers + `SharedArrayBuffer`), with a `main()` that never
   returns?
2. **Dynamic code loading** — can `dlopen()` of an emscripten `SIDE_MODULE`
   stand in for `SDL_LoadObject()`, so codecs and plugins keep working?

Nothing here is meant to ship. Phase 1 starts fresh against `tools/configure`.

**Both risks retired — both paths work.** One flag turned out to be mandatory
rather than optional; see the `PROXY_TO_PTHREAD` finding below.

## Layout

| Path             | What it proves |
|------------------|----------------|
| `spike-dlopen/`  | `dlopen` a SIDE_MODULE, read its `__header`, call in and back out |
| `spike-threads/` | pthreads **and** dynamic linking at the same time, headless |
| `spike-sdl/`     | SDL2 canvas + audio callback + timer + worker pthread, in a browser |
| `serve.py`       | static server with the COOP/COEP headers the pthreads build requires |
| `build.sh`       | builds the above; runs the two headless ones under node |

## Usage

```bash
./build.sh dlopen    # build + run under node
./build.sh threads   # build + run under node
./build.sh sdl       # build only; needs a browser
./build.sh           # all three

./serve.py 8080      # then open http://localhost:8080/spike-sdl.html
```

`build.sh` sources `~/emsdk/emsdk_env.sh`; override with `EMSDK_DIR=...`.

## Results

Run against emscripten 4.0.11, node v24.14.0.

### `dlopen` a SIDE_MODULE — **PASS**

Modelled directly on `firmware/target/hosted/sdl/load_code-sdl.c`: `dlopen` for
`os_lc_open`, `dlsym(handle, "__header")` for `lc_get_header`, `dlclose` for
`lc_close`. `struct lc_header` is copied verbatim from
`firmware/export/load_code.h`.

Confirmed working:

- main module → side module calls (`decode()` returning PCM data)
- side module → main module calls (`host_add()`, resolved back into the core)
- repeat open/close of the same module, as happens when switching tracks

This is the item the plan flags as *"the single riskiest"*. It works, and the
`lc_open`/`lc_get_header`/`lc_close` shape maps 1:1 with no redesign. The
recommended path in plan §3 (core as `MAIN_MODULE`, codecs as `SIDE_MODULE`s)
is viable; the static-linking fallback is not needed.

### pthreads + dynamic linking together — **PASS, with a mandatory flag**

Four threads each running five `dlopen` → `decode` → `dlclose` cycles
concurrently: all 20 succeed, side-module→main-module callbacks stay correct
under concurrency. Worth testing as a pair because Rockbox needs both at once
and `MAIN_MODULE` + `-pthread` is the less-travelled emscripten path — it warns
`-Wexperimental` on both flags.

**Finding: the main thread must stay responsive.** `dlopen` from a worker needs
the main thread to service the module load. Blocking it deadlocks instantly and
silently — the first build of this spike printed its banner and hung forever,
no thread completing a single cycle, because `main()` was sitting in
`pthread_join`.

Either of two arrangements satisfies this, and `spike-threads` is built both
ways (`spike-threads.js`, `spike-threads-mainloop.js`) — both pass 20/20:

- `-sPROXY_TO_PTHREAD`, moving `main()` off the browser main thread
- `emscripten_set_main_loop`, keeping `main()` on it but yielding

The distinction matters because the SDL results below rule out the first one:
proxying breaks video. So the yielding main loop is the arrangement that
satisfies both video and codec loading at once. Rockbox's codec thread loads
codecs exactly this way, so getting this wrong would appear in Phase 3 as a
mysterious hang at first playback rather than as a build error.

Second finding: the side module must also be built `-pthread`, or its memory
model will not match the main module's shared memory.

### SDL2 + pthreads in the browser — **video conflicts with the proxied main**

Cross-origin isolation works: in-browser the spike reports
`emscripten_has_threading_support: 1` and 12 logical cores, so COOP/COEP and
`SharedArrayBuffer` are proven and there is ample room for Rockbox's handful of
kernel threads as real Workers.

Video is the problem. `-sPROXY_TO_PTHREAD` puts `main()` on a worker
(`emscripten_is_main_browser_thread()` returns 0), but the canvas stays on the
browser main thread, so SDL's renderer cannot reach it. Four variants were
built to find a combination that satisfies both video and the `dlopen`
requirement above:

| Variant | Build | Result |
|---------|-------|--------|
| A `spike-sdl-a-proxy` | `PROXY_TO_PTHREAD`, plain canvas | **FAIL** |
| B `spike-sdl-b-offscreen` | `+ OFFSCREENCANVAS_SUPPORT`, canvas to worker | **FAIL** |
| C `spike-sdl-c-mainloop` | no proxy, `emscripten_set_main_loop` | **PASS** |
| D `spike-sdl-d-glproxy` | `PROXY_TO_PTHREAD + OFFSCREEN_FRAMEBUFFER` | **FAIL** |

**C passes completely** — video, audio, timer and a worker pthread all live
together (`RESULT: PASS (video+timer+pthread live+audio)`), sustained across
hundreds of frames. Combined with `spike-threads-mainloop` proving `dlopen`
from workers under the same arrangement, this is a complete, verified
architecture for the port:

- `main()` stays on the browser main thread and yields via
  `emscripten_set_main_loop`
- Rockbox kernel threads run as Web Workers
- codecs `dlopen` from those workers, serviced by the responsive main thread

**D gets video working but dies on audio**, which settles the question: GL
proxying (`OFFSCREEN_FRAMEBUFFER`) does reach the canvas from the proxied
thread — it prints `window + renderer ok` where A and B threw — but
`SDL_OpenAudioDevice` then fails with `Cannot read properties of undefined
(reading 'audioContext')`.

The two stacks name the same function and differ only in routing:

- C: `$func388` ← `_emscripten_asm_const_int_sync_on_main_thread` — reaches the
  main thread and gets the `AudioContext`
- D: `$func388` ← `_emscripten_asm_const_int` — runs on the worker, where
  `Module.SDL2` is undefined

So emscripten proxies GL to the main thread but not SDL audio. For a music
player that is fatal, and no flag fixes it short of patching the SDL2 port.

**Conclusion: the yielding main loop (C) is the only viable arrangement.** The
cost is that Rockbox's `main()` never returns today, so Phase 2 must restructure
the top-level loop to yield. That is now a known, priced-in cost rather than an
open question.

**A** throws in `SDL_CreateWindow`: `_glCreateShader` finds the GL object
`undefined`, because SDL's renderer creates a WebGL context and there is no
canvas on the worker.

**B** throws `InvalidStateError: Cannot get context from a canvas that has
transferred its control to offscreen`, from `_eglCreateContext` reached via
`__emscripten_receive_on_main_thread_js`. The two mechanisms contradict each
other: `OFFSCREENCANVASES_TO_PTHREAD` hands the canvas to the worker, while
SDL2's context creation is still proxied to the main thread, which can then no
longer get a context from it. So OffscreenCanvas is not a route with
emscripten's SDL2 port, independent of browser support.

### (original notes, retained)

Builds clean at 683K wasm with `-sUSE_SDL=2 -pthread -sPROXY_TO_PTHREAD`. The
runtime half cannot be verified from this machine — no browser is installed —
so `spike-sdl.html` is left for a manual look. It prints `RESULT: PASS` to the
console once video, timer, and the worker thread have all ticked.

What it exercises: window/renderer on canvas, an SDL audio callback generating
a tone, `SDL_AddTimer`, a worker `pthread`, and keyboard/touch events — the
same set `lcd-sdl.c`, `pcm-sdl.c`, `kernel-sdl.c`, `timer-sdl.c` and
`button-sdl.c` will need.

`-sPROXY_TO_PTHREAD` is the flag that matters: it moves `main()` off the
browser's main thread, so the conventional blocking loop in the spike (and in
Rockbox's `main()`) is legal without restructuring around
`emscripten_set_main_loop`. Plan §6 lists this as needing confirmation — the
build supports it, but confirm behaviour in the browser before relying on it in
Phase 2.

## Hosting constraint

The pthreads builds need cross-origin isolation, so every response needs:

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

`serve.py` sets these. A plain static host or a `file://` URL will not work,
and **a reverse proxy that drops these headers will break the build** — worth
checking early if the eventual hosting sits behind one.

## Size notes

| Artifact | Size | Note |
|----------|------|------|
| `sine.wasm` (SIDE_MODULE) | 563 B | trivial codec; real ones far larger |
| `spike-dlopen.wasm` (MAIN_MODULE=1) | 1.6 MB | `MAIN_MODULE=1` exports everything |
| `spike-sdl.wasm` | 683 KB | SDL2 + pthreads, no dynamic linking |

`MAIN_MODULE=1` is the lazy option and inflates the core by exporting every
symbol. `MAIN_MODULE=2` plus an explicit `EXPORTED_FUNCTIONS` list is the lever
for plan §6's code-size concern — worth applying in Phase 1 rather than
retrofitting later.
