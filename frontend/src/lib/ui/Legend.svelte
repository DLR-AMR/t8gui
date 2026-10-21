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
  /** Width the user dragged the legend to in px (null: fit the content), and the size of its text and bar relative to
   * the default. */
  let width = $state<number | null>(null);
  let scale = $state(1);
  let boxWidth = $state(0);
  let boxHeight = $state(0);
  let scaleWidth = $state(0);
  /** Width of the title on one line at the legend's font size. */
  let titleWidth = $state(0);
  /** A title wider than the legend shrinks to fit (padding: 0.85em on both sides, and the border). */
  const titleFit = $derived(titleWidth > 0 ? Math.min(1, (boxWidth - 2 - 1.7 * FONT * scale) / titleWidth) : 1);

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
  /** The entries of a list: categories, or the single value of a discrete field. */
  const entries = $derived(steps.length === 1 ? [{ label: `${fmt(range[0])} (single value)`, color: steps[0] }] : (legend?.entries ?? []));
  /** The narrowest the legend gets, in em: the padding, plus room for the end labels of a bar, or for a swatch and the
   * longest entry of a list. */
  const minWidthEm = $derived(
    1.7 +
      (legend?.kind === 'continuous' && steps.length !== 1
        ? 0.6 * Math.max(fmt(range[0]).length, fmt(range[1]).length) + labelEm
        : 1.65 + 0.6 * Math.max(5, ...entries.map((e) => e.label.length))),
  );

  const clamp = (v: number, lo: number, hi: number) => Math.min(Math.max(v, lo), Math.max(lo, hi));

  /** Drag the legend (\a resize false) or its top-left corner (\a resize true): the width makes the bar longer, the
   * height scales text and bar. */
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
        scale = clamp((start.scale * (start.height - dy)) / start.height, 0.6, 4);
        width = clamp(start.width - dx, minWidthEm * FONT * scale, view.width - right);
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
    width = null;
    scale = 1;
  }
</script>

{#if legend && legend.kind !== 'none'}
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div
    class="legend"
    class:sized={width !== null}
    aria-label="Color legend"
    title="Drag to move, drag the top-left corner to resize, double-click to reset"
    style:right="max(0px, min({right}px, calc(100% - {boxWidth}px)))"
    style:bottom="max(0px, min({bottom}px, calc(100% - {boxHeight}px)))"
    style:width={width !== null ? `${width}px` : undefined}
    style:min-width={width !== null ? `${minWidthEm}em` : undefined}
    style:font-size="{FONT * scale}px"
    bind:offsetWidth={boxWidth}
    bind:offsetHeight={boxHeight}
    onpointerdown={(e) => drag(e, false)}
    ondblclick={reset}
  >
    <span class="grip" onpointerdown={(e) => drag(e, true)}></span>
    <div class="title" style:font-size="{titleFit}em">{legend.title}</div>
    <span class="title measure" aria-hidden="true" bind:offsetWidth={titleWidth}>{legend.title}</span>
    {#if entries.length}
      <ul>
        {#each entries as entry (entry.label)}
          <li><span class="swatch" style:background={entry.color}></span><span class="entry">{entry.label}</span></li>
        {/each}
      </ul>
    {/if}
    {#if legend.summary}<p class="summary">{legend.summary}</p>{/if}
    {#if legend.kind === 'continuous' && steps.length > 1}
      <div class="scale steps-scale" bind:clientWidth={scaleWidth}>
        <div class="steps">{#each steps as color, i (i)}<span style:background={color}></span>{/each}</div>
        {#each steps as _, i (i)}
          {#if i % labelEvery === 0}<span class="label num" style:left="{((i + 0.5) / steps.length) * 100}%">{fmt(range[0] + i)}</span>{/if}
        {/each}
      </div>
    {:else if legend.kind === 'continuous' && steps.length === 0}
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
    {#if legend.note}<p class="summary">{legend.note}</p>{/if}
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
    border-radius: var(--radius-lg);
    background: color-mix(in srgb, var(--panel) 90%, transparent);
    cursor: move;
    user-select: none;
    touch-action: none;
  }
  .legend.sized {
    max-width: none;
  }
  .grip {
    position: absolute;
    top: 3px;
    left: 3px;
    width: 8px;
    height: 8px;
    border-top: 2px solid var(--muted);
    border-left: 2px solid var(--muted);
    border-top-left-radius: var(--radius-sm);
    cursor: nwse-resize;
    opacity: 0.5;
  }
  .legend:hover .grip {
    opacity: 1;
  }
  .title {
    margin-bottom: 0.5em;
    font-weight: var(--fw-strong);
    white-space: nowrap;
  }
  .measure {
    position: absolute;
    top: 0;
    left: 0;
    visibility: hidden;
  }
  .entry {
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  ul {
    display: grid;
    gap: 0.25em;
    margin: 0;
    grid-template-columns: minmax(0, 1fr);
    padding: 0;
    list-style: none;
  }
  li {
    display: flex;
    min-width: 0;
    align-items: center;
    gap: 0.65em;
  }
  .swatch {
    flex: none;
    width: 1em;
    height: 1em;
    border-radius: var(--radius-sm);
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
    border-radius: var(--radius-sm);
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
