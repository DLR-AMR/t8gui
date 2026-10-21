<script lang="ts">
  import { tick, untrack } from 'svelte';
  import CodeField from '../CodeField.svelte';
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
  const dim = $derived(forest?.info.dim ?? 3);
  /** The kinds in the groups of the select. */
  const groups = $derived([
    { label: 'Scalar', kinds: kinds.filter((k) => !k.vector && k.id !== 'python') },
    { label: 'Vector', kinds: kinds.filter((k) => k.vector) },
    { label: 'Custom', kinds: kinds.filter((k) => k.id === 'python') },
  ]);
  /** The Python example the code is, or -1 for code of the user's own. */
  const example = $derived(kind?.examples?.findIndex((e) => e.setup === values.setup && e.element === values.element) ?? -1);
  const replaces = $derived((forest?.info.element_data ?? []).some((f) => f.name === name.trim()));

  /** The name a new field of a kind gets: its label without the explanation in parentheses. */
  const defaultName = (k: ElementDataKind) => k.label.replace(/\s*\(.*\)$/, '');
  const round = (v: number) => Number(v.toPrecision(6));

  /** Why a kind can not be chosen for this forest, or ''. */
  function unavailable(k: ElementDataKind): string {
    if (k.id === 'python' && pythonMissing) return 'not available';
    return dim < k.min_dim ? `needs a forest of dimension ${k.min_dim} or more` : '';
  }

  /** The defaults of a kind. Centers lie in the middle of the forest, Gaussians are a quarter of it wide, and a sine
   * wave fits twice along x; Python starts with the code of last time. */
  function defaults(k: ElementDataKind): Values {
    const result: Values = Object.fromEntries(k.params.map((p) => [p.name, p.default]));
    const box = app.meshes[forestId]?.bbox;
    if (box) {
      ['x', 'y', 'z'].forEach((axis, c) => {
        if (`center_${axis}` in result) result[`center_${axis}`] = round((box[c] + box[c + 3]) / 2);
      });
      if ('width' in result) result.width = round(Math.max(box[3] - box[0], box[4] - box[1], box[5] - box[2]) / 4) || 0.25;
      if (k.id === 'sine' && box[3] > box[0]) result.frequency_x = round(2 / (box[3] - box[0]));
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

  /** Replace the code with the example chosen in \a select, after asking if it is the user's own input. */
  async function useExample(select: HTMLSelectElement) {
    const chosen = kind?.examples?.[Number(select.value)];
    if (!chosen) return;
    if (example < 0 && !(await app.confirm({ title: `Replace your last input with “${chosen.label}”?`, message: '', action: 'Replace' }))) {
      select.value = String(example);
      return;
    }
    values = { ...values, components: chosen.components, setup: chosen.setup, element: chosen.element };
  }

  async function showPage(next: 'kind' | 'code') {
    page = next;
    await tick();
    if (next === 'kind') kindSelect?.focus();
    else if (setupField) {
      // Start at the top of the code, not with the caret at its end.
      setupField.focus({ preventScroll: true });
      setupField.setSelectionRange(0, 0);
      setupField.scrollTop = 0;
    }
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
</script>

<Modal title="Element data of {forest?.name ?? 'the forest'}" width={page === 'code' ? '760px' : '520px'} onclose={() => (app.dialog = null)}>
  {#if page === 'kind'}
    <label class="field">
      <span>Kind</span>
      <select bind:this={kindSelect} value={kindId} onchange={(e) => pick(e.currentTarget.value)}>
        {#each groups as group (group.label)}
          <optgroup label={group.label}>
            {#each group.kinds as k (k.id)}
              {@const reason = unavailable(k)}
              <option value={k.id} disabled={!!reason}>{k.label}{reason ? ` (${reason})` : ''}</option>
            {/each}
          </optgroup>
        {/each}
      </select>
    </label>
    {#if kind}
      <p class="muted description">
        {kind.description}
        {#if kind.vector}One component per dimension of the forest ({dim} here), so the style Vectors can draw it as arrows.{/if}
      </p>
    {/if}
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
    {#if kind?.examples?.length}
      <label class="field example">
        <span>Example</span>
        <select value={String(example)} onchange={(e) => useExample(e.currentTarget)}>
          {#if example < 0}<option value="-1" disabled>Your last input</option>{/if}
          {#each kind.examples as e, i (e.label)}<option value={String(i)}>{e.label}</option>{/each}
        </select>
      </label>
    {/if}
    <label class="code">
      <span>Setup <span class="muted">· runs once on every process</span></span>
      <CodeField rows={10} bind:field={setupField} bind:value={() => String(values.setup ?? ''), (code) => (values.setup = code)} />
    </label>
    <label class="code">
      <span>Element callback <span class="muted">· called for every element, returns its {Number(values.components) === 1 ? 'value' : `${values.components} values`}</span></span>
      <CodeField rows={16} bind:value={() => String(values.element ?? ''), (code) => (values.element = code)} />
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
  .example {
    margin-bottom: 8px;
  }
  .code {
    display: grid;
    gap: 4px;
    margin-bottom: 10px;
  }
</style>
