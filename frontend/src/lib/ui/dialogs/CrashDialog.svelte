<script lang="ts">
  import Modal from '../Modal.svelte';
  import { api } from '../../api/client';
  import { app } from '../../state/app.svelte';

  const session = $derived(app.session);
  let restarting = $state(false);

  function close() {
    app.dialog = null;
  }

  async function restart() {
    restarting = true;
    await app.startSession(session?.np ?? app.lastNp(), true);
    restarting = false;
    // A worker that does not start leaves the session stopped: its dialog offers to try again.
    if (app.dialog === 'crash' && app.session?.state === 'stopped') app.dialog = 'session';
  }
</script>

<Modal title="t8code crashed" width="760px" onclose={close}>
  <p class="message">{session?.message}</p>

  <h4>Error</h4>
  {#if session?.crash_error}
    <pre class="error">{session.crash_error}</pre>
  {:else}
    <p class="muted">The worker printed no error message.</p>
  {/if}

  <h4>Trace</h4>
  {#if session?.crash_backtrace}
    <pre class="trace">{session.crash_backtrace}</pre>
  {:else}
    <p class="muted">The worker printed no stack trace.</p>
  {/if}

  <h4>Crash report</h4>
  {#if session?.crash_report}
    <p>
      <span class="mono path">{session.crash_report}</span>
      · <a href={api.crashReportUrl} download>Download report.md</a>
    </p>
  {:else}
    <p class="muted">No crash report was written (the console shows why).</p>
  {/if}

  {#snippet footer()}
    <button class="btn" onclick={close}>Close</button>
    <button class="btn primary" disabled={restarting} onclick={restart}>{restarting ? 'Restarting…' : 'Restart worker'}</button>
  {/snippet}
</Modal>

<style>
  .message {
    margin: 4px 0 0;
  }
  h4 {
    margin: 14px 0 6px;
  }
  p {
    margin: 0;
  }
  pre {
    margin: 0;
    padding: 8px 10px;
    border-radius: 6px;
    font: 12px/18px var(--mono);
    white-space: pre;
    overflow: auto;
  }
  .error {
    background: var(--danger-soft);
    color: var(--text);
  }
  .trace {
    max-height: 280px;
    border: 1px solid var(--border);
    background: var(--panel-2);
    color: var(--text-2);
  }
  .path {
    color: var(--text);
    word-break: break-all;
    user-select: all;
  }
  a {
    color: var(--accent-strong);
  }
</style>
