<script lang="ts">
  import { onMount } from 'svelte';

  export interface MenuItem {
    label: string;
    /** Keyboard shortcut shown on the right. */
    keys?: string;
    /** Why the item can not be chosen now. */
    disabled?: string;
    danger?: boolean;
    run: () => unknown;
  }

  /** A context menu at (\a x, \a y) in the window. null in \a items draws a separator. */
  let { items, x, y, onclose }: { items: (MenuItem | null)[]; x: number; y: number; onclose: () => void } = $props();
  let menu: HTMLUListElement;
  let left = $state(0);
  let top = $state(0);
  const opener = document.activeElement as HTMLElement | null;

  function buttons() {
    return [...menu.querySelectorAll<HTMLButtonElement>('button:not(:disabled)')];
  }

  onMount(() => {
    // Inside the window, also near its right and bottom edges.
    const size = menu.getBoundingClientRect();
    left = Math.min(x, window.innerWidth - size.width - 4);
    top = Math.min(y, window.innerHeight - size.height - 4);
    buttons()[0]?.focus();
    const outside = (event: PointerEvent) => {
      if (!menu.contains(event.target as Node)) onclose();
    };
    window.addEventListener('pointerdown', outside, true);
    return () => window.removeEventListener('pointerdown', outside, true);
  });

  function close() {
    onclose();
    if (opener?.isConnected) opener.focus();
  }

  function choose(item: MenuItem) {
    close();
    item.run();
  }

  function keydown(event: KeyboardEvent) {
    const list = buttons();
    const index = list.indexOf(document.activeElement as HTMLButtonElement);
    if (event.key === 'ArrowDown') list[(index + 1) % list.length]?.focus();
    else if (event.key === 'ArrowUp') list[(index - 1 + list.length) % list.length]?.focus();
    else if (event.key === 'Home') list[0]?.focus();
    else if (event.key === 'End') list[list.length - 1]?.focus();
    else if (event.key === 'Escape' || event.key === 'Tab') close();
    else return;
    event.preventDefault();
    event.stopPropagation();
  }
</script>

<ul class="menu" role="menu" bind:this={menu} style:left="{left}px" style:top="{top}px" onkeydown={keydown}>
  {#each items as item, i (i)}
    {#if item}
      <li role="none">
        <button role="menuitem" class:danger={item.danger} disabled={!!item.disabled} title={item.disabled} onclick={() => choose(item)}>
          <span>{item.label}</span>
          {#if item.keys}<span class="kbd">{item.keys}</span>{/if}
        </button>
      </li>
    {:else}
      <li role="separator" class="separator"></li>
    {/if}
  {/each}
</ul>

<style>
  .menu {
    position: fixed;
    z-index: 70;
    min-width: 200px;
    margin: 0;
    padding: 4px;
    border-radius: var(--radius-lg);
    background: var(--panel);
    box-shadow: var(--shadow);
    list-style: none;
  }
  button {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 16px;
    width: 100%;
    height: var(--row-h);
    padding: 0 8px;
    border: none;
    border-radius: var(--radius-sm);
    background: none;
    color: var(--text);
    text-align: left;
    cursor: pointer;
  }
  button:hover:not(:disabled),
  button:focus-visible {
    background: var(--accent-soft);
    outline: none;
  }
  button:disabled {
    color: var(--muted);
    cursor: default;
  }
  .danger {
    color: var(--danger);
  }
  .separator {
    height: 1px;
    margin: 4px 6px;
    background: var(--border);
  }
</style>
