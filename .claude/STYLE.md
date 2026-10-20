# t8gui style guide

How t8gui looks, feels and reads. The tokens live in `frontend/src/app.css`; this guide says how to use them.
C++ follows t8code's coding guideline (see CLAUDE.md); the rules below add what is specific to t8gui.

## Principles

- **Like ParaView where people know it:** a pipeline on the left, properties below it, the 3D view in the middle, a
  view toolbar above that view, a status bar at the bottom. Don't move these around.
- **Calm and compact:** neutral grays, one blue accent, hairline borders, small rounded corners, no decoration.
  The mesh is the colorful part.
- **Plain words.** Say what happens ("Delete Level 3 from the pipeline?"), not how it is implemented. A button names
  its action; tooltips add the shortcut and, for a disabled button, why it is disabled.
- **Nothing that t8code doesn't do.** The UI shows t8code's options and errors as they are.

## Tokens: no literal values

- **Colors:** only CSS tokens (`--bg`, `--panel`, `--text`, `--muted`, `--accent`, `--border-control`, `--danger`,
  `--warning`, `--ok`, ...). Every change must look right in the light and the dark theme; check both.
  Text on an accent or danger fill uses `--accent-text` or `--on-danger`; accent-colored text and icons use
  `--accent-fg`. Don't write a hex color in a component. The categorical palette and colormaps live in
  `lib/viewer/colormaps.ts`.
- **Type:** `--fs-xs` (11), `--fs-sm` (12), `--fs-md` (13, body), `--fs-lg` (15), `--fs-xl` (17). One emphasis
  weight, `--fw-strong`. Numbers in tables, counts and readouts use tabular numerals (`.num`); code, ids and
  coordinates use `--mono`.
- **Corners:** `--radius-sm` (4, small chips), `--radius` (6, controls), `--radius-lg` (8, panels and dialogs),
  `--radius-pill`.
- **Sizes:** `--control-h` and `--row-h` (28), `--toolbar-h` (40), `--statusbar-h` (24), `--label-col` (96, the
  label column of property forms).
- **Motion:** `--dur-fast`, `--dur`, `--ease`. They are 0 under reduced motion; never animate with a literal time.
- **Shadows:** `--shadow-sm` for popovers and menus, `--shadow` for dialogs.
- **Contrast:** muted text, links, warnings and button text must stay readable (WCAG AA) in both themes. If you
  change a token, check it against its background.

## Components

- **Buttons:** `.btn` (outlined), `.btn.primary` (one per dialog or panel: the main action), `.btn.ghost`
  (toolbar), `.icon-btn` (icon only, needs a tooltip), `.btn.primary.danger` for destructive confirmations. Icons
  come from lucide at 16 px (15 px in panels); never add another icon set.
- **Tooltips:** `use:tooltip={{ label, keys?, disabledReason? }}` from `lib/ui/tooltip.ts` on every icon button. The
  label is also the accessible name.
- **Dialogs:** `Modal` (it traps and restores keyboard focus). Title in the header, one primary button, Escape
  closes. Destructive actions ask with `app.confirm()`.
- **Panels:** collapsible groups use `lib/ui/Section.svelte` (the state is remembered). A sub-heading inside a panel
  is the global `h4`; don't restyle it locally. Splitters need a `label` and a default size and work with the keys.
- **Menus:** `lib/ui/Menu.svelte`. An action that is offered in a menu and a panel comes from one place
  (`lib/ui/objectActions.ts`).
- **Disabled, not hidden:** an option that doesn't apply is greyed out with the reason in a tooltip or a note, so
  people learn it exists. Hide only what makes no sense at all (e.g. coloring without a display).
- **Messages:** errors stay until closed and show t8code's text unchanged. Other notices disappear by themselves and
  wait while the pointer is over them. Busy indicators appear only after 300 ms and say what is happening.

## Keyboard and accessibility

- Everything reachable by mouse is reachable by keyboard, with one visible focus ring (the global
  `:focus-visible` outline in `--accent-fg`). Don't remove or replace it.
- Lists and trees use arrow keys, Home/End, Enter and Space; shortcuts are listed in the About dialog and in the
  tooltips.
- Labels, roles and `aria-label`s are part of the UI: end-to-end tests find controls by role and name.
- Respect `prefers-reduced-motion` and the system color scheme (the theme button cycles system, light, dark).

## Layout

- The toolbar fits down to 1100 px: below about 1150 px, buttons show only their icons. Panel sizes persist
  (`t8gui.layout`); a double click on a splitter resets it.
- Spacing is a multiple of 2 px, usually 4, 6, 8, 12 or 16. Panel content has a 12 px side padding.
- The viewport owns the remaining space; overlays (legend, axes) sit inside it and never push the layout.

## Code

- **Svelte 5 runes** (`$state`, `$derived`, `$effect`, `$props`) and strict TypeScript; `npm run check` fails on
  warnings. Components are named in PascalCase, helpers and stores in lower camel case.
- **State** lives in the store (`lib/state/app.svelte.ts`); components read it and call its methods. Per-viewer
  conveniences (folded sections, panel sizes) go to `localStorage` under a `t8gui.` key and must work without it.
- **Heavy work** on big meshes belongs in the mesh Web Worker or on the GPU, never on the main thread.
- **Offline:** no CDNs, no web fonts; the font stack is the system's.
- **Comments** explain why, not what. No TODOs. Match the density of the surrounding file.
- **Verify** UI changes with screenshots (Playwright) in both themes at 1440 and 1100 px width.

## Words

- English, sentence case ("Create forest", not "Create Forest"). Use t8code's terms: cmesh, forest, tree, element,
  ghost, partition, balance, adapt.
- Don't say "fetch", "store", "payload" or other developer words in the UI; say what it means for the user.
- A pipeline object is deleted "from the pipeline"; input files are never touched.

## Adding a library

Every new C++ library or npm package must be compatible with GPL-2.0-or-later (see CLAUDE.md), is credited in the
About dialog (this happens automatically for CMake dependencies and `package.json`), and has its license text in
`THIRD_PARTY_LICENSES.txt`.
