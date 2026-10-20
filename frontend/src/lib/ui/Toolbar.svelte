<script lang="ts">
  import {
    Box,
    Bug,
    Camera,
    Download,
    FolderOpen,
    Info,
    Maximize,
    Monitor,
    Moon,
    Move,
    Orbit,
    PanelRight,
    Rotate3d,
    Shapes,
    Save,
    SquareDashedMousePointer,
    SquareTerminal,
    Sun,
    ZoomIn,
  } from '@lucide/svelte';
  import { app } from '../state/app.svelte';
  import ActionIcon from './ActionIcon.svelte';
  import { tooltip } from './tooltip';
  import { fieldOptions } from '../viewer/coloring';
  import { COLORMAPS } from '../viewer/colormaps';
  import type { Representation } from '../viewer/display';
  import type { InteractionMode } from '../viewer/Viewer';

  const modes: { mode: InteractionMode; label: string; key: string; icon: typeof Rotate3d }[] = [
    { mode: 'rotate', label: 'Rotate', key: 'R', icon: Rotate3d },
    { mode: 'pan', label: 'Pan', key: 'P', icon: Move },
    { mode: 'zoom', label: 'Zoom', key: 'Z', icon: ZoomIn },
    { mode: 'select', label: 'Select elements', key: 'S', icon: SquareDashedMousePointer },
  ];

  const representations: { id: Representation; label: string }[] = [
    { id: 'surface-edges', label: 'Surface with edges' },
    { id: 'surface', label: 'Surface' },
    { id: 'wireframe', label: 'Wireframe' },
    { id: 'points', label: 'Points' },
  ];

  const active = $derived(app.active);
  const display = $derived(active ? app.displays[active.id] : null);
  const mesh = $derived(active ? app.meshes[active.id] : null);
  const fields = $derived(mesh ? fieldOptions(mesh) : []);
  const fieldKind = $derived(fields.find((f) => f.id === display?.coloring.field)?.kind);
  const canForest = $derived(app.running && active?.kind === 'cmesh');
  const isForest = $derived(app.running && active?.kind === 'forest');
  // Subelements must be discarded before a forest can be partitioned or balanced; adapting does that itself.
  const plainForest = $derived(isForest && !active?.info.subelements);
  const notRunning = 'Start t8code first (in the status bar)';
  const select = (what: string) => (app.running ? `Select ${what} in the pipeline` : notRunning);
  const subelementReason = $derived(isForest && !plainForest ? 'Discard the subelements of this forest first (Source tab)' : null);
  const partitionReason = $derived(
    (app.session?.np ?? 1) < 2 ? 'Needs at least 2 processes: restart t8code with more (in the status bar)' : (subelementReason ?? select('a cmesh or a forest')),
  );

  function setRepresentation(event: Event) {
    if (active) app.updateDisplay(active.id, (d) => (d.representation = (event.target as HTMLSelectElement).value as Representation));
  }
  function setField(event: Event) {
    if (active)
      app.updateDisplay(active.id, (d) => {
        d.coloring.field = (event.target as HTMLSelectElement).value;
        d.coloring.range = null;
      });
  }
  function setColormap(event: Event) {
    if (active) app.updateDisplay(active.id, (d) => (d.coloring.colormap = (event.target as HTMLSelectElement).value));
  }
  function cycleTheme() {
    app.setTheme(app.theme === 'system' ? 'light' : app.theme === 'light' ? 'dark' : 'system');
  }
  async function screenshot() {
    const blob = await app.viewer?.screenshot();
    if (!blob) return;
    const link = document.createElement('a');
    link.href = URL.createObjectURL(blob);
    link.download = `t8gui-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.png`;
    link.click();
    URL.revokeObjectURL(link.href);
  }
  async function quickFilter(cmd: string) {
    if (active) await app.run(cmd, { forest: active.id });
  }
</script>

