# Rockbox WebAssembly (Emscripten) Port — Plan

Status: **playing audio in a browser** (Phases 0-3 done)
Target execution model: **Rockbox's own scheduler on Emscripten fibers
(Asyncify), single-threaded, no SDL, no cross-origin isolation**

## 1. Overview

A WebAssembly port is a new **"hosted" target**, architecturally a sibling of
the existing SDL simulator (`sdlapp`, target id 200). Rockbox cleanly separates
portable code (UI, playback engine, DSP, database, codecs) from a thin platform
layer under `firmware/target/hosted/`. Emscripten provides browser analogues of
nearly everything that layer needs, so the bulk of the work is configuration and
glue rather than new subsystems.

The runtime interfaces a hosted target must provide, and how each maps to the
browser via Emscripten:

| Interface            | SDL simulator source            | Browser via Emscripten                    |
|----------------------|---------------------------------|-------------------------------------------|
| Display blit         | `lcd-sdl.c` -> window           | SDL2 -> `<canvas>` (built into emscripten)|
| Buttons / input      | `button-sdl.c`                  | SDL2 keyboard / touch events              |
| PCM audio sink       | `pcm-sdl.c` (SDL audio callback)| SDL audio -> Web Audio / AudioWorklet     |
| Filesystem           | `filesystem-unix.c` + host FS   | MEMFS (in-RAM) + IDBFS (persistent)       |
| Tick + general timer | `kernel-sdl.c`, `timer-sdl.c`   | emscripten timers / rAF                    |
| Threads / scheduler  | `thread-sdl.c` (SDL threads)    | pthreads (Web Workers)                     |
| Dynamic code load    | `load_code-sdl.c` (dlopen)      | emscripten `dlopen` of SIDE_MODULEs       |
| Power/backlight/RTC  | `*-unix.c`, `rtc.c`             | stubs / `Date` / no-ops                   |

Roughly 80% of the effort is build plumbing and glue. The risk concentrates in
two areas: the threading model (decided below) and dynamic code loading.

## 2. Decided: threading / execution model

Rockbox's scheduler (`firmware/kernel/thread.c`) is cooperative. Hosted builds
back it three ways (see `tools/configure`, thread-support block ~L510-540):
sigaltstack green threads (`firmware/asm/thread-unix.c`, single OS thread using
`setjmp`/`longjmp` + `sigaltstack`), Win32 fibers, or SDL threads
(`firmware/target/hosted/sdl/thread-sdl.c`, real threads serialized by a lock).

**Chosen approach: Rockbox's own scheduler on Emscripten fibers (Asyncify),
single-threaded, with no SDL.** Verified end to end in Phase 0b — see
`wasm-spike/README.md`.

- `firmware/kernel/thread.c` compiles unchanged, so the real scheduler runs:
  priority scheduling, priority inheritance, timeouts and stack reporting, all
  of which `HAVE_SDL_THREADS` discards.
- The backend is a new `firmware/asm/thread-wasm.c`, modelled on the 76-line
  `firmware/asm/thread-win32.c`. `emscripten/fiber.h` maps onto it nearly
  symbol-for-symbol: `ConvertThreadToFiber` →
  `emscripten_fiber_init_from_current_context`, `CreateFiber` →
  `emscripten_fiber_init`, `SwitchToFiber` → `emscripten_fiber_swap`.
- Asyncify uses no `SharedArrayBuffer`, so **no Workers and no cross-origin
  isolation** — the port can be hosted on any plain static file server.
- `apps/main.c` needs no restructuring: its never-returning loop works, because
  Asyncify unwinds to JS from the yield point and rewinds later.
- Measured: 0.6 µs per context switch at call depth 20, 1.8 KB of asyncify stack
  per thread, and a 38 KB canvas+audio spike against 683 KB for the SDL
  equivalent.

Two obligations this creates, both implemented in the backend:

1. **Yielding is not just the idle path.** Rockbox reaches `core_sleep()` only
   when nothing is runnable (`thread.c:1044-1051`), but the codec thread is
   always runnable during playback, so a naive port freezes the tab.
   `store_context()` runs on every switch — exactly where a native target's tick
   ISR would fire — so that is where the tick advances and the browser gets a
   slice. Note the resulting stall is bounded by how often Rockbox code yields,
   not by the slice interval.
2. **Two stacks per thread.** A C stack plus an asyncify stack. The asyncify
   stacks come from a separate static pool; carving them out of the Rockbox
   buffer would break the `DEADBEEF` canary (`thread.c:1029`) or corrupt
   `stack_usage()` (`thread-common.c:239-254`).

Rejected alternatives (recorded for context):
- **pthreads via `HAVE_SDL_THREADS`** — the original choice. Buys no
  parallelism (`thread-sdl.c:57` serialises every thread behind one mutex) and
  costs COOP/COEP hosting plus a `main()` rewrite. See §6 for why SDL and
  `PROXY_TO_PTHREAD` cannot both be satisfied.
