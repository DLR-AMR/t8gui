<script lang="ts">
  import { untrack } from 'svelte';
  import Modal from '../Modal.svelte';
  import { DATA_CAN_NOT_FOLLOW, hasElementData } from '../objectActions';
  import { app } from '../../state/app.svelte';
  import { elementId } from '../../api/payload';

  type Criterion = 'sphere' | 'plane' | 'level_below' | 'random' | 'refine_all' | 'coarsen_all' | 'selection' | 'gradient';

  const forestId = $derived((app.dialogContext.forest as number) ?? app.activeId ?? -1);
  const forest = $derived(app.object(forestId));
  const mesh = $derived(forestId >= 0 ? app.meshes[forestId] : undefined);
  const selectionHere = $derived(app.selection.objectId === forestId && app.selection.cells.length > 0);
  const maxLevel = $derived(forest?.info.max_level ?? 0);

  // Defaults from the mesh as it is when the dialog opens.
  const initialMesh = untrack(() => mesh);
  const center = initialMesh ? [0, 1, 2].map((c) => (initialMesh.bbox[c] + initialMesh.bbox[c + 3]) / 2) : [0.5, 0.5, 0.5];
  const extent = initialMesh ? Math.max(...[0, 1, 2].map((c) => initialMesh.bbox[c + 3] - initialMesh.bbox[c])) : 1;

  let criterion = $state<Criterion>(app.selection.objectId === app.dialogContext.forest && app.selection.cells.length > 0 ? 'selection' : 'sphere');
  let cx = $state(round(center[0]));
  let cy = $state(round(center[1]));
  let cz = $state(round(center[2]));
  let radius = $state(round(extent * 0.3));
  let region = $state<'surface' | 'inside'>('surface');
  let nx = $state(1);
  let ny = $state(0);
  let nz = $state(0);
  let targetLevel = $state((app.object((app.dialogContext.forest as number) ?? -1)?.info.max_level ?? 0) + 1);
  let probability = $state(0.3);
  let seed = $state(1);
  let selectionAction = $state<'refine' | 'coarsen'>('refine');
  let recursive = $state(true);
  let coarsenElsewhere = $state(false);
  let maxLevelInput = $state((app.object((app.dialogContext.forest as number) ?? -1)?.info.max_level ?? 0) + 3);
  let balance = $state(true);
  let partition = $state(false);
  let resolve = $state(true);
  let working = $state(false);
  let gradientField = $state(untrack(() => forest?.info.element_data?.[0]?.name ?? ''));
  // A component index or 'magnitude' (the length of all components).
  let gradientOf = $state('0');
  let thresholdRefine = $state(0);
  let thresholdCoarsen = $state(0);
  suggestThresholds();

  function round(v: number) {
    return Math.round(v * 1e6) / 1e6;
  }

  const fields = $derived(forest?.info.element_data ?? []);
  const gradientInfo = $derived(fields.find((f) => f.name === gradientField));

  /** Thresholds around the average gradient: the spread of the values over the size of the mesh. */
  function suggestThresholds() {
    const info = untrack(() => forest?.info.element_data?.find((f) => f.name === gradientField));
    if (!info) return;
    const component = info.range[Number(gradientOf)];
    const spread =
      gradientOf === 'magnitude'
        ? Math.hypot(...info.range.map((r) => (r ? Math.max(Math.abs(r[0]), Math.abs(r[1])) : 0)))
        : component
          ? component[1] - component[0]
          : 0;
    thresholdRefine = Number((spread / (extent || 1)).toPrecision(2));
    thresholdCoarsen = Number((thresholdRefine / 4).toPrecision(2));
  }

  const geometric = $derived(criterion === 'sphere' || criterion === 'plane');
  const recursiveAllowed = $derived(geometric || criterion === 'level_below');
  const subelementScheme = $derived(forest?.info.scheme === 'subelement');
  const resolvable = $derived(subelementScheme && !!forest?.info.resolves_hanging_nodes);
  // Element data follows only between parents and children (t8_forest_iterate_replace), one level at a time.
  const data = $derived(hasElementData(forest));
  const balanceAllowed = $derived(!data || !!forest?.info.balanced);
  const switchedOff = $derived(
    data
      ? [
          recursiveAllowed && !(geometric && coarsenElsewhere) ? 'refining repeatedly' : '',
          balanceAllowed ? '' : 'balancing (the forest is not known to be balanced)',
          resolvable ? 'resolving hanging nodes' : '',
        ].filter(Boolean)
      : [],
  );

  async function apply() {
    let c: Record<string, unknown>;
    switch (criterion) {
      case 'sphere':
        c = { type: 'sphere', center: [cx, cy, cz], radius, region, coarsen_elsewhere: coarsenElsewhere };
        break;
      case 'plane':
        c = { type: 'plane', point: [cx, cy, cz], normal: [nx, ny, nz], coarsen_elsewhere: coarsenElsewhere };
        break;
      case 'level_below':
        c = { type: 'level_below', level: targetLevel };
        break;
      case 'random':
        c = { type: 'random', probability, seed };
        break;
      case 'refine_all':
        c = { type: 'all', action: 'refine' };
        break;
      case 'coarsen_all':
        c = { type: 'all', action: 'coarsen' };
        break;
      case 'gradient':
        c = {
          type: 'gradient',
          field: gradientField,
          value: gradientOf === 'magnitude' ? 'magnitude' : 'component',
          component: gradientOf === 'magnitude' ? 0 : Number(gradientOf),
          threshold_coarsen: thresholdCoarsen,
          threshold_refine: thresholdRefine,
        };
        break;
      default:
        c = { type: 'selection', action: selectionAction, elements: mesh ? app.selection.cells.map((cell) => elementId(mesh, cell)) : app.selection.cells };
    }
    const args: Record<string, unknown> = { forest: forestId, criterion: c, balance: balance && balanceAllowed, partition };
    if (subelementScheme) args.resolve_hanging_nodes = resolvable && resolve && !data;
    const isRecursive = recursiveAllowed && recursive && !(geometric && coarsenElsewhere) && !data;
    args.recursive = isRecursive;
    if (isRecursive || criterion === 'level_below') args.max_level = criterion === 'level_below' ? targetLevel : maxLevelInput;
    working = true;
    const result = await app.run('forest.adapt', args);
    working = false;
    if (result) {
      if (criterion === 'selection') app.clearSelection();
      app.dialog = null;
    }
  }
