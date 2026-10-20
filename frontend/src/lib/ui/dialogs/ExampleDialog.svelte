<script lang="ts">
  import { untrack } from 'svelte';
  import Modal from '../Modal.svelte';
  import CmeshOptions from '../CmeshOptions.svelte';
  import { app } from '../../state/app.svelte';
  import type { ExampleSpec } from '../../api/types';

  const examples = $derived(app.sources?.examples ?? []);
  const p4est = $derived(app.sources?.p4est ?? []);
  const groups = $derived([...new Set(examples.map((e) => e.group))]);

  let selectedId = $state<string>('hypercube');
  let p4estChoice = $state<{ name: string; dim: number } | null>(null);
  let values = $state<Record<string, number | boolean | string>>({});
  let name = $state('');
  let cmeshOptions = $state<Record<string, boolean>>({});
  let creating = $state(false);
  let filter = $state('');

  const selected = $derived(examples.find((e) => e.id === selectedId) ?? null);
  const matches = (text: string) => !filter || text.toLowerCase().includes(filter.toLowerCase());

  function pick(example: ExampleSpec) {
    selectedId = example.id;
    p4estChoice = null;
    values = Object.fromEntries(example.params.map((p) => [p.name, p.default]));
  }

  // Start with the defaults of the preselected example.
  const initial = untrack(() => examples.find((e) => e.id === selectedId));
  if (initial) values = Object.fromEntries(initial.params.map((p) => [p.name, p.default]));

  async function create() {
    creating = true;
    const args: Record<string, unknown> = { options: $state.snapshot(cmeshOptions) };
    if (name.trim()) args.name = name.trim();
    const result = p4estChoice
      ? await app.run('cmesh.p4est', { connectivity: p4estChoice.name, dim: p4estChoice.dim, ...args })
      : await app.run('cmesh.example', { example: selectedId, params: $state.snapshot(values), ...args });
    creating = false;
    if (result) app.dialog = null;
  }
</script>

<Modal title="Example meshes" width="760px" onclose={() => (app.dialog = null)}>
  <div class="layout">
    <div class="list">
      <input type="search" placeholder="Filter" bind:value={filter} />
      {#each groups as group (group)}
        {@const items = examples.filter((e) => e.group === group && matches(e.label + e.description))}
        {#if items.length > 0}
          <h4>{group}</h4>
          {#each items as example (example.id)}
            <button class:selected={!p4estChoice && selectedId === example.id} onclick={() => pick(example)}>{example.label}</button>
          {/each}
        {/if}
      {/each}
      {#if p4est.some((c) => matches(c.name + c.description))}
        <h4>p4est / p8est connectivities</h4>
        {#each p4est.filter((c) => matches(c.name + c.description)) as c (c.name + c.dim)}
          <button class:selected={p4estChoice?.name === c.name && p4estChoice?.dim === c.dim} onclick={() => (p4estChoice = { name: c.name, dim: c.dim })}>
            {c.name} <span class="muted">{c.dim}D</span>
          </button>
        {/each}
      {/if}
    </div>
    <div class="form">
      {#if p4estChoice}
        {@const c = p4est.find((x) => x.name === p4estChoice?.name && x.dim === p4estChoice?.dim)}
        <h3>{p4estChoice.dim === 2 ? 'p4est' : 'p8est'} “{p4estChoice.name}”</h3>
        <p class="muted">{c?.description}. Built from p4est's connectivity with <span class="mono">t8_cmesh_new_from_p{p4estChoice.dim === 2 ? 4 : 8}est</span>.</p>
      {:else if selected}
        <h3>{selected.label}</h3>
        <p class="muted">{selected.description}</p>
        {#each selected.params as param (param.name)}
          <label class="field">
            <span>{param.label}</span>
            {#if param.type === 'bool'}
              <span><input type="checkbox" checked={!!values[param.name]} onchange={(e) => (values[param.name] = (e.target as HTMLInputElement).checked)} /></span>
            {:else if param.type === 'eclass'}
              <select value={values[param.name]} onchange={(e) => (values[param.name] = (e.target as HTMLSelectElement).value)}>
                {#each param.choices ?? [] as choice (choice)}<option value={choice}>{choice}</option>{/each}
              </select>
            {:else}
              <input
                type="number"
                min={param.min}
                max={param.max}
                step={param.type === 'int' ? 1 : 'any'}
                value={values[param.name]}
                onchange={(e) => (values[param.name] = Number((e.target as HTMLInputElement).value))}
              />
            {/if}
          </label>
        {/each}
      {/if}
      <label class="field"><span>Name</span><input type="text" placeholder="automatic" bind:value={name} /></label>
      <CmeshOptions bind:values={cmeshOptions} />
    </div>
  </div>
  {#snippet footer()}
    <button class="btn" onclick={() => (app.dialog = null)}>Cancel</button>
    <button class="btn primary" disabled={creating || (!selected && !p4estChoice)} onclick={create}>{creating ? 'Creating…' : 'Create cmesh'}</button>
  {/snippet}
</Modal>

<style>
  .layout {
    display: grid;
    grid-template-columns: 240px 1fr;
    gap: 16px;
    height: min(480px, 62vh);
  }
  .list {
    display: flex;
    flex-direction: column;
    gap: 1px;
    padding-right: 6px;
    overflow-y: auto;
  }
  .list input {
    flex: none;
    margin-bottom: 6px;
  }
  h4 {
    margin: 10px 4px 4px;
    font-size: var(--fs-xs);
    font-weight: var(--fw-strong);
    letter-spacing: 0.04em;
    text-transform: uppercase;
    color: var(--muted);
  }
  .list button {
    padding: 5px 8px;
    border: none;
    border-radius: var(--radius);
    background: none;
    text-align: left;
    cursor: pointer;
  }
  .list button:hover {
    background: var(--panel-2);
  }
  .list button.selected {
    background: var(--accent-soft);
    color: var(--accent-fg);
    font-weight: var(--fw-strong);
  }
  .form {
    overflow-y: auto;
  }
  h3 {
    margin: 2px 0 4px;
    font-size: var(--fs-lg);
  }
  .form p {
    margin: 0 0 12px;
  }
  .form :global(label.field) {
    grid-template-columns: 170px 1fr;
  }
</style>
