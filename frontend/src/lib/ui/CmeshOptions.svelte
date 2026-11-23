<script lang="ts">
  import { app } from '../state/app.svelte';

  /** The cmesh options of the worker's catalog as checkboxes. \a values holds the changed ones by name; the worker
   * fills in the defaults of the others. \a unavailable says why a source takes no options: they are then shown
   * greyed out at t8code's defaults. */
  let { values = $bindable(), unavailable = '' }: { values: Record<string, boolean>; unavailable?: string } = $props();
  const options = $derived(app.sources?.cmesh_options ?? []);
</script>

{#if options.length > 0}
  <h4>Options</h4>
  {#each options as option (option.name)}
    {@const disabled = !!unavailable || !option.effective}
    <label class="option" class:disabled>
      <input
        type="checkbox"
        checked={!option.effective ? false : unavailable ? option.default : (values[option.name] ?? option.default)}
        {disabled}
        onchange={(e) => (values[option.name] = e.currentTarget.checked)}
      />
      {option.label}
    </label>
    <p class="muted note">{option.description}{#if option.note}{' '}{option.note}{/if}</p>
  {/each}
  {#if unavailable}<p class="muted note reason">{unavailable}</p>{/if}
{/if}

<style>
  .option {
    display: flex;
    gap: 6px;
    align-items: center;
    min-height: 26px;
  }
  .option.disabled {
    color: var(--muted);
  }
  .note {
    margin: 0 0 6px 22px;
    font-size: var(--fs-sm);
  }
  .reason {
    margin-left: 0;
  }
</style>
