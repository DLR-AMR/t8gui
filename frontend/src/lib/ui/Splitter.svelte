<script lang="ts">
  interface Props {
    orientation: 'vertical' | 'horizontal';
    size: number;
    min?: number;
    max?: number;
    /** The resized panel lies after the splitter (right of it / below it). */
    invert?: boolean;
  }
  let { orientation, size = $bindable(), min = 100, max = 800, invert = false }: Props = $props();

  function down(event: PointerEvent) {
    const handle = event.currentTarget as HTMLElement;
    handle.setPointerCapture(event.pointerId);
    const start = orientation === 'vertical' ? event.clientX : event.clientY;
    const initial = size;
    const move = (e: PointerEvent) => {
      const delta = (orientation === 'vertical' ? e.clientX : e.clientY) - start;
      size = Math.min(max, Math.max(min, initial + (invert ? -delta : delta)));
    };
    const up = () => {
      handle.removeEventListener('pointermove', move);
      handle.removeEventListener('pointerup', up);
    };
    handle.addEventListener('pointermove', move);
    handle.addEventListener('pointerup', up);
  }
</script>

<div
  class="splitter {orientation}"
  role="separator"
  aria-orientation={orientation}
  aria-valuenow={size}
  onpointerdown={down}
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
  .splitter:hover {
    background: color-mix(in srgb, var(--accent) 35%, transparent);
  }
</style>
