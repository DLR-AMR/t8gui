<script lang="ts">
  import Modal from '../Modal.svelte';
  import { app } from '../../state/app.svelte';
  import { buildPackages, runtimePackages } from '../../credits';
  import type { Library } from '../../api/types';

  const shortcuts: [string, string][] = [
    ['R / P / Z / S', 'Rotate, pan, zoom or select with the left mouse button'],
    ['Middle drag', 'Pan'],
    ['Right drag, wheel', 'Zoom (the wheel zooms towards the cursor)'],
    ['Shift + drag', 'Pan (rotate mode)'],
    ['Ctrl + drag', 'Roll (rotate mode)'],
    ['Double click', 'Rotate about the element under the cursor'],
    ['F', 'Fit the visible objects'],
    ['1 – 6, 0', 'Look along ±X, ±Y, ±Z; isometric view'],
    ['Click / Shift / Ctrl', 'Select / add / toggle elements (select mode)'],
    ['Drag a box', 'Select all visible elements inside it'],
    ['Esc', 'Clear the selection'],
    ['Ctrl + O', 'Open a mesh file'],
    ['`', 'Show or hide the console'],
    ['F2 / Delete', 'Rename / delete the focused pipeline object'],
  ];

  const linked = $derived([...(app.session?.libraries ?? []), ...(app.status?.server.libraries ?? [])]);
</script>

{#snippet credits(libraries: Library[])}
  <ul class="credits">
    {#each libraries as library (library.name)}
      <li>
        {#if library.url}<a href={library.url} target="_blank" rel="noreferrer">{library.name}</a>{:else}{library.name}{/if}
        <span class="muted">{library.version}</span>
      </li>
    {/each}
  </ul>
{/snippet}

<Modal title="t8gui" width="560px" onclose={() => (app.dialog = null)}>
  <p>
    t8gui {app.status?.server.version} · a self-hosted GUI for
    <a href="https://github.com/DLR-AMR/t8code" target="_blank" rel="noreferrer">t8code</a>
    {#if app.session?.t8code_version}{app.session.t8code_version}{/if}. GPL-2.0-or-later.
  </p>
  <p class="muted">
    Server {app.status?.server.hostname} · {app.status?.server.mpi}
  </p>
  <h4>Mouse and keyboard</h4>
  <table>
    <tbody>
      {#each shortcuts as [keys, action] (keys)}
        <tr><td><span class="kbd">{keys}</span></td><td>{action}</td></tr>
      {/each}
    </tbody>
  </table>
  <h4>Built with</h4>
  <p class="muted">t8gui stands on the work of these projects. Thank you! Their <a href="licenses.txt" target="_blank">license texts</a>.</p>
  {@render credits([...linked, ...runtimePackages])}
  <details>
    <summary class="muted">Tools that build and test the web interface</summary>
    {@render credits(buildPackages)}
  </details>
</Modal>

<style>
  table {
    width: 100%;
    border-collapse: collapse;
  }
  td {
    padding: 4px 0;
    border-top: 1px solid var(--border);
    vertical-align: top;
  }
  td:first-child {
    width: 170px;
  }
  .credits {
    margin: 0 0 8px;
    padding: 0;
    list-style: none;
    columns: 2;
    font-size: var(--fs-sm);
  }
  .credits li {
    padding: 2px 0;
    break-inside: avoid;
  }
  summary {
    cursor: pointer;
  }
  a {
    color: var(--accent-fg);
  }
</style>
