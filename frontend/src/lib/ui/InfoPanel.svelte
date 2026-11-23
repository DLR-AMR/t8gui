<script lang="ts">
  import { Pencil, Plus, Trash2 } from '@lucide/svelte';
  import type { ElementDataInfo, PipelineObject } from '../api/types';
  import { ECLASS_NAMES } from '../api/types';
  import { app } from '../state/app.svelte';
  import { formatValue } from '../viewer/coloring';
  import { tooltip } from './tooltip';

  let { object }: { object: PipelineObject } = $props();
  const info = $derived(object.info);
  const mesh = $derived(app.meshes[object.id]);

  interface Bar {
    label: string;
    value: number;
  }

  const levels = $derived<Bar[]>((info.levels ?? []).map((v, i) => ({ label: `L${i}`, value: v })).filter((b) => b.value > 0));
  const shapes = $derived<Bar[]>(
    (object.kind === 'forest' ? (info.shapes ?? []) : info.tree_classes)
      .map((v, i) => ({ label: ECLASS_NAMES[i], value: v }))
      .filter((b) => b.value > 0),
  );
  const ranks = $derived<Bar[]>(
    (object.kind === 'forest' ? (info.elements_per_rank ?? []) : info.trees_per_rank).map((v, i) => ({ label: `${i}`, value: v })),
  );
  const imbalance = $derived.by(() => {
    if (ranks.length < 2) return null;
    const total = ranks.reduce((s, b) => s + b.value, 0);
    const max = Math.max(...ranks.map((b) => b.value));
    return total > 0 ? max / (total / ranks.length) : null;
  });

  function fmt(n: number) {
    return n.toLocaleString();
  }
  function fmtCoord(n: number) {
    return Math.abs(n) < 1e-12 ? '0' : n.toPrecision(4);
  }

  /** The range of a field of element data, or its number of components. */
  function dataSummary(field: ElementDataInfo) {
    if (field.components > 1) return `${field.components} components`;
    const range = field.range[0];
    return range ? `${formatValue(range[0])} – ${formatValue(range[1])}` : 'no finite values';
  }

  async function removeData(field: ElementDataInfo) {
    const ok = await app.confirm({ title: `Remove ${field.name} from ${object.name}?`, message: '', action: 'Remove', danger: true });
    if (ok) await app.removeElementData(object.id, field.name);
  }
</script>

