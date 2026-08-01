<script lang="ts">
  import { status, ready } from './loadRockbox'
</script>

{#if !$ready}
  <div class="fixed inset-0 z-10 flex flex-col items-center justify-center gap-5 bg-neutral-950 text-neutral-300">
    <div class="text-[13px] font-semibold tracking-[0.2em] text-neutral-500 uppercase">
      Rock<span class="text-neutral-100">box</span>
    </div>
    <div class="h-1 w-48 overflow-hidden rounded-full bg-white/5">
      <div
        class="h-full rounded-full bg-amber-400 transition-[width]"
        style:width="{$status.progress ?? 8}%"
      ></div>
    </div>
    <div class="text-xs text-neutral-500">{$status.text}</div>
  </div>
{/if}
