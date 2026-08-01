<script lang="ts">
  import { onMount } from 'svelte'
  import { mediaStatus, handleDrop, handleDragOver, pickFiles, loadSampleTracks } from './media'

  onMount(() => {
    // Dropping music works anywhere on the page, not just on this panel.
    document.addEventListener('dragover', handleDragOver)
    document.addEventListener('drop', handleDrop)
    return () => {
      document.removeEventListener('dragover', handleDragOver)
      document.removeEventListener('drop', handleDrop)
    }
  })

  const btn =
    'flex flex-1 touch-manipulation items-center justify-center gap-1.5 rounded-lg bg-white/[0.04] py-2.5 text-[11px] font-medium text-neutral-300 ring-1 ring-white/5 transition-colors active:bg-amber-400/10 active:text-amber-300'
</script>

{#snippet icon(d: string)}
  <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" class="h-4 w-4">
    <path d={d} />
  </svg>
{/snippet}

<div class="flex flex-col gap-3 rounded-xl bg-white/[0.03] p-4 ring-1 ring-white/5">
  <h2 class="text-[11px] font-semibold tracking-wide text-neutral-500 uppercase">Library</h2>

  <div class="flex gap-2">
    <button class={btn} onclick={() => pickFiles(false)}>
      {@render icon('M12 4.5v15m7.5-7.5h-15')}
      Files
    </button>
    <button class={btn} onclick={() => pickFiles(true)}>
      {@render icon(
        'M3.75 9.776c0-.399.162-.78.44-1.06l1.19-1.19a1.5 1.5 0 011.06-.44h4.156a1.5 1.5 0 011.06.44l1.19 1.19c.281.28.44.66.44 1.06M3.75 9.776v8.474c0 .69.56 1.25 1.25 1.25h14a1.25 1.25 0 001.25-1.25V9.776a1.5 1.5 0 00-1.5-1.5H5.25a1.5 1.5 0 00-1.5 1.5z',
      )}
      Folder
    </button>
    <button class={btn} onclick={loadSampleTracks}>
      {@render icon(
        'M9 19V6l10-2v13M9 19a2 2 0 11-4 0 2 2 0 014 0zm10-2a2 2 0 11-4 0 2 2 0 014 0z',
      )}
      Samples
    </button>
  </div>

  <p class="text-[11px] leading-relaxed text-neutral-500">
    {$mediaStatus}
  </p>
</div>
