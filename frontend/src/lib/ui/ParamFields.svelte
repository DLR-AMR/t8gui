<script lang="ts">
  // Form fields for the parameters of a catalog entry (example meshes, element data). Text parameters (code) need
  // more room; the dialogs show them themselves.
  import type { ExampleParam } from '../api/types';

  let { params, values = $bindable() }: { params: ExampleParam[]; values: Record<string, number | boolean | string> } = $props();
</script>

{#each params.filter((p) => p.type !== 'text') as param (param.name)}
  <label class="field">
    <span>{param.label}</span>
    {#if param.type === 'bool'}
      <span><input type="checkbox" checked={!!values[param.name]} onchange={(e) => (values[param.name] = (e.target as HTMLInputElement).checked)} /></span>
    {:else if param.type === 'eclass'}
      <select value={values[param.name]} onchange={(e) => (values[param.name] = (e.target as HTMLSelectElement).value)}>
        {#each param.choices ?? [] as choice (choice)}<option value={choice}>{choice}</option>{/each}
      </select>
    {:else}
      <input
        type="number"
        min={param.min}
        max={param.max}
        step={param.type === 'int' ? 1 : 'any'}
        value={values[param.name]}
        onchange={(e) => (values[param.name] = Number((e.target as HTMLInputElement).value))}
      />
    {/if}
  </label>
{/each}
