<script lang="ts">
  import Modal from '../Modal.svelte';
  import { app } from '../../state/app.svelte';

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
</script>

<Modal title="t8gui" width="560px" onclose={() => (app.dialog = null)}>
  <p>
    t8gui {app.status?.server.version} · a self-hosted GUI for
    <a href="https://github.com/DLR-AMR/t8code" target="_blank" rel="noreferrer">t8code</a>
    {#if app.session?.t8code_version}{app.session.t8code_version}{/if}. GPL-2.0-or-later.
  </p>
  <p class="muted">
    Server {app.status?.server.hostname} · {app.status?.server.mpi} · gmsh {app.status?.server.gmsh || 'not available'}
  </p>
  <h4>Mouse and keyboard</h4>
  <table>
    <tbody>
      {#each shortcuts as [keys, action] (keys)}
        <tr><td><span class="kbd">{keys}</span></td><td>{action}</td></tr>
      {/each}
    </tbody>
  </table>
</Modal>

<style>
  h4 {
    margin: 14px 0 6px;
  }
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
  a {
    color: var(--accent);
  }
</style>
