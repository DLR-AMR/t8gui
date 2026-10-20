<script lang="ts">
  import { Eye, EyeOff, Box, Pencil, Trash2, LoaderCircle } from '@lucide/svelte';
  import ActionIcon from './ActionIcon.svelte';
  import { app } from '../state/app.svelte';
  import { tooltip } from './tooltip';
  import Menu, { type MenuItem } from './Menu.svelte';
  import { objectActions } from './objectActions';

  /** Forests show the operation that created them. */
  function forestIcon(cmd: string) {
    return cmd === 'forest.adapt' ? 'adapt' : cmd === 'forest.balance' ? 'balance' : cmd === 'forest.partition' ? 'partition' : 'forest';
  }
  import type { PipelineObject } from '../api/types';

  interface Row {
    object: PipelineObject;
    depth: number;
  }

  /** Objects as a tree (children below their parent) flattened into rows. */
  const rows = $derived.by(() => {
    const children = new Map<number, PipelineObject[]>();
    for (const object of app.objects) {
      const list = children.get(object.parent) ?? [];
      list.push(object);
      children.set(object.parent, list);
    }
    const result: Row[] = [];
    const visit = (parent: number, depth: number) => {
      for (const object of children.get(parent) ?? []) {
        result.push({ object, depth });
        visit(object.id, depth + 1);
      }
    };
    visit(-1, 0);
    return result;
  });

  let renaming = $state<number | null>(null);
  let renameValue = $state('');

  function startRename(object: PipelineObject) {
    renaming = object.id;
    renameValue = object.name;
  }

  async function commitRename() {
    if (renaming !== null && renameValue.trim()) await app.rename(renaming, renameValue.trim());
    renaming = null;
  }

  async function remove(object: PipelineObject) {
    let derived = 0;
    for (let parents = [object.id]; parents.length > 0; ) {
      const children = app.objects.filter((o) => parents.includes(o.parent)).map((o) => o.id);
      derived += children.length;
      parents = children;
    }
    const ok = await app.confirm({
      title: `Delete ${object.name} from the pipeline?`,
      message: derived ? `The ${derived === 1 ? 'object' : `${derived} objects`} derived from it go too.` : '',
      action: 'Delete',
      danger: true,
    });
    if (ok) await app.remove(object.id);
  }

  function count(object: PipelineObject) {
    const n = object.info.num_elements;
    return n >= 1e6 ? `${(n / 1e6).toFixed(n >= 1e7 ? 0 : 1)}M` : n >= 1e4 ? `${Math.round(n / 1e3)}k` : String(n);
  }

  let list: HTMLUListElement;
  let menu = $state<{ object: PipelineObject; x: number; y: number } | null>(null);

  function menuItems(object: PipelineObject): (MenuItem | null)[] {
    return [
      { label: app.visibility[object.id] ? 'Hide' : 'Show', keys: 'Space', run: () => app.toggleVisibility(object.id) },
      { label: 'Rename', keys: 'F2', run: () => startRename(object) },
      null,
      ...objectActions(object).map((a) => ({ label: a.label, disabled: a.disabled, run: a.run })),
      null,
      { label: 'Delete from the pipeline', keys: 'Del', danger: true, run: () => remove(object) },
    ];
  }

  function openMenu(object: PipelineObject, x: number, y: number) {
    app.setActive(object.id);
    menu = { object, x, y };
  }

  /** Make the row of \a id the active one and give it the focus. */
  function goTo(id: number | undefined) {
    if (id === undefined) return;
    app.setActive(id);
    list.querySelector<HTMLElement>(`[data-object="${id}"]`)?.focus();
  }

  // The tree's keys follow the WAI-ARIA tree pattern: arrows move, Space shows or hides, Enter activates.
  function keydown(event: KeyboardEvent, object: PipelineObject) {
    const index = rows.findIndex((r) => r.object.id === object.id);
    if (event.key === 'ArrowDown') goTo(rows[index + 1]?.object.id);
    else if (event.key === 'ArrowUp') goTo(rows[index - 1]?.object.id);
    else if (event.key === 'Home') goTo(rows[0]?.object.id);
    else if (event.key === 'End') goTo(rows[rows.length - 1]?.object.id);
    else if (event.key === 'ArrowLeft') goTo(app.object(object.parent)?.id);
    else if (event.key === 'ArrowRight') goTo(rows.find((r) => r.object.parent === object.id)?.object.id);
    else if (event.key === 'Enter') app.setActive(object.id);
    else if (event.key === ' ') app.toggleVisibility(object.id);
    else if (event.key === 'F2') startRename(object);
    else if (event.key === 'Delete') void remove(object);
    else if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) {
      const rect = (event.currentTarget as HTMLElement).getBoundingClientRect();
      openMenu(object, rect.left + 24, rect.bottom);
    } else return;
    event.preventDefault();
  }
</script>