<header class="toolbar">
  <div class="brand" title="t8gui — a web GUI for t8code">
    <svg viewBox="0 0 32 32" width="20" height="20" aria-hidden="true">
      <rect width="32" height="32" rx="7" fill="var(--accent)" />
      <path d="M6 6h20v20H6zM16 6v20M6 16h20M11 6v10M6 11h10" fill="none" stroke="#fff" stroke-width="1.6" />
    </svg>
    <span class="label">t8gui</span>
  </div>

  <div class="group">
    <button class="btn ghost" disabled={!app.running} onclick={() => app.openDialog('open')} aria-label="Open" use:tooltip={{ label: 'Open a mesh file', keys: 'Ctrl+O', disabledReason: notRunning }}>
      <FolderOpen size={16} /> <span class="label">Open</span>
    </button>
    <button class="btn ghost" disabled={!app.running} onclick={() => app.openDialog('example')} aria-label="Examples" use:tooltip={{ label: "Create a cmesh from t8code's examples", disabledReason: notRunning }}>
      <Shapes size={16} /> <span class="label">Examples</span>
    </button>
    <button class="icon-btn" disabled={!app.running || app.objects.length === 0} onclick={() => app.saveState()} use:tooltip={{ label: 'Save the pipeline and display settings', disabledReason: app.running ? 'Nothing to save yet' : notRunning }}>
      <Save size={16} />
    </button>
    <label class="icon-btn" class:disabled={!app.running} use:tooltip={{ label: 'Load a saved pipeline (replays it)', disabledReason: notRunning }}>
      <Download size={16} />
      <input type="file" accept=".json,application/json" hidden disabled={!app.running} onchange={(e) => { const f = (e.target as HTMLInputElement).files?.[0]; if (f) app.loadState(f); (e.target as HTMLInputElement).value = ''; }} />
    </label>
  </div>

  <div class="group" aria-label="Filters">
    <button class="icon-btn" disabled={!canForest} onclick={() => app.openDialog('forest', { cmesh: active?.id })} use:tooltip={{ label: 'New forest from the cmesh', disabledReason: select('a cmesh') }}>
      <ActionIcon name="forest" />
    </button>
    <button class="icon-btn" disabled={!isForest} onclick={() => app.openDialog('adapt', { forest: active?.id })} use:tooltip={{ label: 'Adapt the forest', disabledReason: select('a forest') }}>
      <ActionIcon name="adapt" />
    </button>
    <button
      class="icon-btn"
      disabled={!(canForest || plainForest) || (app.session?.np ?? 1) < 2}
      onclick={() => (canForest ? app.openDialog('partition', { cmesh: active?.id }) : quickFilter('forest.partition'))}
      use:tooltip={{ label: canForest ? 'Partition the cmesh…' : 'Repartition the forest', disabledReason: partitionReason }}
    >
      <ActionIcon name="partition" />
    </button>
    <button class="icon-btn" disabled={!plainForest} onclick={() => quickFilter('forest.balance')} use:tooltip={{ label: '2:1 balance the forest', disabledReason: subelementReason ?? select('a forest') }}>
      <ActionIcon name="balance" />
    </button>
  </div>

  <div class="group" role="radiogroup" aria-label="Mouse mode">
    {#each modes as m (m.mode)}
      <button
        class="icon-btn"
        class:active={app.mode === m.mode}
        role="radio"
        aria-checked={app.mode === m.mode}
        use:tooltip={{ label: m.label, keys: m.key }}
        onclick={() => (app.mode = m.mode)}
      >
        <m.icon size={16} />
      </button>
    {/each}
  </div>

  <div class="group display" aria-label="Display of the active object">
    <select class="representation" disabled={!display} value={display?.representation ?? 'surface-edges'} onchange={setRepresentation} title="Representation">
      {#each representations as r (r.id)}<option value={r.id}>{r.label}</option>{/each}
    </select>
    {#if display && fields.length > 0}
      <select class="field" value={display.coloring.field} onchange={setField} title="Color by">
        {#each fields as f (f.id)}<option value={f.id}>{f.label}</option>{/each}
      </select>
    {/if}
    {#if fieldKind === 'continuous' || fieldKind === 'ordinal'}
      <select class="colormap" value={display?.coloring.colormap} onchange={setColormap} title="Color map">
        {#each COLORMAPS as m (m.id)}<option value={m.id}>{m.label}</option>{/each}
      </select>
    {/if}
  </div>

  <div class="group" aria-label="Camera">
    <button class="icon-btn" onclick={() => app.viewer?.fit()} use:tooltip={{ label: 'Fit to view', keys: 'F' }}><Maximize size={16} /></button>
    {#each [['+x', '+X'], ['-x', '−X'], ['+y', '+Y'], ['-y', '−Y'], ['+z', '+Z'], ['-z', '−Z']] as [view, label], i (view)}
      <button class="icon-btn view" onclick={() => app.viewer?.setView(view as never)} use:tooltip={{ label: `Look along ${label}`, keys: String(i + 1) }}>{label}</button>
    {/each}
    <button class="icon-btn" onclick={() => app.viewer?.setView('iso')} use:tooltip={{ label: 'Isometric view', keys: '0' }}><Box size={16} /></button>
    <button class="icon-btn" class:active={!app.perspective} onclick={() => (app.perspective = !app.perspective)} use:tooltip={{ label: 'Orthographic projection' }}>
      <Orbit size={16} />
    </button>
    <button class="icon-btn" onclick={screenshot} use:tooltip={{ label: 'Save a screenshot (PNG)' }}><Camera size={16} /></button>
  </div>

  <div class="spacer"></div>

  <div class="group">
    <button class="icon-btn" onclick={cycleTheme} use:tooltip={{ label: `Theme: ${app.theme}` }}>
      {#if app.theme === 'light'}<Sun size={16} />{:else if app.theme === 'dark'}<Moon size={16} />{:else}<Monitor size={16} />{/if}
    </button>
    <button class="icon-btn" class:active={app.selectionPanelOpen} onclick={() => app.setSelectionPanelOpen(!app.selectionPanelOpen)} use:tooltip={{ label: 'Selection panel' }}>
      <PanelRight size={16} />
    </button>
    <button class="icon-btn" class:active={app.consoleOpen} onclick={() => app.setConsoleOpen(!app.consoleOpen)} use:tooltip={{ label: 'Console', keys: '`' }}>
      <SquareTerminal size={16} />
    </button>
    <button class="icon-btn" disabled={!app.running} onclick={() => app.openDialog('report')} use:tooltip={{ label: 'Report a problem that did not crash t8code', disabledReason: notRunning }}>
      <Bug size={16} />
    </button>
    <button class="icon-btn" onclick={() => app.openDialog('about')} use:tooltip={{ label: 'About and shortcuts' }}><Info size={16} /></button>
  </div>
</header>

<style>
  .toolbar {
    display: flex;
    align-items: center;
    gap: 4px;
    height: var(--toolbar-h);
    padding: 0 8px;
    border-bottom: 1px solid var(--border);
    background: var(--panel);
    overflow: hidden;
  }
  .brand {
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 0 10px 0 4px;
    font-weight: var(--fw-strong);
    letter-spacing: -0.01em;
  }
  .group {
    display: flex;
    align-items: center;
    gap: 2px;
    padding: 0 6px;
    flex-shrink: 0;
    border-left: 1px solid var(--border);
  }
  .representation {
    width: 160px;
  }
  .field {
    width: 160px;
  }
  .colormap {
    width: 110px;
  }
  .display {
    gap: 6px;
  }
  .view {
    width: 28px;
    font-size: var(--fs-xs);
    font-weight: var(--fw-strong);
  }
  /* Narrow windows: the six axis views stay on the keys 1-6, so their buttons go first. */
  @media (max-width: 1500px) {
    .view {
      display: none;
    }
  }
  /* Narrower still: icons without their words (the tooltips keep them), and narrower selects. */
  @media (max-width: 1300px) {
    .label {
      display: none;
    }
    .representation {
      width: 130px;
    }
    .field {
      width: 120px;
    }
    .colormap {
      width: 90px;
    }
    .group {
      padding: 0 3px;
    }
    .btn.ghost {
      padding: 0 6px;
    }
  }
  .spacer {
    flex: 1;
  }
  label.icon-btn.disabled {
    opacity: 0.4;
    cursor: default;
  }
</style>
