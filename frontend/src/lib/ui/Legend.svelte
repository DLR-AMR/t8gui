<script lang="ts">
  import { app } from '../state/app.svelte';
  import { legendTicks } from '../viewer/coloring';
  import { cssGradient } from '../viewer/colormaps';

  const id = $derived(app.activeId !== null && app.visibility[app.activeId] ? app.activeId : (app.objects.find((o) => app.visibility[o.id])?.id ?? null));
  const legend = $derived(id !== null ? app.legends[id] : undefined);

  /** Font size of the legend at scale 1, in px; everything inside is sized in em. */
  const FONT = 12;
  /** Distance of the legend from the bottom-right corner of the view, in px. */
  let right = $state(12);
  let bottom = $state(12);
  /** Size of the legend relative to its default size. */
  let scale = $state(1);
  let boxWidth = $state(0);
  let boxHeight = $state(0);
  let scaleWidth = $state(0);

  function fmt(v: number) {
    if (Number.isInteger(v)) return String(v);
    return Math.abs(v) >= 1e4 || Math.abs(v) < 1e-2 ? Number(v.toExponential(2)).toExponential() : String(Number(v.toPrecision(3)));
  }

  const range = $derived(legend?.range ?? [0, 0]);
  /** Discrete steps: labels in the middle of as many steps as fit. */
  const steps = $derived(legend?.stepColors ?? []);
  /** Room for one label in em: its characters (round values between the ends of a bar may be longer than those), plus
   * space to the next one. */
  const labelEm = $derived(0.6 * Math.max(fmt(range[0]).length, fmt(range[1]).length, steps.length ? 1 : 3) + 1);
  const maxTicks = $derived(Math.max(2, Math.floor(scaleWidth / (labelEm * FONT * scale)) + 1));
  const ticks = $derived(
    legend?.kind === 'continuous' && !legend.stepColors
      ? legendTicks(range[0], range[1], maxTicks, { integer: !!legend.discreteSteps, log: !!legend.logScale })
      : [],
  );
  const labelEvery = $derived(Math.ceil(steps.length / maxTicks));

  const clamp = (v: number, lo: number, hi: number) => Math.min(Math.max(v, lo), Math.max(lo, hi));

  /** Drag the legend (\a resize false) or its top-left corner (\a resize true: scales the legend). */
  function drag(event: PointerEvent, resize: boolean) {
    if (event.button !== 0) return;
    event.preventDefault();
    event.stopPropagation();
    const target = event.currentTarget as HTMLElement;
    const view = target.closest('.legend')!.parentElement!.getBoundingClientRect();
    const start = { x: event.clientX, y: event.clientY, right, bottom, width: boxWidth, height: boxHeight, scale };
    target.setPointerCapture(event.pointerId);
    const move = (e: PointerEvent) => {
      const dx = e.clientX - start.x;
      const dy = e.clientY - start.y;
      if (resize) {
        // The corner follows the pointer along the legend's diagonal.
        const grown = (start.width + start.height - dx - dy) / (start.width + start.height);
        scale = clamp(start.scale * grown, 0.75, Math.min(3, (start.scale * (view.width - right)) / start.width));
      } else {
        right = clamp(start.right - dx, 0, view.width - boxWidth);
        bottom = clamp(start.bottom - dy, 0, view.height - boxHeight);
      }
    };
    const end = () => {
      target.removeEventListener('pointermove', move);
      target.removeEventListener('pointerup', end);
      target.removeEventListener('pointercancel', end);
    };
    target.addEventListener('pointermove', move);
    target.addEventListener('pointerup', end);
    target.addEventListener('pointercancel', end);
  }

  function reset() {
    right = 12;
    bottom = 12;
    scale = 1;
  }
</script>

