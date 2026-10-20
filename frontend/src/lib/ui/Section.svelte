<script lang="ts">
  import { ChevronRight } from '@lucide/svelte';
  import { untrack, type Snippet } from 'svelte';
  import { load, save } from '../state/app.svelte';

  interface Props {
    /** Name under which the section remembers whether it is open. */
    id: string;
    title: string;
    /** Muted words after the title. */
    hint?: string;
    /** A section that is switched on and off (Clip, Threshold): its header carries the switch, and the content
     * shows while it is on. Without it, the header folds the section. */
    enabled?: boolean;
    onenable?: (enabled: boolean) => void;
    children: Snippet;
  }
  let { id, title, hint, enabled, onenable, children }: Props = $props();

  const key = $derived(`t8gui.section.${id}`);
  let open = $state(untrack(() => load(key, true)));

  function toggle() {
    open = !open;
    save(key, open);
  }
</script>

<section>
  {#if enabled === undefined}
    <button class="header" aria-expanded={open} onclick={toggle}>
      <span class="chevron" class:open><ChevronRight size={14} /></span>
      <h4>{title}{#if hint}{' '}<span class="muted">{hint}</span>{/if}</h4>
    </button>
  {:else}
    <label class="header">
      <input type="checkbox" checked={enabled} onchange={(e) => onenable?.(e.currentTarget.checked)} />
      <h4>{title}{#if hint}{' '}<span class="muted">{hint}</span>{/if}</h4>
    </label>
  {/if}
  {#if enabled ?? open}<div class="content">{@render children()}</div>{/if}
</section>

<style>
  section {
    border-bottom: 1px solid var(--border);
  }
  section:last-child {
    border-bottom: none;
  }
  .header {
    display: flex;
    align-items: center;
    gap: 6px;
    width: 100%;
    min-height: var(--row-h);
    margin: 4px 0;
    padding: 0;
    border: none;
    background: none;
    color: inherit;
    text-align: left;
    cursor: pointer;
  }
  .header input {
    width: 14px;
    margin: 0;
  }
  h4 {
    margin: 0;
  }
  .chevron {
    display: flex;
    color: var(--muted);
    transition: transform var(--dur-fast) var(--ease);
  }
  .chevron.open {
    transform: rotate(90deg);
  }
  .content {
    padding-bottom: 8px;
  }
</style>
