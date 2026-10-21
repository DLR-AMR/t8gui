<script lang="ts">
  import { tick, untrack } from 'svelte';
  import type { Action } from 'svelte/action';
  import Modal from '../Modal.svelte';
  import ParamFields from '../ParamFields.svelte';
  import { app, load, save } from '../../state/app.svelte';
  import type { ElementDataKind } from '../../api/types';

  type Values = Record<string, number | boolean | string>;
  /** The last Python code, so it is there again next time. */
  const PYTHON_KEY = 't8gui.elementData.python';

  const forestId = untrack(() => (app.dialogContext.forest as number) ?? app.activeId ?? -1);
  /** The field to edit, if the dialog was opened for one. */
  const editing = untrack(() => app.dialogContext.name as string | undefined);
  const forest = $derived(app.object(forestId));
  const kinds = $derived(app.sources?.element_data ?? []);
  const python = $derived(app.sources?.capabilities.python);
  const pythonMissing = $derived(python?.version ? '' : (python?.error ?? 'Python is not available'));

  let kindId = $state('gaussian');
  let values = $state<Values>({});
  let name = $state('');
  let nameEdited = $state(false);
  let page = $state<'kind' | 'code'>('kind');
  let creating = $state(false);
  /** Why creating failed, e.g. Python's traceback; shown in the dialog, next to the code to fix. */
  let error = $state('');
  let setupField = $state<HTMLTextAreaElement>();
  let kindSelect = $state<HTMLSelectElement>();

  const kind = $derived(kinds.find((k) => k.id === kindId));
  const isPython = $derived(kindId === 'python');
  const replaces = $derived((forest?.info.element_data ?? []).some((f) => f.name === name.trim()));

  /** The name a new field of a kind gets: its label without the explanation in parentheses. */
  const defaultName = (k: ElementDataKind) => k.label.replace(/\s*\(.*\)$/, '');
  const round = (v: number) => Number(v.toPrecision(6));

  /** The defaults of a kind. A Gaussian starts in the middle of the forest, a quarter of it wide; Python with the
   * code of last time. */
  function defaults(k: ElementDataKind): Values {
    const result: Values = Object.fromEntries(k.params.map((p) => [p.name, p.default]));
    const box = app.meshes[forestId]?.bbox;
    if (k.id === 'gaussian' && box) {
      ['x', 'y', 'z'].forEach((axis, c) => (result[`center_${axis}`] = round((box[c] + box[c + 3]) / 2)));
      result.width = round(Math.max(box[3] - box[0], box[4] - box[1], box[5] - box[2]) / 4) || 0.25;
    }
    if (k.id === 'python') Object.assign(result, load<Values>(PYTHON_KEY, {}));
    return result;
  }

  function pick(id: string) {
    kindId = id;
    const k = kinds.find((x) => x.id === id);
    if (!k) return;
    values = defaults(k);
    if (!nameEdited) name = defaultName(k);
  }

  // Start with the field to edit, else with a Gaussian.
  untrack(() => {
    const field = (forest?.info.element_data ?? []).find((f) => f.name === editing);
    if (field) {
      kindId = field.generator.kind;
      values = { ...(field.generator.params as Values) };
      name = field.name;
      nameEdited = true;
    } else {
      pick('gaussian');
    }
  });

  async function showPage(next: 'kind' | 'code') {
    page = next;
    await tick();
    (next === 'code' ? setupField : kindSelect)?.focus();
  }

  async function create() {
    if (!kind) return;
    creating = true;
    error = '';
    const params = $state.snapshot(values);
    if (isPython) save(PYTHON_KEY, { components: params.components, setup: params.setup, element: params.element });
    const result = await app.addElementData(forestId, { name: name.trim() || defaultName(kind), kind: kindId, params }, (message) => (error = message));
    creating = false;
    if (result) app.dialog = null;
  }

  /** Keys of a code field: Tab indents and Enter keeps the indentation (one step more after a colon). As in code
   * editors, Escape and then Tab leaves the field; a second Escape closes the dialog. */
  const codeKeys: Action<HTMLTextAreaElement> = (field) => {
    let leaving = false;
    const insert = (text: string) => {
      // insertText keeps the browser's undo history; setRangeText is the fallback.
      if (!document.execCommand('insertText', false, text)) {
        field.setRangeText(text, field.selectionStart, field.selectionEnd, 'end');
        field.dispatchEvent(new Event('input', { bubbles: true }));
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
        const before = field.value.slice(0, field.selectionStart);
        const line = before.slice(before.lastIndexOf('\n') + 1);
        event.preventDefault();
        insert('\n' + /^ */.exec(line)![0] + (line.trimEnd().endsWith(':') ? '    ' : ''));
      }
    };
    field.addEventListener('keydown', keydown);
    return { destroy: () => field.removeEventListener('keydown', keydown) };
  };
