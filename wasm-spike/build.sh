#!/bin/bash
# Phase 0 spike builds. See docs/wasm-port-plan.md section "Phase 0".
#
#   ./build.sh          build all spikes
#   ./build.sh dlopen   build + run the dlopen spike under node
#   ./build.sh threads  build + run the pthreads+dlopen spike under node
#   ./build.sh sdl      build the SDL/pthreads spike (browser only)
#
# Phase 0b -- the fiber/Asyncify route (see the approved plan):
#   ./build.sh fibers   build + run spike A (fiber context-switch contract)
#   ./build.sh canvas   build spike B (fibers + canvas + audio; browser only)
#   ./build.sh fdlopen  build + run spike C (dlopen under ASYNCIFY)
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

build_fibers() {
    echo "=== building spike A: fiber context-switch contract ==="
    local src="$SPIKE_DIR/spike-fibers"

    # Fibers are implemented on Asyncify only. -sJSPI would link with no error
    # and then break at runtime -- the Fibers machinery is ASYNCIFY==1 only.
    # -O2 is not optional: unoptimized Asyncify builds are enormous.
    #
    # The assertions build is the one that matters here: it is what catches
    # "exportCallStack is empty" if swapping out of a freshly-entered fiber is
    # not supported the way we need.
    emcc "$src/main.c" \
        -sASYNCIFY \
        -sASSERTIONS=2 \
        -O2 \
        -o "$OUT/spike-fibers-assert.js"

    emcc "$src/main.c" \
        -sASYNCIFY \
        -O2 \
        -o "$OUT/spike-fibers.js"

    ls -lh "$OUT"/spike-fibers*.wasm | awk '{print "  " $9 "  " $5}'
}

build_fiber_dlopen() {
    echo "=== building spike C: dlopen under ASYNCIFY ==="
    local src="$SPIKE_DIR/spike-fiber-dlopen"
    local shared="$SPIKE_DIR/spike-dlopen"

    # The side module must be built -sASYNCIFY too: a codec calling back into
    # the core puts codec frames on the stack that an unwind has to cross.
    # (Same shape as the earlier "side module must also be -pthread" finding.)
    # asyncify-relocatable is added automatically for MAIN_MODULE/SIDE_MODULE.
    emcc "$shared/codec_sine.c" \
        -I"$shared" \
        -sSIDE_MODULE=1 \
        -sASYNCIFY \
        -O2 \
        -o "$OUT/sine-asyncify.wasm"

    # MAIN_MODULE=2 is the size lever the Phase 0 README recommends over =1, and
    # this is its cost: it keeps only symbols the MAIN module itself references,
    # so anything a side module imports must be exported explicitly. The codec
    # calls sin() and host_add(); neither is reachable from main, so without
    # these the side module fails to link at dlopen time with
    # "undefined symbol 'sin'". A real port must enumerate the libc/libm
    # surface Rockbox codecs use (or fall back to MAIN_MODULE=1).
    emcc "$src/main.c" \
        -I"$shared" \
        -sMAIN_MODULE=2 \
        -sEXPORTED_FUNCTIONS=_main,_malloc,_free,_host_add,_sin \
        -sASYNCIFY \
        -sASSERTIONS=2 \
        -O2 \
        --embed-file "$OUT/sine-asyncify.wasm"@/codecs/sine.wasm \
        -o "$OUT/spike-fiber-dlopen.js"

    ls -lh "$OUT/sine-asyncify.wasm" "$OUT/spike-fiber-dlopen.wasm" \
        | awk '{print "  " $9 "  " $5}'
}

build_canvas() {
    echo "=== building spike B: fibers + canvas + audio ==="
    local src="$SPIKE_DIR/spike-fiber-canvas"

    # Note what is ABSENT: no -sUSE_SDL, no -pthread, no PROXY_TO_PTHREAD, no
    # set_main_loop. If this runs, none of that is needed -- and neither are
    # the COOP/COEP headers, since Asyncify uses no SharedArrayBuffer.
    emcc "$src/main.c" \
        -sASYNCIFY \
        -sALLOW_MEMORY_GROWTH \
        -sEXIT_RUNTIME=0 \
        -O2 \
        -o "$OUT/spike-fiber-canvas.html"

    ls -lh "$OUT/spike-fiber-canvas.wasm" | awk '{print "  " $9 "  " $5}'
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
    fibers)
        build_fibers
        echo
        echo "=== running under node (ASSERTIONS=2) ==="
        node "$OUT/spike-fibers-assert.js"
        echo
        echo "=== running under node (no assertions, for timings) ==="
        node "$OUT/spike-fibers.js"
        ;;
    canvas)
        build_canvas
        ;;
    fdlopen)
        build_fiber_dlopen
        echo
        echo "=== running under node ==="
        node "$OUT/spike-fiber-dlopen.js"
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
