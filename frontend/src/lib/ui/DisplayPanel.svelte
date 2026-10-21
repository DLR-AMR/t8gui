<script lang="ts">
  import { app } from '../state/app.svelte';
  import type { PipelineObject } from '../api/types';
  import { fieldOptions, fieldValues, valueRange } from '../viewer/coloring';
  import { COLORMAPS } from '../viewer/colormaps';
  import { GHOST_OPACITY, SEE_THROUGH_OPACITY, representationOptions, vectorField, vectorFields, type DisplaySettings, type Representation } from '../viewer/display';
  import FieldOptions from './FieldOptions.svelte';
  import Section from './Section.svelte';

  let { object }: { object: PipelineObject } = $props();

  const display = $derived(app.displays[object.id]);
  const mesh = $derived(app.meshes[object.id]);
  const fields = $derived(mesh ? fieldOptions(mesh) : []);
  const field = $derived(fields.find((f) => f.id === display?.coloring.field));
  const numericFields = $derived(fields.filter((f) => f.kind !== 'solid' && f.kind !== 'distinct'));
  const vectors = $derived(mesh ? vectorFields(mesh) : []);
  const vector = $derived(mesh && display ? vectorField(mesh, display) : undefined);
  const processes = $derived(app.session?.np ?? 1);
  const dataRange = $derived(mesh && field && field.kind !== 'solid' && field.kind !== 'distinct' ? valueRange(fieldValues(mesh, field.id)) : null);

  function update(change: (d: DisplaySettings) => void) {
    app.updateDisplay(object.id, change);
  }
  function numberValue(event: Event) {
    return Number((event.target as HTMLInputElement).value);
  }
  function thresholdRange(fieldId: string): [number, number] {
    return mesh ? valueRange(fieldValues(mesh, fieldId)) : [0, 0];
  }
  function enableThreshold(enabled: boolean) {
    update((d) => {
      d.threshold.enabled = enabled;
      if (enabled && d.threshold.min === d.threshold.max) {
        const [lo, hi] = thresholdRange(d.threshold.field);
        d.threshold.min = lo;
        d.threshold.max = hi;
      }
    });
  }
  function format(value: number) {
    return Number.isInteger(value) ? String(value) : value.toPrecision(4);
  }
</script>

