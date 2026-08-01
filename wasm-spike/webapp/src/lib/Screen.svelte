<script lang="ts">
  import { onMount } from 'svelte'
  import { loadRockbox } from './loadRockbox'

  // Matches firmware/export/config/wasm.h's default LCD_WIDTH/LCD_HEIGHT.
  const LCD_WIDTH = 320
  const LCD_HEIGHT = 240

  let container: HTMLDivElement
  let canvas: HTMLCanvasElement

  onMount(() => {
    loadRockbox(canvas)

    // The wasm side (lcd-wasm.c) only owns the canvas's backing-store size
    // (LCD_WIDTH x LCD_HEIGHT pixels) and blits into it -- this observer
    // owns the CSS display size. Driven off container *width* only (not a
    // fit-to-viewport-height computation): the page scrolls if it needs to,
    // same as any native app screen, so the canvas just grows with the
    // column it's given, capped by the container's own max-width.
    const resize = () => {
      const rect = container.getBoundingClientRect()
      if (!rect.width) return
      const dpr = window.devicePixelRatio || 1
      const zoom = Math.max(1, Math.floor((rect.width * dpr) / LCD_WIDTH))
      canvas.style.width = `${Math.round((LCD_WIDTH / dpr) * zoom)}px`
      canvas.style.height = `${Math.round((LCD_HEIGHT / dpr) * zoom)}px`
    }

    const ro = new ResizeObserver(resize)
    ro.observe(container)
    resize()

    return () => ro.disconnect()
  })
</script>

<div
  bind:this={container}
  class="flex w-full max-w-[640px] items-center justify-center overflow-hidden rounded-2xl bg-black p-3 ring-1 ring-white/10 sm:p-4"
  style:aspect-ratio="{LCD_WIDTH} / {LCD_HEIGHT}"
>
  <canvas
    bind:this={canvas}
    id="canvas"
    width={LCD_WIDTH}
    height={LCD_HEIGHT}
    class="[image-rendering:pixelated]"
  ></canvas>
</div>
