<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import { app, load, save } from './lib/state/app.svelte';
  import { Viewer, type ViewName } from './lib/viewer/Viewer';
  import Toolbar from './lib/ui/Toolbar.svelte';
  import ViewToolbar from './lib/ui/ViewToolbar.svelte';
  import PipelineBrowser from './lib/ui/PipelineBrowser.svelte';
  import Inspector from './lib/ui/Inspector.svelte';
  import SelectionPanel from './lib/ui/SelectionPanel.svelte';
  import ConsolePanel from './lib/ui/ConsolePanel.svelte';
  import StatusBar from './lib/ui/StatusBar.svelte';
  import Legend from './lib/ui/Legend.svelte';
  import Notices from './lib/ui/Notices.svelte';
  import Splitter from './lib/ui/Splitter.svelte';
  import SessionDialog from './lib/ui/dialogs/SessionDialog.svelte';
  import CrashDialog from './lib/ui/dialogs/CrashDialog.svelte';
  import OpenDialog from './lib/ui/dialogs/OpenDialog.svelte';
  import ExampleDialog from './lib/ui/dialogs/ExampleDialog.svelte';
  import ForestDialog from './lib/ui/dialogs/ForestDialog.svelte';
  import PartitionDialog from './lib/ui/dialogs/PartitionDialog.svelte';
  import AdaptDialog from './lib/ui/dialogs/AdaptDialog.svelte';
  import ElementDataDialog from './lib/ui/dialogs/ElementDataDialog.svelte';
  import AboutDialog from './lib/ui/dialogs/AboutDialog.svelte';
  import ReportDialog from './lib/ui/dialogs/ReportDialog.svelte';
  import ConfirmDialog from './lib/ui/dialogs/ConfirmDialog.svelte';
  import AuthOverlay from './lib/ui/AuthOverlay.svelte';
  import { busyLabel } from './lib/ui/labels';

  let container: HTMLDivElement;
  /** Panel sizes in px: their defaults, and the sizes the user dragged them to, kept across sessions. */
  const LAYOUT = { left: 300, right: 320, console: 200, pipeline: 180 };
  const layout = load('t8gui.layout', LAYOUT);
  let leftWidth = $state(layout.left ?? LAYOUT.left);
  let rightWidth = $state(layout.right ?? LAYOUT.right);
  let consoleHeight = $state(layout.console ?? LAYOUT.console);
  let pipelineHeight = $state(layout.pipeline ?? LAYOUT.pipeline);
  $effect(() => save('t8gui.layout', { left: leftWidth, right: rightWidth, console: consoleHeight, pipeline: pipelineHeight }));

  // The busy indicator appears only for commands that take noticeably long, and counts seconds after a while.
  let now = $state(Date.now());
  $effect(() => {
    if (!app.busy) return;
    const timer = window.setInterval(() => (now = Date.now()), 250);
    return () => window.clearInterval(timer);
  });
  const busyFor = $derived(app.busy ? now - app.busy.since : 0);

  onMount(() => {
    app.viewer = new Viewer(
      container,
      {
        select: (objectId, cells, op) => app.select(objectId, cells, op),
        hover: (objectId, cell) => (app.hover = objectId === null || cell === null ? null : { objectId, cell }),
        legend: (objectId) => app.onLegend(objectId),
      },
      app.viewerTheme(),
    );
    app.viewer.setMode(app.mode);
    void app.init();
  });

  onDestroy(() => {
    app.viewer?.dispose();
    app.dispose();
  });

  // Theme: set the attribute, then let the viewer read the resolved CSS tokens.
  $effect(() => {
    const choice = app.theme;
    const root = document.documentElement;
    if (choice === 'system') root.removeAttribute('data-theme');
    else root.dataset.theme = choice;
    void app.systemDark;
    requestAnimationFrame(() => app.viewer?.setTheme(app.viewerTheme()));
  });

  $effect(() => {
    app.viewer?.setMode(app.mode);
  });

  $effect(() => {
    app.viewer?.setProjection(app.perspective);
  });

  const views: Record<string, ViewName> = { '1': '+x', '2': '-x', '3': '+y', '4': '-y', '5': '+z', '6': '-z', '0': 'iso' };

  function keydown(event: KeyboardEvent) {
    const target = event.target as HTMLElement;
    if (target.closest('input, textarea, select, [contenteditable]') || app.dialog) return;
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'o') {
      event.preventDefault();
      if (app.running) app.openDialog('open');
      return;
    }
    if (event.ctrlKey || event.metaKey || event.altKey) return;
    const key = event.key.toLowerCase();
    if (key === 'r') app.mode = 'rotate';
    else if (key === 'p') app.mode = 'pan';
    else if (key === 'z') app.mode = 'zoom';
    else if (key === 's') app.mode = 'select';
    else if (key === 'f') app.viewer?.fit();
    else if (key in views) app.viewer?.setView(views[key]);
    else if (key === 'escape') app.clearSelection();
    else if (key === '`') app.setConsoleOpen(!app.consoleOpen);
    else return;
    event.preventDefault();
  }
</script>

<svelte:window onkeydown={keydown} />

