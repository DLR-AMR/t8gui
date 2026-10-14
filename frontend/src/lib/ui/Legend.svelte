<script lang="ts">
  import { app } from '../state/app.svelte';
  import { COLORMAPS, cssGradient } from '../viewer/colormaps';

  const id = $derived(app.activeId !== null && app.visibility[app.activeId] ? app.activeId : (app.objects.find((o) => app.visibility[o.id])?.id ?? null));
  const legend = $derived(id !== null ? app.legends[id] : undefined);

  /** The color a single-valued field gets: the middle of the color map. */
  const singleColor = $derived.by(() => {
    const stops = (COLORMAPS.find((m) => m.id === legend?.colormap) ?? COLORMAPS[0]).stops;
    return stops[Math.floor(stops.length / 2)];
  });

  function fmt(v: number) {
    return Number.isInteger(v) ? String(v) : Math.abs(v) >= 1e4 || Math.abs(v) < 1e-2 ? v.toExponential(2) : v.toPrecision(3);
  }
  const ticks = $derived.by(() => {
    if (!legend || legend.kind !== 'continuous' || !legend.range) return [];
    const [lo, hi] = legend.range;
    if (legend.discreteSteps && legend.discreteSteps <= 12) return Array.from({ length: legend.discreteSteps }, (_, i) => lo + i);
    return [lo, (lo + hi) / 2, hi];
  });
</script>

{#if legend && legend.kind !== 'none'}
  <div class="legend" aria-label="Color legend">
    <div class="title">{legend.title}</div>
    {#if legend.kind === 'categorical'}
      {#if legend.entries}
        <ul>
          {#each legend.entries as entry (entry.label)}
            <li><span class="swatch" style:background={entry.color}></span>{entry.label}</li>
          {/each}
        </ul>
      {/if}
      {#if legend.summary}<p class="summary">{legend.summary}</p>{/if}
    {:else if legend.discreteSteps === 1}
      <ul><li><span class="swatch" style:background={singleColor}></span>{fmt(legend.range?.[0] ?? 0)} (single value)</li></ul>
    {:else if legend.discreteSteps && legend.discreteSteps <= 12}
      <div class="steps" style:background={cssGradient(legend.colormap ?? 'viridis')}>
        {#each ticks as _, i (i)}<span></span>{/each}
      </div>
      <div class="step-labels num">{#each ticks as t (t)}<span>{fmt(t)}</span>{/each}</div>
    {:else}
      <div class="bar" style:background={cssGradient(legend.colormap ?? 'viridis')}></div>
      <div class="ticks num">{#each ticks as t, i (i)}<span>{fmt(t)}</span>{/each}</div>
      {#if legend.logScale}<p class="summary">logarithmic</p>{/if}
    {/if}
  </div>
{/if}

<style>
  .legend {
    position: absolute;
    right: 12px;
    bottom: 12px;
    min-width: 160px;
    max-width: 240px;
    padding: 8px 10px;
    border: 1px solid var(--border);
    border-radius: 8px;
    background: color-mix(in srgb, var(--panel) 90%, transparent);
    font-size: 12px;
    pointer-events: none;
  }
  .title {
    margin-bottom: 6px;
    font-weight: 650;
  }
  ul {
    display: grid;
    gap: 3px;
    margin: 0;
    padding: 0;
    list-style: none;
  }
  li {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .swatch {
    width: 12px;
    height: 12px;
    border-radius: 3px;
    box-shadow: inset 0 0 0 1px rgba(0, 0, 0, 0.12);
  }
  .bar,
  .steps {
    height: 12px;
    border-radius: 3px;
  }
  .steps {
    display: flex;
    overflow: hidden;
  }
  .steps span {
    flex: 1;
    border-right: 2px solid var(--panel);
  }
  .steps span:last-child {
    border-right: none;
  }
  .ticks,
  .step-labels {
    display: flex;
    justify-content: space-between;
    margin-top: 3px;
    color: var(--text-2);
  }
  .step-labels span {
    flex: 1;
    text-align: center;
  }
  .summary {
    margin: 4px 0 0;
    color: var(--text-2);
  }
</style>
