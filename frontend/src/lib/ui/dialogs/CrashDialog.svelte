<script lang="ts">
  import Modal from '../Modal.svelte';
  import ReportFile from '../ReportFile.svelte';
  import { app } from '../../state/app.svelte';

  const session = $derived(app.session);
  let restarting = $state(false);
  let output = $state<HTMLPreElement>();

  // The crash is at the end of the output.
  $effect(() => {
    if (output && session?.crash_output) output.scrollTop = output.scrollHeight;
  });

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

  <h4>Output</h4>
  {#if session?.crash_output}
    <pre class="output" bind:this={output}>{session.crash_output}</pre>
  {:else}
    <p class="muted">The worker printed nothing.</p>
  {/if}

  <h4>Crash report</h4>
  {#if session?.crash_report}
    <ReportFile directory={session.crash_report} archive={session.crash_archive} />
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
  .output {
    max-height: 360px;
    margin: 0;
    padding: 8px 10px;
    border: 1px solid var(--border);
    border-radius: var(--radius);
    background: var(--panel-2);
    color: var(--text);
    font: var(--fs-sm)/18px var(--mono);
    white-space: pre;
    overflow: auto;
  }
</style>