</script>

<Modal title="Element data of {forest?.name ?? 'the forest'}" width={page === 'code' ? '760px' : '520px'} onclose={() => (app.dialog = null)}>
  {#if page === 'kind'}
    <label class="field">
      <span>Kind</span>
      <select bind:this={kindSelect} value={kindId} onchange={(e) => pick(e.currentTarget.value)}>
        {#each kinds as k (k.id)}<option value={k.id} disabled={k.id === 'python' && !!pythonMissing}>{k.label}</option>{/each}
      </select>
    </label>
    {#if kind}<p class="muted description">{kind.description}</p>{/if}
    {#if pythonMissing}<p class="muted description">Custom (Python function) is not available: {pythonMissing}</p>{/if}
    <label class="field">
      <span>Name</span>
      <input
        type="text"
        value={name}
        oninput={(e) => {
          name = e.currentTarget.value;
          nameEdited = true;
        }}
      />
    </label>
    {#if kind}<ParamFields params={kind.params} bind:values />{/if}
    <p class="muted note">
      {#if replaces}Replaces the element data “{name.trim()}” of this forest.{' '}{/if}
      The data follows the forest when it is adapted, balanced or partitioned: refined elements keep the value of their
      parent, coarsened families get their mean.
    </p>
  {:else}
    <label class="code">
      <span>Setup <span class="muted">· runs once on every process</span></span>
      <textarea
        bind:this={setupField}
        class="mono"
        rows="7"
        spellcheck="false"
        autocapitalize="off"
        autocomplete="off"
        wrap="off"
        value={String(values.setup ?? '')}
        oninput={(e) => (values.setup = e.currentTarget.value)}
        use:codeKeys
      ></textarea>
    </label>
    <label class="code">
      <span>Element <span class="muted">· called for every element, returns its {Number(values.components) === 1 ? 'value' : `${values.components} values`}</span></span>
      <textarea
        class="mono"
        rows="12"
        spellcheck="false"
        autocapitalize="off"
        autocomplete="off"
        wrap="off"
        value={String(values.element ?? '')}
        oninput={(e) => (values.element = e.currentTarget.value)}
        use:codeKeys
      ></textarea>
    </label>
    <p class="muted note">
      Tab indents; Esc, then Tab moves on. print() writes to the log. Python {python?.version} · <span class="mono">{python?.path}</span>
    </p>
  {/if}
  {#if error}<pre class="error mono" role="alert">{error}</pre>{/if}
  {#snippet footer()}
    {#if page === 'code'}
      <button class="btn" onclick={() => showPage('kind')}>Back</button>
    {:else}
      <button class="btn" onclick={() => (app.dialog = null)}>Cancel</button>
    {/if}
    {#if isPython && page === 'kind'}
      <button class="btn primary" disabled={!!pythonMissing} onclick={() => showPage('code')}>Next</button>
    {:else}
      <button class="btn primary" disabled={creating || !kind || !forest} onclick={create}>{creating ? 'Creating…' : replaces ? 'Replace' : 'Create'}</button>
    {/if}
  {/snippet}
</Modal>

<style>
  .description,
  .note {
    margin: 0 0 10px;
    font-size: var(--fs-sm);
  }
  .note {
    margin-top: 8px;
  }
  .description {
    margin-top: 4px;
  }
  .error {
    max-height: 160px;
    margin: 0;
    padding: 6px 8px;
    overflow: auto;
    border: 1px solid var(--danger);
    border-radius: var(--radius);
    background: var(--danger-soft);
    font-size: var(--fs-sm);
    white-space: pre-wrap;
  }
  .code {
    display: grid;
    gap: 4px;
    margin-bottom: 10px;
  }
  textarea {
    display: block;
    width: 100%;
    box-sizing: border-box;
    padding: 6px 8px;
    border: 1px solid var(--border-control);
    border-radius: var(--radius);
    background: var(--panel);
    font-family: var(--mono);
    font-size: var(--fs-sm);
    tab-size: 4;
    resize: vertical;
  }
</style>
