<script lang="ts">
  import { ArrowUp, File as FileIcon, Folder, Upload } from '@lucide/svelte';
  import Modal from '../Modal.svelte';
  import { api } from '../../api/client';
  import type { Listing, Sniff } from '../../api/types';
  import { app } from '../../state/app.svelte';

  const roots = $derived(app.status?.server.data_roots ?? []);
  let listing = $state<Listing | null>(null);
  let error = $state('');
  let selected = $state<string | null>(null);
  let sniff = $state<Sniff | null>(null);
  let sniffing = $state(false);
  let uploading = $state(false);
  let dragging = $state(false);
  let opening = $state(false);
  let showAll = $state(false);

  // Options
  let dim = $state(3);
  let useCad = $state(true);
  let meshSize = $state(0);
  let recombine = $state(false);
  let trustScript = $state(false);

  // Curved geometry from CAD: t8code needs OpenCASCADE, and for .msh files a matching .brep and parametric nodes.
  const occ = $derived(!!app.sources?.capabilities.occ);
  const cadFile = $derived(!!selected && /\.(brep|step|stp|iges|igs)$/i.test(selected));
  const mshCadProblem = $derived.by(() => {
    if (!sniff || sniff.format !== 'msh') return '';
    if (!occ) return 'Needs a t8code built with OpenCASCADE: configure t8gui with T8GUI_T8CODE_ENABLE_OCC=ON (see INSTALL.md).';
    if (!sniff.brep) return `Put ${selected?.split('/').pop()?.replace(/\.msh$/i, '')}.brep next to this file, or drop both files here.`;
    if (!sniff.readable) return 'Only for ASCII MSH 4.1 files with first-order elements: converting would lose the CAD data.';
    if (!sniff.msh?.parametric) return 'The nodes have no parametric coordinates: save the mesh from gmsh with Mesh.SaveParametric = 1.';
    return '';
  });
  const meshExtensions = ['.msh', '.geo', '.step', '.stp', '.brep', '.iges', '.igs', '.stl', '.vtu', '.vtp', '.pvtu', '.pvtp'];
  const visibleEntries = $derived(
    (listing?.entries ?? []).filter((e) => showAll || e.type === 'dir' || meshExtensions.some((x) => e.name.toLowerCase().endsWith(x))),
  );

  async function browse(path: string) {
    error = '';
    try {
      listing = await api.list(path);
    } catch (e) {
      error = e instanceof Error ? e.message : String(e);
    }
  }

  async function choose(path: string) {
    selected = path;
    sniff = null;
    sniffing = true;
    try {
      sniff = await api.sniff(path);
      dim = sniff.suggested_dim && sniff.suggested_dim > 0 ? sniff.suggested_dim : 3;
      useCad = false;
      trustScript = false;
    } catch (e) {
      error = e instanceof Error ? e.message : String(e);
    } finally {
      sniffing = false;
    }
  }

  async function upload(files: FileList | File[] | null) {
    if (!files || files.length === 0) return;
    const list = [...files];
    const main = list.find((f) => !f.name.toLowerCase().endsWith('.brep')) ?? list[0];
    const brep = list.find((f) => f !== main && f.name.toLowerCase().endsWith('.brep'));
    uploading = true;
    error = '';
    try {
      const result = await api.upload(main, brep);
      const uploads = roots.find((r) => r.kind === 'uploads');
      if (uploads) await browse(uploads.path);
      selected = result.path;
      sniff = result.sniff;
      dim = sniff.suggested_dim && sniff.suggested_dim > 0 ? sniff.suggested_dim : 3;
    } catch (e) {
      error = e instanceof Error ? e.message : String(e);
    } finally {
      uploading = false;
    }
  }

  const canOpen = $derived.by(() => {
    if (!sniff || !selected) return false;
    if (sniff.format === 'msh') return sniff.readable || (sniff.needs_conversion && sniff.gmsh);
    if (sniff.format === 'geometry') return sniff.gmsh && (!sniff.script || trustScript);
    if (sniff.format === 'vtk') return !!app.sources?.capabilities.vtk;
    return false;
  });

  async function open() {
    if (!sniff || !selected) return;
    opening = true;
    let result: unknown = null;
    if (sniff.format === 'msh') result = await app.run('cmesh.msh', { path: selected, dim, use_cad: useCad && !mshCadProblem });
    else if (sniff.format === 'geometry')
      result = await app.run('cmesh.geometry', {
        path: selected,
        dim,
        mesh_size: meshSize,
        recombine,
        trust_script: trustScript,
        ...(cadFile ? { use_cad: occ && useCad } : {}),
      });
    else if (sniff.format === 'vtk') result = await app.run('cmesh.vtk', { path: selected });
    opening = false;
    if (result) app.dialog = null;
  }

  function size(bytes?: number) {
    if (bytes === undefined) return '';
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 ** 2) return `${(bytes / 1024).toFixed(0)} KB`;
    return `${(bytes / 1024 ** 2).toFixed(1)} MB`;
  }

  $effect(() => {
    if (!listing && roots.length > 0) void browse(roots[0].path);
  });
