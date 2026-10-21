<script module lang="ts">
  /** The open dialogs, the topmost last. Only that one takes the keyboard: a question can open over a dialog. */
  const open: object[] = [];
</script>

<script lang="ts">
  import { X } from '@lucide/svelte';
  import { onMount, type Snippet } from 'svelte';

  interface Props {
    title: string;
    width?: string;
    onclose?: () => void;
    children: Snippet;
    footer?: Snippet;
  }
  let { title, width = '520px', onclose, children, footer }: Props = $props();

  const FOCUSABLE = 'button, [href], input:not([type=hidden]), select, textarea, [tabindex]:not([tabindex="-1"])';
  let box: HTMLDivElement;
  /** Focus goes back here when the dialog closes (read before the dialog's own fields take focus). */
  const opener = document.activeElement as HTMLElement | null;
  /** This dialog in `open`. */
  const self = {};

  /** What can take focus in the dialog, in order. */
  function focusable() {
    return [...box.querySelectorAll<HTMLElement>(FOCUSABLE)].filter((e) => !(e as HTMLButtonElement).disabled && e.offsetParent !== null);
  }

  onMount(() => {
    open.push(self);
    // Start in the first field, else on the first button of the footer (Cancel, never a destructive action).
    if (!box.contains(document.activeElement)) {
      const items = focusable();
      (items.find((e) => e.closest('.body') && e.matches('input, select, textarea')) ?? items.find((e) => e.closest('footer')) ?? items[0])?.focus();
    }
    return () => {
      open.splice(open.indexOf(self), 1);
      if (opener?.isConnected) opener.focus();
    };
  });

  function keydown(event: KeyboardEvent) {
    if (open.at(-1) !== self) return;
    if (event.key === 'Escape' && onclose) {
      event.stopPropagation();
      onclose();
    } else if (event.key === 'Tab') {
      // Keep the keyboard inside the dialog.
      const items = focusable();
      if (items.length === 0) return;
      const inside = box.contains(document.activeElement);
      if (event.shiftKey && (!inside || document.activeElement === items[0])) {
        event.preventDefault();
        items[items.length - 1].focus();
      } else if (!event.shiftKey && (!inside || document.activeElement === items[items.length - 1])) {
        event.preventDefault();
        items[0].focus();
      }
    }
  }
</script>

<svelte:window onkeydown={keydown} />

<div class="backdrop" role="presentation" onmousedown={(e) => e.target === e.currentTarget && onclose?.()}>
  <div class="modal" role="dialog" aria-modal="true" aria-label={title} style:width bind:this={box}>
    <header>
      <h2>{title}</h2>
      {#if onclose}
        <button class="icon-btn" aria-label="Close" onclick={onclose}><X size={16} /></button>
      {/if}
    </header>
    <div class="body">{@render children()}</div>
    {#if footer}<footer>{@render footer()}</footer>{/if}
  </div>
</div>

<style>
  .backdrop {
    position: fixed;
    inset: 0;
    z-index: 50;
    display: grid;
    place-items: center;
    background: color-mix(in srgb, var(--bg) 55%, transparent);
    backdrop-filter: blur(2px);
  }
  .modal {
    display: flex;
    flex-direction: column;
    max-width: calc(100vw - 32px);
    max-height: calc(100vh - 48px);
    border: 1px solid var(--border);
    border-radius: var(--radius-lg);
    background: var(--panel);
    box-shadow: var(--shadow);
  }
  header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding: 12px 12px 8px 16px;
  }
  h2 {
    margin: 0;
    font-size: var(--fs-lg);
    font-weight: var(--fw-strong);
  }
  .body {
    padding: 4px 16px 12px;
    overflow: auto;
  }
  footer {
    display: flex;
    justify-content: flex-end;
    gap: 8px;
    padding: 10px 16px 14px;
    border-top: 1px solid var(--border);
  }
</style>
