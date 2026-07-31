#!/bin/bash
# Phase 0 spike builds. See docs/wasm-port-plan.md section "Phase 0".
#
#   ./build.sh          build all spikes
#   ./build.sh dlopen   build + run the dlopen spike under node
#   ./build.sh threads  build + run the pthreads+dlopen spike under node
#   ./build.sh sdl      build the SDL/pthreads spike (browser only)
set -e

SPIKE_DIR="$(cd "$(dirname "$0")" && pwd)"
OUT="$SPIKE_DIR/out"
EMSDK="${EMSDK_DIR:-$HOME/emsdk}"

# shellcheck disable=SC1091
source "$EMSDK/emsdk_env.sh" >/dev/null 2>&1

mkdir -p "$OUT"

build_dlopen() {
    echo "=== building dlopen spike ==="
    local src="$SPIKE_DIR/spike-dlopen"

    # The "codec" as a SIDE_MODULE.
    emcc "$src/codec_sine.c" \
        -I"$src" \
        -sSIDE_MODULE=1 \
        -O2 \
        -o "$OUT/sine.wasm"

    # The core as a MAIN_MODULE, with the side module embedded in the FS at the
    # path the loader opens. Rockbox will instead preload a .rockbox bundle.
    #
    # -sMAIN_MODULE=1 exports everything (simple but large); MAIN_MODULE=2 plus
    # an explicit export list is the size-tuning lever for the real port.
    emcc "$src/main.c" \
        -I"$src" \
        -sMAIN_MODULE=1 \
        -O2 \
        --embed-file "$OUT/sine.wasm"@/codecs/sine.wasm \
        -o "$OUT/spike-dlopen.js"

    echo "built: $OUT/spike-dlopen.js"
    ls -lh "$OUT/sine.wasm" "$OUT/spike-dlopen.wasm" | awk '{print "  " $9 "  " $5}'
}

build_threads() {
    echo "=== building pthreads + dlopen spike ==="
    local src="$SPIKE_DIR/spike-threads"
    local shared="$SPIKE_DIR/spike-dlopen"

    # The side module must be built -pthread too, or its memory model will not
    # match the main module's shared memory.
    emcc "$shared/codec_sine.c" \
        -I"$shared" \
        -sSIDE_MODULE=1 \
        -pthread \
        -O2 \
        -o "$OUT/sine-mt.wasm"

    # -sPROXY_TO_PTHREAD is load-bearing here, not just convenience: dlopen from
    # a worker needs the main thread to service the module load, and without the
    # proxy main() blocks in pthread_join and nothing answers -> deadlock.
    emcc "$src/main.c" \
        -I"$shared" \
        -sMAIN_MODULE=1 \
        -pthread \
        -sPROXY_TO_PTHREAD \
        -sPTHREAD_POOL_SIZE=8 \
        -sEXIT_RUNTIME=1 \
        -O2 \
        --embed-file "$OUT/sine-mt.wasm"@/codecs/sine.wasm \
        -o "$OUT/spike-threads.js"

    echo "built: $OUT/spike-threads.js"

    # Variant C arrangement: no PROXY_TO_PTHREAD, main() yields via
    # emscripten_set_main_loop instead of blocking in pthread_join. Tests
    # whether a responsive (rather than proxied) main thread is enough to keep
    # dlopen-from-a-worker working -- the combination Rockbox needs if it adopts
    # a yielding main loop to get SDL video.
    emcc "$src/main.c" \
        -I"$shared" \
        -sMAIN_MODULE=1 \
        -pthread \
        -sPTHREAD_POOL_SIZE=8 \
        -sEXIT_RUNTIME=0 \
        -DSPIKE_USE_MAIN_LOOP \
        -O2 \
        --embed-file "$OUT/sine-mt.wasm"@/codecs/sine.wasm \
        -o "$OUT/spike-threads-mainloop.js"

    echo "built: $OUT/spike-threads-mainloop.js"
}

build_sdl() {
    local src="$SPIKE_DIR/spike-sdl"
    local common=(-sUSE_SDL=2 -pthread -sPTHREAD_POOL_SIZE=8
                  -sALLOW_MEMORY_GROWTH -sEXIT_RUNTIME=0 -O2)

    # Variant A -- proxied main, plain canvas.
    # main() runs on a worker so a Rockbox-style never-returning loop is legal.
    # Observed to hang in SDL_CreateWindow: the canvas lives on the browser main
    # thread and SDL2 does not reach it from the proxied thread.
    echo "=== building SDL spike A: proxied main, plain canvas ==="
    emcc "$src/main.c" "${common[@]}" \
        -sPROXY_TO_PTHREAD \
        -o "$OUT/spike-sdl-a-proxy.html"

    # Variant B -- proxied main + OffscreenCanvas.
    # Transfers the canvas to the proxied thread so SDL can drive it there.
    # Keeps the blocking main loop; costs browser support (Chrome yes,
    # Firefox/Safari weaker).
    echo "=== building SDL spike B: proxied main + OffscreenCanvas ==="
    emcc "$src/main.c" "${common[@]}" \
        -sPROXY_TO_PTHREAD \
        -sOFFSCREENCANVAS_SUPPORT=1 \
        -sOFFSCREENCANVASES_TO_PTHREAD='#canvas' \
        -o "$OUT/spike-sdl-b-offscreen.html"

    # Variant D -- proxied main + GL command proxying.
    # Instead of moving the canvas to the worker, GL calls are forwarded to the
    # browser main thread. Same blocking-loop benefit as B, but does not depend
    # on the OffscreenCanvas API, so browser support should be broader.
    echo "=== building SDL spike D: proxied main + GL proxying ==="
    emcc "$src/main.c" "${common[@]}" \
        -sPROXY_TO_PTHREAD \
        -sOFFSCREEN_FRAMEBUFFER=1 \
        -o "$OUT/spike-sdl-d-glproxy.html"

    # Variant C -- main() on the browser main thread, yielding via
    # emscripten_set_main_loop. Canvas is directly reachable and browser support
    # is broad, but Rockbox's main loop would need restructuring to yield.
    echo "=== building SDL spike C: main-thread + set_main_loop ==="
    emcc "$src/main.c" "${common[@]}" \
        -DSPIKE_USE_MAIN_LOOP \
        -o "$OUT/spike-sdl-c-mainloop.html"

    ls -lh "$OUT"/spike-sdl-*.wasm | awk '{print "  " $9 "  " $5}'
}

case "${1:-all}" in
    dlopen)
        build_dlopen
        echo
        echo "=== running under node ==="
        node "$OUT/spike-dlopen.js"
        ;;
    threads)
        build_threads
        echo
        echo "=== running under node ==="
        node "$OUT/spike-threads.js"
        ;;
    sdl)
        build_sdl
        ;;
    all)
        build_dlopen
        echo
        build_threads
        echo
        build_sdl
        ;;
    *)
        echo "usage: $0 [all|dlopen|sdl]" >&2
        exit 1
        ;;
esac
