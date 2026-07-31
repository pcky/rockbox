/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * PCM driver for the WebAssembly target: Rockbox DMA model -> Web Audio
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

/* Rockbox's PCM model is pull-driven: the sink asks for more by calling
 * pcm_play_dma_complete_callback(). Web Audio's callback, however, fires from
 * JS while our wasm stack is unwound at a yield point, and calling back into
 * Rockbox from there would re-enter the core from outside any thread context.
 *
 * So the pull is done from a tick task instead. The tick runs in proper Rockbox
 * context (call_tick_tasks() is driven from the scheduler's yield path), tops
 * the JS-side queue up to a small target depth, and Web Audio drains it
 * asynchronously. The queue depth is what absorbs browser scheduling jitter.
 */

#include <stdio.h>
#include <string.h>
#include <emscripten/emscripten.h>

#include "config.h"
#include "system.h"
#include "kernel.h"
#include "pcm.h"
#include "pcm-internal.h"

/* Frames pushed per chunk, and how many chunks to keep queued. 1024 frames is
 * ~23ms at 44.1kHz; four of them gives ~93ms of slack, comfortably more than
 * the worst browser stall measured in the Phase 0b spike. */
#define PCM_CHUNK_FRAMES 1024
#define PCM_QUEUE_TARGET 4

static const void *pcm_ptr;      /* current DMA buffer */
static size_t      pcm_remain;   /* bytes left in it */
static bool        pcm_active;
static int         pcm_locked;

static int16_t chunk_buf[PCM_CHUNK_FRAMES * 2];

/* Bounded lifecycle tracing for track-transition debugging. */
static unsigned long pcm_chunks;
static int pcm_starts;

EM_JS(int, js_pcm_init, (int rate), {
    if (typeof window === 'undefined') { Module.__pcmq = []; return 0; }
    try {
        var AC = window.AudioContext || window.webkitAudioContext;
        Module.__ac = new AC({ sampleRate: rate });
        Module.__pcmq = [];
        Module.__pcmUnderruns = 0;

        /* ScriptProcessorNode is deprecated but runs on the main thread, which
         * keeps everything in one place for bring-up. Moving to an
         * AudioWorklet fed by postMessage is a later refinement -- note it
         * must NOT use -sAUDIO_WORKLET, which drags in WASM_WORKERS and with it
         * the SharedArrayBuffer/COOP-COEP requirement this port avoids. */
        var sp = Module.__ac.createScriptProcessor(1024, 0, 2);
        sp.onaudioprocess = function(e) {
            var l = e.outputBuffer.getChannelData(0);
            var r = e.outputBuffer.getChannelData(1);
            var chunk = Module.__pcmq.shift();
            if (!chunk) {
                Module.__pcmUnderruns++;
                l.fill(0); r.fill(0);
                return;
            }
            var n = Math.min(l.length, chunk.length >> 1);
            for (var i = 0; i < n; i++) {
                l[i] = chunk[2 * i] / 32768;
                r[i] = chunk[2 * i + 1] / 32768;
            }
            for (var j = n; j < l.length; j++) { l[j] = 0; r[j] = 0; }
        };
        sp.connect(Module.__ac.destination);
        Module.__pcmNode = sp;

        /* Autoplay policy: the context starts suspended until a gesture. */
        var resume = function() {
            if (Module.__ac && Module.__ac.state !== 'running')
                Module.__ac.resume();
        };
        window.addEventListener('click', resume);
        window.addEventListener('keydown', resume);
        return 1;
    } catch (e) {
        console.log('pcm init failed: ' + e);
        return 0;
    }
});

EM_JS(int, js_pcm_running, (), {
    return Module.__ac ? (Module.__ac.state === 'running' ? 1 : 0) : -1;
});

EM_JS(int, js_pcm_queue_depth, (), {
    return Module.__pcmq ? Module.__pcmq.length : 0;
});

EM_JS(void, js_pcm_push, (const int16_t *p, int frames), {
    if (!Module.__pcmq) return;
    /* copy out: the wasm heap buffer is reused on the next call */
    Module.__pcmq.push(HEAP16.slice(p >> 1, (p >> 1) + frames * 2));
});

EM_JS(void, js_pcm_stop, (), {
    if (Module.__pcmq) Module.__pcmq.length = 0;
});

EM_JS(void, js_pcm_set_rate, (int rate), {
    /* AudioContext sample rate is fixed at construction. Rockbox changes rate
     * per track, so the browser resamples for us; nothing to do here beyond
     * recording it for diagnostics. */
    Module.__pcmRate = rate;
});

/* Move up to one chunk from the current DMA buffer into the JS queue.
 * Returns false when the core has no more data. */
static bool pcm_push_one(void)
{
    if (pcm_remain == 0)
    {
        const void *addr;
        size_t size;

        if (!pcm_play_dma_complete_callback(PCM_DMAST_OK, &addr, &size))
            return false;

        pcm_ptr = addr;
        pcm_remain = size;

        /* Tell the core the new buffer is now playing. Without this the
         * software-volume layer never advances its double buffer and elapsed
         * time never moves -- pcm-sdl.c does the same after every fetch. */
        pcm_play_dma_status_callback(PCM_DMAST_STARTED);
    }

    size_t want = sizeof(chunk_buf);
    size_t take = (pcm_remain < want) ? pcm_remain : want;

    memcpy(chunk_buf, pcm_ptr, take);
    if (take < want)
        memset((uint8_t *)chunk_buf + take, 0, want - take);

    js_pcm_push(chunk_buf, PCM_CHUNK_FRAMES);

    pcm_ptr = (const uint8_t *)pcm_ptr + take;
    pcm_remain -= take;

    return true;
}

/* Runs from the tick, i.e. in Rockbox context rather than from a JS callback. */
static void pcm_tick_pump(void)
{
    if (!pcm_active || pcm_locked)
        return;

    while (js_pcm_queue_depth() < PCM_QUEUE_TARGET)
    {
        if (!pcm_push_one())
        {
            pcm_active = false;
            printf("[pcm] exhausted after %lu chunks (start #%d)\n",
                   pcm_chunks, pcm_starts);
            break;
        }
        pcm_chunks++;

    }
}

void pcm_play_dma_init(void)
{
    js_pcm_init(HW_SAMPR_DEFAULT);
    tick_add_task(pcm_tick_pump);
}

void pcm_play_dma_postinit(void)
{
}

void pcm_play_dma_start(const void *addr, size_t size)
{
    pcm_starts++;
    pcm_chunks = 0;
    printf("[pcm] start #%d: %zu bytes, sampr=%lu\n",
           pcm_starts, size, (unsigned long)pcm_curr_sampr);
    pcm_ptr = addr;
    pcm_remain = size;
    pcm_active = true;

    /* Prime the queue immediately so playback does not wait a tick. */
    pcm_tick_pump();
}

void pcm_play_dma_stop(void)
{
    printf("[pcm] stop (after %lu chunks)\n", pcm_chunks);
    pcm_active = false;
    pcm_ptr = NULL;
    pcm_remain = 0;
    js_pcm_stop();
}

void pcm_play_lock(void)
{
    pcm_locked++;
}

void pcm_play_unlock(void)
{
    if (--pcm_locked <= 0)
    {
        pcm_locked = 0;
        pcm_tick_pump();
    }
}

void pcm_dma_apply_settings(void)
{
    js_pcm_set_rate(pcm_sampr);
}

const void *pcm_play_dma_get_peak_buffer(int *count)
{
    *count = 0;
    return NULL;
}
