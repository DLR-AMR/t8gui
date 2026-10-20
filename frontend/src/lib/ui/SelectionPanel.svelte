<script lang="ts">
  import { Crosshair, X } from '@lucide/svelte';
  import { app } from '../state/app.svelte';
  import { SHAPE_LABELS, fieldValues } from '../viewer/coloring';

  const objectId = $derived(app.selection.objectId);
  const object = $derived(app.object(objectId));
  const mesh = $derived(objectId !== null ? app.meshes[objectId] : undefined);
  const cells = $derived(app.selection.cells);
  const isForest = $derived(object?.kind === 'forest');
  const details = $derived(app.details);

  const columns = $derived.by(() => {
    if (!mesh) return null;
    const level = mesh.fields.find((f) => f.name === 'level')?.values;
    return {
      tree: fieldValues(mesh, 'tree_id'),
      rank: fieldValues(mesh, 'mpi_rank'),
      volume: mesh.fields.find((f) => f.name === 'volume')?.values,
      level,
    };
  });

  const hoverInfo = $derived.by(() => {
    const h = app.hover;
    if (!h) return null;
    const m = app.meshes[h.objectId];
    if (!m || h.cell >= m.numCells) return null;
    const level = m.fields.find((f) => f.name === 'level')?.values;
    return {
      object: app.object(h.objectId)?.name ?? '',
      cell: h.cell,
      tree: fieldValues(m, 'tree_id')[h.cell],
      level: level ? level[h.cell] : null,
      shape: SHAPE_LABELS[m.cellTypes[h.cell]],
    };
  });

  const shown = $derived(cells.slice(0, 1000));

  function fmt(v: number | undefined) {
    if (v === undefined) return '';
    return Math.abs(v) >= 1e4 || (Math.abs(v) < 1e-3 && v !== 0) ? v.toExponential(3) : v.toPrecision(4);
  }

  async function adapt(action: 'refine' | 'coarsen' | 'remove') {
    if (objectId === null) return;
    const result = await app.run('forest.adapt', {
      forest: objectId,
      criterion: { type: 'selection', action, elements: cells },
      balance: false,
      // Refining and coarsening keep a subelement forest conforming; t8code can not do that after deleting.
      ...(action === 'remove' ? { resolve_hanging_nodes: false } : {}),
    });
    if (result) app.clearSelection();
  }

  function selectNeighbors() {
    if (!details?.faces || objectId === null) return;
    const neighbors = details.faces.flatMap((f) => f.neighbors.map((n) => n.id));
    app.select(objectId, neighbors, 'add');
  }

  function hideSelection(isolate: boolean) {
    if (objectId === null) return;
    const selected = new Set(cells);
    const hidden = new Set(app.hiddenCells[objectId] ?? []);
    if (isolate && mesh) {
      for (let c = 0; c < mesh.numCells; c++) if (!selected.has(c)) hidden.add(c);
    } else {
      for (const c of selected) hidden.add(c);
    }
    app.setHiddenCells(objectId, [...hidden]);
    app.clearSelection();
  }
</script>

