<script lang="ts">
  import Modal from '../Modal.svelte';
  import ReportFile from '../ReportFile.svelte';
  import { api } from '../../api/client';
  import { app } from '../../state/app.svelte';

  let description = $state('');
  let writing = $state(false);
  let report = $state<{ path: string; archive: string } | null>(null);

  function close() {
    app.dialog = null;
  }

  async function write() {
    writing = true;
    try {
      const screenshot = (await app.viewer?.screenshot()) ?? null;
      report = await api.report(description.trim(), screenshot);
    } catch (error) {
      app.notify('error', `Could not write the report: ${error instanceof Error ? error.message : error}`);
    }
    writing = false;
  }
</script>

<Modal title="Report a problem" width="560px" onclose={close}>
  {#if report}
    <p>The report is written.</p>
    <ReportFile directory={report.path} archive={report.archive} />
  {:else}
    <p class="muted">
      For a problem that did not crash t8code, such as a mesh that looks wrong. Like a crash report, the report has the
      versions, the pipeline with a script that replays it and the log of all ranks, and also a screenshot of the view.
    </p>
    <!-- svelte-ignore a11y_autofocus -->
    <textarea bind:value={description} rows="6" placeholder="What is wrong? (optional)" aria-label="What is wrong? (optional)" autofocus></textarea>
  {/if}
  {#snippet footer()}
    <button class="btn" onclick={close}>Close</button>
    {#if !report}
      <button class="btn primary" disabled={writing} onclick={write}>{writing ? 'Writing…' : 'Write report'}</button>
    {/if}
  {/snippet}
</Modal>

<style>
  p {
    margin: 0 0 10px;
  }
  textarea::placeholder {
    color: var(--muted);
  }
  textarea {
    display: block;
    width: 100%;
    box-sizing: border-box;
    padding: 6px 8px;
    border: 1px solid var(--border-control);
    border-radius: var(--radius);
    background: var(--panel);
    resize: vertical;
  }
  textarea:focus-visible {
    outline: 2px solid var(--accent);
    outline-offset: 1px;
  }
</style>
