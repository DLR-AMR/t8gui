<script lang="ts">
  import type { PipelineObject } from '../api/types';
  import { app } from '../state/app.svelte';

  let { object }: { object: PipelineObject } = $props();
  const parent = $derived(app.object(object.parent));
  const isForest = $derived(object.kind === 'forest');
  const hasSubelements = $derived(!!object.info.subelements);
  const subelementScheme = $derived(object.info.scheme === 'subelement');

  const commandLabels: Record<string, string> = {
    'cmesh.example': 'Example mesh',
    'cmesh.msh': 'Gmsh file',
    'cmesh.openfoam': 'OpenFOAM case',
    'cmesh.p4est': 'p4est connectivity',
    'cmesh.vtk': 'VTK file',
    'cmesh.partition': 'Partition',
    'forest.uniform': 'Uniform refinement',
    'forest.adapt': 'Adaptation',
    'forest.partition': 'Partition',
    'forest.balance': '2:1 balance',
    'forest.remove_hanging_nodes': 'Hanging node removal',
    'forest.discard_subelements': 'Subelements discarded',
  };

  function value(v: unknown): string {
    if (Array.isArray(v)) return v.length > 8 ? `${v.length} values` : `[${v.join(', ')}]`;
    if (v && typeof v === 'object') return Object.entries(v).map(([k, x]) => `${k}: ${value(x)}`).join(', ');
    return String(v);
  }

  const args = $derived(Object.entries(object.source.args).filter(([key]) => !['cmesh', 'forest', 'name', 'options'].includes(key)));
  // Cmesh options, named as in the dialogs.
  const optionLabels = $derived(Object.fromEntries((app.sources?.cmesh_options ?? []).map((o) => [o.name, o.label])));
  const options = $derived(Object.entries((object.source.args.options ?? {}) as Record<string, unknown>));

  async function exportVtk() {
    const result = await app.run<{ prefix: string }>('object.export_vtk', { id: object.id, name: object.name });
    if (result) app.notify('success', `Wrote ${result.prefix}.pvtu / .vtu`, 8000);
  }
</script>

<dl class="facts">
  <dt>Created by</dt>
  <dd>{commandLabels[object.source.cmd] ?? object.source.cmd}</dd>
  {#if parent}
    <dt>From</dt>
    <dd><button class="link" onclick={() => app.setActive(parent.id)}>{parent.name}</button></dd>
  {/if}
  {#each args as [key, v] (key)}
    <dt>{key}</dt>
    <dd class="mono">{value(v)}</dd>
  {/each}
  {#each options as [key, v] (key)}
    <dt>{optionLabels[key] ?? key}</dt>
    <dd>{typeof v === 'boolean' ? (v ? 'yes' : 'no') : value(v)}</dd>
  {/each}
</dl>

<h4>Next steps</h4>
<div class="actions">
  {#if !isForest}
    <button class="btn primary" onclick={() => app.openDialog('forest', { cmesh: object.id })}>New forest…</button>
    <button class="btn" disabled={(app.session?.np ?? 1) < 2} onclick={() => app.openDialog('partition', { cmesh: object.id })}>Partition…</button>
  {:else if hasSubelements}
    <button class="btn" onclick={() => app.run('forest.discard_subelements', { forest: object.id })}>Discard subelements</button>
  {:else}
    <button class="btn primary" onclick={() => app.openDialog('adapt', { forest: object.id })}>Adapt…</button>
    <button class="btn" onclick={() => app.run('forest.balance', { forest: object.id })}>Balance</button>
    <button class="btn" disabled={(app.session?.np ?? 1) < 2} onclick={() => app.run('forest.partition', { forest: object.id })}>Partition</button>
    {#if subelementScheme}
      <button class="btn" onclick={() => app.run('forest.remove_hanging_nodes', { forest: object.id })} title="Balances first if needed">Remove hanging nodes</button>
    {/if}
  {/if}
  <button class="btn" onclick={exportVtk}>Export VTK</button>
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
  }
  dd {
    margin: 0;
    overflow-wrap: anywhere;
  }
  h4 {
    margin: 14px 0 6px;
    font-size: var(--fs-sm);
    font-weight: var(--fw-strong);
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