{#if legend && legend.kind !== 'none'}
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div
    class="legend"
    aria-label="Color legend"
    title="Drag to move, drag the top-left corner to resize, double-click to reset"
    style:right="max(0px, min({right}px, calc(100% - {boxWidth}px)))"
    style:bottom="max(0px, min({bottom}px, calc(100% - {boxHeight}px)))"
    style:font-size="{FONT * scale}px"
    bind:offsetWidth={boxWidth}
    bind:offsetHeight={boxHeight}
    onpointerdown={(e) => drag(e, false)}
    ondblclick={reset}
  >
    <span class="grip" onpointerdown={(e) => drag(e, true)}></span>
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
    {:else if steps.length === 1}
      <ul><li><span class="swatch" style:background={steps[0]}></span>{fmt(range[0])} (single value)</li></ul>
    {:else if steps.length}
      <div class="scale steps-scale" bind:clientWidth={scaleWidth}>
        <div class="steps">{#each steps as color, i (i)}<span style:background={color}></span>{/each}</div>
        {#each steps as _, i (i)}
          {#if i % labelEvery === 0}<span class="label num" style:left="{((i + 0.5) / steps.length) * 100}%">{fmt(range[0] + i)}</span>{/if}
        {/each}
      </div>
    {:else}
      <!-- The end labels are centered on their marks, so the bar leaves room for half of them on both sides. -->
      <div class="scale" style:margin-inline="{0.3 * Math.max(fmt(range[0]).length, fmt(range[1]).length)}em" bind:clientWidth={scaleWidth}>
        <div class="bar" style:background={cssGradient(legend.colormap ?? 'viridis')}></div>
        {#each ticks as tick (tick.at)}
          <span class="mark" style:left="{tick.at * 100}%"></span>
          <span class="label num" style:left="{tick.at * 100}%">{fmt(tick.value)}</span>
        {/each}
      </div>
      {#if legend.logScale}<p class="summary">logarithmic</p>{/if}
    {/if}
  </div>
{/if}

<style>
  .legend {
    position: absolute;
    min-width: 13em;
    max-width: 20em;
    box-sizing: border-box;
    padding: 0.7em 0.85em;
    border: 1px solid var(--border);
    border-radius: 8px;
    background: color-mix(in srgb, var(--panel) 90%, transparent);
    cursor: move;
    user-select: none;
    touch-action: none;
  }
  .grip {
    position: absolute;
    top: 3px;
    left: 3px;
    width: 8px;
    height: 8px;
    border-top: 2px solid var(--muted);
    border-left: 2px solid var(--muted);
    border-top-left-radius: 3px;
    cursor: nwse-resize;
    opacity: 0.5;
  }
  .legend:hover .grip {
    opacity: 1;
  }
  .title {
    margin-bottom: 0.5em;
    font-weight: 650;
  }
  ul {
    display: grid;
    gap: 0.25em;
    margin: 0;
    padding: 0;
    list-style: none;
  }
  li {
    display: flex;
    align-items: center;
    gap: 0.65em;
  }
  .swatch {
    width: 1em;
    height: 1em;
    border-radius: 3px;
    box-shadow: inset 0 0 0 1px rgba(0, 0, 0, 0.12);
  }
  .scale {
    position: relative;
    /* bar, marks below it and one line of labels */
    height: 2.9em;
  }
  .steps-scale {
    height: 2.4em;
  }
  .steps-scale .label {
    top: 1.2em;
  }
  .bar,
  .steps {
    height: 1em;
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
  .mark {
    position: absolute;
    top: 0;
    width: 1px;
    height: 1.35em;
    margin-left: -0.5px;
    background: var(--text);
    box-shadow: 0 0 0 0.5px color-mix(in srgb, var(--panel) 60%, transparent);
  }
  .label {
    position: absolute;
    top: 1.45em;
    transform: translateX(-50%);
    color: var(--text-2);
    white-space: nowrap;
  }
  .summary {
    margin: 0.35em 0 0;
    color: var(--text-2);
  }
</style>
