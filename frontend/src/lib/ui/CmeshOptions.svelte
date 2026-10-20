<script lang="ts">
  import { app } from '../state/app.svelte';

  /** The cmesh options of the worker's catalog as checkboxes. \a values holds the changed ones by name; the worker
   * fills in the defaults of the others. */
  let { values = $bindable() }: { values: Record<string, boolean> } = $props();
  const options = $derived(app.sources?.cmesh_options ?? []);
</script>

{#if options.length > 0}
  <h4>Options</h4>
  {#each options as option (option.name)}
    <label class="option">
      <input
        type="checkbox"
        checked={values[option.name] ?? option.default}
        disabled={!option.effective}
        onchange={(e) => (values[option.name] = e.currentTarget.checked)}
      />
      {option.label}
    </label>
    <p class="muted note">{option.description}{#if option.note}{' '}{option.note}{/if}</p>
  {/each}
{/if}

<style>
  h4 {
    margin: 12px 0 4px;
    font-size: 12px;
    font-weight: 650;
  }
  .option {
    display: flex;
    gap: 6px;
    align-items: center;
    min-height: 26px;
  }
  .note {
    margin: 0 0 6px 22px;
    font-size: 12px;
  }
</style>
