<script lang="ts">
  /** Icons of the forest operations, drawn on lucide's 24-unit grid so they sit well next to its icons. */
  let { name, size = 16 }: { name: 'forest' | 'adapt' | 'balance' | 'partition'; size?: number } = $props();
  const uid = $props.id();
  const maskId = `action-icon-${uid}`;
</script>

<svg
  xmlns="http://www.w3.org/2000/svg"
  width={size}
  height={size}
  viewBox="0 0 24 24"
  fill="none"
  stroke="currentColor"
  stroke-width="2"
  stroke-linecap="round"
  stroke-linejoin="round"
  aria-hidden="true"
>
  {#if name === 'forest'}
    <!-- Three conifers; the middle one stands in front and hides parts of the other two. -->
    <defs>
      <mask id={maskId}>
        <rect width="24" height="24" fill="#fff" />
        <path d="M12 2 17.5 16H6.5Z" fill="#000" stroke="#000" stroke-width="4" />
      </mask>
    </defs>
    <path mask="url(#{maskId})" d="M5 6 9 16.5H1Z M19 6 23 16.5h-8Z" />
    <path d="M5 16.5v5 M19 16.5v5" />
    <path d="M12 2 17.5 16H6.5Z M12 16v6" />
  {:else if name === 'adapt'}
    <!-- A quad, an arrow, and the quad refined into four. -->
    <rect x="1" y="8" width="8" height="8" rx="0.5" />
    <path d="M10.5 12h3 M12 10.5 13.5 12 12 13.5" />
    <rect x="15" y="8" width="8" height="8" rx="0.5" />
    <path d="M19 8v8 M15 12h8" />
  {:else if name === 'balance'}
    <!-- A large quad connected to two quads of the next level. -->
    <rect x="1.5" y="7.5" width="9" height="9" rx="0.5" />
    <rect x="17.5" y="2.5" width="5" height="5" rx="0.5" />
    <rect x="17.5" y="16.5" width="5" height="5" rx="0.5" />
    <path d="M10.5 12 17.5 5 M10.5 12l7 7" />
  {:else}
    <!-- A row of elements split between process 0 and process 1. -->
    <rect x="1.5" y="14.5" width="21" height="6" rx="0.5" />
    <path d="M6.75 14.5v6 M17.25 14.5v6 M12 2v20" />
    <g fill="currentColor" stroke="none" font-family="system-ui, sans-serif" font-size="7.5" font-weight="700" text-anchor="middle">
      <text x="5.75" y="10">p0</text>
      <text x="18.25" y="10">p1</text>
    </g>
  {/if}
</svg>
