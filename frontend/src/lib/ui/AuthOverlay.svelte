<script lang="ts">
  let token = $state('');
  function submit(event: SubmitEvent) {
    event.preventDefault();
    if (token.trim()) window.location.href = `/?token=${encodeURIComponent(token.trim())}`;
  }
</script>

<div class="overlay">
  <form class="card" onsubmit={submit}>
    <h2>Access token needed</h2>
    <p>
      Open the link that <span class="mono">t8gui</span> printed when it started (it ends in <span class="mono">?token=…</span>),
      or paste the token here.
    </p>
    <!-- svelte-ignore a11y_autofocus -->
    <input type="text" placeholder="Token" bind:value={token} autofocus />
    <button class="btn primary" type="submit">Continue</button>
  </form>
</div>

<style>
  .overlay {
    position: fixed;
    inset: 0;
    z-index: 100;
    display: grid;
    place-items: center;
    background: var(--bg);
  }
  .card {
    display: grid;
    gap: 12px;
    width: min(420px, calc(100vw - 32px));
    padding: 24px;
    border: 1px solid var(--border);
    border-radius: var(--radius-lg);
    background: var(--panel);
    box-shadow: var(--shadow);
  }
  h2 {
    margin: 0;
    font-size: var(--fs-xl);
  }
  p {
    margin: 0;
    color: var(--text-2);
  }
</style>
