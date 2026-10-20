<script lang="ts">
  import { app } from '../state/app.svelte';
  import DisplayPanel from './DisplayPanel.svelte';
  import InfoPanel from './InfoPanel.svelte';
  import SourcePanel from './SourcePanel.svelte';

  type Tab = 'display' | 'info' | 'source';
  let tab = $state<Tab>('display');
  const tabs: { id: Tab; label: string }[] = [
    { id: 'display', label: 'Display' },
    { id: 'info', label: 'Info' },
    { id: 'source', label: 'Source' },
  ];
</script>

<section class="inspector">
  <div class="tabs" role="tablist">
    {#each tabs as t (t.id)}
      <button role="tab" aria-selected={tab === t.id} class:selected={tab === t.id} onclick={() => (tab = t.id)}>{t.label}</button>
    {/each}
    {#if app.active}<span class="current" title={app.active.name}>{app.active.name}</span>{/if}
  </div>
  <div class="content" role="tabpanel">
    {#if !app.active}
      <p class="muted hint">Select an object in the pipeline.</p>
    {:else if tab === 'display'}
      <DisplayPanel object={app.active} />
    {:else if tab === 'info'}
      <InfoPanel object={app.active} />
    {:else}
      <SourcePanel object={app.active} />
    {/if}
  </div>
</section>

<style>
  .inspector {
    flex: 1;
    display: flex;
    flex-direction: column;
    min-height: 0;
  }
  .tabs {
    display: flex;
    align-items: flex-end;
    gap: 2px;
    padding: 8px 8px 0;
    border-bottom: 1px solid var(--border);
  }
  .tabs button {
    padding: 6px 10px;
    border: none;
    border-bottom: 2px solid transparent;
    background: none;
    color: var(--text-2);
    cursor: pointer;
  }
  .tabs button.selected {
    border-bottom-color: var(--accent-fg);
    color: var(--text);
    font-weight: var(--fw-strong);
  }
  .current {
    flex: 1;
    min-width: 0;
    padding: 0 4px 7px;
    overflow: hidden;
    color: var(--muted);
    font-size: var(--fs-sm);
    text-align: right;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .content {
    flex: 1;
    overflow-y: auto;
    padding: 8px 12px 16px;
  }
  .hint {
    margin: 8px 0;
  }
</style>
