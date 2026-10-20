<script lang="ts">
  import Modal from '../Modal.svelte';
  import { app } from '../../state/app.svelte';

  /** The question of app.confirm, kept while the dialog closes. */
  const request = app.confirmation;

  function answer(ok: boolean) {
    app.confirmation = null;
    app.dialog = null;
    request?.resolve(ok);
  }
</script>

{#if request}
  <Modal title={request.title} width="420px" onclose={() => answer(false)}>
    {#if request.message}<p>{request.message}</p>{/if}
    {#snippet footer()}
      <button class="btn" onclick={() => answer(false)}>Cancel</button>
      <button class="btn primary" class:danger={request.danger} onclick={() => answer(true)}>{request.action}</button>
    {/snippet}
  </Modal>
{/if}

<style>
  p {
    margin: 0;
  }
</style>
