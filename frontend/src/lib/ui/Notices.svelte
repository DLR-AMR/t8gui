<script lang="ts">
  import { CircleAlert, CircleCheck, Info, X } from '@lucide/svelte';
  import { app } from '../state/app.svelte';
</script>

<div class="notices" aria-live="polite">
  {#each app.notices as notice (notice.id)}
    <div
      class="notice {notice.kind}"
      role={notice.kind === 'error' ? 'alert' : 'status'}
      onpointerenter={() => app.holdNotice(notice.id, true)}
      onpointerleave={() => app.holdNotice(notice.id, false)}
    >
      <span class="icon">
        {#if notice.kind === 'error'}<CircleAlert size={16} />{:else if notice.kind === 'success'}<CircleCheck size={16} />{:else}<Info size={16} />{/if}
      </span>
      <span class="text">{notice.text}</span>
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
    border-radius: var(--radius-lg);
    background: var(--panel);
    box-shadow: var(--shadow-sm);
    overflow-wrap: anywhere;
    animation: appear var(--dur) var(--ease);
  }
  .icon {
    display: flex;
    padding-top: 6px;
    color: var(--accent-fg);
  }
  .error .icon {
    color: var(--danger);
  }
  .success .icon {
    color: var(--ok);
  }
  .text {
    flex: 1;
    padding-top: 4px;
  }
  @keyframes appear {
    from {
      opacity: 0;
      transform: translateY(6px);
    }
  }
</style>
