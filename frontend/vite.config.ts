import { readFileSync } from 'node:fs';
import { defineConfig } from 'vitest/config';
import { svelte } from '@sveltejs/vite-plugin-svelte';

// During development the C++ server runs separately (default http://127.0.0.1:8080). Start it with
// --token <t> and export T8GUI_TOKEN=<t> before `npm run dev` so the proxy can authenticate.
const target = process.env.T8GUI_SERVER ?? 'http://127.0.0.1:8080';
const token = process.env.T8GUI_TOKEN ?? '';

const packageJson = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf8'));
// Svelte is compiled away, but its small runtime is part of the bundle.
const { svelte: svelteVersion, ...buildTools } = packageJson.devDependencies;

export default defineConfig({
  define: {
    // The versions shown in the About dialog (lib/credits.ts).
    __NPM_PACKAGES__: JSON.stringify({ runtime: { ...packageJson.dependencies, svelte: svelteVersion }, build: buildTools }),
  },
  plugins: [svelte()],
  build: {
    target: 'es2022',
    // Vite 6 minifies CSS with esbuild by default, which drops vendor prefixes that Safari needs (-webkit-user-select).
    cssMinify: 'lightningcss',
    chunkSizeWarningLimit: 1500,
  },
  worker: {
    format: 'es',
  },
  server: {
    proxy: {
      '/api': {
        target,
        changeOrigin: true,
        configure: (proxy) => {
          proxy.on('proxyReq', (request) => {
            request.setHeader('origin', target);
            if (token) request.setHeader('authorization', `Bearer ${token}`);
          });
        },
      },
    },
  },
  test: {
    environment: 'node',
    include: ['src/**/*.test.ts'],
  },
});
