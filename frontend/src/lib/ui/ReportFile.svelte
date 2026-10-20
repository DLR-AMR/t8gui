<script lang="ts">
  import { api } from '../api/client';

  /** A written report: where it is (its archive, or its directory if packing failed), and an invitation to attach it
   * to an issue. */
  let { directory, archive }: { directory: string; archive?: string } = $props();
</script>

<input class="mono path" type="text" readonly value={archive || directory} aria-label="Report file" />
<p>
  You are welcome to <a href={api.issueUrl} target="_blank" rel="noreferrer">open an issue</a> about it on GitHub.
  {#if archive}
    Please attach this file, which holds the whole report: <a href={api.reportUrl(archive)} download>download it</a>.
  {:else}
    Please attach the files of this directory; packing them into one file failed (the console shows why).
  {/if}
</p>

<style>
  .path {
    display: block;
    width: 100%;
    box-sizing: border-box;
    margin: 0 0 6px;
  }
  p {
    margin: 0;
  }
  a {
    color: var(--accent-strong);
  }
</style>
