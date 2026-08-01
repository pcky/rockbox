<script lang="ts">
  import Screen from './lib/Screen.svelte'
  import Controls from './lib/Controls.svelte'
  import Library from './lib/ImportBar.svelte'
  import LoadingScreen from './lib/LoadingScreen.svelte'
  import { ready } from './lib/loadRockbox'
</script>

<LoadingScreen />

<div class="flex h-dvh flex-col bg-neutral-950 text-neutral-200">
  <header class="flex shrink-0 items-center justify-between border-b border-white/10 px-4 py-3 sm:px-6">
    <span class="text-[13px] font-semibold tracking-[0.2em] text-neutral-500 uppercase">
      Rock<span class="text-neutral-100">box</span>
    </span>
    <span class="flex items-center gap-1.5 text-[11px] font-medium text-neutral-500">
      <span
        class="h-1.5 w-1.5 rounded-full {$ready ? 'bg-amber-400' : 'animate-pulse bg-neutral-600'}"
      ></span>
      {$ready ? 'Ready' : 'Loading'}
    </span>
  </header>

  <main
    class="flex min-h-0 flex-1 flex-col items-center gap-4 overflow-y-auto p-4 sm:p-6 lg:flex-row lg:items-center lg:justify-center lg:gap-8"
  >
    <div class="flex w-full flex-1 items-start justify-center lg:h-full lg:items-center">
      <Screen />
    </div>

    <div class="flex w-full flex-col gap-4 sm:max-w-[420px] lg:w-72 lg:max-w-none lg:shrink-0">
      <Controls />
      <Library />
    </div>
  </main>
</div>