<section class="selection">
  <h3 class="section-title">Hover</h3>
  <div class="hover num">
    {#if hoverInfo}
      <span class="muted">{hoverInfo.object}</span> · #{hoverInfo.cell} · {hoverInfo.shape} · tree {hoverInfo.tree}{#if hoverInfo.level !== null}{' '}· level {hoverInfo.level}{/if}
    {:else}
      <span class="muted">Point at an element.</span>
    {/if}
  </div>

  <div class="header">
    <h3 class="section-title">Selection</h3>
    {#if cells.length > 0}
      <button class="icon-btn" title="Clear selection (Esc)" aria-label="Clear selection" onclick={() => app.clearSelection()}><X size={15} /></button>
    {/if}
  </div>

  {#if cells.length === 0}
    <p class="muted hint">
      Switch to <span class="kbd">S</span> select mode, then click an element. Shift+click adds, Ctrl+click toggles, drag a box to
      select all visible elements inside it.
    </p>
    {#if objectId === null && Object.values(app.hiddenCells).some((h) => h.length > 0)}
      <button class="btn" onclick={() => app.showAllCells()}>Show hidden elements</button>
    {/if}
  {:else}
    <div class="summary">
      <strong class="num">{cells.length.toLocaleString()}</strong> {object?.kind === 'cmesh' ? 'tree' : 'element'}{cells.length === 1 ? '' : 's'} of
      <span>{object?.name}</span>
    </div>
    <div class="actions">
      {#if isForest}
        <button class="btn primary" onclick={() => adapt('refine')} title="New forest with the selected elements refined once">Refine</button>
        <button class="btn" onclick={() => adapt('coarsen')} title="Coarsen families whose members are all selected">Coarsen</button>
        <button class="btn danger" onclick={() => adapt('remove')} title="New forest without the selected elements">Delete</button>
      {/if}
      <button class="btn" onclick={() => hideSelection(false)}>Hide</button>
      <button class="btn" onclick={() => hideSelection(true)}>Isolate</button>
    </div>

    {#if details && cells.length === 1}
      <div class="details">
        <div class="details-head">
          <strong>{object?.kind === 'cmesh' ? 'Tree' : 'Element'} {details.id}</strong>
          <button class="icon-btn" title="Focus" aria-label="Focus" onclick={() => objectId !== null && app.viewer?.focusCell(objectId, details.id)}><Crosshair size={15} /></button>
        </div>
        <dl>
          <dt>Shape</dt>
          <dd>{details.shape}{#if details.tree_class !== details.shape}{' '}<span class="muted">in a {details.tree_class} tree</span>{/if}</dd>
          <dt>Tree</dt>
          <dd class="num">{details.tree}{#if details.tree_index !== undefined}{' '}<span class="muted">· index {details.tree_index}</span>{/if}</dd>
          <dt>Level</dt>
          <dd class="num">{details.level}{#if details.child_id !== undefined && details.child_id >= 0}{' '}<span class="muted">· child {details.child_id}</span>{/if}</dd>
          <dt>Rank</dt>
          <dd class="num">{details.rank}</dd>
          <dt>Volume</dt>
          <dd class="num">{fmt(details.volume)}</dd>
          {#if details.linear_id}<dt>Linear id</dt><dd class="mono">{details.linear_id}</dd>{/if}
          <dt>Centroid</dt>
          <dd class="mono">{details.centroid.map(fmt).join(', ')}</dd>
        </dl>
        <h4>Corners <span class="muted">(VTK order)</span></h4>
        <ol class="corners mono">
          {#each details.corners as corner, i (i)}<li>{corner.map(fmt).join(', ')}</li>{/each}
        </ol>
        {#if details.faces}
          <h4>Face neighbors</h4>
          <table class="faces">
            <tbody>
              {#each details.faces as face (face.face)}
                <tr>
                  <td class="muted">face {face.face}</td>
                  <td class="num">
                    {#if face.neighbors.length === 0}<span class="muted">boundary</span>{/if}
                    {#each face.neighbors as n, i (i)}
                      <button class="link" onclick={() => objectId !== null && app.select(objectId, [n.id], 'replace')}>{n.id}</button>{#if n.ghost}{' '}<span class="muted" title="Owned by another rank">ghost</span>{/if}{i < face.neighbors.length - 1 ? ', ' : ''}
                    {/each}
                  </td>
                </tr>
              {/each}
            </tbody>
          </table>
          <button class="btn" onclick={selectNeighbors}>Select neighbors</button>
        {:else}
          <p class="muted">Face neighbors need a ghost layer (not available for this object).</p>
        {/if}
        {#if details.description}
          <h4>t8code</h4>
          <pre class="mono description">{details.description}</pre>
        {/if}
      </div>
    {:else if columns}
      <div class="table-wrap">
        <table class="cells">
          <thead><tr><th>Id</th><th>Tree</th>{#if columns.level}<th>Level</th>{/if}<th>Shape</th><th>Rank</th><th>Volume</th></tr></thead>
          <tbody>
            {#each shown as cell (cell)}
              <tr onclick={() => objectId !== null && app.viewer?.focusCell(objectId, cell)}>
                <td>{cell}</td>
                <td>{columns.tree[cell]}</td>
                {#if columns.level}<td>{columns.level[cell]}</td>{/if}
                <td>{SHAPE_LABELS[mesh!.cellTypes[cell]]}</td>
                <td>{columns.rank[cell]}</td>
                <td>{fmt(columns.volume?.[cell])}</td>
              </tr>
            {/each}
          </tbody>
        </table>
        {#if cells.length > shown.length}<p class="muted">Showing the first {shown.length} of {cells.length}.</p>{/if}
      </div>
    {/if}
  {/if}
</section>

<style>
  .selection {
    display: flex;
    flex-direction: column;
    min-height: 0;
    height: 100%;
    overflow-y: auto;
    padding-bottom: 16px;
  }
  .hover {
    min-height: 34px;
    padding: 0 12px 8px;
    font-size: var(--fs-sm);
    border-bottom: 1px solid var(--border);
  }
  .header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding-right: 8px;
  }
  .hint {
    margin: 0;
    padding: 0 12px 10px;
  }
  .hint + .btn {
    margin: 0 12px;
  }
  .summary {
    padding: 0 12px 8px;
  }
  .actions {
    display: flex;
    flex-wrap: wrap;
    gap: 6px;
    padding: 0 12px 10px;
  }
  .details {
    margin: 0 12px;
    padding: 10px;
    border: 1px solid var(--border);
    border-radius: var(--radius-lg);
    background: var(--panel-2);
  }
  .details-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    margin-bottom: 4px;
  }
  dl {
    display: grid;
    grid-template-columns: 70px 1fr;
    gap: 3px 8px;
    margin: 0;
    font-size: var(--fs-sm);
  }
  dt {
    color: var(--text-2);
  }
  dd {
    margin: 0;
    overflow-wrap: anywhere;
  }
  h4 {
    margin: 12px 0 4px;
    font-size: var(--fs-sm);
    font-weight: var(--fw-strong);
  }
  .corners {
    margin: 0;
    padding-left: 22px;
    font-size: var(--fs-xs);
  }
  .faces {
    width: 100%;
    margin-bottom: 8px;
    font-size: var(--fs-sm);
    border-collapse: collapse;
  }
  .faces td {
    padding: 2px 0;
    vertical-align: top;
  }
  .faces td:first-child {
    width: 56px;
  }
  .link {
    padding: 0;
    border: none;
    background: none;
    color: var(--accent-fg);
    cursor: pointer;
    font-variant-numeric: tabular-nums;
  }
  .description {
    margin: 0;
    padding: 6px;
    border-radius: var(--radius-sm);
    background: var(--panel);
    white-space: pre-wrap;
    font-size: var(--fs-xs);
  }
  .table-wrap {
    padding: 0 8px;
  }
  .cells {
    width: 100%;
    border-collapse: collapse;
    font-size: var(--fs-sm);
    font-variant-numeric: tabular-nums;
  }
  .cells th {
    position: sticky;
    top: 0;
    padding: 4px;
    background: var(--panel);
    color: var(--text-2);
    font-weight: var(--fw-strong);
    text-align: right;
  }
  .cells td {
    padding: 3px 4px;
    border-top: 1px solid var(--border);
    text-align: right;
  }
  .cells tr:hover td {
    background: var(--panel-2);
    cursor: pointer;
  }
</style>
