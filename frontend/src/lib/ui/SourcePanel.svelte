<script lang="ts">
  import type { PipelineObject } from '../api/types';
  import { app } from '../state/app.svelte';
  import { COMMAND_LABELS } from './labels';
  import { objectActions } from './objectActions';

  let { object }: { object: PipelineObject } = $props();
  const parent = $derived(app.object(object.parent));

  function value(v: unknown): string {
    if (Array.isArray(v)) return v.length > 8 ? `${v.length} values` : `[${v.join(', ')}]`;
    if (v && typeof v === 'object') return Object.entries(v).map(([k, x]) => `${k}: ${value(x)}`).join(', ');
    return String(v);
  }

  const args = $derived(Object.entries(object.source.args).filter(([key]) => !['cmesh', 'forest', 'name', 'options'].includes(key)));
  // Cmesh options, named as in the dialogs.
  const optionLabels = $derived(Object.fromEntries((app.sources?.cmesh_options ?? []).map((o) => [o.name, o.label])));
  const options = $derived(Object.entries((object.source.args.options ?? {}) as Record<string, unknown>));
</script>

<dl class="facts">
  <dt>Created by</dt>
  <dd>{COMMAND_LABELS[object.source.cmd] ?? object.source.cmd}</dd>
  {#if parent}
    <dt>From</dt>
    <dd><button class="link" onclick={() => app.setActive(parent.id)}>{parent.name}</button></dd>
  {/if}
  {#each args as [key, v] (key)}
    <!-- Spaces let long argument names wrap within the label column. -->
    <dt>{key.replaceAll('_', ' ')}</dt>
    <dd class="mono">{value(v)}</dd>
  {/each}
  {#each options as [key, v] (key)}
    <dt>{optionLabels[key] ?? key}</dt>
    <dd>{typeof v === 'boolean' ? (v ? 'yes' : 'no') : value(v)}</dd>
  {/each}
</dl>

<h4>Next steps</h4>
<div class="actions">
  {#each objectActions(object) as action (action.id)}
    <button class="btn" class:primary={action.primary} disabled={!!action.disabled} title={action.disabled ?? action.hint} onclick={action.run}>{action.label}</button>
  {/each}
</div>

<style>
  .facts {
    display: grid;
    grid-template-columns: 84px 1fr;
    gap: 4px 10px;
    margin: 4px 0 8px;
  }
  dt {
    color: var(--text-2);
    overflow-wrap: anywhere;
  }
  dd {
    margin: 0;
    overflow-wrap: anywhere;
  }
  .actions {
    display: flex;
    flex-wrap: wrap;
    gap: 6px;
  }
  .link {
    padding: 0;
    border: none;
    background: none;
    color: var(--accent-fg);
    cursor: pointer;
  }
</style>
