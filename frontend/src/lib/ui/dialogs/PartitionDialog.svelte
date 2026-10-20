<script lang="ts">
  import Modal from '../Modal.svelte';
  import { app } from '../../state/app.svelte';

  const cmeshes = $derived(app.objects.filter((o) => o.kind === 'cmesh'));
  let cmeshId = $state<number>((app.dialogContext.cmesh as number) ?? app.objects.find((o) => o.kind === 'cmesh')?.id ?? -1);
  let mode = $state<'uniform' | 'ranges'>('uniform');
  let level = $state(0);
  let name = $state('');
  let creating = $state(false);

  const cmesh = $derived(app.object(cmeshId));
  const numTrees = $derived(cmesh?.info.num_trees ?? 0);
  const np = $derived(app.session?.np ?? 1);

  /** The first tree of each process; process p gets the trees up to the first tree of process p + 1. */
  let firstTrees = $state<number[]>([]);
  function splitEvenly() {
    firstTrees = Array.from({ length: np }, (_, p) => Math.floor((p * numTrees) / np));
  }
  $effect(() => {
    void cmeshId;
    void np;
    splitEvenly();
  });
  const end = (p: number) => Math.min(p + 1 < firstTrees.length ? firstTrees[p + 1] : numTrees, numTrees);
  const invalid = $derived(
    firstTrees.findIndex((first, p) => !Number.isInteger(first) || first < (p === 0 ? 0 : firstTrees[p - 1]) || first > numTrees || (p === 0 && first !== 0)),
  );

  async function partition() {
    creating = true;
    const args: Record<string, unknown> = mode === 'uniform' ? { cmesh: cmeshId, mode, level } : { cmesh: cmeshId, mode, first_trees: $state.snapshot(firstTrees) };
    if (name.trim()) args.name = name.trim();
    const result = await app.run('cmesh.partition', args);
    creating = false;
    if (result) app.dialog = null;
  }
</script>

<Modal title="Partition the coarse mesh" width="480px" onclose={() => (app.dialog = null)}>
  <label class="field">
    <span>Coarse mesh</span>
    <select bind:value={cmeshId}>{#each cmeshes as c (c.id)}<option value={c.id}>{c.name}</option>{/each}</select>
  </label>
  <label class="field">
    <span>Trees go</span>
    <select bind:value={mode}>
      <option value="uniform">evenly to the {np} processes</option>
      <option value="ranges">to the processes I choose</option>
    </select>
  </label>
  {#if mode === 'uniform'}
    <label class="field">
      <span>Level</span>
      <input type="number" min="0" max="30" bind:value={level} />
    </label>
    <p class="hint">
      t8code divides the elements of a uniform refinement to this level evenly. At level 0 every process gets about the same number of trees; at
      higher levels the trees count by their elements, and a tree may be shared by two processes.
    </p>
  {:else}
    <div class="ranges">
      <table>
        <thead><tr><th>Process</th><th>First tree</th><th>Its trees</th></tr></thead>
        <tbody>
          {#each firstTrees as _, p (p)}
            <tr class:bad={p === invalid}>
              <td class="num">{p}</td>
              <td><input type="number" min="0" max={numTrees} step="1" disabled={p === 0} bind:value={firstTrees[p]} aria-label="First tree of process {p}" /></td>
              <td class="num">{end(p) > firstTrees[p] ? `${firstTrees[p]}–${end(p) - 1} (${end(p) - firstTrees[p]})` : 'none'}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    </div>
    <p class="hint" class:error={invalid >= 0}>
      {#if invalid >= 0}
        The first trees must not decrease and must be at most {numTrees}, the number of trees.
      {:else}
        These ranges are for {np} processes. If you restart with another number, the replay stops at this step.
      {/if}
      <button class="link" onclick={splitEvenly}>Split evenly</button>
    </p>
  {/if}
  <label class="field"><span>Name</span><input type="text" placeholder="automatic" bind:value={name} /></label>
  {#snippet footer()}
    <button class="btn" onclick={() => (app.dialog = null)}>Cancel</button>
    <button class="btn primary" disabled={creating || !cmesh || (mode === 'ranges' && invalid >= 0)} onclick={partition}>{creating ? 'Partitioning…' : 'Partition'}</button>
  {/snippet}
</Modal>

<style>
  .hint {
    margin: 4px 0 8px;
    color: var(--text-2);
  }
  .error {
    color: var(--danger);
  }
  .ranges {
    max-height: 240px;
    margin: 6px 0 4px;
    overflow: auto;
    border: 1px solid var(--border);
    border-radius: var(--radius);
  }
  table {
    width: 100%;
    border-collapse: collapse;
  }
  th {
    position: sticky;
    top: 0;
    padding: 5px 8px;
    background: var(--panel-2);
    color: var(--text-2);
    font-weight: var(--fw-strong);
    text-align: left;
  }
  td {
    padding: 3px 8px;
    border-top: 1px solid var(--border);
  }
  td input {
    width: 90px;
  }
  tr.bad td {
    background: var(--danger-soft);
  }
  .link {
    padding: 0;
    border: none;
    background: none;
    color: var(--accent-fg);
    cursor: pointer;
  }
</style>
