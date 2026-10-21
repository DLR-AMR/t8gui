<script lang="ts">
  import { Cpu } from '@lucide/svelte';
  import Modal from '../Modal.svelte';
  import ReportFile from '../ReportFile.svelte';
  import { app } from '../../state/app.svelte';

  const server = $derived(app.status?.server);
  const session = $derived(app.session);
  /** Without an MPI launcher the worker runs directly, on one process. */
  const single = $derived(server?.launcher === 'none');
  /** A running session offers its own number of processes, so restarting does not change it unasked. */
  let np = $state(app.session?.state === 'running' ? app.session.np : app.lastNp());
  let starting = $state(false);
  const presets = $derived(single ? [1] : [1, 2, 4, 8, 16]);
  const running = $derived(session?.state === 'running');
  const hasPipeline = $derived((session?.journal_length ?? 0) > 0);

  $effect(() => {
    if (single && np > 1) np = 1;
    if (np < 1) np = 1;
  });

  async function start(replay: boolean) {
    // More processes than cores work (they share the cores), but are often a typo.
    const cores = server?.cores ?? 0;
    if (cores > 0 && np > cores) {
      const ok = await app.confirm({
        title: `Start t8code on ${np} processes?`,
        message: `${server?.hostname} has ${cores} cores. The processes share them, so t8code runs slower.`,
        action: running ? `Restart on ${np}` : `Start on ${np}`,
      });
      if (!ok) return;
    }
    starting = true;
    await app.startSession(np, replay);
    starting = false;
  }
</script>

<Modal title="t8code session" width="480px" onclose={running ? () => (app.dialog = null) : undefined}>
  {#if session?.state === 'crashed' || (!running && session?.crash_report)}
    <!-- A crash, or a kill during a command (which may have hung): both come with a crash report. -->
    <div class="crash" role="alert">
      <strong>{session?.state === 'crashed' ? 'The worker crashed.' : 'The worker was killed.'}</strong>
      <p>{session?.message}</p>
      {#if session?.crash_report}
        <p>The crash report has the log, the pipeline and a script that reproduces it.</p>
        <ReportFile directory={session.crash_report} archive={session.crash_archive} />
      {/if}
    </div>
  {:else if running}
    <p class="lead">t8code {session?.t8code_version} is running on <strong>{session?.np}</strong> process{session?.np === 1 ? '' : 'es'}.</p>
  {:else}
    <p class="lead">How many MPI processes should t8code run on?</p>
  {/if}

  <div class="np">
    <Cpu size={18} />
    <button class="btn" disabled={np <= 1} onclick={() => np--} aria-label="Fewer processes">−</button>
    <input type="number" min="1" max={single ? 1 : undefined} bind:value={np} aria-label="Number of processes" />
    <button class="btn" disabled={single} onclick={() => np++} aria-label="More processes">+</button>
    <div class="presets">
      {#each presets as p (p)}<button class="btn" class:primary={np === p} onclick={() => (np = p)}>{p}</button>{/each}
    </div>
  </div>
  <p class="muted small">
    {server?.cores ?? '?'} cores on <strong>{server?.hostname}</strong> ·
    {#if single}one process without an MPI launcher{:else}launcher <span class="mono">{server?.launcher}</span>{/if}
  </p>
  {#if hasPipeline && (running || session?.state === 'crashed')}
    <p class="small">Restarting replays the {session?.journal_length} pipeline step{session?.journal_length === 1 ? '' : 's'} on the new processes.
      Element ids follow the space-filling curve, so selections and refinements are reproduced exactly.</p>
  {/if}

  {#snippet footer()}
    {#if running}
      <button class="btn danger" disabled={starting} onclick={() => app.stopSession()}>Stop</button>
      <button class="btn" onclick={() => (app.dialog = null)}>Close</button>
      <button class="btn primary" disabled={starting} onclick={() => start(true)}>{starting ? 'Restarting…' : `Restart on ${np}`}</button>
    {:else}
      {#if hasPipeline}<button class="btn" disabled={starting} onclick={() => start(false)}>Start empty</button>{/if}
      <button class="btn primary" disabled={starting} onclick={() => start(true)}>
        {starting ? 'Starting…' : hasPipeline ? `Restart and replay on ${np}` : `Start on ${np} process${np === 1 ? '' : 'es'}`}
      </button>
    {/if}
  {/snippet}
</Modal>

<style>
  .lead {
    margin: 4px 0 14px;
    font-size: var(--fs-md);
  }
  .np {
    display: flex;
    align-items: center;
    gap: 6px;
    margin-bottom: 10px;
    color: var(--text-2);
  }
  .np input {
    width: 64px;
    text-align: center;
  }
  .presets {
    display: flex;
    gap: 4px;
    margin-left: 10px;
  }
  .presets .btn {
    min-width: 34px;
  }
  .small {
    font-size: var(--fs-sm);
  }
  .crash {
    margin: 4px 0 14px;
    padding: 10px 12px;
    border-radius: var(--radius-lg);
    background: var(--danger-soft);
    color: var(--text);
  }
  .crash p {
    margin: 4px 0 8px;
    color: var(--text-2);
  }
</style>