</script>

<Modal title="Adapt {forest?.name ?? 'forest'}" width="520px" onclose={() => (app.dialog = null)}>
  <label class="field">
    <span>Criterion</span>
    <select bind:value={criterion}>
      <option value="sphere">Sphere</option>
      <option value="plane">Plane</option>
      <option value="level_below">Refine to a level</option>
      <option value="random">Random</option>
      <option value="refine_all">Refine everything once</option>
      <option value="coarsen_all">Coarsen everything once</option>
      <option value="selection" disabled={!selectionHere}>Selected elements{selectionHere ? ` (${app.selection.cells.length})` : ''}</option>
      <option value="gradient" disabled={!data}>Gradient of element data{data ? '' : ' (the forest has none)'}</option>
    </select>
  </label>

  {#if geometric}
    <label class="field">
      <span>{criterion === 'sphere' ? 'Center' : 'Point'}</span>
      <span class="vec"><input type="number" step="any" bind:value={cx} /><input type="number" step="any" bind:value={cy} /><input type="number" step="any" bind:value={cz} /></span>
    </label>
    {#if criterion === 'sphere'}
      <label class="field"><span>Radius</span><input type="number" step="any" min="0" bind:value={radius} /></label>
      <label class="field">
        <span>Refine</span>
        <select bind:value={region}><option value="surface">elements cut by the sphere</option><option value="inside">elements inside the sphere</option></select>
      </label>
    {:else}
      <label class="field">
        <span>Normal</span>
        <span class="vec"><input type="number" step="any" bind:value={nx} /><input type="number" step="any" bind:value={ny} /><input type="number" step="any" bind:value={nz} /></span>
      </label>
    {/if}
    <label class="field"><span>Elsewhere</span><span><input type="checkbox" bind:checked={coarsenElsewhere} /> coarsen families that don't match</span></label>
  {:else if criterion === 'level_below'}
    <label class="field"><span>Target level</span><input type="number" min="0" bind:value={targetLevel} /></label>
  {:else if criterion === 'random'}
    <label class="field"><span>Probability</span><input type="number" min="0" max="1" step="0.05" bind:value={probability} /></label>
    <label class="field"><span>Seed</span><input type="number" step="1" bind:value={seed} /></label>
    <p class="muted small">The choice depends only on the seed and the element id, so it is the same on any number of processes.</p>
  {:else if criterion === 'gradient'}
    <label class="field">
      <span>Field</span>
      <select
        bind:value={gradientField}
        onchange={() => {
          gradientOf = '0';
          suggestThresholds();
        }}
      >
        {#each fields as f (f.name)}<option value={f.name}>{f.name}</option>{/each}
      </select>
    </label>
    {#if (gradientInfo?.components ?? 1) > 1}
      <label class="field">
        <span>Of</span>
        <select bind:value={gradientOf} onchange={suggestThresholds}>
          {#each { length: gradientInfo?.components ?? 1 } as _, i (i)}<option value={String(i)}>component {i}</option>{/each}
          <option value="magnitude">magnitude (length of the vector)</option>
        </select>
      </label>
    {/if}
    <label class="field"><span>Refine above</span><input type="number" min="0" step="any" bind:value={thresholdRefine} /></label>
    <label class="field"><span>Coarsen below</span><input type="number" min="0" step="any" bind:value={thresholdCoarsen} /></label>
    <p class="muted small">
      The gradient of an element is the largest difference of the values to a face neighbor divided by the distance of their centroids. Elements above the refine threshold are refined;
      a family is coarsened if the gradients of all its elements are below the coarsen threshold.
    </p>
  {:else if criterion === 'selection'}
    <label class="field">
      <span>Action</span>
      <select bind:value={selectionAction}>
        <option value="refine">Refine once</option>
        <option value="coarsen">Coarsen (complete families only)</option>
      </select>
    </label>
  {/if}

  {#if recursiveAllowed && !(geometric && coarsenElsewhere)}
    {#if criterion !== 'level_below'}
      <label class="field"><span>Recursive</span><span><input type="checkbox" bind:checked={recursive} disabled={data} /> refine repeatedly</span></label>
      {#if recursive && !data}
        <label class="field"><span>Max level</span><input type="number" min={maxLevel} max={maxLevel + 10} bind:value={maxLevelInput} /></label>
      {/if}
    {/if}
  {/if}
  <label class="field"><span>Afterwards</span><span class="row"><label><input type="checkbox" bind:checked={balance} disabled={!balanceAllowed} /> 2:1 balance</label><label><input type="checkbox" bind:checked={partition} disabled={(app.session?.np ?? 1) < 2} /> repartition</label></span></label>
  {#if resolvable}
    <label class="field">
      <span>Hanging nodes</span>
      <span><input type="checkbox" bind:checked={resolve} disabled={data} /> resolve with subelements (conforming result)</span>
    </label>
  {:else if subelementScheme}
    <p class="muted small">t8code's subelement scheme resolves hanging nodes only in meshes of quadrilaterals and triangles.</p>
  {/if}
  {#if data && forest?.info.subelements}
    <p class="muted small">{DATA_CAN_NOT_FOLLOW.subelements}; remove the element data to adapt this forest.</p>
  {:else if data}
    <p class="muted small">
      The element data follows: refined elements keep the value of their parent, coarsened families get their mean.
      {#if switchedOff.length > 0}t8code carries it only between parents and children, so {switchedOff.join(', ').replace(/, ([^,]*)$/, ' and $1')} {switchedOff.length === 1 ? 'is' : 'are'} off.{/if}
    </p>
  {/if}
  {#if forest?.info.subelements && !data}
    <p class="muted small">The subelements are removed before adapting{resolvable && resolve ? ' and built again afterwards' : ''}. Selected subelements stand for the element they belong to.</p>
  {/if}

  {#snippet footer()}
    <button class="btn" onclick={() => (app.dialog = null)}>Cancel</button>
    <button class="btn primary" disabled={working || !forest || (data && !!forest?.info.subelements)} onclick={apply}>{working ? 'Adapting…' : 'Adapt'}</button>
  {/snippet}
</Modal>

<style>
  .vec {
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 6px;
  }
  .row {
    display: flex;
    gap: 14px;
  }
  .row label {
    display: flex;
    gap: 6px;
    align-items: center;
  }
  .small {
    font-size: var(--fs-sm);
  }
</style>
