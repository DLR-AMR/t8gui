<script lang="ts">
  import Modal from '../Modal.svelte';
  import { app } from '../../state/app.svelte';

  const cmeshes = $derived(app.objects.filter((o) => o.kind === 'cmesh'));
  let cmeshId = $state<number>((app.dialogContext.cmesh as number) ?? app.objects.find((o) => o.kind === 'cmesh')?.id ?? -1);
  let level = $state(2);
  let scheme = $state('default');
  let ghost = $state(true);
  let name = $state('');
  let creating = $state(false);

  const cmesh = $derived(app.object(cmeshId));
  const maxElements = $derived(app.session?.max_elements ?? app.status?.server.max_elements ?? 5e7);

  /** Leaves of one tree of each class after uniform refinement (pyramids refine into 6 pyramids + 4 tets). */
  function leaves(eclass: number, l: number): number {
    switch (eclass) {
      case 0:
        return 1;
      case 1:
        return 2 ** l;
      case 2:
      case 3:
        return 4 ** l;
      case 7: {
        let pyramids = 1;
        let tets = 0;
        for (let i = 0; i < l; i++) [pyramids, tets] = [6 * pyramids, 4 * pyramids + 8 * tets];
        return pyramids + tets;
      }
      default:
        return 8 ** l;
    }
  }
  const estimate = $derived(cmesh ? cmesh.info.tree_classes.reduce((sum, count, ec) => sum + count * leaves(ec, level), 0) : 0);
  const tooMany = $derived(estimate > maxElements);
  const heavy = $derived(!tooMany && estimate > 2e6);

  async function create() {
    creating = true;
    const args: Record<string, unknown> = { cmesh: cmeshId, level, scheme, ghost };
    if (name.trim()) args.name = name.trim();
    const result = await app.run('forest.uniform', args);
    creating = false;
    if (result) app.dialog = null;
  }
</script>

<Modal title="New forest" width="460px" onclose={() => (app.dialog = null)}>
  <label class="field">
    <span>Coarse mesh</span>
    <select bind:value={cmeshId}>{#each cmeshes as c (c.id)}<option value={c.id}>{c.name}</option>{/each}</select>
  </label>
  <label class="field">
    <span>Level</span>
    <span class="level"><input type="range" min="0" max="12" bind:value={level} /><input type="number" min="0" max="30" bind:value={level} /></span>
  </label>
  <label class="field">
    <span>Scheme</span>
    <select bind:value={scheme}>
      <option value="default">default</option>
      <option value="standalone">standalone</option>
      <option value="subelement">subelement (resolves hanging nodes in 2D)</option>
    </select>
  </label>
  <label class="field"><span>Ghost layer</span><span><input type="checkbox" bind:checked={ghost} /> face ghosts (needed for neighbors across ranks)</span></label>
  <label class="field"><span>Name</span><input type="text" placeholder="automatic" bind:value={name} /></label>
  <p class="estimate" class:warn={heavy} class:error={tooMany}>
    ≈ <strong class="num">{estimate.toLocaleString()}</strong> elements
    {#if tooMany}{' '}— above the server's limit of {maxElements.toLocaleString()}{:else if heavy}{' '}— rendering may take a while and use a lot of memory{/if}
  </p>
  {#snippet footer()}
    <button class="btn" onclick={() => (app.dialog = null)}>Cancel</button>
    <button class="btn primary" disabled={creating || !cmesh || tooMany} onclick={create}>{creating ? 'Refining…' : 'Create forest'}</button>
  {/snippet}
</Modal>

<style>
  .level {
    display: grid;
    grid-template-columns: 1fr 64px;
    gap: 8px;
    align-items: center;
  }
  .estimate {
    margin: 10px 0 0;
    color: var(--text-2);
  }
  .warn {
    color: var(--warning);
  }
  .error {
    color: var(--danger);
  }
</style>