- **JSPI** — do not use. `-sJSPI` compiles fiber code with no error and breaks
  at runtime; the `Fibers` machinery is `ASYNCIFY == 1` only.
- **Full `PLATFORM_NATIVE`** — tempting, but `load_code.h:30-44` shows native
  executes codecs directly out of a RAM buffer, which WebAssembly cannot do, and
  it would force reimplementing FAT/block storage that hosted gets free from
  libc. It does not help with threading either: native context-switches in
  assembly, which wasm has no equivalent for.

## 3. Open decision: codec & plugin loading

Codecs and plugins are separately compiled binaries loaded at runtime via
`lc_open()` -> `SDL_LoadObject()` (dlopen) in the simulator (see
`firmware/target/hosted/sdl/load_code-sdl.c` and `firmware/load_code.c`). A music
player without codecs is not useful, so this cannot be skipped for a real MVP.

- **Recommended:** Emscripten dynamic linking — build the core as `MAIN_MODULE`
  and each codec as a `SIDE_MODULE`, implementing `os_lc_open` /
  `lc_get_header` / `lc_close` on top of emscripten `dlopen`. This preserves
  Rockbox's architecture and maps 1:1 onto `load_code`.
- **Fallback for first proof-of-life:** statically link 2-3 codecs (e.g.
  WAV / FLAC / Vorbis) into the core and stub plugins, deferring dynamic linking.

This is the single riskiest item. Prototype `dlopen` of one SIDE_MODULE codec
before committing to the full port (see Phase 0).

## 4. Phases

### Phase 0 — Spike (de-risk) — **done, see `wasm-spike/`**
- Stand up an Emscripten toolchain.
- Get a trivial SDL2 app (canvas + audio callback + one timer) running in the
  browser under pthreads, with COOP/COEP headers.
- Separately prove `dlopen` of one `SIDE_MODULE`.
- Goal: retire the two hard-decision risks (pthreads hosting + dynamic linking).

Outcome (emscripten 4.0.11): both risks retired. `dlopen` of a `SIDE_MODULE`
maps 1:1 onto `lc_open`/`lc_get_header`/`lc_close` with no redesign, including
calls back from the side module into the core, so §3's recommended dynamic
linking path holds and the static-codec fallback is not needed. pthreads and
dynamic linking also work *together* (concurrent load/decode/close from four
threads). The SDL2+pthreads build links and is left for browser confirmation.