<div class="app" style:--left="{leftWidth}px" style:--right="{rightWidth}px" style:--console="{consoleHeight}px">
  <Toolbar />
  <div class="main" class:with-right={app.selectionPanelOpen}>
    <aside class="left" style:--pipeline="{pipelineHeight}px">
      <PipelineBrowser />
      <Splitter orientation="horizontal" bind:size={pipelineHeight} min={80} max={600} label="Pipeline height" initial={LAYOUT.pipeline} />
      <Inspector />
    </aside>
    <Splitter orientation="vertical" bind:size={leftWidth} min={220} max={560} label="Width of the left panels" initial={LAYOUT.left} />
    <div class="view-column">
    <ViewToolbar />
    <section class="viewport-area">
      <div class="viewport" bind:this={container}></div>
      <Legend />
      {#if app.running && app.objects.length === 0}
        <div class="empty">
          <h3>Nothing loaded yet</h3>
          <p>Open a mesh file or start from one of t8code's example meshes.</p>
          <div class="empty-actions">
            <button class="btn primary" onclick={() => app.openDialog('open')}>Open file…</button>
            <button class="btn" onclick={() => app.openDialog('example')}>Example mesh…</button>
          </div>
        </div>
      {/if}
      {#if app.busy && busyFor >= 300}
        <div class="busy" aria-live="polite">
          <span class="spinner"></span>
          <span>{busyLabel(app.busy.cmd)}…{#if busyFor >= 2000}{' '}<span class="muted num">{Math.floor(busyFor / 1000)} s</span>{/if}</span>
          <button class="btn ghost danger" onclick={() => app.killWorker()} title="Kill the t8code processes">Kill</button>
        </div>
      {/if}
      {#if app.replay}
        <div class="busy">
          <span class="spinner"></span>
          <span>Replaying the pipeline: {app.replay.done} of {app.replay.total}</span>
        </div>
      {/if}
    </section>
    </div>
    {#if app.selectionPanelOpen}
      <Splitter orientation="vertical" bind:size={rightWidth} min={240} max={560} invert label="Width of the selection panel" initial={LAYOUT.right} />
      <aside class="right"><SelectionPanel /></aside>
    {/if}
  </div>
  {#if app.consoleOpen}
    <Splitter orientation="horizontal" bind:size={consoleHeight} min={80} max={600} invert label="Console height" initial={LAYOUT.console} />
    <ConsolePanel />
  {/if}
  <StatusBar />
</div>

{#if app.dialog === 'session'}<SessionDialog />{/if}
{#if app.dialog === 'crash'}<CrashDialog />{/if}
{#if app.dialog === 'open'}<OpenDialog />{/if}
{#if app.dialog === 'example'}<ExampleDialog />{/if}
{#if app.dialog === 'forest'}<ForestDialog />{/if}
{#if app.dialog === 'partition'}<PartitionDialog />{/if}
{#if app.dialog === 'adapt'}<AdaptDialog />{/if}
{#if app.dialog === 'elementData'}<ElementDataDialog />{/if}
{#if app.dialog === 'about'}<AboutDialog />{/if}
{#if app.dialog === 'report'}<ReportDialog />{/if}
<!-- After the dialogs: a question can come up over one of them. -->
{#if app.confirmation}<ConfirmDialog />{/if}
{#if app.authRequired}<AuthOverlay />{/if}
<Notices />

<style>
  .app {
    display: flex;
    flex-direction: column;
    height: 100%;
  }
  .main {
    flex: 1;
    display: grid;
    grid-template-columns: var(--left) auto 1fr;
    min-height: 0;
  }
  .main.with-right {
    grid-template-columns: var(--left) auto 1fr auto var(--right);
  }
  .left,
  .right {
    display: flex;
    flex-direction: column;
    min-height: 0;
    background: var(--panel);
  }
  .left {
    border-right: 1px solid var(--border);
  }
  .right {
    border-left: 1px solid var(--border);
  }
  .view-column {
    display: flex;
    flex-direction: column;
    min-width: 0;
    min-height: 0;
  }
  .viewport-area {
    flex: 1;
    position: relative;
    min-width: 0;
    min-height: 0;
    overflow: hidden;
    background: linear-gradient(180deg, var(--viewport-top), var(--viewport-bottom));
  }
  .viewport {
    position: absolute;
    inset: 0;
  }
  .empty {
    position: absolute;
    top: 50%;
    left: 50%;
    transform: translate(-50%, -50%);
    max-width: 360px;
    padding: 20px 24px;
    border: 1px solid var(--border);
    border-radius: var(--radius-lg);
    background: color-mix(in srgb, var(--panel) 92%, transparent);
    text-align: center;
    box-shadow: var(--shadow);
  }
  .empty h3 {
    margin: 0 0 6px;
    font-size: var(--fs-lg);
  }
  .empty p {
    margin: 0 0 14px;
    color: var(--text-2);
  }
  .empty-actions {
    display: flex;
    justify-content: center;
    gap: 8px;
  }
  .busy {
    position: absolute;
    top: 10px;
    left: 50%;
    transform: translateX(-50%);
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 4px 6px 4px 12px;
    border: 1px solid var(--border);
    border-radius: var(--radius-pill);
    background: var(--panel);
    box-shadow: var(--shadow);
    font-size: var(--fs-sm);
  }
  .spinner {
    width: 14px;
    height: 14px;
    border: 2px solid var(--panel-3);
    border-top-color: var(--accent);
    border-radius: 50%;
    animation: spin 0.8s linear infinite;
  }
  @keyframes spin {
    to {
      transform: rotate(360deg);
    }
  }
</style>
