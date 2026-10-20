<script lang="ts">
  import { app } from '../state/app.svelte';

  const session = $derived(app.session);
  const visible = $derived(app.objects.filter((o) => app.visibility[o.id]));
  const elements = $derived(visible.reduce((sum, o) => sum + o.info.num_elements, 0));
  const modeLabel = $derived({ rotate: 'Rotate', pan: 'Pan', zoom: 'Zoom', select: 'Select' }[app.mode]);
</script>

<footer class="status">
  <button class="session {session?.state ?? 'stopped'}" onclick={() => app.openDialog('session')} title="Session: start, restart or stop t8code">
    <span class="dot"></span>
    {#if session?.state === 'running'}
      t8code {session.t8code_version} · {session.np} rank{session.np === 1 ? '' : 's'}
    {:else if session?.state === 'starting'}
      starting…
    {:else if session?.state === 'crashed'}
      worker crashed — click to restart
    {:else}
      not running — click to start
    {/if}
  </button>
  {#if session?.state === 'running' && session.t8code_debug}
    <span class="warn" title="t8code was compiled without optimization and with its debug checks, so forest operations are about 10 times slower. Configure with -DCMAKE_BUILD_TYPE=Release.">debug build of t8code (slow)</span>
  {/if}
  {#if !app.connected}<span class="warn">connection to the server lost, reconnecting…</span>{/if}
  <span class="sep"></span>
  <span class="num">{visible.length} visible · {elements.toLocaleString()} elements</span>
  {#if app.selection.cells.length > 0}<span class="num">{app.selection.cells.length.toLocaleString()} selected</span>{/if}
  <span class="spacer"></span>
  <span>Mode: <strong>{modeLabel}</strong></span>
  {#if app.status}<span class="muted">{app.status.server.hostname}</span>{/if}
</footer>

<style>
  .status {
    display: flex;
    align-items: center;
    gap: 14px;
    height: var(--statusbar-h);
    padding: 0 10px 0 4px;
    border-top: 1px solid var(--border);
    background: var(--panel);
    color: var(--text-2);
    font-size: var(--fs-sm);
    white-space: nowrap;
  }
  .session {
    display: flex;
    align-items: center;
    gap: 6px;
    height: 20px;
    padding: 0 8px;
    border: none;
    border-radius: var(--radius-sm);
    background: none;
    color: var(--text);
    cursor: pointer;
  }
  .session:hover {
    background: var(--panel-2);
  }
  .dot {
    width: 8px;
    height: 8px;
    border-radius: 50%;
    background: var(--muted);
  }
  .running .dot {
    background: var(--ok);
  }
  .starting .dot {
    background: var(--warning);
  }
  .crashed .dot {
    background: var(--danger);
  }
  .crashed {
    color: var(--danger);
  }
  .warn {
    color: var(--warning);
  }
  .spacer {
    flex: 1;
  }
</style>