{#if !display}
  <p class="muted">No display settings.</p>
{:else}
  {#if !mesh}<p class="muted note">Show the object (eye icon) to load its geometry.</p>{/if}
  <Section id="representation" title="Representation">
  <label class="field">
    <span>Style</span>
    <select value={display.representation} onchange={(e) => update((d) => (d.representation = (e.target as HTMLSelectElement).value as Representation))}>
      {#each representationOptions(mesh) as r (r.id)}<option value={r.id} disabled={r.disabled}>{r.label}</option>{/each}
    </select>
  </label>
  {#if display.representation === 'vectors' && mesh}
    {#if vector}
      <label class="field">
        <span>Field</span>
        <select value={vector.name} onchange={(e) => update((d) => (d.vectors = { scale: d.vectors?.scale ?? 1, field: e.currentTarget.value }))}>
          {#each vectors as f (f.name)}<option value={f.name}>{f.label}</option>{/each}
        </select>
      </label>
      <label class="field">
        <span>Length</span>
        <span class="row">
          <input
            type="number"
            min="0"
            step="any"
            aria-label="Length of an arrow per unit of magnitude"
            value={display.vectors?.scale ?? 1}
            onchange={(e) => {
              const scale = numberValue(e);
              if (scale > 0) update((d) => (d.vectors = { field: d.vectors?.field ?? '', scale }));
            }}
          />
          <span class="muted">× magnitude</span>
        </span>
      </label>
    {:else}
      <p class="muted note">No element data with {mesh.dim} component{mesh.dim === 1 ? '' : 's'} to draw as arrows.</p>
    {/if}
  {/if}
  <label class="field">
    <span>Opacity</span>
    <span class="slider"><input type="range" min="0.05" max="1" step="0.05" value={display.opacity} oninput={(e) => update((d) => (d.opacity = numberValue(e)))} /><span class="num">{display.opacity.toFixed(2)}</span></span>
  </label>
  <label class="field">
    <span>Edge width</span>
    <span class="slider"><input type="range" min="0.5" max="4" step="0.1" value={display.edgeWidth} oninput={(e) => update((d) => (d.edgeWidth = numberValue(e)))} /><span class="num">{display.edgeWidth.toFixed(1)}</span></span>
  </label>
  <label class="field">
    <span>Shrink</span>
    <span class="slider"><input type="range" min="0.3" max="1" step="0.02" value={display.shrink} onchange={(e) => update((d) => (d.shrink = numberValue(e)))} /><span class="num">{display.shrink.toFixed(2)}</span></span>
  </label>
  <label class="field">
    <span>Curved</span>
    {#if object.info.curved_geometry}
      <span><input type="checkbox" checked={!!display.curved} onchange={(e) => app.setCurved(object.id, e.currentTarget.checked)} /> quadratic elements</span>
    {:else}
      <span class="muted"><input type="checkbox" disabled /> the geometry is linear</span>
    {/if}
  </label>
  {#if display.representation === 'points'}
    <label class="field">
      <span>Point size</span>
      <span class="slider"><input type="range" min="1" max="16" step="1" value={display.pointSize} oninput={(e) => update((d) => (d.pointSize = numberValue(e)))} /><span class="num">{display.pointSize}</span></span>
    </label>
  {/if}
  </Section>

  {#if object.kind === 'forest'}
    <Section id="process" title="Process">
      <label class="field">
        <span>Show</span>
        <select
          value={String(display.process ?? '')}
          disabled={processes < 2}
          onchange={(e) => app.setProcess(object.id, e.currentTarget.value === '' ? null : Number(e.currentTarget.value))}
        >
          <option value="">All processes</option>
          {#each Array.from({ length: processes }, (_, k) => k) as k (k)}
            <option value={String(k)}>Process {k} · {(object.info.elements_per_rank?.[k] ?? 0).toLocaleString()} elements</option>
          {/each}
        </select>
      </label>
      <label class="field">
        <span>Ghosts</span>
        <span>
          <input
            type="checkbox"
            checked={display.ghosts ?? true}
            disabled={(display.process ?? null) === null || !object.info.ghosts}
            onchange={(e) => update((d) => (d.ghosts = e.currentTarget.checked))}
          /> show, see-through
        </span>
      </label>
      {#if (display.process ?? null) !== null && object.info.ghosts && (display.ghosts ?? true)}
        {@const opacity = display.ghostOpacity ?? GHOST_OPACITY}
        <label class="field">
          <span>Opacity</span>
          <span class="slider"><input type="range" min="0.05" max="1" step="0.05" value={opacity} oninput={(e) => update((d) => (d.ghostOpacity = numberValue(e)))} /><span class="num">{opacity.toFixed(2)}</span></span>
        </label>
      {/if}
      <p class="muted note">
        {#if processes < 2}
          Needs at least 2 processes.
        {:else if !object.info.ghosts}
          This forest has no ghost layer, so a process shows only its own elements.
        {:else}
          A process shows its elements and its ghost elements, with the data t8code exchanged to them.
        {/if}
      </p>
    </Section>
  {/if}

  <Section id="coloring" title="Coloring">
  <label class="field">
    <span>Color by</span>
    <select value={display.coloring.field} onchange={(e) => update((d) => { d.coloring.field = (e.target as HTMLSelectElement).value; d.coloring.range = null; })}>
      <FieldOptions {fields} />
    </select>
  </label>
  {#if field?.kind === 'continuous' || field?.kind === 'ordinal'}
    <label class="field">
      <span>Color map</span>
      <select value={display.coloring.colormap} onchange={(e) => update((d) => (d.coloring.colormap = (e.target as HTMLSelectElement).value))}>
        {#each COLORMAPS as m (m.id)}<option value={m.id}>{m.label}</option>{/each}
      </select>
    </label>
    <div class="field">
      <span>Range</span>
      <span class="segmented" role="radiogroup" aria-label="Range">
        <button role="radio" aria-checked={!display.coloring.range} class:on={!display.coloring.range} onclick={() => update((d) => (d.coloring.range = null))}>Auto</button>
        <button role="radio" aria-checked={!!display.coloring.range} class:on={!!display.coloring.range} onclick={() => update((d) => (d.coloring.range = d.coloring.range ?? (dataRange ? [...dataRange] : null)))}>Custom</button>
      </span>
    </div>
    <div class="field">
      <span></span>
      {#if display.coloring.range}
        <span class="row">
          <input type="number" aria-label="Lowest value" value={display.coloring.range[0]} onchange={(e) => update((d) => (d.coloring.range = [numberValue(e), d.coloring.range![1]]))} />
          <span class="muted">to</span>
          <input type="number" aria-label="Highest value" value={display.coloring.range[1]} onchange={(e) => update((d) => (d.coloring.range = [d.coloring.range![0], numberValue(e)]))} />
        </span>
      {:else}
        <span class="muted num">{#if dataRange}{format(dataRange[0])} – {format(dataRange[1])}, the data{/if}</span>
      {/if}
    </div>
    {#if display.coloring.range && dataRange}
      <div class="field">
        <span></span>
        <span><button class="link" onclick={() => update((d) => (d.coloring.range = [...dataRange]))}>Reset to the data range</button></span>
      </div>
    {/if}
    {#if field.kind === 'continuous'}
      <label class="field">
        <span>Log scale</span>
        <span><input type="checkbox" checked={!!display.coloring.logScale} onchange={(e) => update((d) => (d.coloring.logScale = (e.target as HTMLInputElement).checked))} /></span>
      </label>
    {/if}
  {/if}
  {#if field?.kind === 'solid'}
    <label class="field">
      <span>Color</span>
      <span><input type="color" value={display.coloring.solidColor ?? '#9ab3cf'} onchange={(e) => update((d) => (d.coloring.solidColor = (e.target as HTMLInputElement).value))} /></span>
    </label>
  {/if}

  <label class="field">
    <span>SFC curve</span>
    <span><input type="checkbox" checked={display.sfcCurve} onchange={(e) => update((d) => (d.sfcCurve = (e.target as HTMLInputElement).checked))} /> in element order</span>
  </label>
  </Section>

  <Section id="clip" title="Clip" hint="(whole elements)" enabled={display.clip.enabled} onenable={(on) => update((d) => (d.clip.enabled = on))}>
    <label class="field">
      <span>Normal</span>
      <span class="row">
        {#each ['x', 'y', 'z'] as axis, i (axis)}
          <button class="btn" class:primary={display.clip.axis === i} onclick={() => update((d) => (d.clip.axis = i as 0 | 1 | 2))}>{axis}</button>
        {/each}
        <button class="btn" onclick={() => update((d) => (d.clip.invert = !d.clip.invert))} title="Keep the other side">Flip</button>
      </span>
    </label>
    <label class="field">
      <span>Position</span>
      <span class="slider"><input type="range" min="0" max="1" step="0.01" value={display.clip.position} onchange={(e) => update((d) => (d.clip.position = numberValue(e)))} /><span class="num">{display.clip.position.toFixed(2)}</span></span>
    </label>
    <label class="field">
      <span>Cut part</span>
      <span><input type="checkbox" checked={!!display.clip.seeThrough} onchange={(e) => update((d) => (d.clip.seeThrough = e.currentTarget.checked))} /> see-through</span>
    </label>
    {#if display.clip.seeThrough}
      {@const opacity = display.clip.seeThroughOpacity ?? SEE_THROUGH_OPACITY}
      <label class="field">
        <span>Opacity</span>
        <span class="slider"><input type="range" min="0.05" max="1" step="0.05" value={opacity} oninput={(e) => update((d) => (d.clip.seeThroughOpacity = numberValue(e)))} /><span class="num">{opacity.toFixed(2)}</span></span>
      </label>
    {/if}
  </Section>

  <Section id="threshold" title="Threshold" enabled={display.threshold.enabled} onenable={enableThreshold}>
    <label class="field">
      <span>Field</span>
      <select value={display.threshold.field} onchange={(e) => update((d) => { d.threshold.field = (e.target as HTMLSelectElement).value; [d.threshold.min, d.threshold.max] = thresholdRange(d.threshold.field); })}>
        <FieldOptions fields={numericFields} />
      </select>
    </label>
    <label class="field">
      <span>Keep</span>
      <span class="row">
        <input type="number" value={display.threshold.min} onchange={(e) => update((d) => (d.threshold.min = numberValue(e)))} />
        <span class="muted">to</span>
        <input type="number" value={display.threshold.max} onchange={(e) => update((d) => (d.threshold.max = numberValue(e)))} />
      </span>
    </label>
    <label class="field">
      <span>Cut part</span>
      <span><input type="checkbox" checked={!!display.threshold.seeThrough} onchange={(e) => update((d) => (d.threshold.seeThrough = e.currentTarget.checked))} /> see-through</span>
    </label>
    {#if display.threshold.seeThrough}
      {@const opacity = display.threshold.seeThroughOpacity ?? SEE_THROUGH_OPACITY}
      <label class="field">
        <span>Opacity</span>
        <span class="slider"><input type="range" min="0.05" max="1" step="0.05" value={opacity} oninput={(e) => update((d) => (d.threshold.seeThroughOpacity = numberValue(e)))} /><span class="num">{opacity.toFixed(2)}</span></span>
      </label>
    {/if}
  </Section>
{/if}

<style>
  div.field {
    display: grid;
    grid-template-columns: var(--label-col) 1fr;
    align-items: center;
    gap: 8px;
    min-height: var(--row-h);
    color: var(--text-2);
  }
  .segmented {
    display: inline-flex;
    width: fit-content;
    padding: 2px;
    border-radius: var(--radius);
    background: var(--panel-2);
  }
  .segmented button {
    height: calc(var(--control-h) - 4px);
    padding: 0 12px;
    border: none;
    border-radius: var(--radius-sm);
    background: none;
    color: var(--text-2);
    cursor: pointer;
  }
  .segmented button.on {
    background: var(--panel);
    color: var(--text);
    box-shadow: var(--shadow-sm);
  }
  .link {
    padding: 0;
    border: none;
    background: none;
    color: var(--accent-fg);
    cursor: pointer;
  }
  .slider {
    display: grid;
    grid-template-columns: minmax(0, 1fr) 34px;
    align-items: center;
    gap: 8px;
  }
  .slider input {
    width: 100%;
    min-width: 0;
    margin: 0;
  }
  .slider .num {
    text-align: right;
    color: var(--text-2);
    font-size: var(--fs-sm);
  }
  .row {
    display: flex;
    align-items: center;
    gap: 6px;
  }
  .row input[type='number'] {
    flex: 1;
    width: 0;
  }
  .row .btn {
    min-width: 30px;
    padding: 0 8px;
  }
  .note {
    margin: 0 0 8px;
  }
  input[type='color'] {
    width: 40px;
    height: 26px;
    padding: 0;
    border: 1px solid var(--border-control);
    border-radius: var(--radius);
    background: none;
  }
</style>