<section class="pipeline">
  <h3 class="section-title">Pipeline</h3>
  {#if rows.length === 0}
    <p class="empty muted">{app.running ? 'Open a file or create an example mesh.' : 'Start t8code to begin.'}</p>
  {/if}
  <ul role="tree" aria-label="Pipeline objects" bind:this={list}>
    {#each rows as { object, depth }, i (object.id)}
      <li
        role="treeitem"
        aria-selected={app.activeId === object.id}
        class:active={app.activeId === object.id}
        style:padding-left="{8 + depth * 16}px"
        data-object={object.id}
        tabindex={app.activeId === object.id || (i === 0 && !rows.some((r) => r.object.id === app.activeId)) ? 0 : -1}
        onclick={() => app.setActive(object.id)}
        oncontextmenu={(e) => {
          e.preventDefault();
          openMenu(object, e.clientX, e.clientY);
        }}
        onkeydown={(e) => keydown(e, object)}
        ondblclick={() => startRename(object)}
      >
        <button
          class="icon-btn eye"
          class:on={app.visibility[object.id]}
          aria-label={app.visibility[object.id] ? 'Hide' : 'Show'}
          use:tooltip={{ label: app.visibility[object.id] ? 'Hide' : 'Show' }}
          onclick={(e) => {
            e.stopPropagation();
            app.toggleVisibility(object.id);
          }}
        >
          {#if app.loadingMeshes[object.id]}<LoaderCircle size={15} class="spin" />{:else if app.visibility[object.id]}<Eye size={15} />{:else}<EyeOff size={15} />{/if}
        </button>
        <span class="kind" title={object.kind === 'cmesh' ? 'Coarse mesh' : 'Forest'}>
          {#if object.kind === 'cmesh'}<Box size={14} />{:else}<ActionIcon size={14} name={forestIcon(object.source.cmd)} />{/if}
        </span>
        {#if renaming === object.id}
          <!-- svelte-ignore a11y_autofocus -->
          <input
            class="rename"
            type="text"
            bind:value={renameValue}
            autofocus
            onclick={(e) => e.stopPropagation()}
            onkeydown={(e) => {
              e.stopPropagation();
              if (e.key === 'Enter') commitRename();
              if (e.key === 'Escape') renaming = null;
            }}
            onblur={commitRename}
          />
        {:else}
          <span class="name" title={object.name}>{object.name}</span>
          <span class="count num" title="{object.info.num_elements.toLocaleString()} {object.kind === 'cmesh' ? 'trees' : 'elements'}">{count(object)}</span>
          <span class="actions">
            <button class="icon-btn" use:tooltip={{ label: 'Rename', keys: 'F2' }} onclick={(e) => { e.stopPropagation(); startRename(object); }}><Pencil size={13} /></button>
            <button class="icon-btn" use:tooltip={{ label: 'Delete from the pipeline', keys: 'Del' }} onclick={(e) => { e.stopPropagation(); remove(object); }}><Trash2 size={13} /></button>
          </span>
        {/if}
      </li>
    {/each}
  </ul>
</section>
{#if menu}<Menu items={menuItems(menu.object)} x={menu.x} y={menu.y} onclose={() => (menu = null)} />{/if}

<style>
  .pipeline {
    flex: none;
    height: var(--pipeline, 180px);
    display: flex;
    flex-direction: column;
    border-bottom: 1px solid var(--border);
  }
  ul {
    min-height: 0;
    margin: 0;
    padding: 0 4px 8px;
    list-style: none;
    overflow-y: auto;
  }
  li {
    display: flex;
    align-items: center;
    gap: 4px;
    height: var(--row-h);
    padding-right: 4px;
    border-radius: var(--radius);
    cursor: default;
    user-select: none;
  }
  li:hover {
    background: var(--panel-2);
  }
  li.active {
    background: var(--accent-soft);
  }
  li:focus-visible {
    outline-offset: -2px;
  }
  .eye {
    width: 24px;
    height: 24px;
    color: var(--muted);
  }
  .eye.on {
    color: var(--accent-fg);
  }
  .kind {
    display: inline-flex;
    color: var(--text-2);
  }
  .name {
    flex: 1;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .count {
    padding: 0 6px;
    border-radius: var(--radius-pill);
    background: var(--panel-3);
    color: var(--text-2);
    font-size: var(--fs-xs);
  }
  .actions {
    display: none;
  }
  li:hover .actions,
  li.active .actions {
    display: inline-flex;
  }
  .actions .icon-btn {
    width: 22px;
    height: 22px;
  }
  .rename {
    flex: 1;
    height: 24px;
  }
  .empty {
    margin: 0;
    padding: 4px 12px 12px;
  }
  :global(.spin) {
    animation: spin 0.8s linear infinite;
  }
  @keyframes spin {
    to {
      transform: rotate(360deg);
    }
  }
</style>
