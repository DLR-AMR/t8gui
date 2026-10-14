<script lang="ts">
  import { Trash2 } from '@lucide/svelte';
  import { app } from '../state/app.svelte';

  let filter = $state('');
  let follow = $state(true);
  let list: HTMLDivElement;
  let cleared = $state(-1);

  const lines = $derived(
    app.logs.filter((l) => l.seq > cleared && (!filter || l.text.toLowerCase().includes(filter.toLowerCase()))),
  );

  $effect(() => {
    void lines.length;
    if (follow && list) requestAnimationFrame(() => (list.scrollTop = list.scrollHeight));
  });

  function kind(line: { source: string; text: string }) {
    if (line.source === 'worker-stderr' || /error|abort|fail/i.test(line.text)) return 'error';
    if (line.source === 'server') return 'server';
    if (line.source === 'gmsh') return 'gmsh';
    return 'worker';
  }
  function time(t: number) {
    return new Date(t * 1000).toLocaleTimeString([], { hour12: false });
  }
  async function setLevel(event: Event) {
    await app.run('worker.log_level', { level: (event.target as HTMLSelectElement).value });
  }
</script>

<section class="console">
  <div class="bar">
    <strong>Console</strong>
    <input type="search" placeholder="Filter" bind:value={filter} />
    <label><input type="checkbox" bind:checked={follow} /> Follow</label>
    {#if app.sources}
      <label>
        t8code log level
        <select onchange={setLevel} value="production">
          {#each app.sources.log_levels as level (level)}<option value={level}>{level}</option>{/each}
        </select>
      </label>
    {/if}
    <button class="icon-btn" title="Clear" aria-label="Clear" onclick={() => (cleared = app.logs.at(-1)?.seq ?? -1)}><Trash2 size={15} /></button>
  </div>
  <div class="lines mono" bind:this={list}>
    {#each lines as line (line.seq)}
      <div class="line {kind(line)}"><span class="time">{time(line.time)}</span><span class="src">{line.source}</span><span class="text">{line.text}</span></div>
    {/each}
  </div>
</section>

<style>
  .console {
    display: flex;
    flex-direction: column;
    height: var(--console);
    border-top: 1px solid var(--border);
    background: var(--panel);
  }
  .bar {
    display: flex;
    align-items: center;
    gap: 12px;
    padding: 4px 8px;
    border-bottom: 1px solid var(--border);
    color: var(--text-2);
  }
  .bar strong {
    color: var(--text);
  }
  .bar input[type='search'] {
    width: 180px;
    height: 24px;
  }
  .bar select {
    height: 24px;
  }
  .bar label {
    display: flex;
    align-items: center;
    gap: 6px;
  }
  .bar .icon-btn {
    margin-left: auto;
  }
  .lines {
    flex: 1;
    overflow: auto;
    padding: 4px 0;
    font-size: 11.5px;
    line-height: 1.5;
  }
  .line {
    display: flex;
    gap: 10px;
    padding: 0 10px;
    white-space: pre-wrap;
  }
  .time {
    color: var(--muted);
    flex: none;
  }
  .src {
    flex: none;
    width: 88px;
    color: var(--muted);
  }
  .server .text {
    color: var(--accent);
  }
  .error .text {
    color: var(--danger);
  }
  .gmsh .text {
    color: var(--text-2);
  }
</style>