</script>

<Modal title="Open mesh" width="860px" onclose={() => (app.dialog = null)}>
  <div
    class="layout"
    class:dragging
    role="region"
    aria-label="Files"
    ondragover={(e) => {
      e.preventDefault();
      dragging = true;
    }}
    ondragleave={() => (dragging = false)}
    ondrop={(e) => {
      e.preventDefault();
      dragging = false;
      void upload(e.dataTransfer?.files ?? null);
    }}
  >
    <nav class="roots">
      <h4>Locations</h4>
      {#each roots as root (root.path)}
        <button class="root" class:current={listing?.path.startsWith(root.path)} onclick={() => browse(root.path)} title={root.path}>
          {#if root.kind === 'uploads'}<Upload size={14} />{:else}<Folder size={14} />{/if}
          {root.label || root.path}
        </button>
      {/each}
      <label class="btn upload">
        <Upload size={14} /> {uploading ? 'Uploading…' : 'Upload…'}
        <input type="file" multiple hidden onchange={(e) => upload((e.target as HTMLInputElement).files)} />
      </label>
      <p class="muted hint">Or drop files here. Add the matching .brep to use CAD geometry.</p>
    </nav>

    <div class="files">
      <div class="path">
        <button class="icon-btn" disabled={!listing?.parent} onclick={() => listing?.parent && browse(listing.parent)} aria-label="Up"><ArrowUp size={15} /></button>
        <span class="mono" title={listing?.path}>{listing?.path ?? ''}</span>
        <label class="all"><input type="checkbox" bind:checked={showAll} /> all files</label>
      </div>
      <ul>
        {#each visibleEntries as entry (entry.path)}
          <li>
            <button
              class:selected={selected === entry.path}
              onclick={() => (entry.type === 'dir' ? browse(entry.path) : choose(entry.path))}
              ondblclick={() => entry.type === 'file' && canOpen && open()}
            >
              {#if entry.type === 'dir'}<Folder size={15} />{:else}<FileIcon size={15} />{/if}
              <span class="name">{entry.name}</span>
              <span class="size num muted">{size(entry.size)}</span>
            </button>
          </li>
        {/each}
        {#if listing && visibleEntries.length === 0}<li class="muted empty">No mesh files here.</li>{/if}
      </ul>
    </div>

    <aside class="details">
      {#if error}<p class="error">{error}</p>{/if}
      {#if sniffing}
        <p class="muted">Inspecting…</p>
      {:else if sniff && selected}
        <h4>{selected.split('/').pop()}</h4>
        {#if sniff.format === 'msh' && sniff.msh}
          <dl>
            <dt>Format</dt>
            <dd>Gmsh {sniff.msh.version} {sniff.msh.binary ? 'binary' : 'ASCII'}</dd>
            {#if sniff.msh.elements_per_dim}
              <dt>Elements</dt>
              <dd class="num">
                {#each sniff.msh.elements_per_dim as count, d (d)}{#if count > 0}<span class="pill">{d}D: {count.toLocaleString()}</span>{/if}{/each}
              </dd>
            {/if}
          </dl>
          {#if sniff.readable}
            <p class="ok">t8code reads this file directly.</p>
          {:else if sniff.needs_conversion}
            <p class="warn">{sniff.reason}. {sniff.gmsh ? 'It will be converted with gmsh first' : 'Install gmsh to convert it'}{sniff.first_order && sniff.gmsh ? ' (to first-order elements)' : ''}.</p>
          {:else}
            <p class="error">{sniff.reason}</p>
          {/if}
          <label class="field">
            <span>Dimension</span>
            <select bind:value={dim}>
              {#each [1, 2, 3] as d (d)}<option value={d} disabled={!!sniff.msh.elements_per_dim && sniff.msh.elements_per_dim[d] === 0}>{d}D elements</option>{/each}
            </select>
          </label>
          <label class="field">
            <span>CAD geometry</span>
            <span><input type="checkbox" checked={useCad && !mshCadProblem} disabled={!!mshCadProblem} onchange={(e) => (useCad = e.currentTarget.checked)} /> curved, from the .brep</span>
          </label>
          <p class="muted note">{mshCadProblem || 'Refined elements follow the CAD surfaces; elements are drawn with straight edges.'}</p>
        {:else if sniff.format === 'geometry'}
          <p>Geometry file: it will be meshed with gmsh{sniff.gmsh ? '' : ' (not available)'}.</p>
          <label class="field">
            <span>Dimension</span>
            <select bind:value={dim}>{#each [1, 2, 3] as d (d)}<option value={d}>{d}D</option>{/each}</select>
          </label>
          <label class="field"><span>Element size</span><input type="number" min="0" step="any" bind:value={meshSize} placeholder="automatic" /></label>
          <label class="field"><span>Quads/hexes</span><span><input type="checkbox" bind:checked={recombine} /> recombine</span></label>
          {#if cadFile}
            <label class="field">
              <span>CAD geometry</span>
              <span><input type="checkbox" checked={occ && useCad} disabled={!occ} onchange={(e) => (useCad = e.currentTarget.checked)} /> keep it (curved)</span>
            </label>
            <p class="muted note">
              {occ ? 'Refined elements follow the CAD surfaces; elements are drawn with straight edges.' : 'Needs a t8code built with OpenCASCADE: configure t8gui with T8GUI_T8CODE_ENABLE_OCC=ON (see INSTALL.md).'}
            </p>
          {/if}
          {#if sniff.script}
            <label class="trust"><input type="checkbox" bind:checked={trustScript} /> I trust this .geo script (gmsh executes it, including any system calls).</label>
          {/if}
        {:else if sniff.format === 'vtk'}
          <p>VTK file. {app.sources?.capabilities.vtk ? 'Read with t8code’s VTK reader.' : 'This t8code was built without VTK.'}</p>
        {:else}
          <p class="muted">Unsupported file type.</p>
        {/if}
      {:else}
        <p class="muted">Select a file to see what it contains.</p>
      {/if}
    </aside>
  </div>
  {#snippet footer()}
    <button class="btn" onclick={() => (app.dialog = null)}>Cancel</button>
    <button class="btn primary" disabled={!canOpen || opening} onclick={open}>{opening ? 'Opening…' : 'Open'}</button>
  {/snippet}
</Modal>

<style>
  .layout {
    display: grid;
    grid-template-columns: 170px 1fr 250px;
    gap: 12px;
    height: min(460px, 60vh);
    border-radius: 8px;
  }
  .layout.dragging {
    outline: 2px dashed var(--accent);
    outline-offset: 4px;
  }
  h4 {
    margin: 0 0 6px;
    font-size: 12px;
    font-weight: 650;
    overflow-wrap: anywhere;
  }
  .roots {
    display: flex;
    flex-direction: column;
    gap: 2px;
    overflow-y: auto;
  }
  .root {
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 5px 8px;
    border: none;
    border-radius: var(--radius);
    background: none;
    text-align: left;
    cursor: pointer;
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
  }
  .root:hover,
  .root.current {
    background: var(--panel-2);
  }
  .upload {
    margin-top: 10px;
  }
  .hint {
    margin: 6px 2px;
    font-size: 11px;
  }
  .files {
    display: flex;
    flex-direction: column;
    min-width: 0;
    border: 1px solid var(--border);
    border-radius: 8px;
    overflow: hidden;
  }
  .path {
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 4px 6px;
    border-bottom: 1px solid var(--border);
    background: var(--panel-2);
  }
  .path span {
    flex: 1;
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
    direction: rtl;
    text-align: left;
  }
  .all {
    display: flex;
    gap: 4px;
    align-items: center;
    color: var(--text-2);
    font-size: 12px;
    white-space: nowrap;
  }
  ul {
    flex: 1;
    margin: 0;
    padding: 4px;
    overflow-y: auto;
    list-style: none;
  }
  li button {
    display: flex;
    align-items: center;
    gap: 8px;
    width: 100%;
    padding: 4px 8px;
    border: none;
    border-radius: 4px;
    background: none;
    text-align: left;
    cursor: pointer;
  }
  li button:hover {
    background: var(--panel-2);
  }
  li button.selected {
    background: var(--accent-soft);
  }
  .name {
    flex: 1;
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
  }
  .empty {
    padding: 8px;
  }
  .details {
    overflow-y: auto;
  }
  dl {
    display: grid;
    grid-template-columns: 70px 1fr;
    gap: 4px 8px;
    margin: 0 0 8px;
  }
  dt {
    color: var(--text-2);
  }
  dd {
    margin: 0;
  }
  .pill {
    display: inline-block;
    margin: 0 4px 2px 0;
    padding: 0 6px;
    border-radius: 999px;
    background: var(--panel-3);
    font-size: 11px;
  }
  .details :global(label.field) {
    grid-template-columns: 90px 1fr;
  }
  .note {
    margin: 0 0 8px;
    font-size: 12px;
  }
  .ok {
    color: var(--ok);
  }
  .warn {
    color: var(--warning);
  }
  .error {
    color: var(--danger);
    overflow-wrap: anywhere;
  }
  .trust {
    display: flex;
    gap: 6px;
    margin-top: 8px;
    font-size: 12px;
    color: var(--text-2);
  }
</style>