<dl class="facts">
  <dt>Kind</dt>
  <dd>{object.kind === 'cmesh' ? 'Coarse mesh' : 'Forest'}{#if object.kind === 'forest'}{' '}· {info.scheme} scheme{/if}</dd>
  <dt>Dimension</dt>
  <dd>{info.dim}D</dd>
  <dt>Trees</dt>
  <dd class="num">{fmt(info.num_trees)}{#if object.kind === 'cmesh'}{' '}· {info.partitioned ? 'partitioned' : 'replicated'}{/if}</dd>
  {#if object.kind === 'forest'}
    <dt>Elements</dt>
    <dd class="num">{fmt(info.num_elements)}</dd>
    <dt>Levels</dt>
    <dd class="num">{info.min_level === info.max_level ? info.max_level : `${info.min_level} – ${info.max_level}`}</dd>
    <dt>Properties</dt>
    <dd>
      {info.balanced ? '2:1 balanced' : 'not known to be balanced'}{info.ghosts ? ' · face ghosts' : ''}
      {#if info.subelements}{' '}· subelements{/if}
      {#if info.conforming === true}{' '}· conforming{:else if info.conforming === false}{' '}· hanging nodes{/if}
    </dd>
  {/if}
  {#if mesh}
    <dt>Points</dt>
    <dd class="num">{fmt(mesh.numPoints)}</dd>
    <dt>Bounds</dt>
    <dd class="num mono bounds">
      x [{fmtCoord(mesh.bbox[0])}, {fmtCoord(mesh.bbox[3])}]<br />
      y [{fmtCoord(mesh.bbox[1])}, {fmtCoord(mesh.bbox[4])}]<br />
      z [{fmtCoord(mesh.bbox[2])}, {fmtCoord(mesh.bbox[5])}]
    </dd>
  {/if}
</dl>

{#snippet bars(title: string, data: Bar[], note?: string | null)}
  <h4>{title}{#if note}<span class="muted note">{note}</span>{/if}</h4>
  {@const max = Math.max(1, ...data.map((b) => b.value))}
  <div class="bars">
    {#each data as bar (bar.label)}
      <div class="bar-row" title="{bar.label}: {fmt(bar.value)}">
        <span class="bar-label">{bar.label}</span>
        <span class="bar-track"><span class="bar" style:width="{(100 * bar.value) / max}%"></span></span>
        <span class="bar-value num">{fmt(bar.value)}</span>
      </div>
    {/each}
  </div>
{/snippet}

{#if object.kind === 'forest'}
  <h4>
    Element data
    <button class="icon-btn" use:tooltip={{ label: 'Add element data' }} onclick={() => app.openDialog('elementData', { forest: object.id })}><Plus size={15} /></button>
  </h4>
  {#each info.element_data ?? [] as field (field.name)}
    <div class="data-row">
      <span class="data-name">{field.name}</span>
      <span class="muted num">{dataSummary(field)}</span>
      <button class="icon-btn" use:tooltip={{ label: `Edit ${field.name}` }} onclick={() => app.openDialog('elementData', { forest: object.id, name: field.name })}>
        <Pencil size={15} />
      </button>
      <button class="icon-btn" use:tooltip={{ label: `Remove ${field.name}` }} onclick={() => removeData(field)}><Trash2 size={15} /></button>
    </div>
  {:else}
    <p class="muted empty">None yet. Values on the elements, which follow them when the forest is adapted or partitioned.</p>
  {/each}
{/if}
{#if object.kind === 'cmesh' && info.tree_reindex_map}
  <h4>Tree reordering</h4>
  <div class="reindex num mono" role="region" aria-label="Old and new tree IDs" tabindex="0">
    <span class="muted">Old</span><span class="muted">New</span>
    {#each info.tree_reindex_map as newId, oldId (oldId)}
      <span>{oldId}</span><span>{newId}</span>
    {/each}
  </div>
{/if}
{#if object.kind === 'forest' && levels.length > 0}{@render bars('Elements per level', levels)}{/if}
{#if shapes.length > 0}{@render bars(object.kind === 'forest' ? 'Elements per shape' : 'Trees per class', shapes)}{/if}
{#if ranks.length > 1}
  {@render bars(object.kind === 'forest' ? 'Elements per rank' : 'Trees per rank', ranks, imbalance ? `max/mean ${imbalance.toFixed(2)}` : null)}
{/if}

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
  }
  .bounds {
    line-height: 1.5;
  }
  h4 {
    display: flex;
    justify-content: space-between;
  }
  .note {
    font-weight: 400;
  }
  h4 {
    align-items: center;
  }
  .data-row {
    display: grid;
    grid-template-columns: minmax(0, 1fr) auto auto auto;
    align-items: center;
    gap: 6px;
    font-size: var(--fs-sm);
  }
  .data-name {
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .empty {
    margin: 0 0 4px;
    font-size: var(--fs-sm);
  }
  .reindex {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 2px 10px;
    max-height: 160px;
    overflow-y: auto;
    font-size: var(--fs-sm);
  }
  .bars {
    display: grid;
    gap: 3px;
  }
  .bar-row {
    display: grid;
    grid-template-columns: 58px 1fr 62px;
    align-items: center;
    gap: 8px;
    font-size: var(--fs-sm);
  }
  .bar-label {
    color: var(--text-2);
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .bar-track {
    height: 10px;
    border-radius: var(--radius-sm);
    background: var(--panel-2);
  }
  .bar {
    display: block;
    height: 100%;
    border-radius: var(--radius-sm);
    background: var(--accent);
  }
  .bar-value {
    text-align: right;
    color: var(--text-2);
  }
</style>
