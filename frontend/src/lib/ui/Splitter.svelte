<script lang="ts">
  import { untrack } from 'svelte';

  interface Props {
    orientation: 'vertical' | 'horizontal';
    size: number;
    min?: number;
    max?: number;
    /** The resized panel lies after the splitter (right of it / below it). */
    invert?: boolean;
    /** What the splitter resizes, for screen readers. */
    label: string;
    /** Size that a double-click restores. */
    initial: number;
  }
  let { orientation, size = $bindable(), min = 100, max = 800, invert = false, label, initial }: Props = $props();
  const STEP = 16;
  const clamp = (v: number) => Math.min(max, Math.max(min, v));
  // A remembered size from a larger window may not fit anymore.
  untrack(() => (size = clamp(size)));

  function key(event: KeyboardEvent) {
    const grow = orientation === 'vertical' ? { ArrowRight: 1, ArrowLeft: -1 } : { ArrowDown: 1, ArrowUp: -1 };
    const direction = grow[event.key as keyof typeof grow];
    if (direction !== undefined) size = clamp(size + (invert ? -direction : direction) * STEP);
    else if (event.key === 'Home') size = min;
    else if (event.key === 'End') size = max;
    else return;
    event.preventDefault();
  }

  function down(event: PointerEvent) {
    const handle = event.currentTarget as HTMLElement;
    handle.setPointerCapture(event.pointerId);
    const start = orientation === 'vertical' ? event.clientX : event.clientY;
    const startSize = size;
    const move = (e: PointerEvent) => {
      const delta = (orientation === 'vertical' ? e.clientX : e.clientY) - start;
      size = clamp(startSize + (invert ? -delta : delta));
    };
    const up = () => {
      handle.removeEventListener('pointermove', move);
      handle.removeEventListener('pointerup', up);
    };
    handle.addEventListener('pointermove', move);
    handle.addEventListener('pointerup', up);
  }
</script>

<!-- svelte-ignore a11y_no_noninteractive_tabindex, a11y_no_noninteractive_element_interactions -->
<div
  class="splitter {orientation}"
  role="separator"
  tabindex="0"
  aria-label={label}
  aria-orientation={orientation}
  aria-valuenow={size}
  aria-valuemin={min}
  aria-valuemax={max}
  onpointerdown={down}
  onkeydown={key}
  ondblclick={() => (size = clamp(initial))}
></div>

<style>
  .splitter {
    position: relative;
    z-index: 5;
    background: transparent;
  }
  .splitter.vertical {
    width: 5px;
    margin: 0 -2px;
    cursor: col-resize;
  }
  .splitter.horizontal {
    height: 5px;
    margin: -2px 0;
    cursor: row-resize;
  }
  .splitter:hover,
  .splitter:focus-visible {
    background: color-mix(in srgb, var(--accent) 35%, transparent);
  }
</style>
