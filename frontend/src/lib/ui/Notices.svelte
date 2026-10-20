<script lang="ts">
  import { X } from '@lucide/svelte';
  import { app } from '../state/app.svelte';
</script>

<div class="notices" aria-live="polite">
  {#each app.notices as notice (notice.id)}
    <div class="notice {notice.kind}" role={notice.kind === 'error' ? 'alert' : 'status'}>
      <span>{notice.text}</span>
      <button class="icon-btn" aria-label="Dismiss" onclick={() => app.dismiss(notice.id)}><X size={14} /></button>
    </div>
  {/each}
</div>

<style>
  .notices {
    position: fixed;
    right: 16px;
    bottom: 40px;
    z-index: 60;
    display: grid;
    gap: 8px;
    width: min(420px, calc(100vw - 32px));
  }
  .notice {
    display: flex;
    align-items: flex-start;
    gap: 8px;
    padding: 8px 6px 8px 12px;
    border: 1px solid var(--border);
    border-left: 3px solid var(--accent);
    border-radius: var(--radius-lg);
    background: var(--panel);
    box-shadow: var(--shadow);
    overflow-wrap: anywhere;
  }
  .notice span {
    flex: 1;
    padding-top: 4px;
  }
  .error {
    border-left-color: var(--danger);
  }
  .success {
    border-left-color: var(--ok);
  }
</style>
