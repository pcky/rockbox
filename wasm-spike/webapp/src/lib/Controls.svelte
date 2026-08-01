<script lang="ts">
  import {
    pressButton,
    releaseButton,
    BTN_UP,
    BTN_DOWN,
    BTN_LEFT,
    BTN_RIGHT,
    BTN_SELECT,
    BTN_MENU,
    BTN_BACK,
    BTN_USER,
    BTN_POWER,
  } from './buttonBits'

  let pressed = $state(new Set<number>())

  // Pointer events cover touch and mouse alike; touch-none (touch-action:
  // none) stops iOS Safari from scrolling/zooming the page on a press, which
  // a bare click handler would not prevent. Holding a button sets the same
  // bit a held key would, so button.c's repeat/long-press handling needs no
  // changes to work with either input.
  function down(bit: number) {
    return (e: PointerEvent) => {
      e.preventDefault()
      pressButton(bit)
      pressed.add(bit)
      pressed = new Set(pressed)
    }
  }
  function up(bit: number) {
    return (e: PointerEvent) => {
      e.preventDefault()
      releaseButton(bit)
      pressed.delete(bit)
      pressed = new Set(pressed)
    }
  }
  const noMenu = (e: Event) => e.preventDefault()

  function handlers(bit: number) {
    return {
      onpointerdown: down(bit),
      onpointerup: up(bit),
      onpointercancel: up(bit),
      onpointerleave: up(bit),
      oncontextmenu: noMenu,
    }
  }

  const dpadBtn =
    'flex touch-none select-none items-center justify-center rounded-xl bg-white/[0.04] text-neutral-400 ring-1 ring-white/5 transition-colors'
  const dpadActive = 'bg-amber-400/15 text-amber-300 ring-amber-400/20'

  const toolBtn =
    'flex flex-1 touch-none select-none flex-col items-center justify-center gap-1 py-2.5 text-[10px] font-medium tracking-wide text-neutral-400 uppercase transition-colors'
  const toolActive = 'bg-amber-400/10 text-amber-300'
</script>

{#snippet chevron(d: string)}
  <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.25" stroke-linecap="round" stroke-linejoin="round" class="h-5 w-5">
    <path d={d} />
  </svg>
{/snippet}

{#snippet icon(d: string)}
  <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" class="h-[18px] w-[18px]">
    <path d={d} />
  </svg>
{/snippet}

<div class="flex flex-col gap-4 select-none">
  <!-- D-pad: a 3x3 grid rather than a physical disc -- a native control
       cluster, not a plastic gadget. -->
  <div class="mx-auto grid aspect-square w-full max-w-[220px] grid-cols-3 grid-rows-3 gap-1.5">
    <div></div>
    <button
      class="{dpadBtn} col-start-2 row-start-1 {pressed.has(BTN_UP) ? dpadActive : ''}"
      {...handlers(BTN_UP)}
    >
      {@render chevron('M4.5 15.75l7.5-7.5 7.5 7.5')}
    </button>
    <div></div>

    <button
      class="{dpadBtn} col-start-1 row-start-2 {pressed.has(BTN_LEFT) ? dpadActive : ''}"
      {...handlers(BTN_LEFT)}
    >
      {@render chevron('M15.75 19.5L8.25 12l7.5-7.5')}
    </button>
    <button
      class="{dpadBtn} col-start-2 row-start-2 text-[11px] font-bold tracking-widest ring-1 ring-white/10 {pressed.has(
        BTN_SELECT,
      )
        ? dpadActive
        : 'bg-white/[0.06] text-neutral-300'}"
      {...handlers(BTN_SELECT)}
    >
      SEL
    </button>
    <button
      class="{dpadBtn} col-start-3 row-start-2 {pressed.has(BTN_RIGHT) ? dpadActive : ''}"
      {...handlers(BTN_RIGHT)}
    >
      {@render chevron('M8.25 4.5l7.5 7.5-7.5 7.5')}
    </button>

    <div></div>
    <button
      class="{dpadBtn} col-start-2 row-start-3 {pressed.has(BTN_DOWN) ? dpadActive : ''}"
      {...handlers(BTN_DOWN)}
    >
      {@render chevron('M19.5 8.25l-7.5 7.5-7.5-7.5')}
    </button>
    <div></div>
  </div>

  <!-- Transport row -->
  <div class="flex divide-x divide-white/5 overflow-hidden rounded-xl bg-white/[0.03] ring-1 ring-white/5">
    <button class="{toolBtn} {pressed.has(BTN_MENU) ? toolActive : ''}" {...handlers(BTN_MENU)}>
      {@render icon('M3.75 6.75h16.5M3.75 12h16.5M3.75 17.25h16.5')}
      Menu
    </button>
    <button class="{toolBtn} {pressed.has(BTN_BACK) ? toolActive : ''}" {...handlers(BTN_BACK)}>
      {@render icon('M10.5 19.5L3 12m0 0l7.5-7.5M3 12h18')}
      Back
    </button>
    <button class="{toolBtn} {pressed.has(BTN_USER) ? toolActive : ''}" {...handlers(BTN_USER)}>
      <svg viewBox="0 0 24 24" class="h-[18px] w-[18px]">
        <path d="M9 6v12l7-6z" fill="currentColor" />
        <rect x="16" y="6" width="2.2" height="12" fill="currentColor" opacity="0.55" />
      </svg>
      Play
    </button>
    <button
      class="{toolBtn} {pressed.has(BTN_POWER) ? 'bg-amber-400/10 text-amber-300' : 'text-neutral-500'}"
      {...handlers(BTN_POWER)}
    >
      {@render icon('M12 3v9M18.36 6.64a9 9 0 11-12.73 0')}
      Power
    </button>
  </div>
</div>
