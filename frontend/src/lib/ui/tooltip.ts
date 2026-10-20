// Tooltips for buttons: what the button does, its keyboard shortcut and, while it is disabled, why. One shared
// element shows them: after a short delay on hover, at once on keyboard focus.

import type { Action } from 'svelte/action';

export interface TooltipOptions {
  label: string;
  /** Keyboard shortcut, e.g. 'R' or 'Ctrl+O'. */
  keys?: string;
  /** Why the button is disabled; shown only while it is. */
  disabledReason?: string;
}

const HOVER_DELAY_MS = 500;
let tip: HTMLDivElement | null = null;
let owner: HTMLElement | null = null;
let timer = 0;

function show(node: HTMLElement, options: TooltipOptions) {
  if (!tip) {
    tip = document.createElement('div');
    tip.className = 'tooltip';
    tip.setAttribute('role', 'tooltip');
    document.body.append(tip);
  }
  const label = document.createElement('span');
  label.textContent = options.label;
  tip.replaceChildren(label);
  if (options.keys) {
    const keys = document.createElement('span');
    keys.className = 'kbd';
    keys.textContent = options.keys;
    tip.append(keys);
  }
  const disabled = (node as HTMLButtonElement).disabled || node.classList.contains('disabled');
  if (disabled && options.disabledReason) {
    const reason = document.createElement('span');
    reason.className = 'reason';
    reason.textContent = options.disabledReason;
    tip.append(reason);
  }
  tip.style.display = 'flex';
  // Below the button, or above it near the bottom of the window; always inside the window.
  const anchor = node.getBoundingClientRect();
  const size = tip.getBoundingClientRect();
  const below = anchor.bottom + 6 + size.height <= window.innerHeight;
  tip.style.top = `${below ? anchor.bottom + 6 : anchor.top - 6 - size.height}px`;
  tip.style.left = `${Math.min(Math.max(8, anchor.left + anchor.width / 2 - size.width / 2), window.innerWidth - size.width - 8)}px`;
  owner = node;
}

function hide() {
  window.clearTimeout(timer);
  if (tip) tip.style.display = 'none';
  owner = null;
}

/** Give a button a tooltip; it also becomes the button's accessible name unless the button has an aria-label. */
export const tooltip: Action<HTMLElement, TooltipOptions> = (node, initial) => {
  let options = initial;
  const named = node.hasAttribute('aria-label');
  if (!named) node.setAttribute('aria-label', options.label);
  const enter = () => {
    window.clearTimeout(timer);
    timer = window.setTimeout(() => show(node, options), HOVER_DELAY_MS);
  };
  const focus = () => {
    if (node.matches(':focus-visible')) show(node, options);
  };
  const key = (event: KeyboardEvent) => {
    if (event.key === 'Escape') hide();
  };
  node.addEventListener('pointerenter', enter);
  node.addEventListener('pointerleave', hide);
  node.addEventListener('pointerdown', hide);
  node.addEventListener('focus', focus);
  node.addEventListener('blur', hide);
  node.addEventListener('keydown', key);
  return {
    update(next) {
      options = next;
      if (!named) node.setAttribute('aria-label', options.label);
      if (owner === node) show(node, options);
    },
    destroy() {
      node.removeEventListener('pointerenter', enter);
      node.removeEventListener('pointerleave', hide);
      node.removeEventListener('pointerdown', hide);
      node.removeEventListener('focus', focus);
      node.removeEventListener('blur', hide);
      node.removeEventListener('keydown', key);
      if (owner === node) hide();
    },
  };
};
