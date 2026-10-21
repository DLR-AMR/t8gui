<script lang="ts">
  // The options of a field select: the mesh's fields, then the element data under its own heading.
  import type { FieldOption } from '../viewer/coloring';

  let { fields }: { fields: FieldOption[] } = $props();
  const groups = $derived([...new Set(fields.flatMap((f) => (f.group ? [f.group] : [])))]);
</script>

{#each fields.filter((f) => !f.group) as f (f.id)}<option value={f.id}>{f.label}</option>{/each}
{#each groups as group (group)}
  <optgroup label={group}>
    {#each fields.filter((f) => f.group === group) as f (f.id)}<option value={f.id}>{f.label}</option>{/each}
  </optgroup>
{/each}
