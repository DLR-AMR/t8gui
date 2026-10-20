<script lang="ts">
  import { app } from '../state/app.svelte';
  import type { PipelineObject } from '../api/types';
  import { fieldOptions, fieldValues, valueRange } from '../viewer/coloring';
  import { COLORMAPS } from '../viewer/colormaps';
  import type { DisplaySettings, Representation } from '../viewer/display';

  let { object }: { object: PipelineObject } = $props();

  const display = $derived(app.displays[object.id]);
  const mesh = $derived(app.meshes[object.id]);
  const fields = $derived(mesh ? fieldOptions(mesh) : []);
  const field = $derived(fields.find((f) => f.id === display?.coloring.field));
  const numericFields = $derived(fields.filter((f) => f.kind !== 'solid' && f.kind !== 'distinct'));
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
  <h4>Representation</h4>
  <label class="field">
    <span>Style</span>
    <select value={display.representation} onchange={(e) => update((d) => (d.representation = (e.target as HTMLSelectElement).value as Representation))}>
      <option value="surface-edges">Surface with edges</option>
      <option value="surface">Surface</option>
      <option value="wireframe">Wireframe</option>
      <option value="points">Points</option>
    </select>
  </label>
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
  {#if display.representation === 'points'}
    <label class="field">
      <span>Point size</span>
      <span class="slider"><input type="range" min="1" max="16" step="1" value={display.pointSize} oninput={(e) => update((d) => (d.pointSize = numberValue(e)))} /><span class="num">{display.pointSize}</span></span>
    </label>
  {/if}

  <h4>Coloring</h4>
  <label class="field">
    <span>Color by</span>
    <select value={display.coloring.field} onchange={(e) => update((d) => { d.coloring.field = (e.target as HTMLSelectElement).value; d.coloring.range = null; })}>
      {#each fields as f (f.id)}<option value={f.id}>{f.label}</option>{/each}
    </select>
  </label>
  {#if field?.kind === 'continuous' || field?.kind === 'ordinal'}
    <label class="field">
      <span>Color map</span>
      <select value={display.coloring.colormap} onchange={(e) => update((d) => (d.coloring.colormap = (e.target as HTMLSelectElement).value))}>
        {#each COLORMAPS as m (m.id)}<option value={m.id}>{m.label}</option>{/each}
      </select>
    </label>
    <label class="field">
      <span>Range</span>
      <span class="row">
        <input type="checkbox" checked={!!display.coloring.range} onchange={(e) => update((d) => (d.coloring.range = (e.target as HTMLInputElement).checked && dataRange ? [...dataRange] : null))} />
        {#if display.coloring.range}
          <input type="number" value={display.coloring.range[0]} onchange={(e) => update((d) => (d.coloring.range = [numberValue(e), d.coloring.range![1]]))} />
          <input type="number" value={display.coloring.range[1]} onchange={(e) => update((d) => (d.coloring.range = [d.coloring.range![0], numberValue(e)]))} />
        {:else}
          <span class="muted">auto{#if dataRange}{' '}({format(dataRange[0])} – {format(dataRange[1])}){/if}</span>
        {/if}
      </span>
    </label>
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

  <h4>Clip <span class="muted">(whole elements)</span></h4>
  <label class="field">
    <span>Enabled</span>
    <span><input type="checkbox" checked={display.clip.enabled} onchange={(e) => update((d) => (d.clip.enabled = (e.target as HTMLInputElement).checked))} /></span>
  </label>
  {#if display.clip.enabled}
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
  {/if}

  <h4>Threshold</h4>
  <label class="field">
    <span>Enabled</span>
    <span><input type="checkbox" checked={display.threshold.enabled} onchange={(e) => enableThreshold((e.target as HTMLInputElement).checked)} /></span>
  </label>
  {#if display.threshold.enabled}
    <label class="field">
      <span>Field</span>
      <select value={display.threshold.field} onchange={(e) => update((d) => { d.threshold.field = (e.target as HTMLSelectElement).value; [d.threshold.min, d.threshold.max] = thresholdRange(d.threshold.field); })}>
        {#each numericFields as f (f.id)}<option value={f.id}>{f.label}</option>{/each}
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
  {/if}
{/if}

<style>
  h4 {
    margin: 14px 0 4px;
    font-size: var(--fs-sm);
    font-weight: var(--fw-strong);
  }
  h4:first-of-type {
    margin-top: 4px;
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
    width: 80px;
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
