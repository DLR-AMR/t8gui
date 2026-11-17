<script lang="ts">
  import { Crosshair, X } from '@lucide/svelte';
  import { app } from '../state/app.svelte';
  import { tooltip } from './tooltip';
  import { SHAPE_LABELS, elementDataAt, fieldValues, formatValue } from '../viewer/coloring';
  import { cellOfElement, elementId } from '../api/payload';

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
      data: mesh.fields.filter((f) => f.elementData).map((f) => f.label),
    };
  });


  const shown = $derived(cells.slice(0, 1000));

  async function adapt(action: 'refine' | 'coarsen') {
    if (objectId === null) return;
    const result = await app.run('forest.adapt', {
      forest: objectId,
      criterion: { type: 'selection', action, elements: mesh ? cells.map((c) => elementId(mesh, c)) : cells },
      balance: false,
    });
    if (result) app.clearSelection();
  }

  function selectNeighbors() {
    if (!details?.faces || objectId === null) return;
    // In the view of one process, neighbors beyond its ghosts are not there to select.
    const neighbors = details.faces.flatMap((f) => f.neighbors.map((n) => (mesh ? cellOfElement(mesh, n.id) : n.id)));
    app.select(objectId, neighbors.filter((c) => c >= 0), 'add');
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
  <div class="header">
    <h3 class="section-title">Selection</h3>
    {#if cells.length > 0}
      <button class="icon-btn" use:tooltip={{ label: 'Clear selection', keys: 'Esc' }} onclick={() => app.clearSelection()}><X size={15} /></button>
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
        <button class="btn primary" onclick={() => adapt('refine')} use:tooltip={{ label: 'New forest with the selected elements refined once' }}>Refine</button>
        <button class="btn" onclick={() => adapt('coarsen')} use:tooltip={{ label: 'Coarsen families whose members are all selected' }}>Coarsen</button>
      {/if}
      <button class="btn" onclick={() => hideSelection(false)}>Hide</button>
      <button class="btn" onclick={() => hideSelection(true)}>Isolate</button>
    </div>

    {#if details && cells.length === 1}
      <div class="details">
        <div class="details-head">
          <strong>{object?.kind === 'cmesh' ? 'Tree' : 'Element'} {details.id}</strong>
          <button class="icon-btn" use:tooltip={{ label: 'Focus' }} onclick={() => objectId !== null && app.viewer?.focusCell(objectId, cells[0])}><Crosshair size={15} /></button>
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
          <dd class="num">{formatValue(details.volume)}</dd>
          {#if details.linear_id}<dt>Linear id</dt><dd class="mono">{details.linear_id}</dd>{/if}
          <dt>Centroid</dt>
          <dd class="mono">{details.centroid.map(formatValue).join(', ')}</dd>
          {#if mesh && cells[0] < mesh.numCells}
            {#if mesh.ghost?.[cells[0]]}<dt>Ghost</dt><dd>of process {mesh.rank}; the data below is what t8code exchanged to it</dd>{/if}
            {#each elementDataAt(mesh, cells[0]) as [label, value] (label)}<dt>{label}</dt><dd class="num">{value}</dd>{/each}
          {/if}
        </dl>
        <h4>Corners</h4>
        <ol class="corners mono" start="0">
          {#each details.corners as corner, i (i)}<li>{corner.map(formatValue).join(', ')}</li>{/each}
        </ol>
        <label class="frame-toggle">
          <input type="checkbox" checked={app.showFrame} onchange={(e) => app.setShowFrame(e.currentTarget.checked)} />
          Show local coordinate system
        </label>
        {#if details.face_corners}
          <h4>Faces</h4>
          <ul class="face-list">
            {#each details.face_corners as ids, face (face)}
              <li>
                <button
                  type="button"
                  class="face-btn"
                  aria-pressed={app.highlightedFace === face}
                  use:tooltip={{ label: 'Highlight this face in the view' }}
                  onclick={() => app.toggleFace(face)}
                >
                  <span>face {face}</span>
                  <span class="muted num">corners {ids.join(', ')}</span>
                </button>
              </li>
            {/each}
          </ul>
        {/if}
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
                      {@const cell = mesh ? cellOfElement(mesh, n.id) : n.id}
                      {#if cell >= 0}
                        <button class="link" onclick={() => objectId !== null && app.select(objectId, [cell], 'replace')}>{n.id}</button>
                      {:else}<span title="Not held by this process">{n.id}</span>{/if}{#if n.ghost}{' '}<span class="muted" title="Owned by another rank">ghost</span>{/if}{i < face.neighbors.length - 1 ? ', ' : ''}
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
          <thead>
            <tr>
              <th>Id</th><th>Tree</th>{#if columns.level}<th>Level</th>{/if}<th>Shape</th><th>Rank</th><th>Volume</th>
              {#each columns.data as label (label)}<th>{label}</th>{/each}
            </tr>
          </thead>
          <tbody>
            {#each shown as cell (cell)}
              <tr onclick={() => objectId !== null && app.viewer?.focusCell(objectId, cell)}>
                <td class="id">{elementId(mesh!, cell)}{#if mesh!.ghost?.[cell]}{' '}<span class="muted">ghost</span>{/if}</td>
                <td>{columns.tree[cell]}</td>
                {#if columns.level}<td>{columns.level[cell]}</td>{/if}
                <td>{SHAPE_LABELS[mesh!.cellTypes[cell]]}</td>
                <td>{columns.rank[cell]}</td>
                <td>{formatValue(columns.volume?.[cell])}</td>
                {#each elementDataAt(mesh!, cell) as [label, value] (label)}<td>{value}</td>{/each}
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
  .cells .id {
    white-space: nowrap;
  }
  .selection {
    display: flex;
    flex-direction: column;
    min-height: 0;
    height: 100%;
    overflow-y: auto;
    padding-bottom: 16px;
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
  .corners {
    margin: 0 0 6px;
    padding-left: 22px;
    font-size: var(--fs-xs);
  }
  .frame-toggle {
    display: flex;
    align-items: center;
    gap: 6px;
    font-size: var(--fs-sm);
  }
  .face-list {
    margin: 0;
    padding: 0;
    list-style: none;
    font-size: var(--fs-sm);
  }
  .face-btn {
    display: flex;
    width: 100%;
    align-items: center;
    gap: 8px;
    padding: 2px 6px;
    border: 1px solid transparent;
    border-radius: var(--radius-sm);
    background: none;
    color: inherit;
    font: inherit;
    text-align: left;
    cursor: pointer;
  }
  .face-btn:hover {
    border-color: var(--border-control-hover);
  }
  .face-btn[aria-pressed='true'] {
    border-color: var(--accent);
    background: var(--accent-soft);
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