**The main thread must stay responsive, and this constrains the main loop.**
`dlopen` from a worker needs the main thread to service the load. Blocking it
(e.g. `main()` sitting in `pthread_join`, or Rockbox's never-returning loop)
deadlocks — no error, just a permanent hang, which would otherwise surface in
Phase 3 as a hang at first playback since Rockbox loads codecs from the codec
thread. Two arrangements satisfy it; only one also gives working video:

- `-sPROXY_TO_PTHREAD` moves `main()` to a worker, freeing the browser main
  thread. `dlopen` works, but **the browser APIs do not follow**. The canvas
  stays on the main thread and the renderer's WebGL context is unreachable from
  the worker; handing the canvas over with `OFFSCREENCANVAS_SUPPORT` fails too,
  because SDL2 still proxies context creation back to the main thread, which by
  then cannot get a context from the transferred canvas. Adding
  `OFFSCREEN_FRAMEBUFFER` does fix video by forwarding GL calls to the main
  thread — but `SDL_OpenAudioDevice` then fails, since emscripten proxies GL
  and not SDL audio. Fatal for a music player.
- **`emscripten_set_main_loop`** keeps `main()` on the browser main thread and
  yields to the event loop. Verified end to end: SDL video, audio, timers,
  worker pthreads, *and* `dlopen` from those workers all work together.

So §6's "with `PROXY_TO_PTHREAD` the core can run on a worker and keep a more
conventional loop" does not hold once video is involved. Phase 2 should plan on
converting the top-level loop to yield rather than assuming it can block; see
"Known sharp edges". Note also that emscripten warns `-Wexperimental` for
`MAIN_MODULE`/`SIDE_MODULE` + pthreads, and side modules must themselves be
built `-pthread`.

### Phase 1 — Build plumbing — **done**
Target 205 (`wasm`) configures and builds. `emscriptencc()` in `tools/configure`
deliberately never calls `simcc()`, which is what avoids selecting the wrong
thread backend. The core links to `rockbox.wasm` (~4.2 MB) and all 39 codecs
build as SIDE_MODULEs.

### Phase 2 — Boot to UI — **done**
Rockbox boots in a browser and responds to the keyboard, with `apps/main.c`
untouched: the never-returning main loop works because Asyncify unwinds to the
event loop from the scheduler's yield point. `make zip && make rbroot` stages
the `.rockbox` tree, which the link bakes into MEMFS as `rockbox.data`.
Verified headless too -- `node rockbox.js` runs indefinitely without crashing,
which exercises the scheduler, tick and threads with no display.

### Phase 1 (original) — Build plumbing
- Add a `webassembly` / `wasm` target to `tools/configure` by cloning the
  `sdlapp` block (~L3395): `application="yes"`, `t_cpu="hosted"`, new
  `t_manufacturer="wasm"`, `t_model="app"`.
- Teach configure to emit `emcc` / `em++` and the emscripten link flags
  (`-sUSE_SDL=2 -pthread -sPROXY_TO_PTHREAD`, `MAIN_MODULE`, memory settings).
- Create `firmware/export/config/wasm.h` (capabilities, LCD size,
  `CONFIG_PLATFORM`, memory).
- Create `firmware/target/hosted/wasm/` for any glue not covered by reusing
  `sdl/`.
- Goal: the core links into a `.wasm` even if it does not yet run.

### Phase 2 — Boot to UI
- Wire display (SDL -> canvas), input (keyboard/touch keymap), tick/timer.
- Replace the blocking main loop with `emscripten_set_main_loop` (browsers
  cannot block the main thread) — with `PROXY_TO_PTHREAD` the core can run on a
  worker and keep a more conventional loop; confirm during the spike.
- Filesystem = MEMFS with a preloaded `.rockbox` bundle.
- Goal: Rockbox menu renders and responds to input.

### Phase 3 — Audio + codecs — **done**
A file plays end to end. Codecs load with `dlopen` from Rockbox's own codec
thread, inside a fiber, exactly as Spike C predicted -- the Asyncify unwind
suspends the codec fiber, the idle fiber keeps the browser alive, and the
rewind resumes it. PCM is pumped from a tick task rather than the Web Audio
callback, since that callback fires while the wasm stack is unwound.

Three things had to be right, none of them obvious:
- `rbpaths.h` must treat WASM like a device (ypr0/ctru), not like a generic
  Unix `APPLICATION`, or codecs are looked up under `/usr/local/lib`.
- The driver must call `pcm_play_dma_status_callback(PCM_DMAST_STARTED)` after
  every buffer it fetches. Without it `pcm_sw_volume.c` never advances its
  double buffer and elapsed time stays at 0:00.
- With `HAVE_SW_VOLUME_CONTROL` the audio driver must call
  `pcm_set_master_volume()`. Otherwise the scale factor stays at its initial
  value, every sample is multiplied to silence, and audio flows inaudibly.
- `MAIN_MODULE=2` needs `-sEXPORTED_FUNCTIONS` covering what codecs import.
  Reading the built `.codec` import sections gave the exact list: `abs` for all
  39, `labs`/`llabs` for four.

### Phase 3 (original) — Audio + codecs
- Hook `pcm-sdl` to Web Audio.
- Integrate the codec-loading approach chosen from Phase 0.
- Get one file to play end to end, then broaden codec coverage.

### Phase 4 — Persistence & files
- IDBFS for settings / database / config so they survive reloads.
- A way to load user music: File System Access API, drag-and-drop, or upload
  into MEMFS.

### Phase 5 — Polish
- Plugins (if pursuing dynamic linking).
- Performance and size tuning (thread count, code size, lazy codec loading).
- Packaging / hosting with the required COOP/COEP headers.

## 5. Files to create or touch

- `tools/configure` — new target entry (model the `sdlapp` block at ~L3395).
- `firmware/export/config/wasm.h` — new target config header.
- `firmware/target/hosted/wasm/` — `system-*`, `load_code-*`, and glue not
  covered by reusing `sdl/`.
- Reuse largely as-is: `filesystem-app`/`filesystem-unix`, `pcm-sdl.c`,
  `lcd-sdl.c`, `button-sdl.c`, `kernel-sdl.c`, `timer-sdl.c`,
  `thread-sdl.c`.
- HTML/JS shell page + a build step producing the `.rockbox` asset bundle.

## 6. Known sharp edges

- **Main loop:** browsers cannot block; the top-level loop must yield. Phase 0
  settled this: `PROXY_TO_PTHREAD` does *not* provide a way out, because SDL
  audio (and, without extra flags, video) does not follow `main()` onto a
  worker. Rockbox's never-returning `main()` must be restructured around
  `emscripten_set_main_loop`. Treat this as required Phase 2 work, not a
  contingency.
- **COOP/COEP headers** are mandatory for the pthreads path; plan hosting around
  cross-origin isolation early.
- **`setjmp`/`longjmp` green threads do not port** — a reason the pthreads model
  was chosen over the sigaltstack path.
- **Code size:** a full codec + plugin set as separate wasm modules grows large;
  budget time for size/perf tuning.
