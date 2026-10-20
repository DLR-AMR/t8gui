// The npm packages the web interface is built from, with the versions of package.json (read at build time by Vite),
// for the About dialog. The C++ libraries report themselves (see `libraries` in the status).

import type { Library } from './api/types';

declare const __NPM_PACKAGES__: { runtime: Record<string, string>; build: Record<string, string> };

const URLS: Record<string, string> = {
  svelte: 'https://svelte.dev',
  three: 'https://threejs.org',
  '@lucide/svelte': 'https://lucide.dev',
  vite: 'https://vite.dev',
  '@sveltejs/vite-plugin-svelte': 'https://github.com/sveltejs/vite-plugin-svelte',
  lightningcss: 'https://lightningcss.dev',
  typescript: 'https://www.typescriptlang.org',
  'svelte-check': 'https://github.com/sveltejs/language-tools',
  '@types/three': 'https://github.com/DefinitelyTyped/DefinitelyTyped',
  vitest: 'https://vitest.dev',
  '@playwright/test': 'https://playwright.dev',
};

function libraries(packages: Record<string, string>): Library[] {
  return Object.entries(packages).map(([name, version]) => ({ name, version, url: URLS[name] ?? '' }));
}

/** Packages inside the web interface that runs in the browser. */
export const runtimePackages = libraries(__NPM_PACKAGES__.runtime);
/** Packages that build and test it. */
export const buildPackages = libraries(__NPM_PACKAGES__.build);
