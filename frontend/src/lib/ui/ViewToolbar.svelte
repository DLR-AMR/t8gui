<script lang="ts">
  import { Box, Camera, Maximize, Move, Orbit, Rotate3d, SquareDashedMousePointer, ZoomIn } from '@lucide/svelte';
  import { app } from '../state/app.svelte';
  import { tooltip } from './tooltip';
  import { windowScreenshot } from './windowScreenshot';
  import type { InteractionMode } from '../viewer/Viewer';

  /** The strip above the 3D view, as in ParaView's render views: what the left mouse button does, the camera, and
   * a screenshot. */
  const modes: { mode: InteractionMode; label: string; key: string; icon: typeof Rotate3d }[] = [
    { mode: 'rotate', label: 'Rotate', key: 'R', icon: Rotate3d },
    { mode: 'pan', label: 'Pan', key: 'P', icon: Move },
    { mode: 'zoom', label: 'Zoom', key: 'Z', icon: ZoomIn },
    { mode: 'select', label: 'Select elements', key: 'S', icon: SquareDashedMousePointer },
  ];
  const views = [
    ['+x', '+X'],
    ['-x', '−X'],
    ['+y', '+Y'],
    ['-y', '−Y'],
    ['+z', '+Z'],
    ['-z', '−Z'],
  ];

  async function screenshot() {
    // The 3D view with the legend and everything else over it, not only the bare rendering.
    const blob = await windowScreenshot((await app.viewer?.screenshot()) ?? null, '.viewport-area');
    if (!blob) return;
    const link = document.createElement('a');
    link.href = URL.createObjectURL(blob);
    link.download = `t8gui-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.png`;
    link.click();
    URL.revokeObjectURL(link.href);
  }
</script>

<div class="viewbar">
  <div class="group" role="radiogroup" aria-label="Mouse mode">
    {#each modes as m (m.mode)}
      <button class="icon-btn" class:active={app.mode === m.mode} role="radio" aria-checked={app.mode === m.mode} use:tooltip={{ label: m.label, keys: m.key }} onclick={() => (app.mode = m.mode)}>
        <m.icon size={16} />
      </button>
    {/each}
  </div>
  <div class="group" aria-label="Camera">
    <button class="icon-btn" onclick={() => app.viewer?.fit()} use:tooltip={{ label: 'Fit to view', keys: 'F' }}><Maximize size={16} /></button>
    {#each views as [view, label], i (view)}
      <button class="icon-btn view" onclick={() => app.viewer?.setView(view as never)} use:tooltip={{ label: `Look along ${label}`, keys: String(i + 1) }}>{label}</button>
    {/each}
    <button class="icon-btn" onclick={() => app.viewer?.setView('iso')} use:tooltip={{ label: 'Isometric view', keys: '0' }}><Box size={16} /></button>
    <button class="icon-btn" class:active={!app.perspective} onclick={() => (app.perspective = !app.perspective)} use:tooltip={{ label: 'Orthographic projection' }}>
      <Orbit size={16} />
    </button>
  </div>
  <div class="spacer"></div>
  <button class="icon-btn" onclick={screenshot} use:tooltip={{ label: 'Save a screenshot (PNG)' }}><Camera size={16} /></button>
</div>

<style>
  .viewbar {
    display: flex;
    align-items: center;
    gap: 4px;
    height: 34px;
    padding: 0 6px;
    border-bottom: 1px solid var(--border);
    background: var(--panel);
    container-type: inline-size;
    overflow: hidden;
  }
  .group {
    display: flex;
    flex-shrink: 0;
    align-items: center;
    gap: 2px;
    padding: 0 4px;
  }
  .group + .group {
    border-left: 1px solid var(--border);
  }
  .icon-btn {
    width: 26px;
    height: 26px;
  }
  .view {
    font-size: var(--fs-xs);
    font-weight: var(--fw-strong);
  }
  .spacer {
    flex: 1;
  }
  /* A narrow view: the six axis views stay on the keys 1-6. */
  @container (max-width: 470px) {
    .view {
      display: none;
    }
  }
</style>
