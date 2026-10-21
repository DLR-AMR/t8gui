<script lang="ts">
  // A field for Python code: a text area whose text is transparent, over a copy of the text with the syntax colored.
  // Tab indents and Enter keeps the indentation (one step more after a colon). As in code editors, Escape and then
  // Tab leaves the field; a second Escape closes the dialog.
  import type { Action } from 'svelte/action';
  import { highlightPython } from './python';

  let { value = $bindable(), rows, field = $bindable() }: { value: string; rows: number; field?: HTMLTextAreaElement } = $props();
  let copy: HTMLPreElement;

  const codeKeys: Action<HTMLTextAreaElement> = (area) => {
    let leaving = false;
    const insert = (text: string) => {
      // insertText keeps the browser's undo history; setRangeText is the fallback.
      if (!document.execCommand('insertText', false, text)) {
        area.setRangeText(text, area.selectionStart, area.selectionEnd, 'end');
        area.dispatchEvent(new Event('input', { bubbles: true }));
      }
    };
    const keydown = (event: KeyboardEvent) => {
      if (event.key === 'Escape') {
        if (!leaving) event.stopPropagation();
        leaving = true;
        return;
      }
      const wasLeaving = leaving;
      leaving = false;
      if (event.key === 'Tab' && !event.shiftKey && !wasLeaving) {
        event.preventDefault();
        event.stopPropagation();
        insert('    ');
      } else if (event.key === 'Enter' && !event.shiftKey && !event.ctrlKey && !event.altKey && !event.metaKey) {
        const before = area.value.slice(0, area.selectionStart);
        const line = before.slice(before.lastIndexOf('\n') + 1);
        event.preventDefault();
        insert('\n' + /^ */.exec(line)![0] + (line.trimEnd().endsWith(':') ? '    ' : ''));
      }
    };
    area.addEventListener('keydown', keydown);
    return { destroy: () => area.removeEventListener('keydown', keydown) };
  };

  function follow() {
    copy.scrollTop = field!.scrollTop;
    copy.scrollLeft = field!.scrollLeft;
  }
</script>

<div class="code-field">
  <!-- The final newline keeps the copy as tall as the text area when the text ends with an empty line. -->
  <pre class="copy mono" aria-hidden="true" bind:this={copy}>{@html highlightPython(value)}{'\n'}</pre>
  <textarea
    bind:this={field}
    bind:value
    class="mono"
    {rows}
    spellcheck="false"
    autocapitalize="off"
    autocomplete="off"
    wrap="off"
    onscroll={follow}
    use:codeKeys
  ></textarea>
</div>

<style>
  .code-field {
    position: relative;
  }
  .copy,
  textarea {
    box-sizing: border-box;
    margin: 0;
    padding: 6px 8px;
    border: 1px solid var(--border-control);
    border-radius: var(--radius);
    font-family: var(--mono);
    font-size: var(--fs-sm);
    line-height: 1.5;
    tab-size: 4;
    white-space: pre;
  }
  .copy {
    position: absolute;
    inset: 0;
    overflow: hidden;
    background: var(--panel);
    color: var(--text);
    pointer-events: none;
  }
  textarea {
    position: relative;
    display: block;
    width: 100%;
    background: transparent;
    color: transparent;
    caret-color: var(--text);
    resize: vertical;
  }
  .copy :global(.keyword) {
    color: var(--code-keyword);
  }
  .copy :global(.string) {
    color: var(--code-string);
  }
  .copy :global(.comment) {
    color: var(--code-comment);
    font-style: italic;
  }
  .copy :global(.number) {
    color: var(--code-number);
  }
  .copy :global(.function) {
    color: var(--code-function);
  }
  .copy :global(.builtin) {
    color: var(--code-builtin);
  }
</style>
